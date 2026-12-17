// SPDX-License-Identifier: GPL-3.0-only
// MacHost 与 Qt 桌面端共用的 iAP2 子进程。断线后重建 Link，绝不重放旧坐标。
#include "backend/coordinates.h"
#include "backend/rfcomm.h"
#include "iap2.h"
#include "identity.h"
using namespace Backend;

class Worker : public QObject {
    QProcess bridge, provider;
    Bytes local, certificate, intermediate;
    Identity identity;
    QString target, executable;
    std::unique_ptr<Iap2::Link> link;
    QTimer timeout;
    bool ready = false, submitted = false, ending = false;
    bool liveOnly = false, probingCache = false;
    QString diagnostic;
    int generation = 0;
    Json auth(Json request) {
        require(provider.write(json(request) + '\n') > 0, "认证程序不可用");
        auto result = QJsonDocument::fromJson(line(provider, QDeadlineTimer(40000))).object();
        require(!result.isEmpty() && !result.contains("error"), "认证程序未返回有效结果");
        return result;
    }
    /// 等待上一个桥释放通道后才允许再次打开。仅关闭自己的管道，不断开系统蓝牙。
    void closeBridge() {
        if (bridge.state() == QProcess::NotRunning) return;
        bridge.closeWriteChannel();
        if (!bridge.waitForFinished(2000)) {
            bridge.kill();
            bridge.waitForFinished(2000);
        }
    }
    void open(bool refresh) {
        closeBridge();
        link.reset();
        ending = ready = probingCache = false;
        diagnostic.clear();
        if (bridge.isOpen()) {
            bridge.readAllStandardError();
            bridge.readAllStandardOutput();
        }
        liveOnly = refresh;
        QStringList args;
        if (liveOnly) args << "--live";
        args << target;
        // 首次配对最长 60 秒，两轮 SDP 各 14 秒，打开 RFCOMM 最长 12 秒。
        timeout.start(110000);
        bridge.start(executable, args);
    }
    void fail(QString reason, bool transient = false, bool refresh = false) {
        if (ending) return;
        ending = true;
        ready = false;
        timeout.stop();
        if (link) link->disconnect(this);
        if (bridge.state() == QProcess::Running) bridge.closeWriteChannel();
        // 旧记录可能指向失效的通道。只刷新同一地址一次，不消耗断线重连次数。
        if (!liveOnly && (probingCache || refresh)) {
            publish({{"event", "bluetooth_stage"}, {"stage", "refresh"}});
            QTimer::singleShot(0, this, [this] { open(true); });
            return;
        }
        if (!transient || generation == 2) {
            publish({{"event", "error"}, {"type", "IAP2Error"}, {"detail", reason}});
            QCoreApplication::exit(1);
            return;
        }
        int delay = generation++ ? 5 : 2;
        publish({{"event", "reconnecting"}, {"generation", generation}, {"delay", delay},
                 {"needs_confirmation", submitted}, {"type", "IAP2Error"}, {"detail", reason}});
        QTimer::singleShot(delay * 1000, this, [this] { open(true); });
    }
    /// 仅转发蓝牙桥约定的诊断字段，忽略可能包含设备地址的系统日志。
    void diagnostics() {
        static const QRegularExpression error(
            "^EW_(?:(?:BASEBAND|SDP)_ERROR status=0x[0-9a-f]{8}|"
            "OPEN_ERROR channel=[0-9]{1,2} status=0x[0-9a-f]{8} record=(?:live|cache) cause=(?:busy|permission|timeout|other)|"
            "(?:WINDOWS|LINUX)_(?:RFCOMM|SDP|CACHE)_ERROR status=[0-9]{1,5})$");
        bridge.setReadChannel(QProcess::StandardError);
        while (!ending && bridge.canReadLine()) {
            auto event = bridge.readLine().trimmed();
            if (event == "EW_PHASE baseband" || event == "EW_PHASE discovery" || event == "EW_PHASE system" ||
                event == "EW_PHASE cache" || event == "EW_PHASE open")
                publish({{"event", "bluetooth_stage"}, {"stage", QString::fromLatin1(event.mid(9))}});
            else if (!link && (event == "EW_OPEN_READY" || event == "EW_OPEN_READY cache" || event == "EW_OPEN_READY system")) {
                probingCache = event != "EW_OPEN_READY";
                startLink();
            } else if (error.match(QString::fromLatin1(event)).hasMatch()) diagnostic = QString::fromLatin1(event);
        }
        bridge.setReadChannel(QProcess::StandardOutput);
    }
    void bridgeFinished(int code, QProcess::ExitStatus status) {
        if (ending) return;
        diagnostics();
        if (ending) return;
        if (link) return fail("RFCOMM 已断开", true);
        if (!diagnostic.isEmpty()) {
            auto cause = Rfcomm::failure(diagnostic);
            return fail(diagnostic, cause.transient, cause.refresh);
        }
        if (status == QProcess::NormalExit) {
            switch (code) {
            case 2: return fail("Selected device is not paired");
            case 3: return fail("Bluetooth service discovery failed");
            case 4: return fail("RFCOMM open failed");
            case 6: return fail("iAP2 service unavailable");
            case 8: return fail("Bluetooth target unavailable");
            }
        }
        fail("蓝牙桥在 RFCOMM 打开前退出");
    }
    void consume() {
        if (link && !ending) link->feed(bridge.readAllStandardOutput());
    }
    void startLink() {
        timeout.stop();
        publish({{"event", "rfcomm_connected"}});
        link = std::make_unique<Iap2::Link>(local, certificate, [this](const Bytes &digest) -> Bytes {
            if (provider.program().isEmpty()) return identity.sign(digest);
            try {
                auto response = auth({{"op", "sign"}, {"challenge", QString::fromLatin1(digest.toBase64())}});
                return Bytes::fromBase64(response["signature"].toString().toLatin1(), Bytes::AbortOnBase64DecodingErrors);
            } catch (const QString &) { return {}; }
        }, intermediate);
        connect(link.get(), &Iap2::Link::write, this, [this](Bytes b) { bridge.write(b); });
        connect(link.get(), &Iap2::Link::protocolEvent, this, publish);
        connect(link.get(), &Iap2::Link::detected, this, [this] { probingCache = false; });
        connect(link.get(), &Iap2::Link::failed, this, [this](QString reason, bool transient) { fail(reason, transient); });
        connect(link.get(), &Iap2::Link::status, this, [this](QString, bool ok) {
            if (!ready && ok && generation)
                publish({{"event", "reconnected"}, {"needs_confirmation", submitted}});
            ready = ok;
        });
        link->start();
        consume();
    }
  public:
    ~Worker() override {
        bridge.disconnect(this);
        closeBridge();
        if (provider.state() != QProcess::NotRunning) {
            provider.closeWriteChannel();
            if (!provider.waitForFinished(1500)) provider.kill();
        }
    }
    void load(bool verify, QString external = {}) {
        if (!external.isEmpty() && !verify) {
            require(QFileInfo(external).isAbsolute(), "认证程序须使用绝对路径");
            provider.start(external, QStringList{});
            require(provider.waitForStarted(), "无法启动认证程序");
            auto response = auth({{"op", "certificate"}});
            auto decode = [&](QString name) {
                return Bytes::fromBase64(response[name].toString().toLatin1(), Bytes::AbortOnBase64DecodingErrors);
            };
            if (response["type"] == "baa") {
                intermediate = decode("intermediate");
                require(!intermediate.isEmpty(), "缺少 BAA 中间证书");
            } else require(response["type"] == "mfi", "无法识别配件认证类型");
            certificate = decode("certificate");
            require(!certificate.isEmpty() && certificate.size() + intermediate.size() <= 65516, "配件证书长度无效");
            return;
        }
        auto base = QCoreApplication::applicationDirPath() + "/backend/asset/mfi/";
#ifdef EVERYWHERE_MFI_DIR
        if (!QFile::exists(base + "certificate.p7b")) base = QString::fromUtf8(EVERYWHERE_MFI_DIR) + "/";
#endif
        auto path = base + "identity.pk8";
        if (!verify) {
            if (!QFile::exists(path)) path = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                                           + "/Everywhere/MFi/identity.pk8";
            path = qEnvironmentVariable("EVERYWHERE_MFI_KEY", path);
        }
        certificate = readFile(base + "certificate.p7b");
        require(identity.load(certificate, readFile(path)), "配件身份不匹配");
    }
    void run(QString device, QString helperPath) {
        target = device;
        executable = helperPath;
        local = Iap2::localAddress(QString::fromLatin1(tool(executable, {"--controller"}).trimmed()));
        require(!local.isEmpty() && !Iap2::localAddress(device).isEmpty(), "Expected a six-byte Bluetooth address");
        timeout.setSingleShot(true);
        connect(&timeout, &QTimer::timeout, this, [this] { fail("RFCOMM 连接超时", true); });
        connect(&bridge, &QProcess::readyReadStandardOutput, this, &Worker::consume);
        connect(&bridge, &QProcess::readyReadStandardError, this, &Worker::diagnostics);
        connect(&bridge, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) fail("无法启动蓝牙桥");
        });
        connect(&bridge, &QProcess::finished, this, &Worker::bridgeFinished);
        input([this](Json r) {
            if (!ready || ending || generation != r["generation"].toInt(-1)) return;
            try {
                double radius = r["jitter_radius"].toDouble(2);
                require(radius >= 0 && radius <= 20015114, "抖动半径无效");
                auto p = point(r["latitude"], r["longitude"]);
                if (!link->submit({p, r["jitter"].toBool(), radius})) {
                    if (!ending) fail("配件未接受选点，请重新连接");
                    return;
                }
                submitted = true;
                publish({{"event", "target_updated"}});
            } catch (const QString &error) { fail(error); }
        }, [this] {
            ending = true;
            link.reset();
            closeBridge();
            publish({{"event", "finished"}});
            QCoreApplication::quit();
        });
        open(false);
    }
};
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    auto args = app.arguments();
    auto option = [&](QString name, QString fallback = {}) {
        int i = args.indexOf(name);
        return i < 0 ? fallback : args.value(i + 1);
    };
    try {
        Worker worker;
        if (args.contains("--self-test") || args.contains("--help")) return 0;
        bool verify = args.contains("--verify-bundle");
        worker.load(verify, option("--auth-helper", qEnvironmentVariable("EVERYWHERE_AUTH_PROVIDER")));
        if (verify) return 0;
        require(args.value(1) == "connect", "需要 connect 子命令");
        worker.run(option("--device"), option("--bluetooth-helper", helper("rfcomm")));
        return app.exec();
    } catch (const QString &error) {
        publish({{"event", "error"}, {"detail", error}});
        return 1;
    }
}
