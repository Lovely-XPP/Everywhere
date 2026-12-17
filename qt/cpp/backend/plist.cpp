#include "device.h"

namespace Backend {
/// usbmuxd 和 lockdown 的 XML 属性列表。字节串仅用于本机配对材料。
static void encode(QXmlStreamWriter &xml, const QVariant &item) {
    switch (item.typeId()) {
    case QMetaType::QVariantMap: {
        xml.writeStartElement("dict");
        const auto values = item.toMap();
        for (auto it = values.begin(); it != values.end(); ++it) {
            xml.writeTextElement("key", it.key());
            encode(xml, it.value());
        }
        xml.writeEndElement();
        break;
    }
    case QMetaType::Bool: xml.writeEmptyElement(item.toBool() ? "true" : "false"); break;
    case QMetaType::QByteArray: xml.writeTextElement("data", QString::fromLatin1(item.toByteArray().toBase64())); break;
    case QMetaType::QString: xml.writeTextElement("string", item.toString()); break;
    default: xml.writeTextElement("integer", item.toString());
    }
}
Bytes plist(const Map &values) {
    Bytes result;
    QXmlStreamWriter xml(&result);
    xml.writeStartDocument();
    xml.writeStartElement("plist");
    xml.writeAttribute("version", "1.0");
    encode(xml, values);
    xml.writeEndDocument();
    return result;
}
static QVariant decode(QXmlStreamReader &xml, int depth = 0) {
    require(depth < 48, "设备属性嵌套过深");
    auto tag = xml.name().toString();
    if (tag == "dict") {
        Map result;
        while (xml.readNextStartElement()) {
            require(xml.name() == u"key", "设备属性缺少键");
            auto name = xml.readElementText();
            require(xml.readNextStartElement(), "设备属性缺少值");
            result.insert(name, decode(xml, depth + 1));
        }
        return result;
    }
    if (tag == "array") {
        QVariantList list;
        while (xml.readNextStartElement()) list.append(decode(xml, depth + 1));
        return list;
    }
    auto text = xml.readElementText();
    if (tag == "data") return Bytes::fromBase64(text.toLatin1());
    if (tag == "integer") return text.toLongLong();
    if (tag == "true" || tag == "false") return tag == "true";
    return text;
}
/// 部分主机返回二进制配对记录。仅解析所需的基本类型，对象索引和偏移均受输入长度限制。
class Binary {
    const Bytes &data;
    qint64 limit, count, table, offsetSize, refSize;
    int budget = 65536;
    quint64 number(qint64 pos, qint64 length) const {
        require(pos >= 0 && length > 0 && length <= 8 && pos <= limit - length, "无效的属性偏移");
        quint64 result = 0;
        for (int i = 0; i < length; ++i) result = (result << 8) | quint8(data[pos + i]);
        return result;
    }
    QVariant object(qint64 id, int depth) {
        require(depth < 32 && --budget > 0 && id >= 0 && id < count, "无效的属性索引");
        qint64 pos = number(table + id * offsetSize, offsetSize);
        int header = number(pos, 1), type = header >> 4;
        ++pos;
        qint64 n = header & 15;
        if (type == 0) return n == 9;
        if (type == 1) return number(pos, 1 << n);
        if (n == 15) {
            auto width = 1 << (number(pos, 1) & 15);
            n = number(pos + 1, width);
            pos += 1 + width;
        }
        require(n >= 0 && n <= limit - pos, "无效的属性长度");
        if (type == 4) return data.mid(pos, n);
        if (type == 5) return QString::fromLatin1(data.constData() + pos, n);
        if (type == 6) {
            require(2 * n <= limit - pos, "属性字符串不完整");
            QString text(n, Qt::Uninitialized);
            qFromBigEndian<quint16>(data.constData() + pos, n, text.data());
            return text;
        }
        if (type == 13) {
            Map map;
            for (int i = 0; i < n; ++i) {
                auto name = object(number(pos + i * refSize, refSize), depth + 1).toString();
                map.insert(name, object(number(pos + (n + i) * refSize, refSize), depth + 1));
            }
            return map;
        }
        if (type == 10) {
            QVariantList values;
            for (int i = 0; i < n; ++i) values.append(object(number(pos + i * refSize, refSize), depth + 1));
            return values;
        }
        return {};
    }
  public:
    explicit Binary(const Bytes &raw) : data(raw), limit(raw.size()) {}
    Map parse() {
        offsetSize = number(limit - 26, 1);
        refSize = number(limit - 25, 1);
        count = number(limit - 24, 8);
        table = number(limit - 8, 8);
        require(count > 0 && count <= 65536 && table >= 8 && table < limit, "配对记录已损坏");
        return object(number(limit - 16, 8), 0).toMap();
    }
};
Map dictionary(const Bytes &encoded) {
    if (encoded.startsWith("bplist00")) return Binary(encoded).parse();
    QXmlStreamReader xml(encoded);
    require(xml.readNextStartElement() && xml.name() == u"plist" && xml.readNextStartElement() &&
            xml.name() == u"dict", "设备返回了无效的属性列表");
    auto map = decode(xml).toMap();
    require(!xml.hasError(), "设备属性解析失败");
    return map;
}
} // namespace Backend
