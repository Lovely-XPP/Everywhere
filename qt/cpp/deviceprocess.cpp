#include "desktop.h"

DeviceProcess::DeviceProcess(QString service) : service(std::move(service)) {
    if (this->service.isEmpty()) {
#ifdef EVERYWHERE_SERVICE
        this->service = QString::fromUtf8(EVERYWHERE_SERVICE);
#else
        this->service = QCoreApplication::applicationDirPath() + "/EverywhereService";
#ifdef Q_OS_WIN
        this->service += ".exe";
#endif
#endif
    }
    connect(&process, &QProcess::readyReadStandardOutput, this, &DeviceProcess::read);
    connect(&process, &QProcess::finished, this, [this] {
        read();
        lost();
    });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            lost();
        }
    });
    process.setStandardErrorFile(QProcess::nullDevice());
}
DeviceProcess::~DeviceProcess() {
    process.disconnect(this);
    process.closeWriteChannel();
    if (running() && !process.waitForFinished(2000)) {
        process.kill();
    }
}
void DeviceProcess::call(QJsonObject request, Reply reply) {
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request["id"] = id;
    pending.insert(id, std::move(reply));
    if (request.value("mode") == "software" &&
        (request.value("op") == "apply" || request.value("op") == "clear")) {
        mutations.insert(id, request.value("device").toString());
    }
    if (!running()) {
        if (!interrupted.isEmpty()) {
            request["interrupted"] = QJsonArray::fromStringList(interrupted.values());
        }
        process.start(service, QStringList{});
        // FailedToStart 可能在 start 返回前同步触发并交付全部失败回执。
        if (!pending.contains(id)) return;
    }
    if (process.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n') < 0) {
        lost();
    }
}
void DeviceProcess::read() {
    while (process.canReadLine()) {
        auto event = QJsonDocument::fromJson(process.readLine()).object();
        mutations.remove(event.value("id").toString());
        if (event.contains("state")) {
            state = event["state"].toObject();
            interrupted.clear();
            for (auto device : state.value("interrupted").toArray()) {
                interrupted.insert(device.toString());
            }
            emit changed();
        }
        if (event.contains("notice")) {
            emit notice(event["notice"].toString());
        }
        if (auto callback = pending.take(event["id"].toString())) {
            callback(event["result"], event["error"].toString());
        }
    }
}
void DeviceProcess::lost() {
    // 进程退出时只传递待恢复设备的标识，永不传递或重放旧坐标。
    for (auto row : state.value("sessions").toObject()) {
        if (row.toObject().value("active").toBool()) {
            interrupted.insert(row.toObject().value("device").toString());
        }
    }
    for (const auto &device : std::as_const(mutations)) {
        interrupted.insert(device);
    }
    mutations.clear();
    state = {};
    emit changed();
    QString message = "设备辅助进程已退出，设备状态未知，请检查设备服务并重新连接后恢复定位。";
    auto callbacks = std::exchange(pending, {});
    if (callbacks.isEmpty()) {
        emit notice(message);
    }
    for (const auto &callback : std::as_const(callbacks)) {
        callback({}, message);
    }
}
