#pragma once
#include "coordinates.h"
#ifndef Q_OS_MACOS
#include <QtBluetooth>
#endif
namespace Backend {
/// 手机 App 蓝牙标记。紧凑格式使用有符号微度，RMC 使用 UTC 和 WGS 84。
Bytes marker(QString code, std::optional<Point> value, int capacity, bool rmc);
class Bluetooth : public QObject {
    QProcess worker, gatt, mac;
    QString classic, central, token = uuid(), target;
    int generation = 0;
    bool finalReport = false;
    bool identified = false, authenticated = false, ready = false, hasTarget = false, reverse = false, updating = false;
    void events();
    void close(QProcess &process);
    void advertise(bool status);
    QMap<Bytes, QMap<Bytes, int>> peers();
    QJsonArray scan(QString mode);
    void connectPhone(QString id);
    void writePhone(const Json &request, std::optional<Point> value);
#ifndef Q_OS_MACOS
    QMap<QString, QBluetoothDeviceInfo> phones;
    std::unique_ptr<QLowEnergyController> controller;
    QPointer<QLowEnergyService> service;
#endif
  public:
    Bluetooth();
    ~Bluetooth() override { stop(); }
    void stop();
    Json state() const;
    QJsonValue run(const Json &request, std::optional<Point> value);
};
} // namespace Backend
