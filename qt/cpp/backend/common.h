#pragma once
#include <QtCore>
#include <QtNetwork>
#include <memory>

namespace Backend {
using Json = QJsonObject;
using Bytes = QByteArray;
using Map = QVariantMap;
inline QString key(QString id) { return id.remove('-').toCaseFolded(); }
inline QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
inline qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }
inline Bytes json(const Json &j) { return QJsonDocument(j).toJson(QJsonDocument::Compact); }
inline void require(bool ok, const QString &message) { if (!ok) throw message; }
inline Bytes be16(quint16 v) { v = qToBigEndian(v); return Bytes(reinterpret_cast<const char *>(&v), 2); }
inline Bytes be32(quint32 v) { v = qToBigEndian(v); return Bytes(reinterpret_cast<const char *>(&v), 4); }
inline Bytes le32(quint32 v) { v = qToLittleEndian(v); return Bytes(reinterpret_cast<const char *>(&v), 4); }
inline Bytes le64(quint64 v) { return le32(v) + le32(v >> 32); }
inline QString helper(QString name) {
#ifdef Q_OS_WIN
    name += ".exe";
#endif
    return qEnvironmentVariable("EVERYWHERE_HELPERS", QCoreApplication::applicationDirPath()) + "/" + name;
}
inline Bytes readFile(const QString &path) {
    QFile f(path);
    require(f.open(QIODevice::ReadOnly), "无法读取文件 " + path);
    return f.readAll();
}
inline Bytes tool(const QString &file, const QStringList &args, int timeout = 15000) {
    QProcess p;
    p.start(file, args);
    require(p.waitForStarted(), "无法启动 " + file);
    p.closeWriteChannel();
    require(p.waitForFinished(timeout), file + " 超时");
    require(p.exitStatus() == QProcess::NormalExit && !p.exitCode(),
            file + " 执行失败 " + QString::fromUtf8(p.readAllStandardError().left(256)));
    return p.readAllStandardOutput();
}
/// 从子进程读取一条有界回执，分片到达不会延长调用总期限。
inline Bytes line(QProcess &p, QDeadlineTimer deadline = QDeadlineTimer(12000)) {
    while (!p.canReadLine()) {
        if (deadline.hasExpired()) throw QString("辅助程序响应超时");
        require(p.bytesAvailable() < 131072 &&
                p.waitForReadyRead(int(deadline.remainingTime())), "辅助程序超时或已断开");
    }
    auto data = p.readLine(131073);
    require(data.endsWith('\n'), "辅助程序回执过长");
    return data.trimmed();
}
/// 后台读取每行至多 65536 字节（不含换行）的 JSON 对象，按顺序交给主事件循环。
/// 管道关闭、读取失败或输入无效时，在已接收的命令之后调用 closed。
void input(std::function<void(Json)> receive, std::function<void()> closed);
void publish(const Json &event);
/// 从系统凭据库获取或撤销遥控凭据。访问失败时抛出错误。
QString credential(QString account, bool remove = false);
} // namespace Backend
