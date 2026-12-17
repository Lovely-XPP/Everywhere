#pragma once
#include "service.h"

namespace Backend {
/// TLS 1.2 PSK 控制通道。只有物理 USB 通道可以签发同一 UDID 的授权。
class Remote : public QObject {
    Software &software;
    Receipts receipts;
    QTcpServer server;
    QTimer retry;
    QSet<QObject *> peers;
    QPointer<QObject> cable;
    QString usb, code, secret;
    QLibrary dns;
    void *registration = nullptr;
    void credentials();
    void attach(Socket socket, QString id);
    void stop();
    QString grant(const QString &id) const;
    Json request(const Json &r, QString bound);
  public:
    explicit Remote(Software &software);
    ~Remote() override;
    Json state() const;
    QJsonValue run(const Json &r);
};
} // namespace Backend
