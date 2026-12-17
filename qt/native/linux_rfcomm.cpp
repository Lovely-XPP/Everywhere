// BlueZ 经典蓝牙桥。只连接用户选择的地址和 SDP 广播的 iAP2 通道。
#include "backend/common.h"
#include <bluetooth/bluetooth.h>
#include <bluetooth/rfcomm.h>
#include <bluetooth/sdp.h>
#include <bluetooth/sdp_lib.h>
#include <cerrno>
#include <poll.h>
#include <unistd.h>
#include <sys/socket.h>
using namespace Backend;

// 只接受服务类列表中明确包含 iAP2 UUID 的记录，跳过没有合法 RFCOMM 通道的条目。
static int channel(const sdp_record_t *record, const uuid_t &service) {
    sdp_list_t *classes = nullptr;
    if (sdp_get_service_classes(record, &classes) < 0) return 0;
    bool matches = false;
    for (auto p = classes; p; p = p->next)
        if (sdp_uuid_cmp(p->data, &service) == 0) matches = true;
    sdp_list_free(classes, free);
    if (!matches) return 0;
    sdp_list_t *protocols = nullptr;
    if (sdp_get_access_protos(record, &protocols) < 0) return 0;
    const int port = sdp_get_proto_port(protocols, RFCOMM_UUID);
    for (auto p = protocols; p; p = p->next) sdp_list_free(static_cast<sdp_list_t *>(p->data), nullptr);
    sdp_list_free(protocols, nullptr);
    return port >= 1 && port <= 30 ? port : 0;
}

// 返回 1–30 的通道号，0 表示实际查询后未发现服务，负数是查询失败的 errno。
static int discover(const bdaddr_t &local, const bdaddr_t &target) {
    auto session = sdp_connect(&local, &target, 0);
    if (!session) return errno ? -errno : -EIO;
    uuid_t service{}, all{};
    const auto uuid = QUuid("00000000-deca-fade-deca-deafdecacafe").toRfc4122();
    sdp_uuid128_create(&service, uuid.constData());
    sdp_uuid16_create(&all, L2CAP_UUID);
    uint32_t range = 0x0001'0004; // ServiceClassIDList 至 ProtocolDescriptorList
    sdp_list_t attributes{nullptr, &range};
    int port = 0;
    for (auto filter : {&service, &all}) {
        sdp_list_t pattern{nullptr, filter};
        sdp_list_t *records = nullptr;
        errno = 0;
        if (sdp_service_search_attr_req(session, &pattern, SDP_ATTR_REQ_RANGE, &attributes, &records) < 0)
            port = errno ? -errno : -EIO;
        for (auto p = records; p; p = p->next) {
            auto record = static_cast<sdp_record_t *>(p->data);
            if (!port) port = channel(record, service);
            sdp_record_free(record);
        }
        sdp_list_free(records, nullptr);
        if (port) break;
    }
    sdp_close(session);
    return port;
}

static int failure(const char *phase, int code) {
    fprintf(stderr, "EW_LINUX_%s_ERROR status=%d\\n", phase, code);
    return 4;
}

static sockaddr_rc endpoint(const QString &address, int port = 0) {
    sockaddr_rc addr{};
    addr.rc_family = AF_BLUETOOTH;
    addr.rc_channel = port;
    require(str2ba(address.toLatin1().constData(), &addr.rc_bdaddr) == 0, "无效的蓝牙地址");
    return addr;
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    auto arg = app.arguments().last();
    if (arg == "--self-test") return 0;
    qputenv("LC_ALL", "C");
    try {
        if (arg == "--list" || arg == "--discover") {
            QStringList query{"devices"};
            if (arg == "--list") query << "Paired";
            else tool("bluetoothctl", {"--timeout", "8", "scan", "bredr"});
            for (auto &row : tool("bluetoothctl", query).split('\n')) {
                if (row.startsWith("Device ") && row.size() > 26)
                    printf("%s\t%s\n", row.mid(7, 17).constData(), row.mid(25).simplified().constData());
            }
            return 0;
        }
        static const QRegularExpression controller("^Controller ([0-9A-Fa-f:]{17})\\b", QRegularExpression::MultilineOption);
        const auto local = controller.match(QString::fromUtf8(tool("bluetoothctl", {"show"}))).captured(1);
        auto source = endpoint(local);
        if (arg == "--controller") { printf("%s\\n", qPrintable(local)); return 0; }
        auto remote = endpoint(arg);
        // 按本机适配器与目标地址隔离缓存，只保存检测应答验证过的通道号。
        auto path = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
        QSettings cache(path + "/Everywhere/rfcomm.ini", QSettings::IniFormat);
        auto key = QString::fromLatin1(QCryptographicHash::hash((local + "/" + arg).toUpper().toLatin1(),
                                                                QCryptographicHash::Sha256).toHex());
        const bool live = app.arguments().contains("--live");
        if (live) cache.remove(key);
        int port = live ? 0 : cache.value(key).toInt();
        const bool cached = port >= 1 && port <= 30;
        if (!cached) {
            fprintf(stderr, "EW_PHASE discovery\\n");
            port = discover(source.rc_bdaddr, remote.rc_bdaddr);
            if (port < 0) return failure("SDP", -port);
            if (!port) return 6;
        }
        remote.rc_channel = port;
        int fd = socket(AF_BLUETOOTH, SOCK_STREAM, BTPROTO_RFCOMM);
        bt_security security{BT_SECURITY_MEDIUM, 0};
        if (fd < 0 || setsockopt(fd, SOL_BLUETOOTH, BT_SECURITY, &security, sizeof(security)) ||
            bind(fd, reinterpret_cast<sockaddr *>(&source), sizeof(source))) return failure("RFCOMM", errno);
        fprintf(stderr, "%s\\n", cached ? "EW_PHASE cache" : "EW_PHASE open");
        if (::connect(fd, reinterpret_cast<sockaddr *>(&remote), sizeof(remote))) {
            const int code = errno;
            if (cached) cache.remove(key);
            return failure(cached ? "CACHE" : "RFCOMM", code);
        }
        fprintf(stderr, "%s\\n", cached ? "EW_OPEN_READY cache" : "EW_OPEN_READY");
        Bytes response;
        pollfd fds[]{{0, POLLIN, 0}, {fd, POLLIN, 0}};
        while (poll(fds, 2, -1) > 0) {
            for (int i : {0, 1}) {
                if (!fds[i].revents) continue;
                char data[4096];
                auto size = read(fds[i].fd, data, sizeof(data));
                if (size <= 0) return 0;
                if (!cached && i == 1 && response.size() < 6) {
                    response.append(data, qMin<qsizetype>(size, 6 - response.size()));
                    if (response == Bytes::fromHex("ff550200ee10")) {
                        cache.setValue(key, port);
                        cache.sync();
                    }
                }
                for (int offset = 0; offset < size;) {
                    auto n = write(i == 0 ? fd : 1, data + offset, size - offset);
                    if (n <= 0) return 1;
                    offset += n;
                }
            }
        }
    } catch (const QString &error) { fprintf(stderr, "%s\n", qPrintable(error)); return 1; }
}
