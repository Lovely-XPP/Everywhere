#pragma once
#include "coordinates.h"
#include <openssl/ssl.h>

namespace Backend {
/// 由 usbmuxd 枚举的物理通道，或按 IP 核验过的无线通道。
struct Device {
    QString id, transport, address;
    int number = 0;
};
using Socket = std::unique_ptr<QIODevice>;
Socket usbChannel(const QString &udid, quint16 port);
QJsonArray discover(const QString &address = {}, const QString &expected = {});
Json wireless(const QString &address);
void prepare(const QString &udid);
Bytes plist(const Map &values);
Map dictionary(const Bytes &encoded);
/// 保持 lockdown 和开发服务的连接。所有读写均在辅助进程中执行，有界等待。
class Stream {
    std::unique_ptr<SSL, decltype(&SSL_free)> tls{nullptr, SSL_free};
    void flush(QDeadlineTimer deadline);
    void refill(QDeadlineTimer deadline);
  public:
    Socket socket;
    explicit Stream(Socket connection) : socket(std::move(connection)) {}
    void secure(const Map &pair);
    void write(const Bytes &data, QDeadlineTimer deadline = QDeadlineTimer(5000));
    Bytes read(int size, QDeadlineTimer deadline = QDeadlineTimer(5000));
    Map request(Map data);
    bool connected() const;
};

/// 仅在已核实设备身份，但服务目录中缺少开发服务时，尝试挂载一次镜像。
struct DeveloperImageRequired {};
void mountImage(Stream &stream, QVersionNumber version, QVariant ecid);
Map pairUsb(Stream &channel, const QString &buid, const QString &wifi);

/// 每次建立后仅接受同一台设备的命令，clear 用空坐标表示。
struct Location {
    QString version;
    virtual ~Location() = default;
    virtual void send(std::optional<Point> value, qint64 expires) = 0;
    virtual bool connected() = 0;
};
using Handle = std::unique_ptr<Location>;
Handle location(const QString &udid, const QString &transport, const QString &address = {});
Handle instruments(std::unique_ptr<Stream> tunnel, const QString &udid);
} // namespace Backend
