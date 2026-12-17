#include "backend/service.h"
using namespace Backend;

/// 只替换设备枚举和实际输出，使用与发布版相同的会话、校验和管道。
struct Fake : Location {
    bool connected() override { return true; }
    void send(std::optional<Point> value, qint64) override {
        publish({{"notice", value ? QString("set %1 %2").arg(value->lat).arg(value->lon) : QString("clear")}});
    }
};
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    Driver driver;
    int scans = 0;
    driver.scan = [&scans](QString, QString) {
        if (qEnvironmentVariableIsSet("EVERYWHERE_TEST_DISAPPEAR") && ++scans >= 2 && scans <= 3)
            return QJsonArray{Json{{"id", "TEST-A"}, {"name", "Phone"}, {"usb", true}, {"wifi", true}}};
        return QJsonArray{Json{{"id", "TEST-A"}, {"name", "Phone"}, {"usb", true}, {"wifi", true}},
                          Json{{"id", "TEST-B"}, {"name", "Phone"}, {"usb", true}, {"wifi", true}}};
    };
    driver.open = [](QString id, QString, QString) {
        require(id == "TEST-B", "目标错误");
        return std::make_unique<Fake>();
    };
    driver.classicScan = [] {
        return QJsonArray{Json{{"id", "AA:01"}, {"name", "Phone"}}, Json{{"id", "AA:02"}, {"name", "Phone"}}};
    };
    Service service(driver);
    service.serve();
    return app.exec();
}
