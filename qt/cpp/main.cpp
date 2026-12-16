#include <QtCore/QtGlobal>
#ifdef Q_OS_ANDROID
#include "mobile.h"
#else
#include "desktop.h"
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#endif
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setOrganizationName("Everywhere");
    app.setApplicationName("Everywhere");
    app.setApplicationVersion(EVERYWHERE_VERSION);
    if (app.arguments().contains("--version")) {
        QTextStream(stdout) << app.applicationVersion() << Qt::endl;
        return 0;
    }
#ifdef Q_OS_WIN
    // Windows 主进程被终止时一并释放蓝牙子进程。
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job && (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info)) ||
                !AssignProcessToJobObject(job, GetCurrentProcess()))) {
        CloseHandle(job);
    }
    if (QSslSocket::availableBackends().contains("schannel")) {
        QSslSocket::setActiveBackend("schannel");
    }
    QNetworkProxyFactory::setUseSystemConfiguration(true);
#endif
#ifdef Q_OS_ANDROID
    Mobile window(androidAccessory());
    window.showMaximized();
#else
    bool smoke = app.arguments().contains("--smoke-test");
    if (smoke) {
        app.setApplicationName("EverywhereSmokeTest");
    }
    Desktop window;
    window.show();
    if (smoke) {
        // 不进入设备模式。验证可移动目录中的 Qt、TLS 及设备服务本地管道。
        if (!QSslSocket::supportsSsl()) {
            return 2;
        }
        DeviceProcess service({});
        QTimer::singleShot(60000, &app, [&app] { app.exit(3); });
        QTimer::singleShot(0, &service, [&service, &app] {
            service.call({{"op", "leave"}}, [&app](QJsonValue, QString error) {
                app.exit(error.isEmpty() ? 0 : 4);
            });
        });
        return app.exec();
    }
#endif
    return app.exec();
}
