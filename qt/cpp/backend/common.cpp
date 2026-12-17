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
        char data[65538];
        while (fgets(data, sizeof(data), stdin)) {
            Bytes raw(data);
            if (!raw.endsWith('\n')) break;
            auto request = QJsonDocument::fromJson(raw).object();
            if (request.isEmpty()) break;
            QMetaObject::invokeMethod(qApp, [=] { receive(request); }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(qApp, closed, Qt::QueuedConnection);
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}
} // namespace Backend
