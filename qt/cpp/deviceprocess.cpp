#include "desktop.h"

DeviceProcess::DeviceProcess(QString service) : service(std::move(service)) {
#ifndef EVERYWHERE_PACKAGE
    if (this->service.isEmpty()) {
        this->service = QString::fromUtf8(EVERYWHERE_SERVICE);
    }
#endif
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
    if (!running()) {
        if (!interrupted.isEmpty()) {
            request["interrupted"] = QJsonArray::fromStringList(interrupted.values());
        }
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("PYTHONDONTWRITEBYTECODE", "1");
        env.insert("PYTHONIOENCODING", "utf-8");
        QString program;
        QStringList args;
#ifdef EVERYWHERE_PACKAGE
        // 发布包可随目录移动。只有离屏测试会显式传入模拟服务脚本。
        if (service.isEmpty()) {
            program = QCoreApplication::applicationDirPath() + "/backend/EverywhereService";
#ifdef Q_OS_WIN
            program += ".exe";
#endif
        } else {
            program = qEnvironmentVariable("EVERYWHERE_QT_PYTHON");
            args = {"-u", service};
        }
#else
        auto interpreter = qEnvironmentVariable("EVERYWHERE_QT_PYTHON", QString::fromUtf8(EVERYWHERE_PYTHON));
        env.insert("EVERYWHERE_QT_PYTHON", interpreter);
        auto helpers = QString::fromUtf8(EVERYWHERE_HELPERS);
        if (!env.contains("EVERYWHERE_HELPERS") && QDir(helpers).exists()) {
            env.insert("EVERYWHERE_HELPERS", helpers);
        }
        program = interpreter;
        args = {"-u", service};
#endif
        process.setProcessEnvironment(env);
        process.start(program, args);
    }
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request["id"] = id;
    pending.insert(id, std::move(reply));
    if (request.value("mode") == "software" &&
        (request.value("op") == "apply" || request.value("op") == "clear")) {
        mutations.insert(id, request.value("device").toString());
    }
    if (process.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n') < 0) {
        pending.take(id)({}, "无法发送设备请求");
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
    QString message = "设备辅助进程已退出，设备状态未知，请检查 Python 环境并重新连接后恢复定位。";
    auto callbacks = std::exchange(pending, {});
    if (callbacks.isEmpty()) {
        emit notice(message);
    }
    for (const auto &callback : std::as_const(callbacks)) {
        callback({}, message);
    }
}
