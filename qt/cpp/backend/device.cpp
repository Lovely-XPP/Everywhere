#include "device.h"

namespace Backend {
static Socket tcp(const QHostAddress &address, quint16 port) {
    auto socket = std::make_unique<QTcpSocket>();
    socket->setProxy(QNetworkProxy::NoProxy);
    socket->connectToHost(address, port);
    require(socket->waitForConnected(3000), "无法连接指定地址的设备服务");
    return socket;
}
static Socket mux() {
#ifdef Q_OS_WIN
    return tcp(QHostAddress::LocalHost, 27015);
#else
    auto socket = std::make_unique<QLocalSocket>();
    socket->connectToServer("/var/run/usbmuxd");
    require(socket->waitForConnected(3000), "请检查本机 Apple 设备服务或 usbmuxd");
    return socket;
#endif
}
static Map exchangeMux(Stream &stream, Map request) {
    request.insert("ClientVersionString", "Everywhere");
    request.insert("ProgName", "Everywhere");
    request.insert("kLibUSBMuxVersion", 3);
    auto payload = plist(request);
    stream.write(le32(payload.size() + 16) + le32(1) + le32(8) + le32(1) + payload);
    auto header = stream.read(16);
    require(header.mid(4) == le32(1) + le32(8) + le32(1), "usbmuxd 返回的消息不匹配");
    auto size = qFromLittleEndian<quint32>(header.constData());
    require(size > 16 && size <= 8388608, "usbmuxd 消息长度无效");
    return dictionary(stream.read(size - 16));
}
static QList<Device> devices() {
    Stream stream(mux());
    auto rows = exchangeMux(stream, {{"MessageType", "ListDevices"}}).value("DeviceList").toList();
    QList<Device> result;
    for (auto &entry : rows) {
        auto props = entry.toMap().value("Properties").toMap();
        Device d{props.value("SerialNumber").toString(), props.value("ConnectionType").toString(),
                 {}, props.value("DeviceID").toInt()};
        if (!d.id.isEmpty() && (d.transport == "USB" || d.transport == "Network")) result.append(d);
    }
    return result;
}
/// 请求 Bonjour 的单播 PTR 响应。响应只提供候选地址，后续必须用系统配对记录核验。
static QStringList nearby() {
    QUdpSocket socket;
    socket.setProxy(QNetworkProxy::NoProxy);
    if (!socket.bind(QHostAddress(QHostAddress::AnyIPv4), quint16(0))) return {};
    Bytes name;
    for (auto label : Bytes("_apple-mobdev2._tcp.local").split('.')) name += char(label.size()) + label;
    name += '\0';
    auto query = be16(quint16(QRandomGenerator::system()->generate())) + be16(0) + be16(1) + Bytes(6, 0)
                 + name + be16(12) + be16(0x8001);
    QSet<QString> addresses;
    if (socket.writeDatagram(query, QHostAddress("224.0.0.251"), 5353) < 0) return {};
    QDeadlineTimer deadline(850);
    while (!deadline.hasExpired() && addresses.size() < 16 &&
           (socket.hasPendingDatagrams() || socket.waitForReadyRead(int(deadline.remainingTime())))) {
        auto packet = socket.receiveDatagram(9000);
        auto data = packet.data();
        if (packet.senderPort() != 5353 || data.size() < 12 || !(quint8(data[2]) & 128) ||
            !data.toLower().contains(name) || packet.senderAddress().isLoopback()) continue;
        addresses.insert(packet.senderAddress().toString());
    }
    return addresses.values();
}
static Device select(const QString &id, const QString &transport, const QString &address = {}) {
    if (transport == "Network" && !address.isEmpty()) return {id, transport, address};
    require(transport == "auto" || transport == "Network" || transport == "USB", "连接方式无效");
    auto rows = devices();
    for (auto kind : {"USB", "Network"}) {
        if (transport != "auto" && transport != kind) continue;
        for (auto &d : rows) if (key(d.id) == key(id) && d.transport == kind) return d;
    }
    if (transport == "Network" || transport == "auto") {
        for (const auto &host : nearby()) {
            try {
                auto row = wireless(host);
                if (key(row["id"].toString()) == key(id)) return {row["id"].toString(), "Network", host};
            } catch (const QString &) {}
        }
    }
    throw QString("指定设备未通过所选方式连接，请刷新列表");
}
static Socket connectDevice(const Device &d, quint16 port) {
    if (!d.address.isEmpty()) {
        QHostAddress host(d.address);
        require(!host.isNull() && !host.isMulticast() && !host.isLoopback(), "请输入手机的有效 IP 地址");
        return tcp(host, port);
    }
    Stream channel(mux());
    auto reply = exchangeMux(channel, {{"MessageType", "Connect"}, {"DeviceID", d.number},
                                       {"PortNumber", int(qToBigEndian(port))}});
    require(reply.value("Number", -1).toInt() == 0, "设备服务不可达，请确认已解锁并开启相应服务");
    return std::move(channel.socket);
}
Socket usbChannel(const QString &udid, quint16 port) {
    return connectDevice(select(udid, "USB"), port);
}
static Map record(const QString &id) {
    Stream stream(mux());
    auto raw = exchangeMux(stream, {{"MessageType", "ReadPairRecord"}, {"PairRecordID", id}})
                   .value("PairRecordData").toByteArray();
    require(!raw.isEmpty(), "请先通过 USB 在手机上确认信任这台电脑");
    return dictionary(raw);
}

class Lockdown {
    Device device;
    Stream channel;
    Map pair;
  public:
    Map info;
    explicit Lockdown(Device d) : device(d), channel(connectDevice(d, 62078)) {
        refresh();
        auto id = info.value("UniqueDeviceID").toString();
        static const QRegularExpression valid("^(?:[a-fA-F0-9]{40}|[a-fA-F0-9]{8}-?[a-fA-F0-9]{16})$");
        require(valid.match(id).hasMatch() && (d.id.isEmpty() || key(id) == key(d.id)), "手机 UDID 不匹配");
        if (device.id.isEmpty()) device.id = id;
    }
    void refresh() {
        info = channel.request({{"Request", "GetValue"}}).value("Value").toMap();
    }
    void login() {
        pair = record(device.id);
        auto reply = channel.request({{"Request", "StartSession"}, {"HostID", pair.value("HostID")},
                                      {"SystemBUID", pair.value("SystemBUID")}});
        require(reply.value("EnableSessionSSL").toBool(), "无法确认已配对的加密会话");
        channel.secure(pair);
        refresh();
        auto kind = info.value("DeviceClass").toString();
        require(key(info.value("UniqueDeviceID").toString()) == key(device.id) &&
                (kind == "iPhone" || kind == "iPad"), "未能确认目标 iPhone 或 iPad");
    }
    void pairIfNeeded() {
        require(device.transport == "USB", "首次配对需要 USB 连接");
        Stream lookup(mux());
        auto existing = exchangeMux(lookup, {{"MessageType", "ReadPairRecord"}, {"PairRecordID", device.id}});
        if (!existing.value("PairRecordData").toByteArray().isEmpty()) return;
        Stream system(mux());
        auto buid = exchangeMux(system, {{"MessageType", "ReadBUID"}}).value("BUID").toString();
        auto data = pairUsb(channel, buid, info.value("WiFiAddress").toString());
        Stream store(mux());
        auto saved = exchangeMux(store, {{"MessageType", "SavePairRecord"}, {"PairRecordID", device.id},
                                         {"DeviceID", device.number}, {"PairRecordData", plist(data)}});
        require(saved.value("Number", -1).toInt() == 0, "无法将配对记录保存到系统设备服务");
    }
    /// 仅显示系统设置入口，必须由设备所有者在手机上确认并重启。
    void checkDeveloperMode() {
        auto reply = channel.request({{"Request", "GetValue"}, {"Domain", "com.apple.security.mac.amfi"},
                                      {"Key", "DeveloperModeStatus"}});
        if (reply.value("Value").toBool()) return;
        try { service("com.apple.amfi.lockdown")->request({{"action", 0}}); }
        catch (const QString &) { /* 部分系统已显示该设置，不影响操作提示。 */ }
        throw QString("请在手机的「设置 → 隐私与安全性 → 开发者模式」中开启并按提示重启，然后重新连接");
    }
    void enableWifi() {
        Map req{{"Request", "SetValue"}, {"Key", "EnableWifiConnections"},
                {"Domain", "com.apple.mobile.wireless_lockdown"}, {"Value", true}};
        channel.request(req);
        req["Request"] = "GetValue";
        req.remove("Value");
        require(channel.request(req).value("Value").toBool(), "设备未确认 Wi-Fi 配置");
    }
    std::unique_ptr<Stream> service(QString name) {
        auto reply = channel.request({{"Request", "StartService"}, {"Service", name}});
        auto port = reply.value("Port").toUInt();
        require(port > 0 && port < 65536, "无效的开发服务端口");
        auto stream = std::make_unique<Stream>(connectDevice(device, quint16(port)));
        if (reply.value("EnableServiceSSL").toBool()) stream->secure(pair);
        return stream;
    }
    bool connected() const { return channel.connected(); }
};

void prepare(const QString &udid) {
    auto device = select(udid, "USB");
    Lockdown(device).pairIfNeeded();
    Lockdown connection(select(udid, "USB"));
    connection.login();
    connection.enableWifi();
}
Json wireless(const QString &address) {
    Lockdown connection({{}, "Network", address});
    connection.login();
    auto id = connection.info.value("UniqueDeviceID").toString();
    return {{"id", id}, {"name", connection.info.value("DeviceName", id).toString()},
            {"wifi", true}, {"network", true}, {"address", address}};
}

QJsonArray discover(const QString &address, const QString &expected) {
    QMap<QString, Json> merged;
    for (const auto &d : devices()) {
        auto &row = merged[key(d.id)];
        if (row.isEmpty()) row = {{"id", d.id}, {"name", d.id}};
        row[d.transport == "USB" ? "usb" : "wifi"] = true;
        try {
            Lockdown connection(d);
            connection.login();
            row["name"] = connection.info.value("DeviceName", d.id).toString();
            row["paired"] = true;
        } catch (const QString &) {
            // 插线但尚未信任的设备仍需显示，供用户明确选择配对。
        }
    }
    auto hosts = nearby();
    if (!address.isEmpty()) {
        hosts.removeAll(address);
        hosts.prepend(address);
    }
    QDeadlineTimer budget(4500);
    for (const auto &host : std::as_const(hosts)) {
        if (budget.hasExpired()) break;
        try {
            auto row = wireless(host);
            auto id = key(row["id"].toString());
            if (host != address || id == key(expected)) {
                row["usb"] = merged.value(id)["usb"].toBool();
                row["paired"] = true;
                merged[id] = row;
            }
        } catch (const QString &) {}
    }
    QJsonArray result;
    for (bool wired : {true, false}) {
        for (auto row : std::as_const(merged)) {
            if (row["usb"].toBool() != wired) continue;
            row["network"] = row["wifi"].toBool();
            result.append(row);
        }
    }
    return result;
}

class Legacy final : public Location {
  public:
    Lockdown channel;
    explicit Legacy(Device d) : channel(d) { channel.login(); }
    bool connected() override { return channel.connected(); }
    void send(std::optional<Point> value, qint64 expires) override {
        auto stream = channel.service("com.apple.dt.simulatelocation");
        Bytes data = be32(value ? 0 : 1);
        if (value) {
            for (double v : {value->lat, value->lon}) {
                auto text = Bytes::number(v, 'f', 10);
                data += be32(text.size()) + text;
            }
        }
        require(now() <= expires, "请求在准备期间过期");
        stream->write(data);
    }
};
#ifdef Q_OS_MACOS
/// 当本机开发镜像尚未挂载时，允许 Xcode 通过同一已配对链路准备服务。
class CoreDevice final : public Location {
    QString id, transport;
  public:
    explicit CoreDevice(const Device &device) : id(device.id), transport(device.transport) { verify(); }
    void verify() const {
        auto result = tool("/usr/bin/xcrun", {"devicectl", "list", "devices", "--quiet", "--json-output", "-"}, 6000);
        for (QJsonValue entry : QJsonDocument::fromJson(result).object().value("result")["devices"].toArray()) {
            QJsonValue link = entry["connectionProperties"];
            QJsonValue hardware = entry["hardwareProperties"];
            if (hardware["reality"] == "physical" && (hardware["deviceType"] == "iPhone" || hardware["deviceType"] == "iPad") &&
                key(hardware["udid"].toString()) == key(id) &&
                link["pairingState"] == "paired" && link["tunnelState"] != "unavailable" &&
                link["transportType"].toString() == (transport == "USB" ? "wired" : "localNetwork")) return;
        }
        throw QString("Xcode 未确认指定设备和连接方式");
    }
    bool connected() override {
        try { select(id, transport); return true; } catch (const QString &) { return false; }
    }
    void send(std::optional<Point> value, qint64 expires) override {
        verify();
        require(now() <= expires, "请求在准备期间过期");
        QStringList args{"devicectl", "device", "simulate", "location"};
        if (value) args << "coordinate" << "--latitude=" + QString::number(value->lat, 'f', 10)
                       << "--longitude=" + QString::number(value->lon, 'f', 10);
        else args << "clear";
        tool("/usr/bin/xcrun", args << "--device" << id << "--timeout" << "10", 12000);
    }
};
#endif

Handle location(const QString &udid, const QString &transport, const QString &address) {
    auto d = select(udid, transport, address);
    if (d.transport == "USB") Lockdown(d).pairIfNeeded();
    auto client = std::make_unique<Legacy>(d);
    auto version = client->channel.info.value("ProductVersion").toString();
    auto system = QVersionNumber::fromString(version);
    require(!system.isNull(), "无法核对系统版本");
    if (system.majorVersion() >= 16) client->channel.checkDeveloperMode();
    client->version = version;
    auto mount = [&] {
        auto mounter = client->channel.service("com.apple.mobile.mobile_image_mounter");
        mountImage(*mounter, system, client->channel.info.value("UniqueChipID"));
    };
    if (system.majorVersion() < 17) {
        mount();
        return client;
    }
    Handle result;
    try {
        require(system >= QVersionNumber(17, 4), "此开发通道需要 iOS 17.4 或更高版本");
        auto open = [&] {
            auto proxy = client->channel.service("com.apple.internal.devicecompute.CoreDeviceProxy");
            return instruments(std::move(proxy), d.id);
        };
        try { result = open(); }
        catch (const DeveloperImageRequired &) {
            mount();
            try { result = open(); }
            catch (const DeveloperImageRequired &) { throw QString("挂载后仍未发现开发服务"); }
        }
    } catch (const QString &failure) {
#ifdef Q_OS_MACOS
        if (d.address.isEmpty()) {
            try { result = std::make_unique<CoreDevice>(d); } catch (const QString &) {}
        }
#endif
        require(bool(result), failure + "。请确认开发者模式已开启并挂载匹配的开发镜像");
    }
    result->version = version;
    return result;
}
} // namespace Backend
