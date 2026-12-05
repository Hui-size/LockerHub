# LockerHub · 校园智能柜

LockerHub（智能快递柜状态监控与管理系统）是基于 Qt Widgets 的校园快递柜课程设计。项目使用软件模拟柜机，界面方案以可交互的实体快递柜控制台为主，结合虚构校园地图。

## 当前状态

主程序可通过 qmake 构建并启动。默认柜机控制页展示 A01 自绘柜机、12 个可选格口、模拟触屏和格口详情。三柜 36 个格口由同一个状态服务管理，启动时实时状态均为未知，可通过右侧按钮查看格口列表。窗口提供六项顶部导航和全局状态栏。柜机控制页提供独立的动画组件预览，可查看开关门、待应答、故障及离线的样例。校园分布页提供 A01、B01、C01 虚构校园图钉和柜机跳转，并与柜机控制页共享选择。启动时通过 QSQLITE 初始化 SQLite 文件库，界面右上角显示数据库状态。数据库仓储支持操作预留、事务释放和重启后的待核对提示。历史格口缓存会单独标为过期。共享报文的字段和分帧规则见 [通信协议](docs/protocol.md)。“通信调试”页可启动和停止本机 TCP 服务，默认端口为 9000，并显示监听状态和注册会话数。使用 [独立模拟器](simulator/LockerSimulator.pro) 连接本机服务，可将三个虚拟柜机的状态同步到主端校园地图、柜机和格口列表。模拟器测试模式可以上报单格状态或暂停心跳。选择在线格口后可以确认执行模拟柜门的维护开关门，主端同时核对 ACK 和柜门上报。中央模拟触屏的“存件”进入统一表单，可选柜机和规格。系统预留最小适配格口并发送存件开门命令，开门后显示待处理。在模拟器完成放入及关门后，主端确认存件并一次性显示取件码。“取件”入口可核对六位取件码，在模拟器取出并关闭柜门后办结，原码随即失效。模拟器对每个开启的格口单独计时，默认 90 秒后自动关门并上报。卡门时主端显示带格口编号的告警。

## 开发环境

- Windows、Qt Creator 20.0.1。
- Qt 6.10.3 MinGW 64-bit、MinGW GCC/G++ 13.1.0、C++17。
- qmake 和 mingw32-make。主工程配置 Qt Core、Gui、Widgets、Network、SQL 模块。

## 用 Qt Creator 打开并运行

1. 双击项目根目录的 [LockerHub.pro](LockerHub.pro)。如系统文件关联未生效，从 Qt Creator 的“打开文件或项目”选择同一个文件。
2. 选择 **Desktop Qt 6.10.3 MinGW 64-bit**，使用 **Debug**，将构建目录设在源码树之外，例如 F:\Codex\huancun\LockerHub\build-main-debug。
3. 按 Ctrl+B 构建、Ctrl+R 运行。试选柜门并核对右侧详情，也可检查导航切换和底部状态栏。

## 用 PowerShell 构建

下列路径对应本机已验证的安装。其他电脑将工程路径、Qt SDK 和 MinGW 路径替换为实际值。

```powershell
$project = 'F:\QT\LockerHub\LockerHub.pro'
$qt = 'F:\QT\qt\6.10.3\mingw_64\bin'
$mingw = 'F:\QT\qt\Tools\mingw1310_64\bin'
$build = 'F:\Codex\huancun\LockerHub\build-main-debug'
$env:Path = "$qt;$mingw;$env:Path"
New-Item -ItemType Directory -Path $build -Force | Out-Null
Push-Location -LiteralPath $build
try {
    & "$qt\qmake.exe" $project -spec win32-g++ CONFIG+=debug
    if ($LASTEXITCODE -ne 0) { throw 'qmake failed' }
    & "$mingw\mingw32-make.exe" -j2 debug
    if ($LASTEXITCODE -ne 0) { throw 'mingw32-make failed' }
    & '.\debug\LockerHub.exe'
} finally {
    Pop-Location
}
```

## SQLite 数据文件

正式数据库使用 Qt 的 AppLocalDataLocation 下的 data/lockerhub.sqlite，Windows 通常位于 %LOCALAPPDATA%\LockerHub\data\lockerhub.sqlite。测试时可用 --database-file 指定 F 盘独立文件。

## 开发文档

- [全流程开发任务书](docs/LockerHub_全流程开发任务书.md)
- [32 项任务进度](docs/PROGRESS.md)
- [项目甘特图](docs/LockerHub_项目开发计划甘特图.xlsx)
- [逐项开发记录](docs/开发记录/)
