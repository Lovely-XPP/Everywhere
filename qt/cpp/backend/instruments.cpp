#include "tunnel.h"

namespace Backend {
/// 仅生成 DTX 使用的 NSKeyedArchiver 标量和能力字典。对象引用为 1 字节，偏移为 4 字节。
class Archive {
    QList<Bytes> objects;
    static Bytes length(int type, int size) {
        if (size < 15) return Bytes(1, char(type + size));
        return Bytes(1, char(type + 15)) + char(0x12) + be32(size);
    }
    char add(Bytes data) {
        require(objects.size() < 255, "归档对象过多");
        objects.append(data);
        return char(objects.size() - 1);
    }
    char string(const Bytes &data) { return add(length(0x50, data.size()) + data); }
    char index(int n) { return add(Bytes(1, char(0x80)) + char(n)); }
    char array(Bytes refs) { return add(length(0xa0, refs.size()) + refs); }
    char map(QList<QPair<Bytes, char>> entries) {
        Bytes keys, values;
        for (auto &entry : entries) {
            keys += string(entry.first);
            values += entry.second;
        }
        return add(length(0xd0, entries.size()) + keys + values);
    }
    static Bytes large(quint64 value) { return be32(value >> 32) + be32(value); }
  public:
    Bytes encode(const QVariant &item) {
        Bytes refs(1, string("$null"));
        if (item.typeId() == QMetaType::Double) {
            auto number = item.toDouble();
            quint64 bits;
            memcpy(&bits, &number, sizeof(bits));
            refs += add(Bytes(1, char(0x23)) + large(bits));
        } else if (item.typeId() == QMetaType::QVariantMap) {
            auto values = item.toMap();
            Bytes fields, keys, nums;
            for (auto it = values.begin(); it != values.end(); ++it) {
                keys += index(fields.size() + 2);
                fields += string(it.key().toLatin1());
                nums += index(fields.size() + 2);
                fields += add(Bytes(1, char(0x10)) + char(it.value().toInt()));
            }
            refs += map({{"NS.keys", array(keys)}, {"NS.objects", array(nums)}, {"$class", index(2 + fields.size())}});
            refs += fields;
            Bytes classes(1, string("NSDictionary"));
            classes += string("NSObject");
            refs += map({{"$classname", classes.at(0)}, {"$classes", array(classes)}});
        } else {
            refs += string(item.toByteArray());
        }
        auto root = map({{"$archiver", string("NSKeyedArchiver")}, {"$version", add(Bytes(1, char(0x12)) + be32(100000))},
                         {"$objects", array(refs)}, {"$top", map({{"root", index(1)}})}});
        Bytes data = "bplist00", offsets;
        for (auto &entry : std::as_const(objects)) {
            offsets += be32(data.size());
            data += entry;
        }
        return data + offsets + Bytes(6, 0) + char(4) + char(1) + large(objects.size()) +
               large(quint8(root)) + large(data.size());
    }
};
static Bytes argument(const QVariant &value) {
    auto buffer = Archive().encode(value);
    return le32(10) + le32(2) + le32(buffer.size()) + buffer;
}

class Instruments final : public Location {
    Tunnel tunnel;
    quint32 serial = 0;
    static quint32 field(const Bytes &data, int offset) {
        return qFromLittleEndian<quint32>(data.constData() + offset);
    }
    /// 按消息号、会话方向与通道匹配响应，拒绝错误、截断或未识别的回复。
    void wait(quint32 id, int channel, bool handshake) {
        QDeadlineTimer deadline(12000);
        while (!deadline.hasExpired()) {
            Bytes data;
            quint32 rid = 0, conversation = 0, code = 0;
            int count = 1;
            for (int i = 0; i < count; ++i) {
                auto h = tunnel.read(32, deadline);
                require(field(h, 0) == 0x1f3d5b79 && field(h, 4) == 32 && (field(h, 8) & 65535) == quint32(i),
                        "开发服务分片错误");
                if (!i) {
                    count = int(field(h, 8) >> 16);
                    rid = field(h, 16);
                    conversation = field(h, 20);
                    code = field(h, 24);
                }
                require(count >= 1 && count <= 128 && field(h, 16) == rid && field(h, 20) == conversation &&
                        field(h, 24) == code && int(field(h, 8) >> 16) == count, "开发服务响应不匹配");
                if (!i && count > 1) continue;
                data += tunnel.read(int(field(h, 12)), deadline);
                require(data.size() <= 4194304, "开发服务响应过长");
            }
            require(data.size() >= 16 && field(data, 8) == data.size() - 16, "开发服务响应不完整");
            if (handshake && !conversation && !code && data.contains("_notifyOfPublishedCapabilities:")) return;
            if (!handshake && rid == id && conversation == 1 && code == quint32(channel)) {
                require((data[0] == 0 || data[0] == 3) && !data.contains("NSError"), "开发服务拒绝定位命令");
                return;
            }
        }
        throw QString("未收到开发服务响应");
    }
    void invoke(int channel, const Bytes &selector, Bytes args, bool reply, bool handshake = false) {
        if (!args.isEmpty()) args = le64(0x1f0) + le64(args.size()) + args;
        auto body = Archive().encode(selector);
        auto data = le32(2) + le32(args.size()) + le32(body.size() + args.size()) + le32(0) + args + body;
        auto id = ++serial;
        tunnel.write(le32(0x1f3d5b79) + le32(32) + le32(65536) + le32(data.size()) + le32(id) +
                     le32(0) + le32(channel) + le32(reply) + data);
        if (reply || handshake) wait(id, channel, handshake);
    }
  public:
    Instruments(std::unique_ptr<Stream> stream, const QString &id) : tunnel(std::move(stream), id) {
        invoke(0, "_notifyOfPublishedCapabilities:", argument(Map{{"com.apple.private.DTXBlockCompression", 0},
                                                                  {"com.apple.private.DTXConnection", 1}}), false, true);
        invoke(0, "_requestChannelWithCode:identifier:", le32(10) + le32(3) + le32(1) +
               argument(Bytes("com.apple.instruments.server.services.LocationSimulation")), true);
    }
    bool connected() override { return tunnel.connected(); }
    void send(std::optional<Point> value, qint64 expires) override {
        require(now() <= expires, "请求在准备期间过期");
        if (value) invoke(1, "simulateLocationWithLatitude:longitude:", argument(value->lat) + argument(value->lon), true);
        // stopLocationSimulation 是单向调用，不能把写入成功当作设备恢复。
        else invoke(1, "stopLocationSimulation", {}, false);
    }
};
Handle instruments(std::unique_ptr<Stream> stream, const QString &udid) {
    return std::make_unique<Instruments>(std::move(stream), udid);
}
} // namespace Backend
