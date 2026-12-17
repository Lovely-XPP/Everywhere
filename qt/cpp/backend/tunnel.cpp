#include "tunnel.h"
namespace Backend {
static quint16 word(const Bytes &b, int offset) { return qFromBigEndian<quint16>(b.constData() + offset); }
static quint32 number(const Bytes &b, int offset) { return qFromBigEndian<quint32>(b.constData() + offset); }
static quint16 checksum(Bytes data) {
    if (data.size() % 2) data.append('\0');
    quint32 sum = 0;
    for (int i = 0; i < data.size(); i += 2) sum += word(data, i);
    while (sum >> 16) sum = (sum & 65535) + (sum >> 16);
    return quint16(~sum);
}
static Bytes ipv6(QString value) {
    QHostAddress host(value);
    require(host.protocol() == QAbstractSocket::IPv6Protocol, "开发隧道地址无效");
    auto address = host.toIPv6Address();
    return Bytes(reinterpret_cast<const char *>(address.c), 16);
}
Tunnel::Tunnel(std::unique_ptr<Stream> connection, const QString &id) : stream(std::move(connection)) {
    auto payload = json({{"type", "clientHandshakeRequest"}, {"mtu", 16000}});
    stream->write("CDTunnel" + be16(payload.size()) + payload);
    auto header = stream->read(10);
    require(header.startsWith("CDTunnel"), "开发隧道握手失败");
    const auto reply = QJsonDocument::fromJson(stream->read(word(header, 8))).object();
    source = ipv6(reply["clientParameters"]["address"].toString());
    target = ipv6(reply["serverAddress"].toString());
    QDeadlineTimer deadline(12000);
    open(rsd, reply["serverRSDPort"].toVariant().toInt(), deadline);
    int port = discover(id, deadline);
    if (!port) throw DeveloperImageRequired{};
    open(dvt, port, deadline);
}
void Tunnel::send(Channel &ch, int flags, const Bytes &data) {
    Bytes options = flags & 2 ? Bytes::fromHex("020404b0") : Bytes(); // MSS 1200
    auto segment = be16(ch.local) + be16(ch.remote) + be32(ch.seq) + be32(ch.next) +
                   char(options.isEmpty() ? 0x50 : 0x60) + char(flags) + be16(65535) + be32(0) + options + data;
    auto sum = checksum(source + target + be32(segment.size()) + be32(6) + segment);
    segment.replace(16, 2, be16(sum));
    stream->write(be32(0x60000000) + be16(segment.size()) + char(6) + char(64) + source + target + segment);
    ch.seq += quint32(data.size()) + ((flags & 2) ? 1 : 0);
}
void Tunnel::receive(QDeadlineTimer deadline) {
    auto h = stream->read(40, deadline);
    require((quint8(h[0]) >> 4) == 6, "隧道数据帧无效");
    auto seg = stream->read(word(h, 4), deadline);
    if (h[6] != 6 || h.mid(8) != target + source || seg.size() < 20) return;
    auto local = word(seg, 2);
    auto &ch = local == rsd.local ? rsd : dvt;
    if (!ch.local || ch.local != local || word(seg, 0) != ch.remote) return;
    int flags = quint8(seg[13]), offset = (quint8(seg[12]) >> 4) * 4;
    require(!(flags & 5) && offset >= 20 && offset <= seg.size(), "设备已关闭开发通道");
    auto seq = number(seg, 4);
    if (flags & 16) ch.ack = number(seg, 8);
    if (!ch.established) {
        require((flags & 18) == 18 && ch.ack == ch.seq, "开发端口握手失败");
        ch.established = true;
        ch.next = ++seq;
        send(ch, 16);
    }
    if (offset < seg.size() || seq != ch.next) {
        if (seq == ch.next) {
            ch.buffer += seg.mid(offset);
            require(ch.buffer.size() <= 8388608, "开发通道积压过多");
            ch.next += quint32(seg.size() - offset);
        }
        send(ch, 16);
    }
}
void Tunnel::open(Channel &ch, int port, QDeadlineTimer deadline) {
    require(port > 0 && port <= 65535, "开发服务端口无效");
    ch.remote = quint16(port);
    do { ch.local = quint16(QRandomGenerator::system()->bounded(49152, 65536)); }
    while (&ch != &rsd && ch.local == rsd.local);
    ch.seq = QRandomGenerator::system()->generate();
    send(ch, 2);
    while (!ch.established) receive(deadline);
}
void Tunnel::write(Channel &ch, const Bytes &data) {
    for (qsizetype i = 0; i < data.size(); i += 1000) send(ch, 24, data.mid(i, 1000));
}
Bytes Tunnel::read(Channel &ch, int size, QDeadlineTimer deadline) {
    require(size >= 0 && size <= 4194304, "开发服务响应过长");
    while (ch.buffer.size() < size) {
        require(!deadline.hasExpired(), "开发服务响应超时");
        receive(deadline);
    }
    auto bytes = ch.buffer.left(size);
    ch.buffer.remove(0, size);
    return bytes;
}
bool Tunnel::connected() {
    if (!stream->connected()) return false;
    try {
        QDeadlineTimer deadline(1000);
        while (stream->socket->bytesAvailable() && !deadline.hasExpired()) receive(deadline);
        return true;
    } catch (const QString &) { return false; }
}

/// 构造 RemoteXPC 的小端字典及 HTTP/2 帧。连接只读取设备身份和服务端口。
static Bytes aligned(Bytes data) {
    while (data.size() % 4) data.append('\0');
    return data;
}
static Bytes dict(QList<QPair<Bytes, Bytes>> items) {
    Bytes payload = le32(items.size());
    for (auto &i : items) payload += aligned(i.first + '\0') + i.second;
    return le32(0xf000) + le32(payload.size()) + payload;
}
static Bytes wrap(quint32 flags, const Bytes &value = {}, int id = 0) {
    auto data = value.isEmpty() ? Bytes() : le32(0x42133742) + le32(5) + value;
    return le32(0x29b00b92) + le32(flags) + le64(data.size()) + le64(id) + data;
}
static Bytes frame(int type, int flags, int stream, const Bytes &body = {}) {
    return be32(body.size()).mid(1) + char(type) + char(flags) + be32(stream) + body;
}
class Decoder {
    Bytes data;
    int pos = 0;
    Bytes take(quint32 n) {
        require(n <= 4194304 && pos + n <= data.size(), "RemoteXPC 数据不完整");
        auto result = data.mid(pos, n);
        pos += int(n);
        return result;
    }
    quint32 integer() { return qFromLittleEndian<quint32>(take(4).constData()); }
    void align() { take((4 - pos % 4) % 4); }
  public:
    explicit Decoder(Bytes raw) : data(std::move(raw)) {}
    QVariant value(int depth = 0) {
        require(depth < 48, "RemoteXPC 嵌套过深");
        auto type = integer();
        switch (type) {
        case 0x1000: return {};
        case 0x2000: case 0xb000: return integer();
        case 0x3000: case 0x4000: case 0x5000: case 0x7000: return qFromLittleEndian<quint64>(take(8).constData());
        case 0xa000: return take(16);
        case 0x8000: case 0x9000: {
            auto bytes = take(integer());
            align();
            if (type == 0x9000) return QString::fromUtf8(bytes.chopped(bytes.endsWith('\0') ? 1 : 0));
            return bytes;
        }
        case 0xe000: { take(integer()); align(); return {}; }
        case 0xf000: {
            auto length = integer();
            require(length <= 4194304 && pos + length <= data.size(), "RemoteXPC 字典长度无效");
            auto end = pos + length;
            Map entries;
            auto n = integer();
            require(n <= 65536, "RemoteXPC 键过多");
            for (quint32 i = 0; i < n; ++i) {
                auto stop = data.indexOf('\0', pos);
                require(stop >= pos && stop < end, "RemoteXPC 键名无效");
                auto name = QString::fromUtf8(take(stop - pos));
                ++pos;
                align();
                entries.insert(name, value(depth + 1));
            }
            require(pos == int(end), "RemoteXPC 字典不完整");
            return entries;
        }
        default: throw QString("无法识别的 RemoteXPC 类型 %1").arg(type);
        }
    }
};
int Tunnel::discover(const QString &id, QDeadlineTimer deadline) {
    Bytes hello = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";
    hello += frame(4, 0, 0, be16(3) + be32(100) + be16(4) + be32(16777216));
    hello += frame(8, 0, 0, be32(16777216 - 65535)) + frame(1, 4, 1) + frame(0, 0, 1, wrap(1, dict({})));
    hello += frame(1, 4, 3) + frame(0, 0, 1, wrap(0x201)) + frame(0, 0, 3, wrap(0x400001));
    write(rsd, hello);
    QMap<int, Bytes> pending;
    while (!deadline.hasExpired()) {
        auto h = read(rsd, 9, deadline);
        auto payload = read(rsd, int(number(h, 0) >> 8), deadline);
        int type = h[3], flags = h[4], channel = int(number(h, 5));
        require(type != 7 && type != 3, "设备拒绝了开发服务查询");
        if (type == 4 && !(flags & 1)) {
            auto host = QUuid::createUuidV5(QUuid("{05bb190e-478f-429b-a9b7-3cc7fe39301a}"),
                                             QSysInfo::machineUniqueId() + id.toUtf8());
            auto message = dict({{"MessageType", le32(0x9000) + le32(10) + aligned(Bytes("Handshake\0", 10))},
                                 {"MessagingProtocolVersion", le32(0x4000) + le64(7)},
                                 {"UUID", le32(0xa000) + host.toRfc4122()},
                                 {"Properties", dict({{"RemoteXPCVersionFlags", le32(0x4000) + le64(0x0100000000000006)},
                                                      {"SensitivePropertiesVisible", le32(0x2000) + le32(1)}})},
                                 {"Services", dict({})}});
            write(rsd, frame(4, 1, 0) + frame(0, 0, 1, wrap(0x101, message, 1)));
        }
        if (type == 6 && !(flags & 1)) write(rsd, frame(6, 1, 0, payload));
        if (type != 0 || (channel != 1 && channel != 3)) continue;
        auto &raw = pending[channel];
        raw += payload;
        while (raw.size() >= 24) {
            auto length = qFromLittleEndian<quint64>(raw.constData() + 8);
            require(raw.startsWith(le32(0x29b00b92)) && length <= 4194304, "RemoteXPC 帧错误");
            if (quint64(raw.size()) < length + 24) break;
            auto body = raw.mid(24, length);
            raw.remove(0, 24 + length);
            if (body.isEmpty()) continue;
            require(body.startsWith(le32(0x42133742) + le32(5)), "RemoteXPC 版本错误");
            auto reply = Decoder(body.mid(8)).value().toMap();
            if (!reply.contains("Services")) continue;
            auto serial = reply.value("Properties").toMap().value("UniqueDeviceID").toString();
            require(key(serial) == key(id), "开发服务 UDID 与所选手机不同");
            return reply.value("Services").toMap().value("com.apple.instruments.dtservicehub").toMap()
                .value("Port").toInt();
        }
    }
    throw QString("开发服务查询超时");
}
} // namespace Backend
