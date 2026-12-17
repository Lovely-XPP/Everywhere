#include "service.h"
namespace Backend {
Json Receipts::once(const QString &id, const Json &request, std::function<Json()> action) {
    auto hash = QCryptographicHash::hash(json(request), QCryptographicHash::Sha256);
    if (cache.contains(id)) {
        auto old = cache.value(id);
        require(old.hash == hash, "请求 ID 已被使用");
        return old.reply;
    }
    auto result = action();
    cache.insert(id, Record{hash, result});
    order.enqueue(id);
    if (order.size() > 1024) cache.remove(order.dequeue());
    return result;
}
void Software::Session::interrupt() {
    revision = uuid();
    client.reset();
    if (active) unknown = true;
}
void Software::poll() {
    for (auto &[k, s] : sessions) if (s.client && !s.client->connected()) s.interrupt();
}
void Software::restore(QString id) {
    if (!id.isEmpty()) interrupted.insert(key(id), id);
}
Json Software::state() const {
    Json rows;
    for (auto &[k, s] : sessions) {
        rows[k] = Json{{"device", s.id}, {"revision", s.revision}, {"active", s.active}, {"unknown", s.unknown},
                       {"transport", s.client ? s.transport : QString()}};
    }
    return {{"sessions", rows}, {"interrupted", QJsonArray::fromStringList(interrupted.values())}};
}
QJsonArray Software::targets(QString id) const {
    auto it = sessions.find(key(id));
    if (it == sessions.end()) return {};
    auto &s = it->second;
    return {Json{{"id", s.id}, {"available", visible.contains(key(id))}, {"session", s.revision},
                 {"hasActiveLocation", s.active}, {"needsClear", s.unknown}, {"recoveryScope", "device"},
                 {"detail", s.unknown ? "结果未知，请先恢复" : s.active ? "会话已建立" : "等待设点"}}};
}
QJsonValue Software::run(const Json &r, std::optional<Point> value, qint64 expires) {
    auto op = r["op"].toString(), id = r["device"].toString(), k = key(id);
    if (op == "address") {
        auto row = wireless(r["address"].toString().trimmed());
        address = row["address"].toString();
        expected = row["id"].toString();
        return expected;
    }
    if (op == "scan") {
        QString message;
        QJsonArray rows;
        try { rows = driver.scan(address, expected); }
        catch (const QString &error) { message = error; }
        QMap<QString, Json> next;
        for (auto v : rows) {
            auto row = v.toObject();
            auto serial = row["id"].toString(), index = key(serial);
            next.insert(index, row);
            auto &s = sessions[index];
            s.id = serial;
            if (interrupted.remove(index)) {
                s.active = true;
                s.interrupt();
                message = "上次会话结果未知，请先恢复原始定位。";
            }
        }
        for (auto it = visible.begin(); it != visible.end(); ++it) {
            auto &s = sessions.at(it.key());
            auto row = next.value(it.key());
            for (auto field : {"usb", "wifi"}) {
                if (it.value()[field].toBool() && !row[field].toBool()) {
                    s.revision = uuid();
                    if (s.client && ((s.transport == "USB") == (QString(field) == "usb"))) s.interrupt();
                }
            }
        }
        visible = next;
        return Json{{"rows", rows}, {"message", message}};
    }
    require(sessions.count(k), "请先刷新并选择目标设备");
    auto &s = sessions.at(k);
    if (op == "prepare") {
        require(usb(id) && !s.active, "请先恢复定位，再通过 USB 连接所选手机");
        prepare(s.id);
        return {};
    }
    require(op == "apply" || op == "clear", "未知定位操作");
    auto revision = r["revision"].toString();
    require(revision == s.revision, "设备会话已变化，请刷新");
    require(!value || !s.unknown, "上次定位结果未知，请先恢复定位");
    auto link = r["transport"].toString("auto");
    if (s.client && (link == "auto" || !value)) link = s.transport;
    if (link == "auto") link = usb(id) ? "USB" : "Network";
    require(link == "USB" || link == "Network", "未知连接方式");
    require(!s.client || link == s.transport, "请先恢复定位，再切换执行链路");
    auto row = visible.value(k);
    require((!value && s.client) || row[link == "USB" ? "usb" : "wifi"].toBool(), "所选连接不可用");
    require(now() <= expires, "请求已过期");
    if (!s.client) {
        s.transport = link;
        auto client = driver.open(s.id, link, row["address"].toString());
        require(now() <= expires, "请求在准备期间过期");
        s.client = std::move(client);
    }
    s.revision = uuid();
    s.active = s.unknown = true;
    try {
        s.client->send(value, expires);
        require(s.client->connected(), "发送时连接已断开");
    } catch (const QString &error) {
        s.interrupt();
        throw QString("定位结果未知，请重新连接并恢复 · ") + error;
    }
    s.active = value.has_value();
    s.unknown = false;
    if (!s.active) s.client.reset();
    return {};
}
void Software::shutdown() {
    QStringList failures = interrupted.values();
    for (auto &[k, s] : sessions) {
        if (!s.active) continue;
        try {
            run({{"op", "clear"}, {"device", s.id}, {"revision", s.revision}}, {}, now() + 30000);
        } catch (const QString &) { failures.append(s.id); }
    }
    require(failures.isEmpty(), "恢复结果未知，请重连原设备后重试 · " + failures.join(", "));
}
} // namespace Backend
