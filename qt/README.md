# Everywhere 1.0.1 Qt 控制台

## C++ Qt 开发入口

在 Qt Creator 打开 [CMakeLists.txt](CMakeLists.txt)，选择桌面或 Android arm64-v8a Kit，运行 `EverywhereQt`。两个平台共用 [cpp/](cpp/) 中的 C++17、Qt Widgets、地图、地点簿和发送设置。请将构建目录设在仓库外。所有发布脚本和 CI 统一打包 Release，macOS 仅分发 Swift 版。

| 平台 | 构建与运行依赖 | 执行位置 |
| --- | --- | --- |
| 桌面 | CMake 3.22+、Qt 6.8+ Widgets 和 Network、OpenSSL 3。Windows 和 Linux 另需 Qt Bluetooth，macOS 需要 Xcode | 进入模式时启动 [EverywhereService](cpp/backend/service.cpp)。USB、Wi-Fi、BLE、iAP2 与遥控运行在原生进程中，沿用本地 JSON 行接口。 |
| Android | CMake 3.22+、Qt 6.9+ Android Kit 和同版本的主机 Qt、Widgets、Network、Bluetooth、Concurrent、SDK、NDK、JDK | 应用直接在手机的工作线程运行 RFCOMM 和 iAP2。通过 JNI 查询已配对设备，用 OpenSSL 校验配件身份和签名。APK 不含 Python。 |

### 桌面构建

构建程序、设备服务和 CTest 均无需 Python。可通过 `OPENSSL_ROOT_DIR` 指定 OpenSSL 3。下列命令以本机 macOS 的 Qt 6.12.1 和 Ninja 为例，从仓库根目录执行。

```sh
out="$(mktemp -d "${TMPDIR:-/tmp}/EverywhereQt.XXXXXXXX")"
"$HOME/Qt/6.12.1/macos/bin/qt-cmake" -S qt -B "$out" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DEVERYWHERE_TESTS=ON
cmake --build "$out"
ctest --test-dir "$out" --output-on-failure
open "$out/cpp/EverywhereQt.app"
```

在 Windows 或 Linux 上使用对应 Kit 的 `qt-cmake` 和 Ninja。目标为 `cpp/EverywhereQt.exe` 或 `cpp/EverywhereQt`。CMake 默认准备 `DeviceHelpers`，仅开发界面时可用 `-DEVERYWHERE_BUILD_HELPERS=OFF` 跳过蓝牙桥。运行时可用 `EVERYWHERE_HELPERS` 选择现有辅助程序目录。桌面开发产物依赖本机 Qt 和构建目录中的辅助程序，请保留这些路径。

### Android C++ 构建

在 Qt Creator 中选 Android arm64-v8a Kit 即可配置。命令行构建先设置 `ANDROID_SDK_ROOT`、`ANDROID_NDK_ROOT` 和 `JAVA_HOME`，再执行以下命令。

```sh
out="$(mktemp -d "${TMPDIR:-/tmp}/EverywhereAndroid.XXXXXXXX")"
qt="$HOME/Qt/6.12.1"
"$qt/android_arm64_v8a/bin/qt-cmake" -S qt -B "$out" -G Ninja \
    -DQT_HOST_PATH="$qt/macos" -DCMAKE_BUILD_TYPE=Release \
    -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT"
GRADLE_USER_HOME="$out/gradle" cmake --build "$out" --target apk
```

初次配置需要联网获取固定提交和校验值的 [Android OpenSSL](https://github.com/KDAB/android_openssl/tree/b71f1470962019bd89534a2919f5925f93bc5779) 及 Gradle 依赖。已有该提交的解压目录时可指定 `-DFETCHCONTENT_SOURCE_DIR_ANDROID_OPENSSL=/绝对路径/android_openssl`。依赖接入方式见 [Qt Android OpenSSL 文档](https://doc.qt.io/qt-6/android-openssl-support.html)。

发布配置生成 `cpp/android-build/EverywhereQt.apk`。未配置 Android 签名时该文件不能直接安装。覆盖升级需要复用原 APK 的发布密钥。包名为 `com.virtuallocation.everywhere`，最低 API 28。配件身份与 APK 签名是两套材料。默认将 `asset/mfi/certificate.p7b` 和 `asset/mfi/identity.pk8` 打入资源，也可通过 `EVERYWHERE_MFI_DIR` CMake 变量选择目录。**拿到 APK 的人可以提取这套配件私钥。** 配件协议移植自 [accessory-location](../swift/Host/IAP2Client/NOTICE)，保留上游 [GPL-3.0-only](../swift/Host/IAP2Client/LICENSE) 声明。

### C++ 验证范围

设备服务改写后，已在 macOS arm64 使用 Qt 6.12.1 构建桌面开发程序、蓝牙桥和 Android arm64 Release APK。桌面端通过离屏测试及设备服务自检。APK 使用项目本地发布密钥签名，并通过签名与对齐校验。Android 构建使用 JDK 17、SDK 37.0、Build Tools 36.0.0、NDK 26.1.10909125。已检查 APK 的包名、权限、ABI、Qt TLS 插件和 OpenSSL 资源。

`EVERYWHERE_TESTS=ON` 开启桌面离屏测试。使用本地底图和模拟设备验证坐标、收藏、手动输入、确认取消、目标改变、过期会话、恢复、移动端横竖屏、蓝牙分片与订阅。另有 C++ 服务测试覆盖请求去重、未知会话、坐标边界和载荷编码，身份测试使用一次性密钥。可指定 `EVERYWHERE_SCREENSHOTS` 为已有临时目录保存截图，或设置 `EVERYWHERE_BENCH=1` 输出缓存地图重绘计时。真机网络、系统权限、配对、位置采纳与恢复、覆盖升级以及 Windows 和 Linux 原生构建仍需分别验证。

## 桌面 Release 打包

在目标系统的项目根目录运行。默认 `all` 一次构建、分别导出两种格式，输出在 `Build/Exports/`。只要便携包时不需要 IFW。只要安装包时，仍会在临时目录执行 Qt 部署并自检。

| 目标 | Windows x64（PowerShell） | Linux |
| --- | --- | --- |
| 两种格式 | `.\package-windows.ps1` | `./package-linux.sh` |
| 仅便携包 | `.\package-windows.ps1 -Format deploy` | `./package-linux.sh --format deploy` |
| 仅离线安装包 | `.\package-windows.ps1 -Format ifw` | `./package-linux.sh --format ifw` |

- **便携包**将完整目录解压到可执行位置。Windows 的 `*-deploy.zip` 从 `Everywhere\bin\EverywhereQt.exe` 启动，Linux 的 `*-deploy.tar.gz` 从 `Everywhere/bin/EverywhereQt` 启动。请保留同目录的插件、运行库和设备服务。
- **安装包**在 Windows 运行 `*-ifw.exe`。Linux 下载 `*-ifw.run` 后先用 `chmod +x 文件名` 增加执行权限，再运行 `./文件名`。安装目录中提供维护工具。
- **Mac** 使用 [Swift 发布入口](../README.md#导出-ipa-和-mac-app) `./package.sh --mac-only`。旧的 `package-python-macos.sh` 和 `package-python-linux.sh` 分别转到 Swift 和 Linux C++ 打包入口。

构建需要 Ninja、CMake、共享版 Qt 6.8+ 桌面 Kit（含 Test 和 Bluetooth）、OpenSSL 3 静态库。打包脚本使用构建机的 Python 3.13 标准库。使用 `QT_ROOT_DIR` 指向 Kit，例如 `C:\Qt\6.10.3\msvc2022_64` 或 `$HOME/Qt/6.10.3/gcc_64`。使用 `EVERYWHERE_QT_PYTHON` 指定解释器。IFW 通过 `BINARYCREATOR` 指定可执行文件，也可以把 `binarycreator` 所在目录加入 PATH，或使用 Qt 安装目录的 `Tools/QtInstallerFramework/<版本>/bin/`。

Windows 需要 Visual Studio 2022 的 x64 C++ Build Tools、Windows SDK 和 C++/WinRT。USB 识别需要系统的 Apple 设备服务。Windows CI 使用 vcpkg 的 `openssl:x64-windows-static-md`。Linux 构建还需要 `patchelf`、OpenGL、Qt/XCB、`libbluetooth-dev`、`libglib2.0-dev` 和 `pkg-config`，CI 安装列表见 [prepare-qt](../.github/actions/prepare-qt/action.yml)。桌面打包执行 CTest 后再部署。

携带私钥的桌面包和 CI 构建自动执行成品检查。脚本把便携包解压到临时目录，把 IFW 包静默安装到另一个临时目录，逐一核对配件证书和私钥与打包输入是否一致，检查证书与私钥是否匹配，再检查程序版本、设备服务和离屏启动。验证失败时不替换导出文件。无私钥的本地构建也可设置 `EVERYWHERE_VERIFY_PACKAGES=1`，按所选模式检查文件和启动情况。

**Linux**。构建机需要 `binutils`。建议在计划支持的最旧 glibc 发行版上构建。运行端需要图形桌面及 Qt 的 X11/XCB 或 Wayland 运行库、系统 D-Bus 和 usbmuxd。蓝牙模式还需要已启动的 BlueZ、`bluetoothctl`、`libbluetooth` 和支持经典蓝牙的适配器。iAP2 服务由 BlueZ 的 SDP 接口查询。创建新配对需要桌面蓝牙配对代理。手机扫描电脑还需要控制器支持 BLE 外设广播，BlueZ 提供按设备的 `AcquireNotify`。手机遥控通过 `secret-tool`（libsecret-tools）将配对材料保存到 Secret Service。可选 Bonjour 广播使用 `libdns_sd.so.1`。Windows 使用系统凭据管理器及可选的 Bonjour 服务。打包脚本自检不会代替驱动及实机验收。

[桌面打包脚本](package_desktop.py) 使用 `EVERYWHERE_PACKAGE=ON`、Ninja 和 `CMAKE_BUILD_TYPE=Release`。完成 CTest 后，通过 [Qt CMake 部署 API](https://doc.qt.io/qt-6/qt-generate-deploy-app-script.html) 收集运行库和插件。Windows 使用 windeployqt，Linux 使用 Qt 的原生 Linux 部署流程。`EverywhereService`、`EverywhereWorker`、`EverywhereGatt` 和 `rfcomm` 与主程序安装在 `bin/`。打包会拒绝混入的 Python 脚本及运行库。启动自检校验 Qt TLS、后端接口、辅助程序和本地管道，不连接手机。CI 还会解压便携包、静默安装 IFW 包并复查启动。

**本地选项**包括 Windows 的 `-OutputDirectory` 和 Linux 的 `--output-dir`。

**配件身份**默认将 `asset/mfi/certificate.p7b` 与 `identity.pk8` 校验后随包分发，下载者能提取原始私钥。Windows 用 `-EmbedMfiKey:$false`、Linux 用 `--without-key` 仅带证书。此时运行端可通过 `EVERYWHERE_MFI_KEY` 指定私钥，也可使用 Windows 的 `%LOCALAPPDATA%\Everywhere\MFi\identity.pk8` 或 Linux 的 `${XDG_DATA_HOME:-~/.local/share}/Everywhere/MFi/identity.pk8`。设置 `EVERYWHERE_BUNDLE_MFI_IDENTITY=0` 可在桌面自检时省略两项材料。

可通过 `EVERYWHERE_AUTH_PROVIDER` 指定兼容的外部认证程序。

## iAP2 连接与恢复

- Windows 首次按服务 UUID 请求系统连接。系统通道失效时，客户端对同一台 iPhone 刷新一次 SDP，重新打开查询到的 RFCOMM 通道。
- Linux 按本机适配器和所选手机的地址组合隔离缓存。只在收到正确的 iAP2 检测应答后，把通道号写入用户缓存目录的 `Everywhere/rfcomm.ini`，键使用地址组合的 SHA-256 摘要。无可用缓存时先按 iAP2 UUID 查询，再从 L2CAP 服务记录中筛选同一 UUID 的通道。
- Android 先按 UUID 连接已配对的手机。首次连接或协议检测失败时，关闭旧通道并向所选手机重新查询服务。系统拒绝权限时请在设置中确认附近设备授权。
- 确认未发现服务、权限被拒绝或配件认证被拒绝时，界面显示对应原因。临时超时和连接中断最多自动重试两次，分别等待 2 秒和 5 秒。重新认证后请再次确认选点。手机上的主机状态订阅断开时，配件连接是否仍然有效需在主机上核对。

## 使用

- **软件模拟**。用数据线接入并解锁手机，刷新列表，点击目标设备和“信任设备并启用 Wi-Fi”。无线连接需要两端在同一局域网。按 iOS 要求确认信任、开启开发者模式及准备开发镜像。同一 UDID 合并展示可用链路，同名手机保留独立条目并显示设备标识后八位。在「仅 Wi-Fi」下也可输入手机 IP，使用本机已有配对记录验证。后续连接会再次核对 UDID；活动链路断开后须先恢复结果未知的会话。[原生定位后端](../swift/Host/ModernBackend/README.md) 使用已配对的设备服务。17.0–17.3 的独立 RemotePairing 隧道尚未移植。
- **地图**。点击地图或手输 WGS 84 经纬度，各模式共用底部的“发送地图选点”。目标连接就绪并选择有效坐标后，点击发送并确认“我已知晓”才会提交。地图铺满工作区。左侧指引和右侧控制台均为半透明浮窗，仅模糊下方底图。点指引标题折叠步骤，点侧栏图标收起控制台，选点和会话会保留。桌面可拖动浮窗左边缘调宽。Android 窄屏点右下角「设置」打开，点浮窗外或按返回键关闭。桌面端的 OpenStreetMap 固定使用 WGS 84，自定义带署名的 HTTPS XYZ 图层可按提供方说明选择 WGS 84 或 GCJ-02。偏移图层仅在绘制标记和地图点击时换算。手输、搜索、收藏和设备坐标均使用 WGS 84。默认地图和地点搜索分别访问 OpenStreetMap 和 Nominatim，离线时可以使用经纬度输入和本地收藏。
- **最近使用**。Qt 各端在本机保留最近 100 个不同地点，可在地点簿单独清空。iAP2 客户端接受选点后记录用户确认的原始位置。链路回执对应实际发送的坐标，系统是否采用仍需在手机上核对。
- **经典蓝牙 iAP2**。从“已有iPhone连接”选择目标，或点“连接新 iPhone”搜索并选择附近的设备。应用通过本机系统蓝牙流程打开 RFCOMM，随后完成 iAP2 配件识别和 MFi 认证。初次连接和重连均等候用户确认新选点。桌面和 Android 的右侧浮窗统一显示地点、设备与发送设置。精度随机抖动默认关闭，初始半径 2 米。开关和半径（含 0 米）分别保存在本机，重启后恢复，修改后下次发送时生效。会话页显示位置订阅、链路回执与发送坐标。
- **手机 App 蓝牙标记**。在“电脑扫描手机”和“手机扫描电脑”之间选择对应方向。打开 iPhone 的 Everywhere 蓝牙接收页并输入其六位码。电脑扫描手机时，先连接接收服务。手机扫描电脑时，先点“开启电脑蓝牙广播”，待手机订阅后刷新并选择目标。反向链路按设备和消息编号核对手机回执。手机当前版本中“Mac”的文案对应此处的桌面主机。
- **手机遥控**。新手机先选择已接线的 USB 目标，开启 USB 遥控并在手机输入配对码，取得本机绑定。之后可开启网络遥控，使用 Bonjour 或手动地址、端口连接。主机在系统凭据存储中保存配对材料，可在遥控菜单撤销。公网访问还需要用户自己的可达网络入口。
- **清除与退出**。退出模式时，客户端会尝试清除本次软件模拟。失联或结果未知时需重连同一设备并显式恢复。iAP2 发送选点后，点「恢复原始定位」以结束配件位置输出；普通 BLE 模式使用「清除蓝牙位置」。

## 验证范围

建议首先用同一部已在 Mac 版正常工作的 iPhone，关闭抖动后依次记录真实位置 A、选点 B、换点 C、停止后恢复 A。同步观察独立 Core Location 新样本、样本时间和来源字段。新设备另测首次 USB 信任与拔线后的 Wi-Fi 识别。Windows 分发包还应在没有 Qt SDK、Python 和 Xcode 的第二台电脑验收。

## Android 配件执行端（实验）

Android 手机运行前台 Qt 控制台，在系统蓝牙设置中配对 iPhone，返回控制台允许访问附近设备并刷新。在列表中选择目标手机；若本机地址留空，从 Android 系统的关于手机或状态页填写安卓本机的经典蓝牙地址。连接后等待配件识别和认证通过，在地图上选点并确认发送。结束会话会断开配件连接，请在 iPhone 的独立定位诊断中检查恢复结果。前台进程退出或蓝牙断开后重新连接需要重新选定发送操作。

安装下限为 **Android 9.0（API 28）及 arm64-v8a**。Android 9–11 使用普通蓝牙权限，Android 12 起申请附近设备权限。两部手机通过系统正常配对，Android 端无需 root 或开启模拟位置权限。

在 macOS 或 Linux 项目根目录执行。需安装 JDK 17、CMake、Ninja、宿主 Python 3.10+ 和对应 Qt Kit。默认查找 `$HOME/Qt/<版本>/android_arm64_v8a` 和同版本的 `macos` 或 `gcc_64`。可设置 `QT_ANDROID_ROOT`、`QT_HOST_PATH`、`JAVA_HOME`、`ANDROID_HOST_PYTHON` 和 `ANDROID_SDK_ROOT`。

```sh
./setup-android.sh            # 仅检查工具并补齐缺少的 SDK 组件
./setup-android.sh --release  # 从干净目录构建、签名并验证
```

CI 使用 Qt 6.10.3、SDK 36、Build Tools 36.0.0 和 NDK 27.2.12479018。本机可用 `EVERYWHERE_ANDROID_API`、`EVERYWHERE_ANDROID_BUILD_TOOLS`、`ANDROID_NDK_ROOT` 指定版本。安装多个 Qt Kit 时请指定与 NDK 匹配的版本。脚本使用 `qt-cmake` 和 `androiddeployqt`，每次从新目录构建，兼容原有 `--release --clean`。可通过 `GRADLE_USER_HOME` 复用 Gradle 缓存，通过环境变量 `FETCHCONTENT_SOURCE_DIR_ANDROID_OPENSSL` 指定已解压的固定提交。首次运行通常需要联网。

发布包默认使用本机 `asset/android-signing/release.p12`（别名 `everywhere`）和同目录的 `password` 文件。迁移构建机时应安全备份并复用发布身份。也可使用 `EVERYWHERE_ANDROID_KEYSTORE`、`EVERYWHERE_ANDROID_KEY_ALIAS` 和 `EVERYWHERE_ANDROID_PASSWORD_FILE` 指定现有身份。它们用于 Android 安装包签名。用于 iPhone 配件认证的 `asset/mfi/` 身份会随包分发；持有 APK 的人可以提取配件私钥。

发布构建检查最终 APK 的最低系统版本、arm64 原生库、调试标志和签名，通过后输出到 `Build/Android/Everywhere-1.0.1-arm64-release.apk`。可用已安装工具链执行 `python package-android.py --help` 查看独立打包参数。仍需通过 Android 真机和 iPhone 核对识别、认证、连续设点和恢复。
