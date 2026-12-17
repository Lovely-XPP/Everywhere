#pragma once
#include "iap2.h"
#include "places.h"

/// 前台页面与 Android 工作线程之间的接口，所有信号在主线程交付。
class Accessory : public QObject {
    Q_OBJECT
  public:
    virtual void scan() = 0;
    virtual void open(QString device, QByteArray address) = 0;
    virtual void send(Iap2::Target target, QString name) = 0;
    virtual void stop() = 0;
  signals:
    void devices(QJsonArray list, QString address, QString error);
    void progress(QString detail, bool ready);
    /// 协议已接受用户确认的原始选点，尚不能据此判断手机定位结果。
    void accepted(Place place);
    void ended(QString error);
};
#ifdef Q_OS_ANDROID
std::unique_ptr<Accessory> androidAccessory();
#endif

class Mobile final : public QWidget {
    Q_OBJECT
  public:
    explicit Mobile(std::unique_ptr<Accessory> platform, QString profile = "Android");

  private:
    std::unique_ptr<Accessory> platform;
    QSettings settings;
    MapView *map;
    Places *places;
    QWidget *brand;
    QVBoxLayout *navigation;
    QTabBar *tabs;
    QPushButton *refresh, *automatic, *connectButton, *save, *apply, *end;
    QLabel *connection, *status, *position;
    QScrollArea *statusArea;
    ElidingLabel *title;
    Dropdown *devices;
    QLineEdit *lat, *lon, *address;
    JitterSettings *jitter;
    std::optional<Point> point;
    QString selectedDevice;
    bool replaceAddress = false;
    bool scanning = false, active = false, ready = false, stopping = false, closing = false, submitted = false;
    int epoch = 0;
    QWidget *placePage();
    QWidget *devicePage();
    void footer(QVBoxLayout *);
    void resizeEvent(QResizeEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void draft(Point p, const QString &name = {}, bool center = true);
    void showEntry();
    void controls();
    void discover(bool requestAddress = false);
    void results(QJsonArray list, QString local, QString error);
    void connectDevice();
    void sendPoint();
    void stop();
};
