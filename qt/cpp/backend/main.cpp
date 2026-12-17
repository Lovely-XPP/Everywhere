#include "service.h"
using namespace Backend;

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().contains("--self-test")) {
        try {
            require(QSslSocket::supportsSsl(), "无法加载开发镜像下载所需的 TLS 插件");
            tool(helper("EverywhereWorker"), {"--self-test"});
            if (app.arguments().contains("--verify-bundle")) tool(helper("EverywhereWorker"), {"--verify-bundle"});
#ifdef Q_OS_MACOS
            tool(helper("QtBluetoothBridge"), {"--self-test"});
#else
            tool(helper("rfcomm"), {"--self-test"});
            tool(helper("EverywhereGatt"), {"--self-test"});
#endif
            return 0;
        } catch (const QString &reason) {
            fprintf(stderr, "%s\n", qPrintable(reason));
            return 1;
        }
    }
    Service service;
    service.serve();
    return app.exec();
}
