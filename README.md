<h1 align="center">
  <img src="swift/Host/MacApp/VirtualLocation.png" width="112" height="112" alt="Everywhere 应用图标"><br>
  Everywhere 1.0.0
</h1>

<p align="center">在 macOS、Windows 或 Linux 桌面地图上选点，模拟 iPhone 和 iPad 的位置。</p>

<p align="center">
  <strong>简体中文</strong> · <a href="README.en.md">English</a><br>
  <a href="#主要功能">主要功能</a> · <a href="#快速开始">快速开始</a> · <a href="#开发入口">开发入口</a> · <a href="#致谢">致谢</a>
</p>

> **免责声明**
>
> 本项目仅供技术测试使用，不得用于任何非法活动。

## 主要功能

- **地图选点**。搜索地名、点按地图、输入经纬度，或从收藏中打开地点。发送到设备的坐标统一使用 WGS 84。
- **USB 与 Wi-Fi 模拟定位**。在桌面控制台为已配对的设备设点、换点或清除模拟位置。三个桌面平台共用软件定位后端。
- **手机遥控**。首次通过 USB 将手机与主机绑定，之后可在手机上选点，由在线主机执行。每台移动设备只能操作自己的位置。
- **定位诊断**。在 iPhone 或 iPad 上查看 Core Location 返回的坐标、采样时间、水平精度和来源标记，核对设点与恢复结果。
- **蓝牙模式**。实验性 iAP2 配件模式通过经典蓝牙发送位置。BLE 直连模式用于更新 Everywhere 手机应用内的地图标记。

## 快速开始

| 平台 | 从源码构建 | 启动控制台 |
| --- | --- | --- |
| macOS（Swift） | `./package.sh --mac-only`。[Apple 构建要求](#导出-ipa-和-mac-app) | 解压 `Everywhere-macOS.zip` 并打开 `Everywhere.app` |
| Linux 桌面（C++ Qt） | `./package-linux.sh` | 解压便携包运行 `Everywhere/bin/EverywhereQt`，或给 IFW 的 `.run` 添加执行权限并安装 |
| Windows x64（C++ Qt） | PowerShell 运行 `.\package-windows.ps1` | 解压便携包运行 `Everywhere\bin\EverywhereQt.exe`，或运行 IFW 安装程序 |
| Android arm64（C++ Qt） | `./setup-android.sh --release` | 安装 `Build/Android/` 中已签名的 APK |

所有打包入口只导出 **Release**。Windows、Linux 默认同时生成便携包与 Qt Installer Framework 离线安装包，可按需[只生成一种](qt/README.md#桌面-release-打包)。开发时可在 Qt Creator 打开 [qt/CMakeLists.txt](qt/CMakeLists.txt)。macOS 只分发 Swift 版。

1. **连接设备**。选择「软件模拟模式」，解锁 iPhone 或 iPad，用 USB 数据线连接电脑，在设备上确认信任，并按提示开启开发者模式。在控制台选中目标设备。
2. **关闭手机定位**。在目标手机的「设置 → 隐私与安全性 → 定位服务」关闭定位。
3. **选择需要定位的地点**。点按地图、搜索地点或输入经纬度。
4. **发送位置**。点击「发送地图选点」，阅读提示并点击「我已知晓」。重新打开手机定位服务后，可在「诊断」查看新的定位样本。

**恢复定位**。保持设备连接，点击「恢复原始定位」。收到清除回执后，在目标设备查看下一条定位样本，核对是否回到实际位置。

### GitHub Actions 安装包

手动运行 **Package Swift** 可生成 macOS x64 和 arm64 的 Swift ZIP。**Package Qt** 可选择 Windows x64、Linux x64 或全部，再选择 `deploy` 便携包、`ifw` 离线安装包或 `all`。**package-apk** 生成 Android arm64 签名 APK。各产物在运行记录的 **Artifacts** 单独下载。

推送提交或标签、创建或更新拉取请求均不会自动运行工作流。需要打包时，在 **Actions** 中选择对应工作流并点击 **Run workflow**。Qt 桌面打包仍会对所选格式执行解压或静默安装及离屏自检。

正式发布从 **Actions → Release → Run workflow** 选择分支或标签。Release 调用三个打包工作流，核对 Swift 与 Qt 版本及 `CHANGELOG` 条目，收齐四个 Qt 桌面文件、两个 Mac ZIP 和一个 Android APK 后发布 `v<版本号>`。

APK 构建使用仓库 Actions secrets `ANDROID_KEYSTORE_BASE64`（既有 Android 发布密钥库的 Base64 编码）和 `ANDROID_KEYSTORE_PASSWORD`（密钥库与私钥使用相同密码）。别名默认 `everywhere`，可通过仓库变量 `ANDROID_KEY_ALIAS` 指定。请使用与既有安装包相同的发布密钥，以便用户覆盖升级。

手动打包和发布任务从 [v0.1.0 的 asset.zip](https://github.com/Lovely-XPP/Everywhere/releases/download/v0.1.0/asset.zip) 提取 `certificate.p7b` 和 `identity.pk8`，校验证书与私钥匹配后随安装包分发。下载者可以从成品中提取这套配件身份。本地打包默认仍使用 `asset/mfi/`。

## 检查本机定位来源

在 iPhone 上打开 Everywhere，在「本机定位来源」点击「开始检测」，允许使用期间定位。每条 Core Location 样本分别显示 `isSimulatedBySoftware` 和 `isProducedByAccessory`。软件模拟字段为 `true` 时显示警告；来源缺失时显示「未知」。停止检测或进入后台后，面板保留最后一条样本及时间。该检测可独立于 Mac 连接使用。

点右侧栏的「诊断」可查看坐标、水平精度、样本时间、来源标记及网络对照。首页和诊断页共用一轮定位监听。真机比较 Wi-Fi 接入点时，签名需要支持 Access Wi-Fi Information。

## 恢复定位

在 Mac 控制台选择目标，或在已连接的手机上直接点击本机操作区的「恢复原始定位」。保持执行链路在线，收到停止模拟回执后在目标设备打开地图、点“我的位置”，也可以在 Everywhere 的「诊断」中查看最新样本。如果仍停在旧位置，可手动重启该设备后复查。若命令超时或连接中断，请重新连接同一目标，刷新设备后再次执行恢复。

蓝牙接收模式显示「清除蓝牙位置」，Mac 可移除手机应用标记，接收可继续。模拟器显示「清除模拟器定位」，随后可能没有可用位置样本。

## Mac 模式与地图选点

启动时选择「蓝牙配件模式」或「软件模拟模式」。软件模拟默认自动列出 USB 和 Wi-Fi 设备，直接点选手机。发布包内置 Python 运行时及开发定位服务，目标 Mac 可在未安装 Xcode 的情况下设点、换点和清除。会话结束后可在右侧栏返回模式选择。Swift 端使用大陆偏移底图时，选择 GCJ-02，地图点击将反算到 WGS 84；原生 WGS 84 底图选择 WGS 84。手工输入、地点簿和发往手机的坐标均为 WGS 84。

**操作指引与抖动**。地图铺满工作区，左右两侧是半透明浮窗。点左上角标题可折叠四步操作指引。右侧浮窗集中显示地点、图层、设备、会话和发送控件，点右上角的侧栏图标收起。桌面上拖动浮窗左边缘可调宽，收起后点「控制台」重新打开。手机窄屏点右下角「设置」打开，点窗外可关闭。收起浮窗会保留当前选点和连接。iAP2 发送端的「精度随机抖动」默认关闭，初始半径为 2 米。开关和半径分别保存在本机，重启后恢复上次设置。关闭抖动或设为 0 米时发送原选点。设置在下一次发送时生效。

**发送选点**。Mac、iPhone 和 iPad 每次发送或更换选点时都会显示定位服务操作说明。点击「我已知晓」才会下发本次命令，点击「取消」可返回地图。

**首次连接新机**。解锁 iPhone，通过 USB 数据线接入 Mac，在「设备」列表点选对应设备。要使用无线连接，点击「信任设备并启用 Wi-Fi」，在手机上确认信任。两端处于同一局域网后拔线，等待同一设备显示 Wi-Fi。软件模拟按手机提示开启开发者模式，首次准备匹配的开发镜像可能需要联网。iOS 17.0–17.3 的独立隧道还需要已有的 RemotePairing 记录，17.4 起支持通过已信任的 USB 开始准备。

## iAP2 蓝牙配件定位（实验）

Mac 版内置蓝牙客户端、RFCOMM 桥和 MFi v3 认证程序。配件证书与匹配的签名私钥位于 App 内的 `Contents/Resources/asset/mfi/`，复制 Mac App 即携带这套可复制的签名身份。在启动页选择「蓝牙模式」，在设备页选择「iAP2 配件」，让 iPhone 停留在「设置 → 蓝牙」，从 Mac 点击「连接新 iPhone」卡片。在设备栏内点选手机后，Mac 直接建立经典蓝牙连接，查询 iAP2 服务并执行配件认证。若系统提示配对，请在系统界面完成确认。控制台显示「配件认证通过」表示 iPhone 已接受本次身份。已有外部程序仍可在「认证程序」中选择。

在 iPhone 的 Everywhere 打开「连接设置 → 蓝牙 → 手机扫描 Mac」，选择执行 iAP2 的那台 Mac，即可通过加密的只读蓝牙服务看到 Mac 所选设备、握手、认证、失败与结束状态。这条状态通道不需要接收码；系统是否采用坐标仍在「本机定位来源」中观察。

在「已有iPhone连接」下拉框选择已配对的手机即可连接并验证 iAP2。连接结束或失败后，再次选择同一台手机即可重试。认证与识别完成后，控制台保持同一条连接，点击「发送地图选点」并确认才提交坐标。在 Mac 地图选点，点击「发送地图选点」，在 iPhone 上打开地图并请求当前位置。控制台依照客户端事件显示认证、位置请求和链路回执。发送会话在识别和认证完成后持续保持连接；手机暂停订阅时暂停发包，恢复订阅后继续。短暂断线时，发送会话会在 2 秒和 5 秒后最多重连两次。重新认证后点击「确认选点并继续发送」，待手机重新订阅后恢复发送。结束配件定位时点击「恢复原始定位」；更换地点后再次点击「发送地图选点」，在同一连接等待新坐标的回执。手机端的系统采纳与恢复均需用独立的 Core Location 样本核对。内置程序、对应源码与许可证随 App 分发。上游版本和打包说明见 swift/Host/IAP2Client。构建机用 EVERYWHERE_IAP2_PYTHON 指定装有 PyInstaller 6 的 Python 3.11+；使用安装包的 Mac 无需安装 Python。

## 蓝牙直连

手机在「连接设置 → 蓝牙」点「让 Mac 扫描本机」，在前台完成首次连接。Mac 打开打包的控制台，在「蓝牙模式 → 设备」选择「Mac 扫描手机」，点击「扫描蓝牙设备」、选中手机并点击「连接手机」。显示「控制台已连接」后，输入手机显示的六位接收码。两端更新到新版后，手机首页和连接设置在蓝牙服务订阅成功时即显示「蓝牙已连接」，独立于后续坐标回执。扫描同时列出附近广播和系统已连接的定位接收端；系统连接状态取自本次扫描，控制台持有的连接会跟随断开事件更新。两端系统设置只需打开蓝牙。然后从地图应用固定点、更换坐标或清除。首次加密连接时按系统提示配对。此路径可在拔掉 USB 和关闭 Wi-Fi 后使用。

新版两端会协商 NMEA GPRMC 格式，设点携带 UTC 时间与日期、WGS 84 经纬度、模拟模式标志和 XOR 校验和。接收端校验成功后更新应用地图。旧端点或单包容量不足时沿用紧凑坐标；清除沿用独立控制命令。该格式运行于 Everywhere 的 BLE 服务，系统级定位仍由 USB 或 Wi-Fi 开发连接执行。

手机收到写入后先更新应用内的“蓝牙位置”，再返回回执。接收码只在本轮有效，首个通过校验的 Mac 持有本轮接收权。锁屏、返回主屏幕或切换到其他应用后继续接收系统派发的蓝牙事件。关闭接收或切换连接模式会清除标记并撤销接收码。用户从多任务界面强制退出或系统终止进程后，本轮接收结束，需要重新打开并连接。已有 Mac 会话时，先在 Mac 清除位置再切换后端。手机开启新一轮接收后，可在 Mac 重新输入接收码并清除旧会话。

蓝牙验收观察手机地图依次显示 A、B 并在清除后移除标记。USB、Wi-Fi 的系统开发定位使用内置「诊断」读取系统位置验收。普通 BLE 接收端只更新本应用的位置。手机返回前台后可点「开始检测」，查看新系统样本与蓝牙标记的距离及水平精度。Mac 蓝牙权限说明随 `package.sh` 打包写入应用。

手机也可主动发起蓝牙连接。在 Mac 的「蓝牙模式 → 设备」选择「手机扫描 Mac」并开启广播，在手机点「手机扫描 Mac」并选择对应主机。系统提示时确认蓝牙配对，再在 Mac 输入手机的六位接收码。坐标更新和清除均以手机应用回执为准。

Qt 桌面端保留 WGS 84 和 GCJ-02 两项。OpenStreetMap 对两项都按 WGS 84 对齐，同一像素选点得到相同经纬度。自定义 XYZ 图层也应与 WGS 84 对齐。

在 Swift 端，如果大陆偏移底图上的地标与已知 WGS 84 坐标错位，可在地图图层菜单将「底图坐标系」切换为 GCJ-02 并重新选点。默认使用 WGS 84。点击和搜索结果按所选底图坐标系转换，手输、收藏及发送给设备的坐标统一使用 WGS 84。旧收藏缺少坐标来源，原先在错误模式下存下的点需要重新选取。

## 项目目录

| 目录 | 用途 |
| --- | --- |
| `asset/mfi/` | 构建 Mac 配件认证服务所用的 `certificate.p7b` 和 `identity.pk8`。Git 忽略此目录，打包时将这两个文件复制到 Mac App。 |
| `asset/ios-signing/` | iOS 分发签名材料和本机签名密码文件。 |
| `swift/Sources/MacHost/` | Mac 启动入口；`Console/` 管理控制台，`Devices/` 负责设备发现，`Remote/` 处理遥控连接，`Bluetooth/` 包含 BLE 和 iAP2。 |
| `swift/Host/` | iAP2 客户端、蓝牙桥、软件模拟后端、App 打包和 iOS 签名工具。 |
| `swift/Apps/`、`swift/Tests/` | iOS 应用与独立诊断工程，以及各模块的测试。 |
| `qt/` | 桌面与 Android 的 C++ Qt 工程、设备后端接口、蓝牙桥、PySide6 对照版与测试。见 [Qt 构建说明](qt/README.md)。 |

Android 手机作为 iAP2 执行端的实验入口与 arm64 APK 构建方法见 [Android 构建与使用](qt/README.md#android-配件执行端实验)。

## 导出 IPA 和 Mac App

构建机需要完整 Xcode（含 iPhoneOS SDK）、Python 3.11+、PyInstaller 6.x。软件定位后端固定为 `pymobiledevice3==11.62.0`，两个 Python 辅助程序随 App 分发。本地 ad-hoc 构建会复用最近完整导出中签名有效、源码、依赖声明、脚本与 CPU 架构均匹配的软件定位辅助程序。显式指定后端解释器会强制重新构建。首次构建将依赖安装到 `Build/` 下的专用虚拟环境，也可用 `EVERYWHERE_IAP2_PYTHON` 和 `EVERYWHERE_PORTABLE_PYTHON` 指向准备好的解释器。Mac App 内含可读取的配件私钥，iOS 分发签名材料只在构建机使用。

从项目根目录执行

```sh
./package.sh
```

使用 `./package.sh --mac-only` 或 `./package.sh --ios-only` 可只导出一个平台。单平台构建输出到独立目录。

Mac 默认构建本机架构。指定 `EVERYWHERE_MAC_ARCH=arm64` 或 `EVERYWHERE_MAC_ARCH=x86_64` 可选择目标架构。请同时通过 `EVERYWHERE_IAP2_PYTHON` 和 `EVERYWHERE_PORTABLE_PYTHON` 指定与目标匹配的 Python 环境。构建机还需能运行目标架构的程序，以便解压 ZIP 后验证应用版本、签名、各可执行文件的架构和辅助程序。

默认完整打包从固定目录 `Build/Everywhere/` 获取最新一次成功导出的产物。该目录链接到 `Build/Exports/` 下对应的历史版本，包含 `Everywhere.ipa`（iPhone / iPad 通用）、已签名的 `Everywhere.app`（当前 Mac 架构）和方便传输的 `Everywhere-macOS.zip`。脚本会解压 ZIP 并验证其中的 App 签名。项目的 `asset/ios-signing/` 目录存放一份 P12 证书和对应的描述文件。签名时优先读取环境变量 `EVERYWHERE_IOS_P12_PASSWORD`，其次读取该目录的本机文件 `p12-password`，两者都缺少时在终端提示输入。签名后的安装包为 `Everywhere.ipa`，原始包为 `Everywhere-unsigned.ipa`。签名副本使用描述文件授权的应用标识。缺少证书目录时仍可导出未签名 IPA。

Mac 默认使用 ad-hoc 本机签名。如已有自签代码签名证书，可指定钥匙串中的身份名称或指纹。可选参数为导出父目录。

```sh
MAC_SIGN_IDENTITY="你的代码签名证书名称" ./package.sh "$HOME/Desktop/Everywhere"
```

通过浏览器下载时，接收方的 Mac 可能给 ZIP 添加 `com.apple.quarantine` 隔离属性，系统解压工具也可能将其传给 App。在打包机上移除这一属性无法保证接收方直接打开。若需通过 Gatekeeper 验证开发者身份并公开分发，应使用 Developer ID Application 证书签名并完成 Apple 公证。[Apple 分发说明](https://developer.apple.com/developer-id/)

若在已有外层沙箱的构建环境中遇到 `sandbox_apply: Operation not permitted`，可用 `EVERYWHERE_NESTED_SANDBOX=1 ./package.sh` 运行。

## 开发入口

| 入口 | 用途 |
| --- | --- |
| [swift/Package.swift](swift/Package.swift) | 在 Xcode 中打开，选择 MacHost 和 My Mac 运行。命令行也可使用下方 SwiftPM 入口。Mac 最低部署版本为 14。 |
| [Everywhere 移动端](swift/Apps/Mobile/Mobile.xcodeproj) | iPhone 和 iPad 共用的主应用，包含本机定位、连接与诊断。 |
| [现代系统辅助进程](swift/Host/ModernBackend/README.md) | 创建项目外的 Python 环境、安装指定版本的依赖、准备开发设备及使用独立 JSONL 调试入口。 |
| [跨平台 Qt 控制台](qt/README.md) | 桌面设备连接、各平台依赖、构建与测试说明。 |

命令从项目根目录执行。将缓存放在临时目录。MacHost 的启动本身不会发出设点请求。

```sh
swift run --package-path swift --scratch-path "${TMPDIR:-/tmp}/virtual-location-build" MacHost
swift test --package-path swift --scratch-path "${TMPDIR:-/tmp}/virtual-location-build"
```

本次交付位于 `Build/Everywhere/`。移动端 IPA 支持 iPhone 和 iPad；真机安装需要匹配的签名和描述文件。

## Mac 直接给已配对的设备无线设点

高级设置中的「仅 Wi-Fi（Xcode）」沿用 Xcode 路径。在 Xcode 的 Device Hub 中完成 iPhone 或 iPad 配对，确认开发者模式和开发服务可用。将 Mac 与设备接入同一局域网，拔掉 USB 线，打开控制台的「设备 → 执行后端 → 已配对真机 · Wi-Fi」，点击「刷新无线设备」，再从列表选择目标。回到地图即可定点、换点、清除；目标设备无需运行遥控 App，Mac 也无需开启遥控监听。

该入口使用 Xcode 的 `devicectl device simulate location coordinate/clear`，已核对 Xcode 27.2 命令接口。仅列出 CoreDevice 报告为局域网连接的已配对 iPhone / iPad，执行前再次核对 UDID 与连接类型；查询结果仅表示当次发现。工具版本须提供上述子命令。清除后以目标设备 Everywhere 诊断页的新样本验收。

## 通过公网连接遥控服务

Mac 在「设备 → 手机遥控 → 网络遥控」设置 TCP 端口（默认 49372），点击「开启网络遥控」。端口下次启动保留；更换端口先停止监听。启用 Bonjour 可同时在局域网发现主机，手动地址连接直接使用同一个 TLS 服务。

在有公网入站能力的网络中，允许客户端到达该 TCP 端口。Mac 在 IPv4 路由器后时，把公网 TCP 端口转发到 Mac 的局域网地址和监听端口；公网 IPv6 可通过可路由地址及对应防火墙入站规则直达。运营商共享 IPv4 且没有入站映射时，可采用可达的 IPv6 或已有的 TCP 转发入口。服务端显示的是本机监听状态，公网可达性应通过外网客户端验证。

移动遥控选择「Wi-Fi → 手动输入地址」，填写公网域名或 IP、**外部 TCP 端口**和 Mac 的配对码。该连接也可通过移动数据建立。配对码由 Mac 单独提供，可在 Mac 撤销。公网只需转发遥控服务端口，设备开发工具连接仍由 Mac 在本地发起。

## 手机选点，由在线 Mac 执行

1. 从项目根目录运行 `./package.sh` 构建两个平台。启动 Mac 控制台：

   ```sh
   open Build/Everywhere/Everywhere.app
   ```

2. 在 Xcode 打开 [Mobile.xcodeproj](swift/Apps/Mobile/Mobile.xcodeproj)，选择 iPhone 或 iPad（iOS/iPadOS 17+）。真机首次运行须配置开发团队与唯一 Bundle ID。Mac 保持唤醒，控制台保持运行。
3. 在 Mac 控制台切到“设备”，或点击固定底栏的“选择设备”，按下表连接。Mac 可以同时开启两种遥控，手机在“连接 Mac”中选择一种。首次连接时输入 Mac 面板“显示配对码”中的凭据。

| 方式 | Mac 上的设置 | 手机上的设置 |
| --- | --- | --- |
| Wi-Fi | 准备已绑定的本机真机目标，点击“开启网络遥控”。如需在 Mac 按手机 IP 核实无线开发连接，在 Wi-Fi 后端输入 iPhone 的 IP 并点“验证连接”。 | 接入同一局域网并允许本地网络访问。默认可手动输入 Mac 的 IP 和监听端口，也可选择 Bonjour 主机。已有 USB 绑定时可选择“使用已保存的 USB 配对连接”。 |
| USB | 用数据线接入已信任的 iPhone/iPad，点击“连接 USB 手机”。单根线自动识别，多台设备时先选定目标。 | 选择 USB，输入配对码并点“开启 USB 接收”，保持应用在前台。Mac 通过本机 usbmuxd 连接手机 App，双方通过 TLS 验证。无需输入 IP 或额外安装 iproxy。 |

4. 手机显示“已绑定本机”后直接选点。搜索、点按地图、输入经纬度或调出收藏，再点击“应用到本机”。换点时再次应用，结束时点击“恢复原始定位”。切至其他 App 后，Mac 继续管理会话。手机回到前台时尝试恢复控制连接并查询状态。
5. 在目标设备打开 Everywhere 的「诊断」，查看 Core Location 样本。对照操作时间、坐标与水平精度，分别记录设点的首次新样本和清除后恢复的样本。

配对码存入钥匙串。手机“忘记此 Mac”删除当前方式的本地凭据，Mac“撤销配对”使两种方式的旧凭据同时失效。检测到拔线后，有活动会话的设备会显示结果未知。重新连接同一台设备后，请先清除再设点。单纯退出手机遥控界面不会触发清除。

### 搜索、收藏与最近使用

Mac、iPhone 和 iPad 的右侧栏提供搜索和图层菜单，目的地卡片下方可打开收藏与最近使用。地点搜索使用 MapKit，可输入地名、地址或地标。点选结果会将地图移到该点并更新草稿。收藏可自定义名称、重命名、移除，也可以打开地图收藏标记。图层菜单可切换标准地图和卫星地图。

“最近”保留本机最近成功应用的 20 个不同模拟地点，重复使用的地点移到最前。可单独清空最近使用记录。收藏和最近使用分别保存在各端本地。选择地点、保存收藏和浏览地图均可在连接 Mac 之前完成。

### 既有模拟器验证记录（本机绑定改动前）

在 iPhone 18 Pro / iOS 27.2 模拟器上，手机遥控 App 通过回环地址与 MacHost 的 TLS 服务配对，MacHost 通过 simctl 操作同一台模拟器。切换到独立 LocationProbe 后读取以下样本。

| 手机操作 | Probe 读数（纬度，经度） | 样本时间（UTC，2026-11-24） |
| --- | --- | --- |
| 地图点选后应用 | 31.25712434，121.47370000 | 03:33:10.492 |
| 改点后应用 | -33.86880000，151.20930000 | 03:33:54.938 |
| 清除并再次监听 | 等待新样本，最后坐标仍为悉尼 | 最近样本 03:34:31.340，早于再次监听的 03:34:49.580 |

手机返回前台后重连成功；Mac 撤销配对后，已有连接断开，旧凭据无法再次握手。本环境可通过 Bonjour 发现 Mac，经服务名连接超时，使用 Mac 的局域网 IP 也未建立连接。本轮端到端通过的地址为同机模拟器的 127.0.0.1；跨设备局域网连接、USB 有线遥控握手、USB 真机设点及实际位置恢复仍待验证。

本次在同一模拟器实际操作了地图选点、命名收藏、搜索其他地点和从收藏返回，回填坐标与保存时一致。USB 监听可进入就绪状态。Xcode 集成测试使用临时 UNIX socket 模拟 usbmuxd，将 Connect 后的字节转发给回环 TLS 服务，已验证分片握手、手机发起请求和回执往返。物理数据线、系统守护进程与真机定位需另外验收。

## 选择真机后端

| 候选系统 | 主机环境与目标选择 |
| --- | --- |
| Xcode 能列出的已配对 USB 真机 | 在“设备 → 执行后端”选“已配对真机 · USB 自动”，刷新并选择目标。按每次查询的系统主版本分流：16 使用下方旧版工具；17 及以上核对本机 Xcode 是否提供定位命令，再对该 UDID 设点或清除。版本未知、配对失效、设备不再通过 USB 可见时停止。 |
| iOS / iPadOS 17.4 及以上 | 也可使用现代 USB 后端。准备已获信任、启用开发者模式且可用开发者服务的设备；选择装有指定版本 pymobiledevice3 的 Python 解释器，输入目标设备 UDID。可在 Xcode 设备信息中复制标识。 |
| iOS / iPadOS 16.x | 使用旧版 USB 后端。预先准备匹配的开发者镜像，以及同一安装目录下的 libimobiledevice 1.4.0 工具组；支持搜索 /opt/homebrew/bin 和 /usr/local/bin。刷新列表后确认选中设备。 |
| 其他情况 | 17.0–17.3 可尝试上方 Xcode USB 自动路径；Python 辅助进程要求 17.4 起。本表描述代码的候选范围，各系统版本的真机兼容性需要实测。 |

在地图选点或输入十进制经纬度，检查目标设备后再应用。改点时提交新的草稿。结束操作时主动清除，保持设备连接并在 Everywhere 的「诊断」中检查后续新样本。若主机断电或设备失联，请在重连后向同一设备显式清除。重新启动控制台后，从最近一次清除结果和新样本判断是否恢复，避免根据空白界面推断设备状态。

桌面和手机共用每台设备的定位会话。收到设点回执后两秒内再次提交完全相同的经纬度，控制台提示复用已有回执；超过两秒可主动重发。断线后的未知会话须先清除。现代 USB 辅助进程仅在首次就绪前遇到连接错误或超时时额外尝试一次，两次合计最多等待 75 秒；重试前释放通道并重新核验 USB 身份。

## 判读结果

1. 在实际地点 A 启动独立 Probe，记录定位权限、样本时间、精度与来源。
2. 在 Mac 上依次设两个相距明确的点 B、C。观察每次操作后 Probe 是否收到对应的新样本，并单独记录朋友圈“所在位置”的默认附近地点。
3. 清除后分别记录工具返回时间、首个恢复 A 的新样本时间。拒绝权限、旧缓存样本和默认地点未变化要单独记录。

主机工具回执、系统定位样本、朋友圈界面是三个独立观测。本项目当前没有经真机验收的兼容性组合。

## 致谢

感谢 [DiPlay](https://github.com/shihabal3amri/DiPlay) 的作者和贡献者分享 MFi 配件认证的思路，为 Everywhere 的蓝牙配件模式提供了参考。

感谢 [accessory-location](https://github.com/aur3l14no/accessory-location) 的作者和贡献者分享通过 iAP2 传递位置的思路。Everywhere 的蓝牙 iAP2 客户端也在该项目的基础上改编，具体版本与许可证见[上游声明](swift/Host/IAP2Client/NOTICE)。
