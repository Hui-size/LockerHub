# LockerHub · 校园智能柜

LockerHub 是基于 Qt Widgets 的校园快递柜课程设计。主界面结合自绘格口、模拟触屏和虚构校园地图。独立模拟器通过本机 TCP 与主端交互，提供 A01、B01、C01 三台柜机，共 36 个格口。

## 功能

| 页面 | 可执行操作 |
|---|---|
| 柜机控制 | 查看门、占用、健康和上报时间。选择格口可查看详情、发起维护开关门或预览动画 |
| 校园分布 | 点击图钉或用键盘选柜，查看可用格口并进入对应柜机 |
| 存取件 | 按柜机和规格分配格口。存件办结后一次性显示六位取件码，默认 72 小时有效。取件办结后原码失效 |
| 运营记录 | 筛选包裹与审计记录。查看格口统计、近七天存取件和滞留提醒，并导出 UTF-8 CSV |
| 异常事件 | 查看柜门、连接、命令和状态异常。确认告警后仍按设备上报判断恢复 |
| 通信调试 | 启停本机服务，查看、过滤和导出脱敏报文 |

待核对记录在工作区提示栏处理。格口维护锁可在人工确认门已关且格口为空后解除，系统保留审计。模拟器分别计时，默认 90 秒自动关门。超过取件码有效期的包裹进入维护提醒，保留占用。

## Qt Creator 构建与启动

1. 双击 [LockerHub.pro](LockerHub.pro)，选择 Desktop Qt 6.10.3 MinGW 64-bit 套件，并使用 Debug。
2. 在 Qt Creator 打开 [LockerSimulator.pro](simulator/LockerSimulator.pro)，选择同一套件。两个项目分别使用源码树外的构建目录，例如 `F:\Codex\huancun\LockerHub\build-main-debug` 和 `F:\Codex\huancun\LockerHub\build-sim-debug`。
3. 分别按 Ctrl+B 构建，按 Ctrl+R 运行。主程序进入「通信调试」启动服务。模拟器填写 `127.0.0.1` 和相同端口，默认 9000，然后点击「连接全部」。

Qt 6.10.3、MinGW GCC 13.1.0 和 qmake 是本机验证环境。用命令行构建时，将 Qt 和 MinGW 的 bin 目录加入 PATH，在各自的构建目录执行 `qmake <绝对项目路径> -spec win32-g++ CONFIG+=debug`，再执行 `mingw32-make -j2 debug`。两端的产物分别为 `debug\LockerHub.exe` 和 `debug\LockerSimulator.exe`。

## 用新数据进行演示

正式数据库和模拟器快照由 Qt 的 AppLocalDataLocation 管理，Windows 通常位于 `%LOCALAPPDATA%\LockerHub\data\lockerhub.sqlite` 和 `%LOCALAPPDATA%\LockerSimulator\device-state.json`。重新演示时创建新的测试目录，同时给两端传入独立路径。在 Qt Creator 左侧「项目 → 运行 → 命令行参数」配置，或在 PowerShell 按实际构建路径运行。

```powershell
$root = 'F:\Codex\huancun\LockerHub'
$run = Join-Path $root ('demo-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Path $run | Out-Null
$env:Path = 'F:\QT\qt\6.10.3\mingw_64\bin;' + $env:Path
Start-Process -FilePath "$root\build-main-debug\debug\LockerHub.exe" -ArgumentList '--database-file', "$run\lockerhub.sqlite"
Start-Process -FilePath "$root\build-sim-debug\debug\LockerSimulator.exe" -ArgumentList '--snapshot-file', "$run\device-state.json"
```

1. 两端连接后，在主程序提交一个新包裹号，例如 `DEMO-001`，选择小型和目标柜机。
2. 模拟器选主程序实际分配的格口，点「模拟放入」和「关闭柜门」。主程序显示存件成功，弹出取件码。
3. 主程序提交取件码。模拟器在同一格口点「模拟取出」和「关闭柜门」。主程序显示取件成功，格口恢复空闲。

## 回归测试与限制

独立 qmake QtTest 工程覆盖 [协议](tests/protocol/ProtocolTest.pro)、[TCP 会话](tests/tcp/TcpServerTest.pro)、[业务和 SQLite](tests/business/BusinessTest.pro)、[数据库故障界面](tests/ui/DatabaseUiTest.pro)。在独立构建目录使用同样的 qmake 和 make 命令，然后运行 `debug\protocol-check.exe`、`debug\tcp-check.exe`、`debug\business-check.exe` 或 `debug\database-ui-check.exe`。可用 `QT_QPA_PLATFORM=offscreen` 运行 GUI 测试，在 F 盘建目录并设置 TEMP/TMP 强制隔离测试数据。

- 项目面向本机软件模拟。主端只监听 IPv4 环回，模拟器测试模式默认关闭，并限制为回环连接。
- SQLite 与界面事件循环使用同一线程。测试使用独立文件。外部程序长期锁住数据库时，SQLite 等待会影响窗口响应。
- 滞留阈值默认 48 小时，可在统计页调整，重新启动后回到默认值。
- Windows x64 解压运行和重新部署见[Release 运行说明](docs/Windows_Release运行说明.md)。第二台未安装开发环境的机器仍待补测。

[架构与验收证据](docs/验收证据/9.3/README.md) · [通信协议](docs/protocol.md) · [全流程任务书](docs/LockerHub_全流程开发任务书.md) · [任务进度](docs/PROGRESS.md) · [项目甘特图](docs/LockerHub_项目开发计划甘特图.xlsx)
