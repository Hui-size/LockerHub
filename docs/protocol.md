# LockerHub JSON Lines 协议 v1

[全流程开发任务书](LockerHub_全流程开发任务书.md)第 5 章定义双方通信约定。[共享协议](../common/protocol.pri)供 qmake 工程引用。

## 传输与分帧

默认管理端监听 `127.0.0.1:9000`，模拟器发起连接。每条消息为一个紧凑 UTF-8 JSON 对象，发送时加 LF，接收允许 LF 或 CRLF。64 KiB 上限按 JSON 正文字节计算，排除换行分隔符。

每条连接持有一个 `FrameDecoder`。收到字节后调用 `feed()`，它按接收顺序返回完整报文和错误。半帧保留到下一批字节，UTF-8 解码在收齐整帧后执行。非法 UTF-8、非法 JSON 或字段错误仅丢弃该帧。超过长度时返回 `FrameTooLong`，`mustDisconnect()` 置为真，调用方须关闭该连接。错误描述只含固定文字或字段名，便于限长记录。

## 公共字段

| 字段 | 类型与含义 |
|---|---|
| `version` | 整数，固定为 1 |
| `type` | 下表中的消息类型 |
| `device_id` | `A01`、`B01` 或 `C01` |
| `session_id` | 模拟器每次连接生成的新 UUID，采用带连字符的非空 UUID |
| `seq` | 整数，范围 1 至 9007199254740991。每个会话按发送方向从 1 递增 |
| `timestamp` | UTC ISO 8601 毫秒时间，例如 `2026-12-04T08:30:00.123Z`。接收也支持 `+00:00` |
| `payload` | 当前消息的 JSON 对象 |
| `request_id` | `command` 和 `ack` 必填的带连字符非空 UUID，ACK 回传原命令 ID |

## 消息与字段

| 类型 | 方向 | `payload` |
|---|---|---|
| `register` | 模拟器 → 主端 | `name` 非空字符串，`locker_count` 固定为 12 |
| `register_ack` | 主端 → 模拟器 | `ok` 布尔值，失败时 `error` 为非空字符串 |
| `heartbeat` | 模拟器 → 主端 | `uptime_ms` 非负整数，上限与 `seq` 相同 |
| `snapshot` | 模拟器 → 主端 | `lockers` 含本柜 12 个唯一格口；每个格口都必须含下行 `state` 的必需字段，另含 `size` |
| `state` | 模拟器 → 主端 | `locker_id`、`door`、`occupancy`、`health`，`active_request_id` 可空 |
| `command` | 主端 → 模拟器 | `action`、`locker_id`、`purpose`、`params` 对象 |
| `ack` | 模拟器 → 主端 | `action`、`locker_id`、`ok` 布尔值、`error_code` 字符串（失败时非空）、`message` 字符串 |
| `event` | 模拟器 → 主端 | `event_id` UUID、`code` 和 `severity` 非空字符串、`message` 字符串，`locker_id` 与 `related_request_id` 可空 |

- `locker_id` 以本柜编号开头，后接 `-01` 至 `-12`。可空字段可省略或传 JSON `null`。非空的 `active_request_id` 和 `related_request_id` 使用 UUID。
- `size` 为 `S`、`M`、`L`。门状态为 `UNKNOWN`、`CLOSED`、`OPEN`；占用为 `UNKNOWN`、`EMPTY`、`OCCUPIED`；健康为 `UNKNOWN`、`NORMAL`、`FAULT`。
- `action` 支持 `open_door`、`close_door`、`request_snapshot`；只有请求快照时的命令及 ACK 允许 `locker_id` 可空。`purpose` 为 `deposit`、`pickup` 或 `maintenance`。关联既有操作的关门命令使用 `params.operation_request_id`，值为 UUID。设备根据会话中的业务上下文判断能否执行。
- 快照逐项校验，通过后才返回完整消息。示例错误码有 `INVALID_FIELD`、`UNKNOWN_LOCKER`、`OFFLINE`、`BUSY`、`FAULT`、`INVALID_STATE`、`REQUEST_CONFLICT`。

## 会话与业务约定

先注册，注册通过后将设备和会话与连接绑定。 主端收到会话首条合法心跳和完整快照后发布在线。距上次合法心跳满 10 秒时丢弃当前会话，保留最后上报作为过期数据。重新注册后仍须重新同步。重复在线设备连接应被拒绝，旧连接清理后可重连。新会话重置两个发送方向的序号。 第一条有效消息须为序号 1 的注册，主端应答序号为 1。重复设备、非法注册序号和复用该设备最近一次会话 UUID 分别返回 `DEVICE_BUSY`、`INVALID_SEQUENCE`、`SESSION_REUSED` 后断开。未知设备或无有效注册直接断开。重复及过旧序号由会话层忽略并记录，旧会话消息不能覆盖新会话。重复命令按请求 ID 返回已知结果，避免重复执行。

心跳间隔为 3 秒，10 秒无合法心跳判离线；在线判定和超时使用本地单调计时。重连采用 1、2、4、8 秒退避并支持手动停止。重连后需注册并同步全量快照，之后才开放控制。

ACK 应匹配会话、设备、请求 ID、动作和格口。默认 ACK 超时 3 秒，一般状态确认 5 秒，业务关门可用 25 秒。成功 ACK 后仍需对应设备状态；状态先到时按关联 ID 缓存，超时标记待核对。快照请求先回 ACK 再发全量快照；其他上报不要求 command ACK。可发新快照请求核对，开门超时后禁止自动重发。

## 示例

以下是协议样例，实际传输时在每条末尾追加 LF。

```json
{"version":1,"type":"command","device_id":"A01","session_id":"3e3cee3c-be67-410e-b75d-7940c9d510cb","seq":2,"timestamp":"2026-12-04T08:30:00.123Z","request_id":"96d44a17-deae-421c-a105-5dc7605a5331","payload":{"action":"open_door","locker_id":"A01-01","purpose":"deposit","params":{}}}
```

```json
{"version":1,"type":"ack","device_id":"A01","session_id":"3e3cee3c-be67-410e-b75d-7940c9d510cb","seq":5,"timestamp":"2026-12-04T08:30:00.180Z","request_id":"96d44a17-deae-421c-a105-5dc7605a5331","payload":{"action":"open_door","locker_id":"A01-01","ok":true,"error_code":"","message":"accepted"}}
```

```json
{"version":1,"type":"state","device_id":"A01","session_id":"3e3cee3c-be67-410e-b75d-7940c9d510cb","seq":6,"timestamp":"2026-12-04T08:30:00.200Z","payload":{"locker_id":"A01-01","door":"OPEN","occupancy":"EMPTY","health":"NORMAL","active_request_id":"96d44a17-deae-421c-a105-5dc7605a5331"}}
```

## 模拟维护控制

维护开关门命令使用 purpose=maintenance。主端记录待发操作后下发，按设备、会话、请求 UUID、动作和格口匹配 ACK。只有收到匹配的成功 ACK 和目标门状态上报，主端才完成操作。模拟器通过 state.active_request_id 回传此次 UUID，维护动作只更新门状态。

ACK 默认等待 3 秒，成功 ACK 之后默认等待门状态 5 秒。任一超时或会话断开会保留格口并标记待核对。状态先到时暂存匹配结果。模拟器对相同 UUID 和相同命令复用 ACK，拒绝同 UUID 的不同命令。请求快照在 ACK 后返回全量快照。

## 存件开门

主端完成业务预留后使用 purpose=deposit 的 open_door。预留操作编号与 request_id 一致。模拟器先校验目标格口为关闭、空闲、健康，再保存开启状态并回 ACK 和关联的 state。已开始存件的格口拒绝其他开关门命令。成功 ACK 和关联的 OPEN 到齐后，主端进入 WAIT_CLOSE。

## 存件办结状态

模拟放入后上报 OPEN + OCCUPIED。用户在模拟器关闭柜门时上报 CLOSED 及当前占用。两种 state 均沿用存件开门的 active_request_id。主端只在等待关门阶段接受同一会话、格口及请求 UUID 的 CLOSED + OCCUPIED + NORMAL 作为办结证据。取件码仅由管理端在事务提交后展示。

## 取件办结状态

主端验证取件码并锁定包裹后，发送 purpose=pickup 的 open_door。模拟器仅对关闭、占用、健康的格口执行。取出后上报 OPEN + EMPTY，关闭后上报 CLOSED 及当前占用，两次 state 都沿用取件开门的 active_request_id。主端依据同一会话、格口、请求 UUID 的 CLOSED + EMPTY + NORMAL 办结。取件码的验证和失效由主端处理，报文只携带业务关联。

## 柜门超时与自动关闭

模拟器按格口独立计时，默认限时 90 秒。测试模式可将随后开启格口的限时缩短到 3 秒，并为选中格口模拟卡门。超时后先保存格口状态，再发送 `state` 和 `event`。自动关门保持当前占用，状态为 `CLOSED`，事件 `code` 为 `door_auto_closed`，级别为 `INFO`。卡门保持 `OPEN` 并上报 `FAULT`，事件 `code` 为 `door_close_timeout`，级别为 `WARN`。

两个事件均携带 `locker_id`，`related_request_id` 沿用开门的请求 UUID，没有关联请求时使用 JSON `null`。对应的 `state` 保留 `active_request_id`。主端仍通过关联的实时状态核对业务结果，超时或卡门事件用于告警。主端收到同步的开门状态后独立计时 91 秒，含 1 秒上报余量，收到在线格口的正常关闭状态后确认恢复。

## 待核对包裹移除后的格口清空

主端通过 `command` 发送 `action=clear_locker`、`purpose=maintenance` 和明确的 `locker_id`。模拟器保存 `CLOSED + EMPTY`，保留已有健康状态，使用指令 UUID 作为 `active_request_id` 回报状态。主端只在收到匹配柜机、会话、格口和指令 UUID 的关闭、空闲状态后解除清空预留。离线或未收到匹配上报时，主端保留清空记录并以同一 UUID 重试。模拟器回复已成功的重复指令时会重新上报当前状态。
## 新会话与全量同步

模拟器每次连接使用新的 `session_id`，并从 `seq=1` 注册。注册成功后主动发送完整快照和心跳。主端收到首条有效心跳及匹配柜机配置的完整快照后，才允许该会话接收控制指令。先收到快照时，随后到达的有效单格更新会合入待发布快照。初始同步须在注册后 10 秒内完成，之后每条有效心跳续期。

断线时主端保留旧状态供历史查看，实时在线标记立即失效。模拟器继续处理本地门计时，重连时上报当前快照。其他会话的消息及当前会话中重复或倒退的序号均不更新格口。

## 待核对操作的快照请求

主端在已同步会话中发送只读 `command`，其中 `action=request_snapshot`。模拟器在返回 `ack` 后发送完整快照，在快照外层带上相同的 `request_id`。主端用该编号及当前会话识别这次快照，并用格口内的 `active_request_id` 核对原操作，两者用途独立。后续格口状态变化、快照替换、断线或证据过期均要求重新查询后再人工处理。

## 本机通信故障测试

模拟器在本机环回会话打开测试模式后，可对下一条门控命令延迟或丢弃 `ack`，门控执行后的真实 `state` 仍照常发送。重复状态测试复用同一个 `seq`，错误 JSON 测试使用固定样本。故障格口经测试界面恢复健康后，模拟器先上报 `state`，再发送 `door_fault_cleared` 事件。关门告警仍由正常关闭的实际状态解除。
