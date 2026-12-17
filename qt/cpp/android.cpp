#include "mobile.h"
#include "identity.h"
#include <QtBluetooth>
#include <QtConcurrent>
#include <QJniObject>
#include <QJniEnvironment>
#include <QBluetoothPermission>

namespace {
struct Scan {
    QJsonArray list;
    QString local, error;
};

/// 系统已绑定的设备可直接查询，不发起附近地址扫描。
Scan paired() {
    auto adapter = QJniObject::callStaticObjectMethod(
        "android/bluetooth/BluetoothAdapter", "getDefaultAdapter", "()Landroid/bluetooth/BluetoothAdapter;");
    if (!adapter.isValid() || !adapter.callMethod<jboolean>("isEnabled")) {
        return {{}, {}, "请先在 Android 系统设置中打开经典蓝牙。"};
    }
    auto set = adapter.callObjectMethod("getBondedDevices", "()Ljava/util/Set;");
    if (!set.isValid()) {
        return {{}, {}, "无法读取已配对设备，请检查附近设备权限。"};
    }
    auto iterator = set.callObjectMethod("iterator", "()Ljava/util/Iterator;");
    QList<QPair<QString, QString>> devices;
    while (iterator.isValid() && iterator.callMethod<jboolean>("hasNext")) {
        auto device = iterator.callObjectMethod("next", "()Ljava/lang/Object;");
        if (!device.isValid()) {
            break;
        }
        auto id = device.callObjectMethod("getAddress", "()Ljava/lang/String;").toString();
        auto name = device.callObjectMethod("getName", "()Ljava/lang/String;").toString();
        if (!id.isEmpty()) {
            devices.append({name.isEmpty() ? id : name, id});
        }
    }
    std::sort(devices.begin(), devices.end());
    Scan result;
    for (const auto &[name, id] : std::as_const(devices)) {
        result.list.append(QJsonObject{{"id", id}, {"name", name}});
    }
    result.local = adapter.callObjectMethod("getAddress", "()Ljava/lang/String;").toString();
    return result;
}

QByteArray resource(QString name) {
    QFile f(":/mfi/" + name);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

/// Socket、协议和定时器都在同一个工作线程创建和销毁。停止会唤醒事件循环。
class Session final : public QThread {
    Q_OBJECT
  public:
    QString device, error;
    QByteArray address;
  signals:
    void target(Iap2::Target target, QString name);
    void accepted(Place place);
    void progress(QString text, bool ready);
    void cancelled();

  private:
    const QBluetoothUuid service{QUuid("00000000-deca-fade-deca-deafdecacafe")};
    enum class Next { Stop, Refresh, Retry };
    struct Failure {
        QString message;
        Next next = Next::Stop;
    };

    /// 所选设备的系统通道不可用时，仅查询这台手机。缺少服务及权限拒绝不再重试。
    Failure refreshService() {
        QBluetoothServiceDiscoveryAgent agent;
        const QBluetoothAddress remote(device);
        if (remote.isNull() || !agent.setRemoteAddress(remote)) return {"所选 iPhone 蓝牙地址无效。"};
        agent.setUuidFilter(service);
        QEventLoop loop;
        QTimer deadline;
        deadline.setSingleShot(true);
        bool found = false, done = false;
        Failure result;
        auto finish = [&](Failure reason) {
            if (done) return;
            done = true;
            result = reason;
            loop.quit();
        };
        connect(this, &Session::cancelled, &loop, &QEventLoop::quit);
        connect(&deadline, &QTimer::timeout, &loop, [&] { finish({"查询 iAP2 服务超时", Next::Retry}); });
        connect(&agent, &QBluetoothServiceDiscoveryAgent::serviceDiscovered, &loop,
                [&](const QBluetoothServiceInfo &info) {
            if (info.device().address() == remote &&
                (info.serviceUuid() == service || info.serviceClassUuids().contains(service))) found = true;
        });
        connect(&agent, &QBluetoothServiceDiscoveryAgent::finished, &loop, [&] {
            if (found) finish({});
            else finish({"未发现 iAP2 服务，请解锁 iPhone 并核对蓝牙配对记录。"});
        });
        connect(&agent, &QBluetoothServiceDiscoveryAgent::errorOccurred, &loop,
                [&](QBluetoothServiceDiscoveryAgent::Error code) {
            if (code == QBluetoothServiceDiscoveryAgent::MissingPermissionsError)
                finish({"查询 iAP2 服务需要附近设备权限。"});
            else if (code == QBluetoothServiceDiscoveryAgent::PoweredOffError)
                finish({"请先在 Android 系统设置中打开蓝牙。"});
            else finish({QString("查询 iAP2 服务失败（%1）").arg(int(code)),
                         code == QBluetoothServiceDiscoveryAgent::InputOutputError ? Next::Retry : Next::Stop});
        });
        emit progress("正在重新查询所选 iPhone 的 iAP2 服务…", false);
        deadline.start(35000);
        agent.start(QBluetoothServiceDiscoveryAgent::FullDiscovery);
        if (!done && !isInterruptionRequested()) loop.exec();
        agent.stop();
        return result;
    }

    /// 每次尝试使用独立的 Socket、协议与坐标队列。只有检测应答完成后才进入握手阶段。
    Failure connectOnce(Identity &identity, const QByteArray &certificate, bool refreshed) {
        QBluetoothSocket socket(QBluetoothServiceInfo::Protocol::RfcommProtocol);
        socket.setPreferredSecurityFlags(QBluetooth::Security::Authentication | QBluetooth::Security::Encryption);
        Iap2::Link link(address, certificate, [&](const QByteArray &digest) { return identity.sign(digest); });
        QEventLoop loop;
        QTimer connecting, writing;
        connecting.setSingleShot(true);
        writing.setSingleShot(true);
        bool opened = false, detected = false;
        Failure failure;
        auto fail = [&](QString reason, Next next) {
            if (failure.message.isEmpty()) failure = {reason, next};
            loop.quit();
        };
        auto transport = [&](const QString &reason) {
            fail(reason, !refreshed && !detected ? Next::Refresh : Next::Retry);
        };
        connect(this, &Session::cancelled, &loop, &QEventLoop::quit);
        connect(&connecting, &QTimer::timeout, &loop, [&] { transport("打开 RFCOMM 通道超时"); });
        connect(&writing, &QTimer::timeout, &loop, [&] { transport("RFCOMM 写入超时"); });
        connect(&socket, &QBluetoothSocket::errorOccurred, &loop, [&](QBluetoothSocket::SocketError code) {
            using Error = QBluetoothSocket::SocketError;
            if (code == Error::MissingPermissionsError) fail("请允许访问附近设备后重新连接。", Next::Stop);
            else if (code == Error::UnsupportedProtocolError) fail("本机不支持 RFCOMM。", Next::Stop);
            else if (code == Error::HostNotFoundError) fail("找不到所选 iPhone，请核对配对状态。", Next::Stop);
            else if (code == Error::ServiceNotFoundError)
                fail("未发现 iAP2 服务。", refreshed ? Next::Stop : Next::Refresh);
            else transport((opened ? "RFCOMM 通信失败 · " : "RFCOMM 通道打开失败 · ") + socket.errorString());
        });
        connect(&socket, &QBluetoothSocket::disconnected, &loop, [&] {
            transport(opened ? "RFCOMM 连接中断" : "RFCOMM 通道未能打开");
        });
        connect(&socket, &QBluetoothSocket::connected, &loop, [&] {
            connecting.stop();
            opened = true;
            link.start();
        });
        connect(&socket, &QIODevice::readyRead, &loop, [&] { link.feed(socket.readAll()); });
        connect(&socket, &QIODevice::bytesWritten, &loop, [&] {
            if (!socket.bytesToWrite()) writing.stop();
        });
        connect(&link, &Iap2::Link::detected, &loop, [&] { detected = true; });
        connect(&link, &Iap2::Link::failed, &loop, [&](QString reason, bool transient) {
            if (!detected && !refreshed) fail(reason, Next::Refresh);
            else fail(reason, transient ? Next::Retry : Next::Stop);
        });
        connect(&link, &Iap2::Link::status, this, &Session::progress, Qt::DirectConnection);
        connect(this, &Session::target, &link, [this, &link](Iap2::Target target, QString name) {
            if (!isInterruptionRequested() && link.submit(target)) emit accepted({name, target.point});
        }, Qt::QueuedConnection);
        connect(&link, &Iap2::Link::write, &loop, [&](const QByteArray &data) {
            if (isInterruptionRequested()) return;
            if (socket.write(data) != data.size()) transport("RFCOMM 写入失败 · " + socket.errorString());
            else if (socket.bytesToWrite() && !writing.isActive()) writing.start(15000);
        });
        emit progress(refreshed ? "已找到 iAP2 服务，正在打开 RFCOMM 通道…" : "正在通过系统连接 iAP2 服务…", false);
        connecting.start(35000);
        socket.connectToService(QBluetoothAddress(device), service);
        if (failure.message.isEmpty() && !isInterruptionRequested()) loop.exec();
        socket.disconnect(&loop);
        socket.abort();
        return failure;
    }

    void run() override {
        const auto certificate = resource("certificate.p7b");
        Identity identity;
        if (!identity.load(certificate, resource("identity.pk8"))) {
            error = "配件证书与私钥不匹配或未随包提供。";
            return;
        }
        bool refresh = false;
        int retries = 0;
        while (!isInterruptionRequested()) {
            auto result = refresh ? refreshService() : Failure{};
            if (isInterruptionRequested()) return;
            if (result.message.isEmpty()) result = connectOnce(identity, certificate, refresh);
            if (isInterruptionRequested()) return;
            if (result.next == Next::Stop || (result.next == Next::Retry && retries == 2)) {
                error = result.message;
                return;
            }
            refresh = true;
            if (result.next == Next::Refresh) continue;
            const int delay = retries++ ? 5 : 2;
            emit progress(result.message + QString(" · %1 秒后重试同一台 iPhone（第 %2/2 次）").arg(delay).arg(retries), false);
            QEventLoop wait;
            connect(this, &Session::cancelled, &wait, &QEventLoop::quit);
            QTimer::singleShot(delay * 1000, &wait, &QEventLoop::quit);
            if (!isInterruptionRequested()) wait.exec();
        }
    }
};

class AndroidAccessory final : public Accessory {
    Session *session = nullptr;
    void startScan() {
        auto watcher = new QFutureWatcher<Scan>(this);
        connect(watcher, &QFutureWatcher<Scan>::finished, this, [this, watcher] {
            auto result = watcher->result();
            watcher->deleteLater();
            emit devices(result.list, result.local, result.error);
        });
        watcher->setFuture(QtConcurrent::run(paired));
    }

  public:
    ~AndroidAccessory() override {
        if (session) {
            stop();
            session->wait();
        }
    }
    void scan() override {
        QBluetoothPermission permission;
        permission.setCommunicationModes(QBluetoothPermission::Access);
        if (QNativeInterface::QAndroidApplication::sdkVersion() < 31 ||
            qApp->checkPermission(permission) == Qt::PermissionStatus::Granted) {
            startScan();
            return;
        }
        qApp->requestPermission(permission, this, [this](const QPermission &result) {
            if (result.status() == Qt::PermissionStatus::Granted) {
                startScan();
            } else {
                emit devices({}, {}, "请在系统的应用权限中允许访问附近设备，然后刷新。");
            }
        });
    }
    void open(QString device, QByteArray address) override {
        session = new Session;
        session->setParent(this);
        session->device = device;
        session->address = address;
        connect(session, &Session::accepted, this, [this, origin = session](Place place) {
            if (session == origin) emit accepted(place);
        }, Qt::QueuedConnection);
        connect(
            session, &Session::progress, this,
            [this, origin = session](QString text, bool ready) {
                if (session == origin) {
                    emit progress(text, ready);
                }
            },
            Qt::QueuedConnection);
        connect(session, &QThread::finished, this, [this] {
            auto old = std::exchange(session, nullptr);
            old->deleteLater();
            emit ended(old->error);
        });
        session->start();
    }
    void send(Iap2::Target target, QString name) override {
        if (session) {
            emit session->target(target, name);
        }
    }
    void stop() override {
        if (session) {
            session->requestInterruption();
            emit session->cancelled();
        }
    }
};
} // namespace
std::unique_ptr<Accessory> androidAccessory() {
    return std::make_unique<AndroidAccessory>();
}
#include "android.moc"
