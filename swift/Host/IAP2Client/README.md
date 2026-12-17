# Everywhere iAP2 客户端

固定上游版本见 NOTICE。桌面端与 Android 共用 `qt/cpp/iap2.cpp`。Mac 的 C++ 客户端 `qt/cpp/worker_main.cpp` 通过 Foundation 与 IOBluetooth 桥接经典蓝牙，沿用独立的 Swift 签名工具及 JSONL 认证接口。构建依赖见根目录 README。

打包时将项目 `asset/mfi` 的 `certificate.p7b` 和 `identity.pk8` 写入 Mac App 的 `Contents/Resources/asset/mfi/`，核对公钥一致后再签署 App。分发 ZIP 携带完整的配件签名身份，持有 App 的人可以读取私钥。新 Mac 复制 App 后即可打开「蓝牙模式 → 设备 → iAP2 配件」检测握手。收到 iPhone 的 `0xAA05` 表示认证通过。

在项目根目录针对待组装应用重建辅助程序时，运行 `./package.sh --iap2-helper /path/to/staged/Everywhere.app`。签名和分发整个 App 时，使用工程根目录的 `./package.sh`。

Mac 首次连接会先检测所选配对设备已保存的 iAP2 通道。缓存通道打不开或检测失败时，客户端释放旧通道，向同一台设备重新查询一次。实时查询先请求 iAP2 服务，查询完成后仍无可用通道时再枚举全部服务。未发现服务和权限被拒绝会直接提示原因。遇到临时超时或链路断开时，最多分别等待 2 秒、5 秒重试两次。

重连时重新进行握手和认证，之前提交的坐标不会自动发出。`location_link_acknowledged` 记录链路回执和实际发送坐标。位置是否被系统采用请在手机查看独立样本。
