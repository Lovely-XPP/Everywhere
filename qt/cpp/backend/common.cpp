#include "common.h"
#include <cstdio>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#else
#include <csignal>
#endif

namespace Backend {
void publish(const Json &event) {
    const auto data = json(event) + '\n';
    fwrite(data.constData(), 1, data.size(), stdout);
    fflush(stdout);
}
void input(std::function<void(Json)> receive, std::function<void()> closed) {
#ifdef Q_OS_WIN
    _setmode(0, _O_BINARY);
    _setmode(1, _O_BINARY);
#else
    std::signal(SIGPIPE, SIG_IGN);
#endif
    auto thread = QThread::create([receive, closed] {
        // 直接读文件描述符。阻塞在 fgets 会持有 stdin 锁，Linux 退出时可能一直等父进程关管道。
        QFile channel;
        if (channel.open(0, QIODevice::ReadOnly)) {
            constexpr int maxPayload = 65536;
            for (;;) {
                const auto raw = channel.readLine(maxPayload + 2); // 预留换行和结尾空字符
                if (!raw.endsWith('\n')) break;
                auto request = QJsonDocument::fromJson(raw).object();
                if (request.isEmpty()) break;
                QMetaObject::invokeMethod(qApp, [=] { receive(request); }, Qt::QueuedConnection);
            }
        }
        QMetaObject::invokeMethod(qApp, closed, Qt::QueuedConnection);
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}
} // namespace Backend
