// SPDX-License-Identifier: GPL-3.0-only
// 根据 accessory-location 的 wire、profile、link 和 cli 改写，协议字段沿用上游字节序。
#include "iap2.h"

namespace Iap2 {
static const QByteArray detect = QByteArray::fromHex("ff550200ee10");
static const QByteArray offer = QByteArray::fromHex("0101100007d000160501010002");
constexpr quint8 Syn = 0x80, Ack = 0x40, Eak = 0x20, Reset = 0x10;

QByteArray localAddress(QString text) {
    static const QRegularExpression format("^(?:[0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}$");
    text = text.trimmed();
    if (!format.match(text).hasMatch()) {
        return {};
    }
    auto raw = QByteArray::fromHex(text.toLatin1());
    if (raw == QByteArray(6, 0) || raw == QByteArray(6, char(255)) ||
        raw == QByteArray::fromHex("020000000000")) {
        return {};
    }
    return raw;
}
static QByteArray word(quint16 n) {
    return QByteArray(1, char(n >> 8)) + char(n);
}
static quint16 read16(const QByteArray &b, int offset) {
    return qFromBigEndian<quint16>(b.constData() + offset);
}
static char checksum(QByteArrayView data) {
    quint8 sum = 0;
    for (char c : data) {
        sum -= quint8(c);
    }
    return char(sum);
}
QByteArray frame(quint8 flags, quint8 seq, quint8 ack, quint8 session, const QByteArray &body) {
    auto b = QByteArray::fromHex("ff5a") + word(9 + body.size() + !body.isEmpty()) + char(flags) + char(seq) +
             char(ack) + char(session);
    b += checksum(b);
    if (!body.isEmpty()) {
        b += body + checksum(body);
    }
    return b;
}
QByteArray message(quint16 id, const QByteArray &body) {
    return "@@" + word(6 + body.size()) + word(id) + body;
}
QByteArray parameter(quint16 id, const QByteArray &value) {
    return word(4 + value.size()) + word(id) + value;
}
static QByteArray text(int id, const QByteArray &value) {
    return parameter(id, value + '\0');
}
static QByteArray identity(const QByteArray &local) {
    QByteArray fields;
    int i = 0;
    for (auto v : {"Accessory Location Lab", "AL-1", "Local Research", "AL-LOCAL-001", "0.1", "1"}) {
        fields += text(i++, v);
    }
    fields += parameter(6, word(0xfffb)) + parameter(7, word(0xfffa) + word(0xfffc)) +
              parameter(8, QByteArray(1, 0)) + parameter(9, word(0)) + text(12, "en") + text(13, "en");
    fields += parameter(17, parameter(0, word(0)) + text(1, "Location Transport") + parameter(2) +
                                parameter(3, local));
    fields += parameter(22, parameter(0, word(0)) + text(1, "GPS") + parameter(17) + parameter(18));
    return message(0x1d01, fields);
}
static QByteArray coordinate(double v, bool lat) {
    auto n = qint64(std::nearbyint(std::abs(v) * 60 * 1000000));
    return QByteArray::number(n / 60000000).rightJustified(lat ? 2 : 3, '0') +
           QByteArray::number(n / 1000000 % 60).rightJustified(2, '0') + '.' +
           QByteArray::number(n % 1000000).rightJustified(6, '0') + ',' +
           (lat ? (v < 0 ? 'S' : 'N') : (v < 0 ? 'W' : 'E'));
}
QByteArray sentence(int id, Point p, const QDateTime &utc) {
    auto time = utc.toUTC().toString("HHmmss").toLatin1() + ".00";
    auto coords = coordinate(p.lat, true) + ',' + coordinate(p.lon, false);
    auto body = id == 1 ? "GPGGA," + time + ',' + coords + ",1,08,0.9,10.0,M,0.0,M,,"
                        : "GPRMC," + time + ",A," + coords + ",0.0,0.0," +
                              utc.toUTC().toString("ddMMyy").toLatin1() + ",,,A";
    quint8 sum = 0;
    for (char c : std::as_const(body)) {
        sum ^= quint8(c);
    }
    return '$' + body + '*' + QByteArray::number(sum, 16).rightJustified(2, '0').toUpper() + "\r\n";
}
Point sample(Target t) {
    if (!t.jitter || t.radius == 0) {
        return t.point;
    }
    auto rng = QRandomGenerator::global();
    double arc = t.radius * std::sqrt(rng->generateDouble()) / 6371008.8,
           bearing = 2 * M_PI * rng->generateDouble();
    double phi = qDegreesToRadians(t.point.lat);
    double north = std::sin(arc) * std::cos(bearing), east = std::sin(arc) * std::sin(bearing);
    double x = std::cos(phi) * std::cos(arc) - std::sin(phi) * north,
           y = std::sin(phi) * std::cos(arc) + std::cos(phi) * north;
    return {qRadiansToDegrees(std::atan2(y, std::hypot(x, east))),
            std::fmod(t.point.lon + qRadiansToDegrees(std::atan2(east, x)) + 540., 360.) - 180};
}
Link::Link(QByteArray address, QByteArray certificate, Signer signer, QByteArray intermediate)
    : address(address), certificate(certificate), intermediate(intermediate), sign(std::move(signer)) {
    seq = QRandomGenerator::system()->bounded(256);
    retry.setSingleShot(true);
    authentication.setSingleShot(true);
    periodic.setSingleShot(true);
    periodic.setTimerType(Qt::PreciseTimer);
    connect(&retry, &QTimer::timeout, this, &Link::transmit);
    connect(&authentication, &QTimer::timeout, this, [this] { fail("iAP2 配件识别或认证超时", true); });
    connect(&periodic, &QTimer::timeout, this, &Link::tick);
}
void Link::start() {
    if (phase != Idle) {
        return;
    }
    phase = Detect;
    retry.start(20000);
    emit write(detect);
    report("RFCOMM 已连接，正在检测 iAP2。");
}
void Link::fail(QString error, bool transient) {
    if (phase == Failed) {
        return;
    }
    phase = Failed;
    retry.stop();
    authentication.stop();
    periodic.stop();
    emit failed(error, transient);
}
void Link::report(QString text) {
    if (phase != Failed) {
        emit status(text, identified && authenticated);
    }
}
bool Link::submit(Target next) {
    if (phase != Connected || !identified || !authenticated || !next.point.valid() ||
        !(next.radius >= 0 && next.radius <= 20015114)) {
        return false;
    }
    target = next;
    report("选点已提交，等待 iPhone 订阅和链路回执。");
    tick();
    return phase != Failed;
}
void Link::transmit() {
    if (phase == Detect) {
        fail("iAP2 检测超时", true);
        return;
    }
    if (phase == Handshake) {
        if (++attempts > 3) {
            fail("iAP2 握手超时", true);
            return;
        }
        retry.start(2000);
        emit write(frame(Syn, seq, 0, 0, offer));
        return;
    }
    if (phase != Connected || payload.isEmpty()) {
        return;
    }
    if (++attempts > 4) {
        fail("未收到链路回执", true);
        return;
    }
    retry.start(timeout);
    emit write(frame(Ack, seq, peer, 1, payload));
}
void Link::pump() {
    if (phase != Connected || !payload.isEmpty() || outgoing.isEmpty()) {
        return;
    }
    payload = outgoing.head().data.left(limit - 10);
    ++seq;
    attempts = 0;
    transmit();
}
void Link::feed(const QByteArray &data) {
    rx += data;
    if (phase == Detect) {
        if (rx.size() < 6) {
            return;
        }
        if (!rx.startsWith(detect)) {
            fail("iAP2 检测响应无效");
            return;
        }
        rx.remove(0, 6);
        phase = Handshake;
        emit detected();
        transmit();
    }
    while ((phase == Handshake || phase == Connected) && rx.size() >= 9) {
        int size = read16(rx, 2);
        if (!rx.startsWith("\xff\x5a") || checksum(QByteArrayView(rx).first(9)) || size < 9 || size == 10 ||
            size > 4096) {
            fail("iAP2 数据包头无效");
            return;
        }
        if (rx.size() < size) {
            return;
        }
        auto packet = rx.left(size);
        rx.remove(0, size);
        if (checksum(QByteArrayView(packet).sliced(9))) {
            fail("iAP2 数据校验失败");
            return;
        }
        receive(packet);
    }
}
void Link::receive(const QByteArray &packet) {
    quint8 flags = packet[4], number = packet[5], ack = packet[6];
    auto body = packet.size() > 9 ? packet.mid(9, packet.size() - 10) : QByteArray();
    if (flags & Reset) {
        fail("对方已重置 iAP2 连接", true);
        return;
    }
    if (phase == Handshake) {
        if ((flags & (Syn | Ack)) != (Syn | Ack) || ack != seq || body.size() < 13 || body[0] != 1 ||
            !body[1] || read16(body, 2) <= 10 || (body.size() - 10) % 3) {
            fail("iAP2 握手参数无效");
            return;
        }
        bool accepted = false;
        for (int i = 10; i < body.size(); i += 3) {
            if (body.mid(i, 3) == offer.right(3)) {
                accepted = true;
            }
        }
        if (!accepted) {
            fail("设备未接受 iAP2 控制会话");
            return;
        }
        limit = qMin(4096, int(read16(body, 2)));
        timeout = qMax(100, int(read16(body, 4)));
        peer = number;
        retry.stop();
        phase = Connected;
        clock.start();
        authentication.start(120000);
        emit write(frame(Ack, seq, peer));
        emit protocolEvent({{"event", "link_ready"}});
        report("iAP2 已握手，等待配件识别和认证。");
        return;
    }
    if (flags & Syn) {
        if (number != peer) {
            fail("意外的 iAP2 握手");
            return;
        }
        emit write(frame(Ack, seq, peer));
        return;
    }
    if (!body.isEmpty() && !(flags & Eak)) {
        if (number == quint8(peer + 1)) {
            if (packet[7] != 1) {
                fail("iAP2 控制会话无效");
                return;
            }
            peer = number;
            messages += body;
        }
        emit write(frame(Ack, seq, peer));
    }
    if (!payload.isEmpty() && (flags & Ack) && ack == seq) {
        retry.stop();
        auto &data = outgoing.head().data;
        data.remove(0, payload.size());
        payload.clear();
        if (data.isEmpty()) {
            auto sent = outgoing.dequeue();
            if (sent.location) {
                emit protocolEvent({{"event", "location_link_acknowledged"}, {"count", ++count},
                            {"latitude", sent.sent.lat}, {"longitude", sent.sent.lon}});
                report(QString("位置包已获链路回执（%1）。请在 iPhone 检查系统位置。").arg(count));
            }
        }
    }
    while (phase == Connected && messages.size() >= 6) {
        int size = read16(messages, 2);
        if (!messages.startsWith("@@") || size < 6) {
            fail("iAP2 控制消息无效");
            return;
        }
        if (messages.size() < size) {
            break;
        }
        control(read16(messages, 4), messages.mid(6, size - 6));
        messages.remove(0, size);
    }
    pump();
    tick();
}
void Link::control(quint16 id, const QByteArray &body) {
    QList<QPair<int, QByteArray>> fields;
    for (int pos = 0; pos < body.size();) {
        if (body.size() - pos < 4 || read16(body, pos) < 4 || pos + read16(body, pos) > body.size()) {
            fail("iAP2 参数长度无效");
            return;
        }
        int length = read16(body, pos);
        fields.append({read16(body, pos + 2), body.mid(pos + 4, length - 4)});
        pos += length;
    }
    if (outgoing.size() > 64) {
        fail("iAP2 待处理消息过多");
        return;
    }
    switch (id) {
    case 0x1d00:
        outgoing.enqueue({identity(address), false});
        break;
    case 0x1d02:
    case 0xaa05:
        if (id == 0x1d02) {
            identified = true;
            emit protocolEvent({{"event", "identification_accepted"}});
        } else {
            authenticated = true;
            emit protocolEvent({{"event", "authentication_succeeded"}});
        }
        if (identified && authenticated) {
            authentication.stop();
        }
        report(identified && authenticated ? "识别和认证已通过，可以发送选点。" : "正在完成配件识别和认证…");
        break;
    case 0x1d03:
        fail("配件识别被拒绝");
        break;
    case 0xaa00: {
        auto chain = parameter(0, certificate);
        if (!intermediate.isEmpty()) chain += parameter(1, QByteArray(1, 1)) + parameter(2, intermediate);
        outgoing.enqueue({message(0xaa01, chain), false});
        break;
    }
    case 0xaa02: {
        QList<QByteArray> requests;
        for (const auto &[key, v] : std::as_const(fields)) {
            if (key == 0) {
                requests << v;
            }
        }
        if (requests.size() != 1 || requests.first().isEmpty() || requests.first().size() > 4096 ||
            (intermediate.isEmpty() && requests.first().size() != 32)) {
            fail("配件认证挑战长度无效。");
            return;
        }
        auto raw = sign(requests.first());
        if (raw.isEmpty() || raw.size() > 4096 || (intermediate.isEmpty() && raw.size() != 64)) {
            fail("配件签名失败");
            return;
        }
        outgoing.enqueue({message(0xaa03, parameter(0, raw)), false});
        break;
    }
    case 0xaa04:
        fail("配件认证失败");
        break;
    case 0xfffa:
        intervals.clear();
        last.clear();
        for (const auto &[key, v] : std::as_const(fields)) {
            if ((key == 1 || key == 2) && v.isEmpty()) {
                intervals[key] = 1000;
            }
        }
        for (const auto &[key, v] : std::as_const(fields)) {
            if (intervals.contains(key - 0x8000) && v.size() == 4) {
                intervals[key - 0x8000] = qMax<qint64>(1000, qFromBigEndian<quint32>(v.constData()));
            }
        }
        {
            QJsonArray ids;
            for (int key : intervals.keys()) ids.append(key);
            emit protocolEvent({{"event", "location_requested"}, {"sentences", ids}});
        }
        report("iPhone 已更新定位订阅。");
        break;
    case 0xfffc:
        intervals.clear();
        emit protocolEvent({{"event", "location_stopped"}});
        report("iPhone 已暂停定位订阅。");
        break;
    }
}
void Link::tick() {
    // 仅在下一条已订阅语句到期时唤醒。等待回执期间由重传计时器负责，收到回执后再排期。
    periodic.stop();
    if (phase != Connected || !identified || !authenticated || !target || intervals.isEmpty() || !outgoing.isEmpty()) {
        return;
    }
    const auto now = clock.elapsed();
    qint64 delay = std::numeric_limits<int>::max();
    QList<int> due;
    for (auto it = intervals.cbegin(); it != intervals.cend(); ++it) {
        const auto previous = last.constFind(it.key());
        if (previous == last.cend() || now - *previous >= it.value()) {
            due << it.key();
        } else {
            delay = qMin(delay, it.value() - (now - *previous));
        }
    }
    if (due.isEmpty()) {
        periodic.start(int(delay));
        return;
    }
    auto point = sample(*target);
    auto when = QDateTime::currentDateTimeUtc();
    QByteArray body;
    for (int id : std::as_const(due)) {
        body += text(0, sentence(id, point, when));
        last[id] = now;
    }
    outgoing.enqueue({message(0xfffb, body), true, point});
    pump();
}
} // namespace Iap2
