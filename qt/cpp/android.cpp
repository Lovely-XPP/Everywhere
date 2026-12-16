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
    void target(Iap2::Target target);
    void progress(QString text, bool ready);

  private:
    void run() override {
        auto certificate = resource("certificate.p7b");
        Identity identity;
        if (!identity.load(certificate, resource("identity.pk8"))) {
            error = "配件证书与私钥不匹配或未随包提供。";
            return;
        }
        if (isInterruptionRequested()) {
            return;
        }
        QBluetoothSocket socket(QBluetoothServiceInfo::Protocol::RfcommProtocol);
        socket.setPreferredSecurityFlags(QBluetooth::Security::Authentication |
                                         QBluetooth::Security::Encryption);
        Iap2::Link link(address, certificate,
                        [&](const QByteArray &digest) { return identity.sign(digest); });
        QTimer connecting, writing;
        connecting.setSingleShot(true);
        writing.setSingleShot(true);
        auto fail = [this](const QString &text) {
            if (error.isEmpty() && !isInterruptionRequested()) {
                error = text;
            }
            quit();
        };
        connect(&connecting, &QTimer::timeout, &socket, [&] { fail("RFCOMM 连接超时"); });
        connect(&writing, &QTimer::timeout, &socket, [&] { fail("RFCOMM 写入超时"); });
        connect(&socket, &QBluetoothSocket::errorOccurred, &link, [&] { fail(socket.errorString()); });
        connect(&socket, &QBluetoothSocket::disconnected, &link, [&] { fail("RFCOMM 连接中断"); });
        connect(&socket, &QBluetoothSocket::connected, &link, [&] {
            connecting.stop();
            link.start();
        });
        connect(&socket, &QIODevice::readyRead, &link, [&] { link.feed(socket.readAll()); });
        connect(&socket, &QIODevice::bytesWritten, &link, [&] {
            if (!socket.bytesToWrite()) {
                writing.stop();
            }
        });
        connect(&link, &Iap2::Link::failed, &socket, fail);
        connect(&link, &Iap2::Link::status, this, &Session::progress, Qt::DirectConnection);
        connect(this, &Session::target, &link, &Iap2::Link::submit, Qt::QueuedConnection);
        connect(&link, &Iap2::Link::write, &socket, [&](const QByteArray &data) {
            if (isInterruptionRequested()) {
                return;
            }
            if (socket.write(data) != data.size()) {
                fail(socket.errorString());
            } else if (socket.bytesToWrite() && !writing.isActive()) {
                writing.start(15000);
            }
        });
        connecting.start(35000);
        socket.connectToService(QBluetoothAddress(device),
                                QBluetoothUuid(QUuid("00000000-deca-fade-deca-deafdecacafe")));
        if (error.isEmpty() && !isInterruptionRequested()) {
            exec();
        }
        socket.disconnect(&link);
        socket.abort();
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
    void send(Iap2::Target target) override {
        if (session) {
            emit session->target(target);
        }
    }
    void stop() override {
        if (session) {
            session->requestInterruption();
            session->quit();
        }
    }
};
} // namespace
std::unique_ptr<Accessory> androidAccessory() {
    return std::make_unique<AndroidAccessory>();
}
#include "android.moc"
