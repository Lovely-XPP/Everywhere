#pragma once
#include "device.h"
#include <map>

namespace Backend {
/// 同一进程串行处理控制台和手机请求。只有测试目标会替换驱动。
struct Driver {
    std::function<QJsonArray(QString, QString)> scan = discover;
    std::function<QJsonArray()> classicScan;
    std::function<Handle(QString, QString, QString)> open = location;
};
class Software {
    struct Session {
        QString id, revision = uuid(), transport;
        Handle client;
        bool active = false, unknown = false;
        void interrupt();
    };
    std::map<QString, Session> sessions;
    QMap<QString, Json> visible;
    QMap<QString, QString> interrupted;
    QString address, expected;
    Driver driver;
  public:
    explicit Software(Driver driver = {}) : driver(std::move(driver)) {}
    Json state() const;
    QJsonArray targets(QString id) const;
    void restore(QString id);
    void poll();
    void shutdown();
    bool usb(const QString &id) const { return visible.value(key(id))["usb"].toBool(); }
    QJsonValue run(const Json &request, std::optional<Point> value, qint64 expires);
};
/// 最近 1024 条操作仅保留请求摘要与回执。相同 ID 不允许指向另一项操作。
class Receipts {
    struct Record { Bytes hash; Json reply; };
    QHash<QString, Record> cache;
    QQueue<QString> order;
  public:
    Json once(const QString &id, const Json &request, std::function<Json()> action);
};
class Bluetooth;
class Remote;
class Service : public QObject {
    std::function<QJsonArray()> classicScan;
    Software software;
    Receipts receipts;
    std::unique_ptr<Bluetooth> bluetooth;
    std::unique_ptr<Remote> remote;
    QTimer observer;
    Json previous;
    QJsonValue run(const Json &request);
    QQueue<Json> requests;
    bool busy = false, closing = false;
  public:
    explicit Service(Driver driver = {});
    ~Service() override;
    Json state() const;
    Json dispatch(const Json &request);
    void serve();
    void submit(Json request);
    void changed();
};
} // namespace Backend
