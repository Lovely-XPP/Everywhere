#include "service.h"
using namespace Backend;

/// Swift MacHost 的 JSONL 入口。每个进程绑定一个 UDID，关闭输入时尽力恢复。
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // Swift 从嵌套的 .app 直接启动命令行程序。只加载随此程序一起签名的 Qt 插件。
    const auto bin = QCoreApplication::applicationDirPath();
    if (bin.endsWith(".app/Contents/MacOS")) {
        QCoreApplication::setLibraryPaths({QDir::cleanPath(bin + "/../PlugIns")});
    }
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOptions({{"check-runtime", "检查原生程序"}, {"nearby", "查询已配对设备"},
                       {"prepare-wifi", "准备无线连接"}, {"udid", "目标设备标识", "id"},
                       {"transport", "USB、Network 或 auto", "transport", "auto"}});
    parser.process(app);
    auto id = parser.value("udid");
    try {
        if (parser.isSet("check-runtime")) {
            require(QSslSocket::supportsSsl(), "无法加载开发镜像下载所需的 TLS 插件");
            return 0;
        }
        if (parser.isSet("nearby")) {
            QJsonArray peers;
            for (QJsonValue row : discover()) {
                if (!row["paired"].toBool()) continue;
                peers.append(Json{{"id", row["id"]}, {"name", row["name"]}, {"network", row["network"]}});
            }
            publish({{"devices", peers}});
            return 0;
        }
        require(!id.isEmpty(), "未指定目标设备");
        if (parser.isSet("prepare-wifi")) { prepare(id); return 0; }
        auto client = location(id, parser.value("transport"));
        publish({{"event", "ready"}, {"deviceID", id}, {"productVersion", client->version}});
        Receipts cache;
        bool active = false, unknown = false;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, [&] {
            if (!client->connected()) {
                publish({{"event", "error"}, {"deviceID", id}, {"message", "设备连接已中断，定位结果未知"}});
                app.exit(1);
            }
        });
        timer.start(1000);
        input([&](Json r) {
            auto rid = r["requestID"].toString(), command = r["command"].toString();
            Json reply{{"event", "receipt"}, {"deviceID", id}, {"requestID", rid}, {"command", command}};
            try {
                require(!QUuid(rid).isNull(), "请求 ID 无效");
                publish(cache.once(rid, r, [&] {
                    try {
                        require(command == "clear" || (command == "set" && !unknown), "请先清除未知会话");
                        std::optional<Point> value;
                        if (command == "set") value = point(r["latitude"], r["longitude"]);
                        auto deadline = r["expires"].toInteger();
                        require(deadline >= now() && deadline <= now() + 20000, "请求已过期");
                        active = unknown = true;
                        client->send(value, deadline);
                        active = value.has_value();
                        unknown = false;
                        reply["status"] = "sent";
                    } catch (const QString &error) {
                        reply["status"] = unknown ? "unknown" : "rejected";
                        reply["message"] = error;
                    }
                    return reply;
                }));
            } catch (const QString &error) {
                reply["status"] = "rejected";
                reply["message"] = error;
                publish(reply);
            }
        }, [&] {
            if (active) {
                try { client->send({}, now() + 15000); } catch (const QString &) { app.exit(1); return; }
            }
            app.quit();
        });
        return app.exec();
    } catch (const QString &error) {
        publish({{"event", "error"}, {"deviceID", id}, {"status", "rejected"}, {"message", error}});
        fprintf(stderr, "%s\n", qPrintable(error));
        return 1;
    }
}
