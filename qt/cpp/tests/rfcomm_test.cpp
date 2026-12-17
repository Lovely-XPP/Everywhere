// 使用临时桥和认证替身启动实际 C++ 客户端，不访问系统蓝牙或配件密钥。
#include "backend/common.h"
#include "backend/rfcomm.h"
#include <QtTest>
#include <cstdio>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif
using namespace Backend;

// 子进程复用本测试程序，保证 Windows、Linux 和 macOS 使用同一套二进制管道测试。
static int fixture(const QStringList &args, const QString &scenario) {
#ifdef Q_OS_WIN
    _setmode(0, _O_BINARY);
    _setmode(1, _O_BINARY);
#endif
    if (args.isEmpty()) {
        char request[256];
        if (!fgets(request, sizeof(request), stdin)) return 1;
        puts(R"({"type":"mfi","certificate":"AQ=="})");
        fflush(stdout);
        while (getchar() != EOF) {}
        return 0;
    }
    if (args.first() == "--controller") { puts("12:34:56:78:9A:BC"); return 0; }
    QFile calls("calls");
    if (!calls.open(QIODevice::Append)) return 1;
    calls.write(args.join(' ').toLatin1() + '\n');
    calls.close();
    fprintf(stderr, "SYSTEM_ERROR private-log\n");
    if (args.first() == "--live" || scenario == "missing") {
        fprintf(stderr, "EW_PHASE discovery\n");
        return 6;
    }
    static const QMap<QString, Bytes> errors{
        {"permission", "EW_SDP_ERROR status=0xe00002e2"},
        {"timeout", "EW_SDP_ERROR status=0xe00002d6"},
        {"open", "EW_OPEN_ERROR channel=7 status=0xe00002cd record=cache cause=other"},
        {"windows-cache", "EW_WINDOWS_RFCOMM_ERROR status=10051"},
        {"windows-denied", "EW_WINDOWS_RFCOMM_ERROR status=10013"},
        {"linux-cache", "EW_LINUX_CACHE_ERROR status=111"},
        {"linux-denied", "EW_LINUX_SDP_ERROR status=13"},
        {"linux-timeout", "EW_LINUX_SDP_ERROR status=110"}
    };
    if (errors.contains(scenario)) {
        fprintf(stderr, "%s\n", errors.value(scenario).constData());
        return 4;
    }
    const char *origin = scenario == "windows-detect" ? "system" : "cache";
    fprintf(stderr, "EW_PHASE %s\nEW_OPEN_READY %s\n", origin, origin);
    fflush(stderr);
    char packet[6];
    if (fread(packet, 1, 6, stdin) != 6) return 1;
    QFile detect("detect");
    if (!detect.open(QIODevice::WriteOnly)) return 1;
    detect.write(packet, 6);
    detect.close();
    if (scenario == "eof") return 0;
    if (scenario == "detected") {
        fwrite(packet, 1, 6, stdout);
        fputs("badheader", stdout);
    } else fputs("abcdef", stdout);
    fflush(stdout);
    while (getchar() != EOF) {}
    return 0;
}

class RfcommTest final : public QObject {
    Q_OBJECT
  private slots:
    void diagnostics() {
        using Rfcomm::failure;
        for (auto code : {"EW_WINDOWS_SDP_ERROR status=10108", "iAP2 service unavailable"}) {
            auto cause = failure(code);
            QVERIFY(!cause.refresh && !cause.transient);
            QVERIFY(cause.message.contains("未发现 iAP2"));
        }
        for (auto code : {"EW_WINDOWS_SDP_ERROR status=10060", "EW_LINUX_SDP_ERROR status=110"}) {
            auto cause = failure(code);
            QVERIFY(cause.transient && !cause.refresh);
            QVERIFY(cause.message.contains("查询 iAP2 服务超时"));
        }
        QVERIFY(!failure("EW_LINUX_CACHE_ERROR status=13").refresh);
        QVERIFY(failure("EW_WINDOWS_RFCOMM_ERROR status=10013").message.contains("权限"));
        QVERIFY(Rfcomm::stage("discovery").contains("查询"));
        QVERIFY(Rfcomm::stage("system").contains("系统"));
    }
    void discovery_data() {
        QTest::addColumn<QString>("scenario");
        QTest::addColumn<QString>("expected");
        QTest::addColumn<bool>("refresh");
        QTest::addColumn<bool>("retry");
        for (auto id : {"windows-cache", "windows-detect", "linux-cache"})
            QTest::newRow(id) << QString(id) << QString("iAP2 service unavailable") << true << false;
        QTest::newRow("windows-denied") << QString("windows-denied") << QString("EW_WINDOWS_RFCOMM_ERROR status=10013") << false << false;
        QTest::newRow("linux-denied") << QString("linux-denied") << QString("EW_LINUX_SDP_ERROR status=13") << false << false;
        QTest::newRow("linux-timeout") << QString("linux-timeout") << QString("iAP2 service unavailable") << false << true;
        QTest::newRow("missing") << QString("missing") << QString("iAP2 service unavailable") << false << false;
        QTest::newRow("permission") << QString("permission") << QString("EW_SDP_ERROR status=0xe00002e2") << false << false;
        QTest::newRow("timeout") << QString("timeout") << QString("iAP2 service unavailable") << false << true;
        QTest::newRow("cache-open") << QString("open") << QString("iAP2 service unavailable") << true << false;
        QTest::newRow("cache-eof") << QString("eof") << QString("iAP2 service unavailable") << true << false;
        QTest::newRow("cache-invalid") << QString("invalid") << QString("iAP2 service unavailable") << true << false;
        QTest::newRow("after-detection") << QString("detected") << QString("iAP2 数据包头无效") << false << false;
    }
    void discovery() {
        QFETCH(QString, scenario);
        QFETCH(QString, expected);
        QFETCH(bool, refresh);
        QFETCH(bool, retry);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto bridge = QCoreApplication::applicationFilePath();
        QProcess process;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("EVERYWHERE_RFCOMM_TEST", scenario);
        process.setProcessEnvironment(env);
        process.setWorkingDirectory(dir.path());
        const QString address = "22:33:44:55:66:77";
        process.start(WORKER, {"connect", "--device", address, "--bluetooth-helper", bridge,
                               "--auth-helper", bridge});
        QVERIFY(process.waitForFinished(7500));
        QCOMPARE(process.exitStatus(), QProcess::NormalExit);
        QCOMPARE(process.exitCode(), 1);
        auto calls = address + '\n';
        if (refresh || retry) calls += "--live " + address + '\n';
        QCOMPARE(readFile(dir.filePath("calls")), calls.toLatin1());
        if (scenario == "windows-detect" || scenario == "invalid" || scenario == "detected" || scenario == "eof")
            QCOMPARE(readFile(dir.filePath("detect")), Bytes::fromHex("ff550200ee10"));
        else QVERIFY(!QFile::exists(dir.filePath("detect")));
        auto output = process.readAllStandardOutput();
        QVERIFY(!output.contains("private-log"));
        QCOMPARE(output.count("\"stage\":\"refresh\""), int(refresh));
        QCOMPARE(output.count("\"event\":\"reconnecting\""), int(retry));
        if (retry) QVERIFY(output.contains(scenario == "timeout" ? "EW_SDP_ERROR status=0xe00002d6" : "EW_LINUX_SDP_ERROR status=110"));
        auto last = QJsonDocument::fromJson(output.trimmed().split('\n').last()).object();
        QCOMPARE(last["event"].toString(), "error");
        QCOMPARE(last["detail"].toString(), expected);
    }
};
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    auto scenario = qEnvironmentVariable("EVERYWHERE_RFCOMM_TEST");
    if (!scenario.isEmpty()) return fixture(app.arguments().mid(1), scenario);
    RfcommTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "rfcomm_test.moc"
