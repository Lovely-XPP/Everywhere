// SPDX-License-Identifier: GPL-3.0-only
// 移植自 accessory-location，见 swift/Host/IAP2Client 的 NOTICE 和 LICENSE。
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
    /// BAA 提供方须附带中间证书。默认使用 MFi 的固定长度挑战与签名。
    Link(QByteArray address, QByteArray certificate, Signer signer, QByteArray intermediate = {});
    void start();
    void feed(const QByteArray &data);
    /// 返回当前连接是否接受了有效选点。链路回执仍由 protocolEvent 单独报告。
    bool submit(Target next);
  signals:
    void write(QByteArray data);
    /// 已收到完整的 iAP2 检测应答，此后握手或认证失败不再归因于缓存通道。
    void detected();
    /// 结构化链路事件，回执中的度数对应已获确认的数据包。
    void protocolEvent(QJsonObject data);
    void status(QString text, bool ready);
    /// transient 为真时桌面端可以重建连接。协议不匹配和认证拒绝需要用户处理。
    void failed(QString error, bool transient);

  private:
    enum Phase { Idle, Detect, Handshake, Connected, Failed } phase = Idle;
    struct Outgoing {
        QByteArray data;
        bool location;
        Point sent{};
    };
    QByteArray address, certificate, intermediate, rx, messages, payload;
    Signer sign;
    QQueue<Outgoing> outgoing;
    QTimer retry, authentication, periodic;
    QElapsedTimer clock;
    quint8 seq = 0, peer = 0;
    int attempts = 0, limit = 4096, timeout = 2000, count = 0;
    bool identified = false, authenticated = false;
    std::optional<Target> target;
    QMap<int, qint64> intervals, last;
    void fail(QString error, bool transient = false);
    void report(QString text);
    void transmit();
    void pump();
    void receive(const QByteArray &packet);
    void control(quint16 id, const QByteArray &body);
    void tick();
};
} // namespace Iap2
