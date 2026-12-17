#include "service.h"
#include "bluetooth.h"
#include "remote.h"
namespace Backend {
Service::Service(Driver driver)
    : classicScan(driver.classicScan), software(std::move(driver)), bluetooth(std::make_unique<Bluetooth>()),
      remote(std::make_unique<Remote>(software)) {}
Service::~Service() = default;
Json Service::state() const {
    auto result = software.state();
    for (auto part : {bluetooth->state(), remote->state()}) {
        for (auto it = part.begin(); it != part.end(); ++it) result.insert(it.key(), it.value());
    }
    return result;
}
void Service::changed() {
    auto current = state();
    if (current != previous) {
        previous = current;
        publish({{"state", current}});
    }
}
QJsonValue Service::run(const Json &r) {
    auto op = r["op"].toString(), mode = r["mode"].toString();
    if (op == "disconnect" || op == "leave") {
        bluetooth->stop();
        if (op == "leave") {
            remote->run({{"op", "stop"}});
            software.shutdown();
        }
        return {};
    }
    if (op == "usb" || op == "network" || op == "stop" || op == "reveal" || op == "revoke")
        return remote->run(r);
    if (op == "scan" && mode == "classic" && classicScan) return Json{{"rows", classicScan()}};
    std::optional<Point> value;
    auto expires = r["expires"].toInteger();
    if (op == "apply" || op == "clear") {
        auto timestamp = now();
        require(expires >= timestamp && expires <= timestamp + 180000, "请求已过期，请重新确认");
        if (op == "apply") {
            auto coords = r["coords"].toArray();
            require(coords.size() == 2, "请输入经纬度");
            value = point(coords.at(0), coords.at(1));
        }
    }
    if (mode == "software" || op == "address" || op == "prepare") return software.run(r, value, expires);
    return bluetooth->run(r, value);
}
Json Service::dispatch(const Json &r) {
    for (auto id : r["interrupted"].toArray()) software.restore(id.toString());
    auto action = [&]() -> Json {
        try { return {{"result", run(r)}}; }
        catch (const QString &error) { return {{"error", error}}; }
    };
    if (r["op"] != "apply" && r["op"] != "clear") return action();
    try {
        auto id = r["id"].toString();
        require(!id.isEmpty(), "缺少请求 ID");
        return receipts.once(id, r, action);
    } catch (const QString &error) { return {{"error", error}}; }
}
void Service::submit(Json request) {
    if (!request.isEmpty()) requests.enqueue(request);
    if (busy) return;
    busy = true;
    while (!requests.isEmpty() && !closing) {
        auto r = requests.dequeue();
        auto reply = dispatch(r);
        reply["id"] = r["id"];
        previous = state();
        reply["state"] = previous;
        publish(reply);
    }
    busy = false;
    if (closing) {
        dispatch({{"op", "leave"}});
        QCoreApplication::quit();
    }
}
void Service::serve() {
    connect(&observer, &QTimer::timeout, this, [this] {
        if (!busy) { software.poll(); changed(); }
    });
    observer.start(400);
    input([this](Json r) { submit(r); }, [this] { closing = true; submit({}); });
}
} // namespace Backend
