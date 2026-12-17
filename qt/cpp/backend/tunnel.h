#pragma once
#include "device.h"
namespace Backend {
/// 仅在已配对设备的有序 CoreDeviceProxy 字节流内使用。无系统路由或监听端口。
class Tunnel {
    struct Channel {
        quint16 local = 0, remote = 0;
        quint32 seq = 0, next = 0, ack = 0;
        bool established = false;
        Bytes buffer;
    };
    std::unique_ptr<Stream> stream;
    Bytes source, target;
    Channel rsd, dvt;
    void send(Channel &ch, int flags, const Bytes &data = {});
    void receive(QDeadlineTimer deadline);
    void open(Channel &ch, int port, QDeadlineTimer deadline);
    void write(Channel &ch, const Bytes &data);
    Bytes read(Channel &ch, int size, QDeadlineTimer deadline);
    int discover(const QString &id, QDeadlineTimer deadline);
  public:
    Tunnel(std::unique_ptr<Stream> stream, const QString &id);
    void write(const Bytes &data) { write(dvt, data); }
    Bytes read(int size, QDeadlineTimer deadline) { return read(dvt, size, deadline); }
    bool connected();
};
} // namespace Backend
