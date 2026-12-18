#include "backend/service.h"
#include "backend/bluetooth.h"
#include <QtTest>
#include <cstdio>
using namespace Backend;

class ServiceTest final : public QObject {
    Q_OBJECT
  private slots:
    // 与实际辅助进程一样保持写端打开。读线程等待下一条命令时，子进程也必须能主动退出。
    void inputPipe() {
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(), {"--input-test"});
        QVERIFY(child.waitForStarted());
        child.write("{\"id\":1}\n{\"id\":");
        QVERIFY(child.waitForReadyRead(3000));
        QCOMPARE(child.readLine(), "{\"id\":1}\n");
        const auto limit = Bytes("{\"id\":3}").leftJustified(65536, ' ');
        child.write("2}\n" + limit + "\n{\"stop\":true}\n");
        QVERIFY(child.waitForFinished(3000));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), 0);
        QCOMPARE(child.readAllStandardOutput(), "{\"id\":2}\n{\"id\":3}\n{\"stop\":true}\n");
    }
    void inputLimit() {
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(), {"--input-test"});
        QVERIFY(child.waitForStarted());
        child.write(Bytes("{\"id\":1}").leftJustified(65537, ' ') + "\n{\"stop\":true}\n");
        QVERIFY(child.waitForFinished(3000));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), 1);
        QVERIFY(child.readAllStandardOutput().isEmpty());
    }
    void accessoryReceipt() {
        QTemporaryDir helpers;
        QVERIFY(helpers.isValid());
        const auto original = qgetenv("EVERYWHERE_HELPERS");
        auto reset = qScopeGuard([&] {
            if (original.isNull()) qunsetenv("EVERYWHERE_HELPERS");
            else qputenv("EVERYWHERE_HELPERS", original);
        });
        qputenv("EVERYWHERE_HELPERS", helpers.path().toUtf8());
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), helper("EverywhereWorker")));
        for (auto id : {"accepted", "interrupted"}) {
            Service service(Driver{});
            Json request{{"mode", "classic"}, {"device", id}, {"op", "connect"}};
            QVERIFY(!service.dispatch(request).contains("error"));
            QTRY_VERIFY(service.state()["ready"].toBool());
            QVERIFY(!service.state()["hasTarget"].toBool());
            request["op"] = "apply";
            request["id"] = uuid();
            request["revision"] = service.state()["link"];
            request["coords"] = QJsonArray{31, 121};
            request["expires"] = now() + 10000;
            auto reply = service.dispatch(request);
            bool accepted = request["device"] == "accepted";
            QCOMPARE(!reply.contains("error"), accepted);
            QCOMPARE(service.state()["hasTarget"].toBool(), accepted);
        }
    }
    void lifecycle() {
        int writes = 0;
        bool connected = true;
        struct Fake : Location {
            int &writes;
            bool &live;
            Fake(int &count, bool &connection) : writes(count), live(connection) {}
            bool connected() override { return live; }
            void send(std::optional<Point>, qint64) override { ++writes; }
        };
        Driver driver;
        driver.scan = [&](QString, QString) { return QJsonArray{Json{{"id", "TEST-B"}, {"usb", connected}}}; };
        driver.open = [&](QString, QString, QString) { return std::make_unique<Fake>(writes, connected); };
        Service host(driver);
        auto scan = [&] { host.dispatch({{"op", "scan"}, {"mode", "software"}}); };
        auto session = [&] { return host.state().value("sessions")["testb"].toObject(); };
        scan();
        Json r{{"id", uuid()}, {"op", "apply"}, {"mode", "software"}, {"device", "TEST-B"},
               {"coords", QJsonArray{90, -180}}, {"revision", session()["revision"]}, {"expires", now() + 10000}};
        QVERIFY(!host.dispatch(r).contains("error"));
        QVERIFY(!host.dispatch(r).contains("error"));
        QCOMPARE(writes, 1);
        QCOMPARE(session()["transport"].toString(), "USB");
        r["coords"] = QJsonArray{0, 0};
        QVERIFY(host.dispatch(r).contains("error"));
        r["id"] = uuid();
        QVERIFY(host.dispatch(r).contains("error"));
        connected = false;
        scan();
        QVERIFY(session()["unknown"].toBool());
        QVERIFY(session()["transport"].toString().isEmpty());
        connected = true;
        scan();
        r["id"] = uuid();
        r["revision"] = session()["revision"];
        QVERIFY(host.dispatch(r).contains("error"));
        r["id"] = uuid();
        r["op"] = "clear";
        QVERIFY(!host.dispatch(r).contains("error"));
        QVERIFY(!session()["active"].toBool());
        r["revision"] = session()["revision"];
        r["id"] = uuid();
        r["expires"] = now() - 1;
        QVERIFY(host.dispatch(r).contains("error"));
        QCOMPARE(writes, 2);
    }
    void failedWriteRequiresClear() {
        struct Uncertain final : Location {
            QStringList &operations;
            explicit Uncertain(QStringList &log) : operations(log) {}
            bool connected() override { return true; }
            void send(std::optional<Point> point, qint64) override {
                operations << (point ? "apply" : "clear");
                if (point) throw QString("发送后断开");
            }
        };
        QStringList log;
        Driver driver;
        driver.scan = [](QString, QString) { return QJsonArray{Json{{"id", "A"}, {"usb", true}}}; };
        driver.open = [&](QString, QString, QString) { return std::make_unique<Uncertain>(log); };
        Service host(driver);
        host.dispatch({{"op", "scan"}, {"mode", "software"}});
        auto session = [&] { return host.state().value("sessions")["a"].toObject(); };
        Json r{{"id", uuid()}, {"op", "apply"}, {"mode", "software"}, {"device", "A"},
               {"coords", QJsonArray{1, 2}}, {"revision", session()["revision"]}, {"expires", now() + 10000}};
        auto response = host.dispatch(r);
        QVERIFY(response["error"].toString().contains("结果未知"));
        QCOMPARE(host.dispatch(r), response);
        QVERIFY(session()["unknown"].toBool());
        r["id"] = uuid();
        r["revision"] = session()["revision"];
        QVERIFY(host.dispatch(r).contains("error"));
        QVERIFY(!host.dispatch({{"op", "leave"}}).contains("error"));
        QCOMPARE(log, QStringList({"apply", "clear"}));
        QVERIFY(!session()["active"].toBool());
        QVERIFY(!session()["unknown"].toBool());
    }
    void encoding() {
        Map values{{"name", "设备 & <>"}, {"pair", Bytes("x\0y", 3)}, {"wifi", true}};
        QCOMPARE(dictionary(plist(values)), values);
        QCOMPARE(marker("123456", {}, 20, false), Bytes("\0" "123456", 7));
        QCOMPARE(marker("123456", Point{1, -1}, 20, true), Bytes::fromHex("01313233343536000f4240fff0bdc0"));
        QVERIFY(marker("123456", Point{0, 0}, 160, true).contains("$GPRMC,"));
        QVERIFY_EXCEPTION_THROWN(point(true, 0), QString);
        QVERIFY_EXCEPTION_THROWN(point(-91, 0), QString);
        QVERIFY_EXCEPTION_THROWN(point(0, 181), QString);
    }
};
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().value(1) == "--input-test") {
        input([](Json request) {
            publish(request);
            if (request["stop"].toBool()) QCoreApplication::quit();
        }, [] { QCoreApplication::exit(1); });
        return app.exec();
    }
    // 测试进程充当配件客户端。先返回旧包的链路回执，再接受当前命令或中途断线。
    if (app.arguments().value(1) == "connect") {
        publish({{"event", "identification_accepted"}});
        publish({{"event", "authentication_succeeded"}});
        char command[512];
        if (!std::fgets(command, sizeof(command), stdin)) return 1;
        publish({{"event", "location_link_acknowledged"}, {"count", 1}});
        if (app.arguments().contains("interrupted"))
            publish({{"event", "reconnecting"}, {"generation", 1}});
        else publish({{"event", "target_updated"}});
        while (std::getchar() != EOF) {}
        return 0;
    }
    ServiceTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "service_test.moc"
