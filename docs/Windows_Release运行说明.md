# Windows Release 运行说明

面向 Windows x64，本机已在 Windows 11 验证。先完整解压 ZIP，保留两个应用各自的 DLL 和插件子目录。

## 启动与连接

1. 打开 `Release/LockerHub/LockerHub.exe`。右上角显示「数据库就绪」后进入「通信调试」，点击「启动服务」。
2. 打开 `Release/LockerSimulator/LockerSimulator.exe`。地址填 `127.0.0.1`，端口与主程序一致，默认 `9000`。点击「连接全部」。
3. 主程序出现三柜在线后，在「存取件」提交测试包裹。模拟器按实际分配的柜机与格口执行「模拟放入 → 关闭柜门」。主程序显示存件成功并弹出六位取件码。
4. 在主程序验证该取件码，再到模拟器执行「模拟取出 → 关闭柜门」。确认主端显示取件成功，格口恢复空闲。

端口被占用时，在两端同时改为一个空闲端口。主程序只监听本机环回地址。若报 Qt 平台插件或 SQLite 驱动不可用，核对主端 `platforms/qwindows.dll`、`sqldrivers/qsqlite.dll`，以及模拟器的 `platforms/qwindows.dll` 是否处于各自的应用目录下。两个目录的运行库应随程序一同保留。

## 数据与重新演示

默认数据位置为 `%LOCALAPPDATA%\LockerHub\data\lockerhub.sqlite` 和 `%LOCALAPPDATA%\LockerSimulator\device-state.json`。为每次演示建立新的可写目录，并通过命令行给两端指定独立文件。此方法保留已有记录。以下示例从 ZIP 的解压根目录运行，按实际情况更换数据位置。

```powershell
$data = Join-Path 'F:\Codex\huancun\LockerHub' ('demo-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Path $data -Force | Out-Null
Start-Process '.\Release\LockerHub\LockerHub.exe' -ArgumentList '--database-file', ('"' + (Join-Path $data 'lockerhub.sqlite') + '"')
Start-Process '.\Release\LockerSimulator\LockerSimulator.exe' -ArgumentList '--snapshot-file', ('"' + (Join-Path $data 'device-state.json') + '"')
```

模拟器的「重置演示快照」会重置当前 JSON 中的格口状态。它适合专用演示数据，且应在模拟器断开后使用。要同时重置主程序和模拟器，使用新的 SQLite 与 JSON 路径。

## 故障演示

启用模拟器「本地测试状态」中的测试模式。对选中的柜机可以单独暂停心跳或模拟断线。选中空闲格口后启用「新开门限时 3 秒」与「当前格口模拟卡门」，再通过主端维护开门，观察带格口编号的关门超时告警。模拟器默认自动关门时间为 90 秒。故障演示结束后关闭测试模式并按需重连。

## 从源码重建

分别在两个空构建目录，用 **Qt 6.10.3 MinGW 64-bit** 的 qmake 处理主项目 `LockerHub.pro` 和模拟器项目 `simulator/LockerSimulator.pro`。例如：

```powershell
$qt = 'F:\QT\qt\6.10.3\mingw_64\bin'
$mingw = 'F:\QT\qt\Tools\mingw1310_64\bin'
$env:Path = "$qt;$mingw;$env:Path"
& "$qt\qmake.exe" '<源码项目.pro 的绝对路径>' -spec win32-g++ CONFIG+=release CONFIG-=debug
if ($LASTEXITCODE) { throw 'qmake failed' }
& "$mingw\mingw32-make.exe" -j2 release
if ($LASTEXITCODE) { throw 'Release build failed' }
# 复制 release 目录中的应用 EXE 到独立发布目录后再部署
& "$qt\windeployqt.exe" --release --compiler-runtime --no-translations '<发布目录中的应用.exe>'
if ($LASTEXITCODE) { throw 'windeployqt failed' }
```

主端和模拟器各执行一次。地图、样式表和 SQLite 建表脚本通过 Qt 资源编入程序。源码包中的 .pro、源码、测试和资源可用于重新构建。
