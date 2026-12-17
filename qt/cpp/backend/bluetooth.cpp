#include "bluetooth.h"
#include "rfcomm.h"

namespace Backend {
static void notice(QString text) { publish({{"notice", text}}); }
Bytes marker(QString code, std::optional<Point> value, int capacity, bool rmc) {
    static const QRegularExpression valid("^[0-9]{6}$");
    require(valid.match(code).hasMatch(), "请输入手机显示的六位接收码");
    auto prefix = code.toLatin1();
    if (!value) return char(0) + prefix;
    auto lat = value->lat, lon = value->lon;
    require(value->valid() && capacity >= 15, "坐标或蓝牙载荷长度无效");
    if (rmc) {
        auto dm = [](double v, int digits) {
            auto m = qRound64(std::abs(v) * 6000000);
            return Bytes::number(m / 6000000).rightJustified(digits, '0') +
                   Bytes::number((m / 100000) % 60).rightJustified(2, '0') + '.' +
                   Bytes::number(m % 100000).rightJustified(5, '0');
        };
        auto utc = QDateTime::currentDateTimeUtc();
        auto body = "GPRMC," + utc.toString("HHmmss").toLatin1() + ",A," + dm(lat, 2) +
                    (lat < 0 ? ",S," : ",N,") + dm(lon, 3) + (lon < 0 ? ",W,,," : ",E,,,") +
                    utc.toString("ddMMyy").toLatin1() + ",,,S";
        quint8 sum = 0;
        for (char c : std::as_const(body)) sum ^= quint8(c);
        auto packet = char(2) + prefix + '$' + body + '*' + Bytes::number(sum, 16).rightJustified(2, '0').toUpper() + "\r\n";
        if (packet.size() <= capacity) return packet;
    }
    return char(1) + prefix + be32(qRound(lat * 1e6)) + be32(qRound(lon * 1e6));
}
Bluetooth::Bluetooth() {
    connect(&worker, &QProcess::readyReadStandardOutput, this, &Bluetooth::events);
    connect(&worker, &QProcess::finished, this, [this] {
        events();
        classic.clear();
        token = uuid();
        hasTarget = ready = updating = authenticated = identified = false;
        if (!reverse && finalReport && gatt.state() == QProcess::Running) {
            // 状态订阅者收到通知后还要读取一次最终报告。手动停止仍由 stop() 立即关闭。
            QTimer::singleShot(3000, this, [this, ended = token] {
                if (token == ended && !reverse && classic.isEmpty()) close(gatt);
            });
        } else if (!reverse) close(gatt);
    });
    connect(&gatt, &QProcess::finished, this, [this] {
        if (reverse) { reverse = false; token = uuid(); }
    });
    connect(&mac, &QProcess::finished, this, [this] { central.clear(); token = uuid(); });
}
void Bluetooth::close(QProcess &process) {
    if (process.state() != QProcess::NotRunning) {
        process.closeWriteChannel();
        if (!process.waitForFinished(3500)) { process.kill(); process.waitForFinished(2000); }
    }
    if (process.isOpen()) process.readAllStandardOutput();
}
void Bluetooth::stop() {
    close(worker);
    close(gatt);
    close(mac);
#ifndef Q_OS_MACOS
    controller.reset();
#endif
    central.clear();
    classic.clear();
    reverse = ready = updating = hasTarget = false;
    token = uuid();
}
Json Bluetooth::state() const {
    return {{"ready", ready && !updating}, {"classic", classic}, {"central", central},
            {"link", token}, {"reverse", reverse}, {"hasTarget", hasTarget}};
}
void Bluetooth::events() {
    while (worker.canReadLine()) {
        auto row = QJsonDocument::fromJson(worker.readLine()).object();
        auto event = row["event"].toString();
        QString message;
        if (event == "bluetooth_stage") {
            message = Rfcomm::stage(row["stage"].toString());
        } else if (event == "reconnecting") {
            token = uuid();
            generation = row["generation"].toInt();
            ready = updating = authenticated = identified = false;
            message = Rfcomm::failure(row["detail"].toString("蓝牙连接中断")).message +
                      QString(" · %1 秒后重试同一台 iPhone（第 %2/2 次）").arg(row["delay"].toInt()).arg(generation);
        } else if (event == "authentication_succeeded" || event == "identification_accepted") {
            if (event == "authentication_succeeded") authenticated = true;
            else identified = true;
            ready = authenticated && identified;
            message = ready ? "配件已就绪，请确认选点" : "正在完成配件识别和认证";
        } else if (event == "target_updated") {
            if (!updating) continue;
            updating = false;
            hasTarget = true;
            message = "选点已更新";
        } else if (event == "location_link_acknowledged") {
            message = QString("链路回执 %1 · %2, %3").arg(row["count"].toInt())
                .arg(row["latitude"].toDouble(), 0, 'f', 7).arg(row["longitude"].toDouble(), 0, 'f', 7);
        } else if (event == "location_requested") message = "手机已请求位置";
        else if (event == "location_stopped") message = "手机已暂停位置订阅";
        else if (event == "error") {
            finalReport = true;
            ready = updating = authenticated = identified = false;
            message = Rfcomm::failure(row["detail"].toString("iAP2 连接失败")).message;
        } else if (event == "rfcomm_connected") message = "RFCOMM 已连接，正在检测 iAP2";
        else if (event == "link_ready") message = "iAP2 握手完成，等待配件识别和认证";
        if (message.isEmpty()) continue;
        notice(message);
        if (gatt.state() == QProcess::Running && !reverse) {
            auto summary = event == "location_link_acknowledged"
                ? QString("定位包已获链路确认 · 累计回执 %1").arg(row["count"].toInt()) : message;
            Json report{{"target", target.left(24)}, {"message", summary.left(80)}, {"authenticated", authenticated && identified}};
#ifdef Q_OS_MACOS
            report["op"] = "status";
            gatt.write(json(report) + '\n');
            gatt.readAllStandardOutput();
#else
            gatt.write("STATUS " + json(report).toHex() + '\n');
#endif
        }
    }
}
#ifdef Q_OS_MACOS
static Json response(QProcess &p) {
    auto result = QJsonDocument::fromJson(line(p, QDeadlineTimer(40000))).object();
    require(!result.isEmpty() && !result.contains("error"), result["error"].toString("蓝牙服务已关闭"));
    return result;
}
#else
static const QBluetoothUuid serviceId(QUuid("b26ff64e-e453-4987-9102-a99ab34b6db8"));
static const QBluetoothUuid fieldId(QUuid("971735a6-f422-4bb2-a924-47fb7a5385c3"));
static const QBluetoothUuid rmcId(QUuid("221c5cf2-5e82-4bb1-ab2d-48a729b9071f"));
/// Qt 蓝牙信号由设备服务的事件循环驱动。超时不会被后续写入当作成功回执。
static void waitFor(std::function<bool()> done, int timeout) {
    QDeadlineTimer deadline(timeout);
    while (!done() && !deadline.hasExpired()) {
        QEventLoop loop;
        QTimer::singleShot(25, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(done(), "蓝牙操作超时");
}
#endif
QJsonArray Bluetooth::scan(QString mode) {
    QJsonArray rows;
    if (mode == "classic" || mode == "nearby") {
        auto output = tool(helper("rfcomm"), {mode == "nearby" ? "--discover" : "--list"}, 45000);
#ifdef Q_OS_MACOS
        for (QJsonValue row : QJsonDocument::fromJson(output).array()) {
            auto id = row["address"].toString().replace('-', ':').toUpper();
            rows.append(Json{{"id", id}, {"name", row["name"].toString(id)}});
        }
#else
        for (auto raw : output.split('\n')) {
            auto row = raw.trimmed().split('\t');
            if (row.size() >= 2) rows.append(Json{{"id", QString::fromUtf8(row[0])}, {"name", QString::fromUtf8(row[1])}});
        }
#endif
    } else if (mode == "reverse") {
#ifdef Q_OS_MACOS
        gatt.write(json({{"op", "peers"}}) + '\n');
        for (QJsonValue id : response(gatt)["peers"].toArray())
            rows.append(Json{{"id", id}, {"name", "手机 · " + id.toString().right(26)}});
#else
        for (auto id : peers().keys())
            rows.append(Json{{"id", QString::fromLatin1(id)}, {"name", "手机 · " + QString::fromUtf8(Bytes::fromHex(id)).right(26)}});
#endif
    } else {
#ifdef Q_OS_MACOS
        rows = QJsonDocument::fromJson(tool(helper("QtBluetoothBridge"), {"scan"}, 40000)).object()["devices"].toArray();
#else
        phones.clear();
        QBluetoothDeviceDiscoveryAgent agent;
        agent.setLowEnergyDiscoveryTimeout(4500);
        agent.start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
        waitFor([&] { return !agent.isActive(); }, 12000);
        require(agent.error() == QBluetoothDeviceDiscoveryAgent::NoError, agent.errorString());
        for (auto &phone : agent.discoveredDevices()) {
            if (!phone.serviceUuids().contains(serviceId)) continue;
            auto id = phone.address().toString();
            phones.insert(id, phone);
            rows.append(Json{{"id", id}, {"name", phone.name().isEmpty() ? id : phone.name()}});
        }
#endif
    }
    return rows;
}
void Bluetooth::connectPhone(QString id) {
#ifdef Q_OS_MACOS
    mac.start(helper("QtBluetoothBridge"), {"central", id});
    require(mac.waitForStarted(), "无法启动蓝牙桥");
    require(response(mac)["ready"].toBool(), "手机连接失败");
#else
    require(phones.contains(id), "请重新扫描手机");
    controller.reset(QLowEnergyController::createCentral(phones.value(id)));
    connect(controller.get(), &QLowEnergyController::disconnected, this, [this] {
        central.clear();
        token = uuid();
        notice("手机接收服务已断开");
    });
    controller->connectToDevice();
    waitFor([&] { return controller->state() == QLowEnergyController::ConnectedState ||
                         controller->error() != QLowEnergyController::NoError; }, 20000);
    require(controller->state() == QLowEnergyController::ConnectedState, controller->errorString());
    controller->discoverServices();
    waitFor([&] { return controller->state() == QLowEnergyController::DiscoveredState; }, 12000);
    service = controller->createServiceObject(serviceId, controller.get());
    require(!service.isNull(), "未找到手机定位服务");
    service->discoverDetails();
    waitFor([&] { return service && service->state() == QLowEnergyService::RemoteServiceDiscovered; }, 12000);
    auto field = service->characteristic(fieldId);
    require(field.properties().testFlag(QLowEnergyCharacteristic::Write), "手机未提供带回执的定位特征");
    if (field.properties().testFlag(QLowEnergyCharacteristic::Notify))
        service->writeDescriptor(field.clientCharacteristicConfiguration(), QLowEnergyCharacteristic::CCCDEnableNotification);
#endif
    central = id;
}
void Bluetooth::advertise(bool status) {
    close(gatt);
    QStringList args{status ? "status" : "markers"};
#ifdef Q_OS_MACOS
    gatt.start(helper("QtBluetoothBridge"), args);
    require(gatt.waitForStarted(), "无法启动蓝牙桥");
    require(response(gatt)["ready"].toBool(), "无法开启广播");
#else
    gatt.start(helper("EverywhereGatt"), args);
    require(gatt.waitForStarted() && line(gatt) == "READY", "无法开启蓝牙广播");
#endif
    reverse = !status;
}
QMap<Bytes, QMap<Bytes, int>> Bluetooth::peers() {
    require(reverse && gatt.write("PEERS\n") > 0, "请先开启广播");
    QMap<Bytes, QMap<Bytes, int>> result;
    QDeadlineTimer deadline(12000);
    for (;;) {
        auto parts = line(gatt, deadline).split(' ');
        if (parts[0] == "END") return result;
        if (parts[0] == "PEER" && parts.size() == 4) result[parts[1]][parts[2]] = parts[3].toInt();
    }
}
void Bluetooth::writePhone(const Json &r, std::optional<Point> value) {
    QString id = r["device"].toString(), code = r["code"].toString();
    require(r["mode"] == "reverse" ? reverse : (!central.isEmpty() && central == id), "蓝牙连接已变化");
#ifdef Q_OS_MACOS
    auto &proc = reverse ? gatt : mac;
    Json request{{"op", "marker"}, {"id", id}, {"code", code}, {"coords", QJsonValue::Null}};
    if (value) request["coords"] = QJsonArray{value->lat, value->lon};
    proc.write(json(request) + '\n');
    try { require(response(proc)["ok"].toBool(), "未收到手机回执"); }
    catch (...) { close(proc); throw; }
#else
    if (!reverse) {
        require(service && controller, "手机已断开");
        auto packet = marker(code, value, qMax(20, controller->mtu() - 3), service->characteristic(rmcId).isValid());
        bool written = false, failed = false;
        QObject scope;
        connect(service.data(), &QLowEnergyService::characteristicWritten, &scope,
                [&](QLowEnergyCharacteristic c, Bytes data) { written = c.uuid() == fieldId && data == packet; });
        connect(service.data(), &QLowEnergyService::errorOccurred, &scope, [&] { failed = true; });
        service->writeCharacteristic(service->characteristic(fieldId), packet, QLowEnergyService::WriteWithResponse);
        try {
            waitFor([&] { return written || failed || central != id; }, 35000);
            require(written && !failed && central == id, "手机未确认标记，请检查接收码");
        } catch (...) { stop(); throw; }
        return;
    }
    auto caps = peers().value(id.toLatin1());
    int minimum = value ? 19 : 11;
    Bytes kind = caps.value("R") >= minimum ? "R" : "C";
    require(caps.value(kind) >= minimum, "手机未订阅或特征容量不足");
    auto nonce = be32(QRandomGenerator::system()->generate());
    auto packet = nonce + marker(code, value, caps.value(kind) - 4, kind == "R");
    require(now() <= r["expires"].toInteger(), "请求已过期");
    gatt.write("SEND " + id.toLatin1() + ' ' + kind + ' ' + packet.toHex() + '\n');
    QDeadlineTimer deadline(12000);
    for (;;) {
        auto parts = line(gatt, deadline).split(' ');
        require(parts[0] != "ERROR", "手机已断开");
        if (parts.size() != 3 || parts[0] != "ACK" || parts[1] != id.toLatin1()) continue;
        auto ack = Bytes::fromHex(parts[2]);
        if (ack.size() != 5 || !ack.startsWith(nonce)) continue;
        require(ack[4] == 0, "手机拒绝了命令，请检查接收码");
        break;
    }
#endif
}
QJsonValue Bluetooth::run(const Json &r, std::optional<Point> value) {
    auto op = r["op"].toString(), mode = r["mode"].toString(), id = r["device"].toString();
    require(mode == "classic" || mode == "nearby" || mode == "reverse" || mode == "central", "未知蓝牙模式");
    if (op == "scan") return Json{{"rows", scan(mode)}};
    if (op == "connect") {
        require(central.isEmpty() && classic.isEmpty() && !reverse, "请先断开设备");
        token = uuid();
        try {
            if (mode == "reverse") advertise(false);
            else if (mode == "central") connectPhone(id);
            else {
                require(mode == "classic" && !id.isEmpty(), "请选择配件目标");
                auto path = r["provider"].toString();
                QStringList args{"connect", "--device", id};
                if (!path.isEmpty()) args << "--auth-helper" << path;
                classic = id;
                target = r["target"].toString().section(" · ", 0, 0);
                if (target.compare(id, Qt::CaseInsensitive) == 0) target = "所选 iPhone";
                generation = 0;
                identified = authenticated = finalReport = false;
                worker.start(helper("EverywhereWorker"), args);
                require(worker.waitForStarted(), "无法启动配件客户端");
                try { advertise(true); }
                catch (const QString &error) { notice("手机状态广播不可用 · " + error); }
            }
        } catch (...) { stop(); throw; }
        return {};
    }
    require((op == "apply" || op == "clear") && r["revision"] == token, "连接已变化，请重新确认选点");
    if (mode == "classic") {
        require(!classic.isEmpty() && id == classic && (value ? ready && !updating : hasTarget), "配件会话已变化");
        if (!value) { stop(); return {}; }
        auto radius = r["radius"].toDouble(2);
        require(radius >= 0 && radius <= 20015114, "抖动半径无效");
        auto command = json({{"latitude", value->lat}, {"longitude", value->lon}, {"generation", generation},
                             {"jitter", r["jitter"]}, {"jitter_radius", radius}});
        // 写入管道只代表排队。设备服务在独立进程等待当前连接的 target_updated，
        // 不把旧坐标的链路回执或重连后的就绪事件当作本次提交成功。
        require(worker.write(command + '\n') == command.size() + 1, "无法提交选点");
        updating = true;
        QDeadlineTimer deadline(5000);
        while (updating && worker.state() == QProcess::Running && !deadline.hasExpired()) {
            worker.waitForReadyRead(int(deadline.remainingTime()));
        }
        if (updating) {
            stop();
            throw QString("等待配件客户端回执超时，已停止输出，定位结果未知，请在 iPhone 核对");
        }
        require(ready && hasTarget && r["revision"] == token, "配件连接已变化，提交结果未知，请重新确认选点");
    } else {
        require(mode == "central" || mode == "reverse", "未知蓝牙模式");
        writePhone(r, value);
    }
    return {};
}
} // namespace Backend
