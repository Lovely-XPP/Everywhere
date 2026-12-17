# 原生定位辅助程序

MacHost 使用独立的 C++ 程序 `DeviceLocation`，Qt 桌面端通过 `EverywhereService` 使用同一套[设备通信代码](../../../qt/cpp/backend/)。两者只操作获得设备所有者许可的 iPhone 或 iPad。原生辅助程序已在 Apple 芯片 Mac 上构建并通过启动自检，定位与恢复仍需真机验收。

## 执行入口

从项目根目录运行 `./package.sh --mac-only` 后，程序位于发布包的 `Everywhere.app/Contents/Helpers/DeviceLocation.app/Contents/MacOS/DeviceLocation`。单独开发时，在 Qt 的 CMake 工程设置 `EVERYWHERE_MAC_HELPERS_ONLY=ON`，构建 `DeviceLocation` 和 `EverywhereWorker`。发布布局从外层 App 的 Frameworks 加载 Qt。

- `--nearby` 查询配对设备，返回含 `devices` 的 JSON 对象。
- `--prepare-wifi --udid <UDID>` 仅在用户选择的 USB 设备上请求信任、保存系统配对记录并启用无线连接。
- `--udid <UDID> --transport USB` 打开持续会话。连接方式还可选 `Network` 或 `auto`，后者优先 USB。
- `--check-runtime` 用于打包时核对可执行程序和动态库加载。

## 协议与恢复

就绪消息含 `event=ready`、`deviceID` 和 `productVersion`。每行请求包含独立 UUID 格式的 `requestID`、命令 `command` 及绝对过期时间 `expires`（Unix 毫秒，最多提前 20 秒）。`set` 另传 WGS 84 十进制度 `latitude`（±90）与 `longitude`（±180）。`clear` 无坐标。回执包含原消息 ID、设备 ID、命令和状态。相同 ID 与相同内容复用回执。

`sent` 表示本地开发服务调用已返回。部分清除命令只有单向写入。进程退出、链路中断或响应超时应视为结果未知，重连后先清除。独立记录真实位置 A、设点 B、换点 C、清除后恢复 A 的新样本和时间。

## 系统和镜像

- 旧版开发服务使用 `com.apple.dt.simulatelocation`。17.4 及以上尝试 CoreDeviceProxy、RemoteXPC 服务发现和 Instruments 定位通道。Mac 在原生通道准备失败时可尝试在同一 UDID 和连接方式上使用 Xcode。17.0–17.3 的独立 RemotePairing 和新版独立 Cryptex 安装尚未移植。
- 开启开发者模式并解锁设备。首次准备优先使用已挂载的镜像。个性化镜像优先读取本机 Xcode 的 `/Library/Developer/DeveloperDiskImages/iOS_DDI/Restore`。缺少本机文件时沿用 [DeveloperDiskImage](https://github.com/doronz88/DeveloperDiskImage) 的镜像来源，缓存公共文件，个性化时向 Apple 签名服务提交设备标识、随机数和镜像摘要。仅支持清单列出的板型。准备失败时可先用匹配的开发工具挂载镜像。
- 设备配对材料交给本机 Apple 设备服务或 usbmuxd 保管。Qt 手机遥控的新凭据使用系统凭据库，迁移后可能需要重新通过 USB 绑定。
