# LockerHub 架构与验收证据

以下运行截图和报文来自 9.2 的隔离测试环境，对应已验收提交 `b074916`。9.3 的重新构建和回归结果见开发记录。

## 架构

```mermaid
flowchart LR
    subgraph Hub["主程序进程"]
        MW["MainWindow 和六个页面"]
        SEL["CabinetSelection"]
        LS["LockerService"]
        PS["ParcelService"]
        CT["CommandTracker"]
        DS["DeviceSync"]
        AL["AlarmService 和 DoorMonitor"]
        REV["OperationReviewService"]
        TP["TcpServer 和 TrafficLogModel"]
        REPO["LockerRepository"]
        DB["DatabaseManager · SQLite"]
        MW --> SEL
        MW --> PS --> CT
        MW --> REV
        LS --> MW
        DS --> LS
        TP --> DS
        CT --> TP
        CT --> REPO
        REV --> REPO
        PS --> REPO
        LS --> AL --> REPO
        REPO --> DB
    end
    subgraph SIM["模拟器进程"]
        SW["SimulatorWindow"]
        CS["每柜一个 CabinetSession"]
        ST["SnapshotStore · JSON"]
        SW --> CS
        CS --> ST
    end
    TP <-->|"环回 TCP · JSON 分帧"| CS
```

- **存取件**。ParcelService 验证条件和预留格口，CommandTracker 匹配会话、命令应答和关门状态。LockerRepository 在 SQLite 事务中办结并追加审计。
- **断线恢复**。DeviceSync 结合首条心跳和完整快照更新设备，再允许命令。OperationReviewService 获取核对证据，异常恢复前保留未确定的格口。
- **界面联动**。CabinetSelection 同步地图和柜机选择，LockerService 向各页面发布统一状态。模拟器以 SnapshotStore 保存状态，写入后再发送上报。

## 核心截图

| 截图 | 展示 |
|---|---|
| [三柜在线](three-cabinets.png) | A01、B01、C01 状态与校园地图联动 |
| [存件办结](deposit-complete.png) | B01-01 存件成功，已关闭取件码弹窗 |
| [取件办结](pickup-complete.png) | 同一格口取件成功 |
| [通信调试](traffic.png) | 本轮 TCP 报文和注册会话 |

## 真实报文

- [存件报文组](deposit-wire.jsonl)包含开门命令、ACK、空门开启、放入和关门占用。
- [取件报文组](pickup-wire.jsonl)包含开门命令、ACK、取出、自动关门及事件。设备在两组之间经历重连，使用新会话。

两组均来自主程序的通信记录模型。命令与 ACK 以 `request_id` 关联，状态和自动关门事件以载荷中的请求编号关联。两组文件均可逐行解析，内容没有取件码或凭据字段。

## 记录

- [9.1 自动化测试](../../开发记录/9.1_自动化测试与边界验证.md)
- [9.2 全流程联调与本人验收](../../开发记录/9.2_全流程联调与问题修复.md)
- [9.3 代码审查与回归](../../开发记录/9.3_代码审查、最终界面与证据整理.md)
- [截至 9.2 的 Git 实际历史](git-history.txt)
- [AI 协作记录](ai-collaboration.md)
