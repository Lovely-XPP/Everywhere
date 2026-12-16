// SPDX-License-Identifier: GPL-3.0-only
// 移植自 swift/Host/IAP2Client/src/accessory_location，见同目录上游 NOTICE 和 LICENSE。
#pragma once
#include "point.h"

namespace Iap2 {
/// 本机经典蓝牙地址，返回 6 字节，格式错误及系统隐私占位地址返回空数组。
QByteArray localAddress(QString text);
struct Target {
    Point point;
    bool jitter;
    double radius;
};
QByteArray sentence(int id, Point point, const QDateTime &utc);
Point sample(Target target);
QByteArray frame(quint8 flags, quint8 seq, quint8 ack, quint8 session = 0, const QByteArray &body = {});
QByteArray message(quint16 id, const QByteArray &body = {});
QByteArray parameter(quint16 id, const QByteArray &value = {});

/// 单连接停等协议。所有方法在蓝牙线程执行，外层关闭连接时销毁本实例及全部定时器。
class Link final : public QObject {
    Q_OBJECT
  public:
    using Signer = std::function<QByteArray(const QByteArray &)>;
    Link(QByteArray address, QByteArray certificate, Signer signer);
    void start();
    void feed(const QByteArray &data);
    void submit(Target next);
  signals:
    void write(QByteArray data);
    void status(QString text, bool ready);
    void failed(QString error);

  private:
    enum Phase { Idle, Detect, Handshake, Connected, Failed } phase = Idle;
    struct Outgoing {
        QByteArray data;
        bool location;
    };
    QByteArray address, certificate, rx, messages, payload;
    Signer sign;
    QQueue<Outgoing> outgoing;
    QTimer retry, authentication, periodic;
    QElapsedTimer clock;
    quint8 seq = 0, peer = 0;
    int attempts = 0, limit = 4096, timeout = 2000, count = 0;
    bool identified = false, authenticated = false;
    std::optional<Target> target;
    QMap<int, qint64> intervals, last;
    void fail(QString error);
    void report(QString text);
    void transmit();
    void pump();
    void receive(const QByteArray &packet);
    void control(quint16 id, const QByteArray &body);
    void tick();
};
} // namespace Iap2
