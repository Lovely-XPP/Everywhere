#pragma once
#include <QtCore>

namespace Rfcomm {
/// 蓝牙桥只返回操作阶段和平台错误码，禁止把系统诊断中的设备地址发给状态订阅者。
struct Failure {
    QString message;
    bool transient = false;
    bool refresh = false;
};

/// Windows 和 Linux 错误码分别为 Winsock 与 Linux errno，在所有构建平台上按来源解读。
inline Failure failure(const QString &detail) {
    if (detail == "iAP2 service unavailable")
        return {"未发现 iAP2 服务，请解锁 iPhone 并核对经典蓝牙配对记录。"};
    if (detail == "Bluetooth service discovery failed") return {"查询 iAP2 服务失败，请检查蓝牙连接。"};
    if (detail == "Selected device is not paired") return {"所选 iPhone 尚未完成经典蓝牙配对。"};
    if (detail == "Bluetooth target unavailable") return {"找不到所选蓝牙设备，请重新搜索。"};
    if (detail == "RFCOMM open failed") return {"RFCOMM 通道打开失败。"};
    if (!detail.startsWith("EW_")) return {detail};
    auto status = detail.section(" status=", 1).section(' ', 0, 0);
    auto code = status.toInt();
    auto suffix = "（" + status + "）";
    const bool sdp = detail.contains("_SDP_ERROR ");
    const auto stage = sdp ? QString("查询 iAP2 服务") : QString("打开 RFCOMM 通道");
    if (detail.startsWith("EW_WINDOWS_")) {
        if (code == 10013) return {stage + "被拒绝，请检查蓝牙权限和配对状态" + suffix};
        if (code == 10108 || code == 10102 || code == 10110 || code == 11004)
            return {"未发现 iAP2 服务，请解锁 iPhone 并核对配对记录" + suffix, false, !sdp};
        const bool retry = code == 10051 || code == 10053 || code == 10054 || code == 10060 ||
                           code == 10064 || code == 10065;
        return {stage + (code == 10060 ? "超时" : "失败") + suffix, retry,
                !sdp && (retry || code == 10061 || code == 11001)};
    }
    if (detail.startsWith("EW_LINUX_")) {
        if (code == 1 || code == 13) return {stage + "被拒绝，请检查蓝牙权限和配对状态" + suffix};
        if (code == 19 || code == 100 || code == 132) return {"蓝牙适配器不可用，请检查系统蓝牙开关" + suffix};
        const bool retry = code == 11 || code == 16 || code == 101 || code == 103 || code == 104 ||
                           code == 110 || code == 112 || code == 113;
        return {stage + (code == 110 ? "超时" : "失败") + suffix, retry,
                detail.startsWith("EW_LINUX_CACHE_ERROR ")};
    }
    const bool retry = QStringList{"0xe00002c5", "0xe00002cd", "0xe00002d5", "0xe00002d6",
                                   "0xe00002d7", "0xe00002d8", "0xe00002ed"}.contains(status);
    const bool stale = detail.startsWith("EW_OPEN_ERROR ") && detail.contains(" record=cache ") &&
                       !detail.endsWith("cause=permission");
    return {(detail.startsWith("EW_BASEBAND_ERROR ") ? QString("经典蓝牙连接") : stage) + "失败" + suffix, retry, stale};
}

inline QString stage(const QString &name) {
    if (name == "baseband") return "正在建立经典蓝牙连接";
    if (name == "system") return "正在通过系统连接所选 iPhone 的 iAP2 服务";
    if (name == "cache") return "正在打开已保存的 iAP2 通道";
    if (name == "refresh") return "原通道不可用，正在重新查询同一台 iPhone";
    if (name == "discovery") return "正在查询 iAP2 服务";
    if (name == "open") return "已找到 iAP2 服务，正在打开 RFCOMM 通道";
    return {};
}
} // namespace Rfcomm
