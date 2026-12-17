#pragma once
#include "places.h"

using Reply = std::function<void(QJsonValue, QString)>;

/// 非阻塞 JSONL 通道，窗口线程只处理完整回执。后端异常退出后不重放请求。
class DeviceProcess final : public QObject {
    Q_OBJECT
  public:
    explicit DeviceProcess(QString service);
    ~DeviceProcess() override;
    void call(QJsonObject request, Reply reply);
    bool running() const { return process.state() != QProcess::NotRunning; }
    QJsonObject state;
  signals:
    void notice(QString message);
    void changed();

  private:
    QString service;
    QProcess process;
    QHash<QString, Reply> pending;
    QHash<QString, QString> mutations;
    QSet<QString> interrupted;
    void read();
    void lost();
};

class Desktop final : public QMainWindow {
    Q_OBJECT
  public:
    explicit Desktop(QString service = {});

  private:
    QSettings settings;
    DeviceProcess backend;
    QTimer timer;
    bool busy = false, scanning = false, closing = false, pairing = false;
    int epoch = 0;
    QString mode = "software", preferred, lastScan, codeDevice;
    QJsonArray rows;
    QHash<QString, QJsonObject> catalog;
    QStackedWidget *stack, *tabs;
    MapView *map = nullptr;
    Places *places;
    std::optional<Place> named;
    QLineEdit *lat, *lon, *code, *port;
    QLabel *title, *status, *placeCoord, *deviceTitle, *pairStatus, *hint, *noDevices, *scanResult, *provider,
        *remoteCode, *sessionTarget;
    ElidingLabel *placeTitle, *favorites, *recent, *targetName;
    QFrame *waypoint;
    QPushButton *back, *save, *view, *retry, *advanced, *pair, *refresh, *auth, *reset, *wifi, *prepare,
        *connectButton, *stopDevice, *network, *usb, *reveal, *remoteStop, *apply, *clear;
    QWidget *btGroup, *deviceControls, *pairBox, *transportGroup, *authBox, *remoteGroup, *summary,
        *targetRow;
    QTabBar *roles;
    QListWidget *nearby, *software;
    Dropdown *datum, *transport, *devices;
    Switch *bonjour;
    JitterSettings *jitter;
    QPlainTextEdit *history;
    QWidget *chooser();
    QWidget *workspace();
    void placePage(QVBoxLayout *);
    void devicePage(QVBoxLayout *);
    void remotePage(QVBoxLayout *);
    void sessionPage(QVBoxLayout *);
    void footer(QVBoxLayout *);
    void draft(Point point, const QString &name = {}, bool center = true);
    std::optional<Point> coords() const;
    void destination();
    void log(const QString &msg);
    QString device() const { return devices->currentData().toString(); }
    QJsonObject session() const;
    void enter(const QString &next);
    void controls();
    bool ready(bool recover = false) const;
    void job(QJsonObject request, Reply done = {});
    void scan(bool automatic = false);
    void populate(const QJsonArray &list);
    void discover();
    void connectDevice();
    void remote(const QString &op);
    void send(bool recover);
    void leave(bool exit);
    void closeEvent(QCloseEvent *) override;
};
