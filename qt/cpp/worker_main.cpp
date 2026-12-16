// Windows 上沿用现有蓝牙桥的标准流和参数，不依赖 PyInstaller 或 Python Qt。
#include <QCoreApplication>
#include <QProcess>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QProcess worker;
    worker.setProcessChannelMode(QProcess::ForwardedChannels);
    worker.setInputChannelMode(QProcess::ForwardedInputChannel);
    auto args = app.arguments().mid(1);
    args.prepend(QString::fromUtf8(EVERYWHERE_WORKER));
    args.prepend("-u");
    worker.start(qEnvironmentVariable("EVERYWHERE_QT_PYTHON", "python3.13"), args);
    return worker.waitForFinished(-1) && worker.exitStatus() == QProcess::NormalExit ? worker.exitCode() : 1;
}
