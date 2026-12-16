#include "desktop.h"
#include "mobile.h"
#include <QtTest>

/// 不访问无线电、手机或公网。真实窗口使用临时配置和本地底图。
class FakeAccessory final : public Accessory {
  public:
    int commands = 0;
    void scan() override {
        emit devices({QJsonObject{{"id", "AA:BB:CC:DD:EE:FF"}, {"name", "Phone"}}}, "11:22:33:44:55:66", {});
    }
    void open(QString, QByteArray) override { emit progress("等待认证", false); }
    void send(Iap2::Target) override { ++commands; }
    void stop() override { emit ended({}); }
};

class ConsoleTest final : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    QString fixture = QString::fromUtf8(FIXTURE);
    static QPushButton *findButton(QWidget &parent, const QString &text) {
        for (auto w : parent.findChildren<QPushButton *>()) {
            if (w->text() == text && w->isVisible()) {
                return w;
            }
        }
        return nullptr;
    }
    static QLineEdit *field(QWidget &parent, const QString &name) {
        for (auto w : parent.findChildren<QLineEdit *>()) {
            if (w->accessibleName() == name) {
                return w;
            }
        }
        return nullptr;
    }
    static void answer(QString name) {
        QTimer::singleShot(0, qApp, [name] {
            auto d = QApplication::activeModalWidget();
            QVERIFY(d);
            auto b = findButton(*d, name);
            if (!b) {
                d->close();
            }
            QVERIFY(b);
            b->click();
        });
    }
    void localMap(QWidget &window) {
        auto map = window.findChild<MapView *>();
        QVERIFY(map);
        // 可选的本地 XYZ 样图用于检查玻璃在复杂纹理上的可读性。
        auto tiles = qEnvironmentVariable("EVERYWHERE_TEST_MAP");
        if (!tiles.isEmpty()) {
            map->layer(QUrl::fromLocalFile(tiles).toString() + "/{z}/{x}/{y}.png", "离线示意图");
            return;
        }
        auto path = dir.filePath("tile.png");
        QImage tile(256, 256, QImage::Format_RGB32);
        tile.fill(QColor("#e9edf0"));
        QVERIFY(tile.save(path));
        map->layer(QUrl::fromLocalFile(path).toString(), "© OpenStreetMap contributors");
    }
    void capture(QWidget &window, QString name) {
        if (!qEnvironmentVariableIsSet("EVERYWHERE_SCREENSHOTS")) {
            return;
        }
        QTest::qWait(120);
        QVERIFY(
            window.grab().save(QDir(qEnvironmentVariable("EVERYWHERE_SCREENSHOTS")).filePath(name + ".png")));
    }
  private slots:
    void initTestCase() {
        QVERIFY(dir.isValid());
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("Everywhere-offscreen");
        QCoreApplication::setApplicationName("Test");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    }
    void coordinates() {
        QVERIFY(Point::parse("90", "-180"));
        QVERIFY(!Point::parse("nan", "1"));
        QVERIFY(!Point::parse("-90.1", "0"));
        QVERIFY(!Point::parse("0", "181"));
        for (Point p : {Point{31.2304, 121.4737}, Point{-80, -179.5}, Point{0, 0}}) {
            QVERIFY(MapView::unproject(MapView::project(p, 19), 19).near(p, 1e-8));
        }
        QCOMPARE(MapView::unproject({-1, 0}, 1).lon, 179.296875);
        QVERIFY(Iap2::localAddress("02:00:00:00:00:00").isEmpty());
        QCOMPARE(Iap2::localAddress("12-34-56-AB-CD-EF").toHex(), QByteArray("123456abcdef"));
    }
    void placesAndTiles() {
        Desktop window(fixture);
        auto map = window.findChild<MapView *>();
        auto places = window.findChild<Places *>();
        QVERIFY(map && places);
        auto path = dir.filePath("cached.png");
        QImage tile(256, 256, QImage::Format_RGB32);
        tile.fill(QColor("#335577"));
        QVERIFY(tile.save(path));
        map->layer(QUrl::fromLocalFile(path).toString(), "© OpenStreetMap contributors");
        window.show();
        window.findChild<QPushButton *>("softwareCard")->click();
        auto pixel = [&] { return map->grab().toImage().pixelColor(350, 300); };
        QTRY_COMPARE(pixel(), QColor("#335577"));
        if (qEnvironmentVariableIsSet("EVERYWHERE_BENCH")) {
            // 与原版同一离屏地图，计时包含选点和整个控件的同步绘制，排除瓦片下载。
            for (int round = 0; round < 6; ++round) {
                QElapsedTimer timer;
                timer.start();
                for (int i = 0; i < 200; ++i) {
                    map->choose({31.2304 + i * .00001, 121.4737}, false);
                    auto image = map->grab();
                    QVERIFY(!image.isNull());
                }
                qInfo() << "cached map 200 frames (ms)" << timer.elapsed() << map->size();
            }
        }
        places->remember("favorites", {"上海", {31.2304, 121.4737}});
        places->remember("favorites", {"人民广场", {31.2304, 121.4737}});
        QCOMPARE(places->records("favorites").size(), 1);
        places->browse("favorites");
        QTest::qWait(20);
        auto dialog = window.findChild<QDialog *>("consoleDialog");
        QVERIFY(dialog);
        auto items = dialog->findChild<QListWidget *>();
        QCOMPARE(items->count(), 1);
        QVERIFY(items->item(0)->text().startsWith("人民广场"));
        emit items->itemClicked(items->item(0));
        QCOMPARE(field(window, "纬度")->text(), QString("31.23040000"));
        auto picker = window.findChild<Dropdown *>();
        for (auto w : window.findChildren<Dropdown *>()) {
            if (w->accessibleName() == "选点底图") {
                picker = w;
            }
        }
        picker->setCurrentIndex(1);
        QCOMPARE(field(window, "经度")->text(), QString("121.47370000"));
        picker->setCurrentIndex(0);
        QSettings().remove("favorites");
        QTRY_COMPARE(window.findChild<QListWidget *>("softwareDevices")->count(), 2);
        window.close();
        QTRY_VERIFY(!window.isVisible());
    }
    void jitter() {
        QSettings settings(dir.filePath("jitter.ini"), QSettings::IniFormat);
        {
            JitterSettings first(settings);
            QVERIFY(!first.toggle->isChecked());
            QVERIFY(!first.radius->isEnabled());
            QCOMPARE(first.radius->value(), 2.);
            first.toggle->setChecked(true);
            first.radius->setValue(7.5);
            first.toggle->setChecked(false);
        }
        JitterSettings next(settings);
        QVERIFY(!next.toggle->isChecked());
        QCOMPARE(next.radius->value(), 7.5);
        Point p{89.9, 179.99};
        QVERIFY(Iap2::sample({p, false, 15}) == p);
        QVERIFY(Iap2::sample({p, true, 0}) == p);
        for (int i = 0; i < 100; ++i) {
            QVERIFY(Iap2::sample({p, true, 20015114}).valid());
        }
    }
    void protocol() {
        using namespace Iap2;
        auto utc = QDateTime::fromString("2026-12-16T01:02:03Z", Qt::ISODate);
        Point p{31.2304, 121.4737};
        QCOMPARE(sentence(1, p, utc),
                 QByteArray("$GPGGA,010203.00,3113.824000,N,12128.422000,E,1,08,0.9,10.0,M,0.0,M,,*6E\r\n"));
        QCOMPARE(sentence(2, p, utc),
                 QByteArray("$GPRMC,010203.00,A,3113.824000,N,12128.422000,E,0.0,0.0,161226,,,A*5C\r\n"));
        QCOMPARE(frame(64, 255, 23, 1, "hello").toHex(), QByteArray("ff5a000f40ff17014168656c6c6fec"));
        Link link(QByteArray(6, 1), "test", [](QByteArray) { return QByteArray(64, 's'); });
        QList<QByteArray> writes;
        connect(&link, &Link::write, this, [&](QByteArray b) { writes << b; });
        QSignalSpy events(&link, &Link::status), errors(&link, &Link::failed);
        link.start();
        QCOMPARE(writes.takeFirst(), QByteArray::fromHex("ff550200ee10"));
        link.feed(QByteArray::fromHex("ff55"));
        QVERIFY(writes.isEmpty());
        link.feed(QByteArray::fromHex("0200ee10"));
        auto syn = writes.takeFirst();
        auto ack = frame(0xc0, 254, syn[5], 0, syn.mid(9, 13));
        link.feed(ack.left(7));
        link.feed(ack.mid(7));
        QCOMPARE(writes.takeFirst(), frame(64, syn[5], 254));
        link.submit({p, false, 2});
        auto joined = message(0x1d02) + message(0xaa05) + message(0xfffa, parameter(1) + parameter(2));
        auto first = frame(64, 255, syn[5], 1, joined.left(4));
        link.feed(first);
        link.feed(first);
        link.feed(frame(64, 0, syn[5], 1, joined.mid(4)));
        QCOMPARE(writes.size(), 3);
        QVERIFY(events.last()[1].toBool());
        link.submit({p, false, 2});
        auto packet = writes.last();
        QVERIFY(packet.contains("$GPGGA"));
        QVERIFY(packet.contains("$GPRMC"));
        link.feed(frame(64, 1, packet[5], 1, message(0xfffc)));
        QVERIFY(events.last()[0].toString().contains("暂停"));
        writes.clear();
        link.submit({p, false, 2});
        QVERIFY(writes.isEmpty());
        QVERIFY(errors.isEmpty());
        packet[8] ^= 1;
        link.feed(packet);
        QCOMPARE(errors.count(), 1);
    }
    void interrupted() {
        DeviceProcess backend(fixture);
        bool done = false;
        QString error;
        auto reply = [&](QJsonValue, QString message) {
            error = message;
            done = true;
        };
        backend.call({{"op", "scan"}, {"mode", "software"}, {"interrupted", QJsonArray{"TEST-B"}}}, reply);
        QTRY_VERIFY(done);
        QVERIFY(error.isEmpty());
        auto state = [&] { return backend.state["sessions"].toObject()["testb"].toObject(); };
        QVERIFY(state()["unknown"].toBool());
        QJsonObject request{{"op", "apply"},
                            {"mode", "software"},
                            {"device", "TEST-B"},
                            {"transport", "auto"},
                            {"revision", state()["revision"].toString()},
                            {"coords", QJsonArray{22.5, 114.5}},
                            {"expires", QDateTime::currentMSecsSinceEpoch() + 10000}};
        done = false;
        backend.call(request, reply);
        QTRY_VERIFY(done);
        QVERIFY(error.contains("未知"));
        request["op"] = "clear";
        done = false;
        backend.call(request, reply);
        QTRY_VERIFY(done);
        QVERIFY(error.isEmpty());
        QVERIFY(!state()["unknown"].toBool());
        request["op"] = "apply";
        done = false;
        backend.call(request, reply);
        QTRY_VERIFY(done);
        QVERIFY(error.contains("已变化"));
    }
    void floatingPanels() {
        Desktop window(fixture);
        localMap(window);
        window.show();
        window.findChild<QPushButton *>("softwareCard")->click();
        auto map = window.findChild<MapView *>();
        auto panel = map->inspector;
        auto heading = map->guide->findChild<QToolButton *>("guideHeading");
        auto handle = panel->findChild<QWidget *>("resizeGrip");
        QVERIFY(heading && handle);
        QTRY_COMPARE(window.findChild<QListWidget *>("softwareDevices")->count(), 2);
        QCOMPARE(map->size(), window.size());
        QCOMPARE(panel->geometry().right(), map->width() - 19);
        QCOMPARE(panel->width(), 390);
        QSignalSpy picks(map, &MapView::picked);
        QTest::mouseClick(heading, Qt::LeftButton);
        QTRY_VERIFY(map->guide->height() < 60);
        QTest::mouseClick(heading, Qt::LeftButton);
        QTRY_VERIFY(map->guide->height() > 200);
        QTest::mouseClick(panel, Qt::LeftButton, {}, {8, 10});
        QCOMPARE(picks.count(), 0);

        auto tabs = window.findChild<QTabBar *>();
        QCOMPARE(tabs->tabText(0), "地点");
        tabs->setCurrentIndex(0);
        QTest::mouseClick(map, Qt::LeftButton, {}, {356, 360});
        QCOMPARE(picks.count(), 1);
        auto latitude = field(window, "纬度");
        auto longitude = field(window, "经度");
        QCOMPARE(latitude->text(), "31.23040000");
        QCOMPARE(longitude->text(), "121.47370000");
        capture(window, "floating");
        {
            const auto original = QApplication::palette();
            const auto restore = qScopeGuard([original] { QApplication::setPalette(original); });
            auto dark = original;
            dark.setColor(QPalette::Window, QColor("#14182b"));
            QApplication::setPalette(dark);
            auto title = heading->findChild<QLabel *>("guideTitle");
            QVERIFY(title);
            QTRY_VERIFY(title->palette().windowText().color().lightness() > 150);
            capture(window, "floating-dark");
        }
        map->collapse->click();
        QVERIFY(!panel->isVisible());
        auto open = findButton(window, "控制台");
        QVERIFY(open);
        capture(window, "collapsed");
        open->click();
        QVERIFY(panel->isVisible());
        QCOMPARE(tabs->currentIndex(), 0);
        QCOMPARE(latitude->text(), "31.23040000");
        QTest::mousePress(handle, Qt::LeftButton);
        QTest::mouseMove(handle, handle->rect().center() - QPoint(60, 0));
        QTest::mouseRelease(handle, Qt::LeftButton);
        QCOMPARE(panel->width(), 450);
        QCOMPARE(picks.count(), 1);

        window.resize(800, 560);
        QTRY_COMPARE(panel->width(), 380);
        QVERIFY(!map->guide->geometry().intersects(panel->geometry()));
        QTest::mouseClick(map, Qt::LeftButton, {}, {310, 280});
        QCOMPARE(picks.count(), 2);
        QCOMPARE(longitude->text(), "121.47370000");
        capture(window, "small");
        window.close();
        QTRY_VERIFY(!window.isVisible());
    }
    void desktop() {
        Desktop window(fixture);
        localMap(window);
        window.show();
        capture(window, "chooser");
        window.findChild<QPushButton *>("softwareCard")->click();
        auto list = window.findChild<QListWidget *>("softwareDevices");
        QTRY_COMPARE(list->count(), 2);
        QCOMPARE(list->currentRow(), -1);
        list->setCurrentRow(1);
        capture(window, "devices");
        auto map = window.findChild<MapView *>();
        emit map->picked({22.5, 114.5}, {});
        auto apply = findButton(window, "发送地图选点");
        QVERIFY(apply && apply->isEnabled());
        auto history = window.findChild<QPlainTextEdit *>();
        answer("取消");
        apply->click();
        QVERIFY(!history->toPlainText().contains("set "));
        QTimer::singleShot(0, &window, [&] {
            list->setCurrentRow(0);
            findButton(*QApplication::activeModalWidget(), "我已知晓")->click();
        });
        apply->click();
        QVERIFY(history->toPlainText().contains("连接已变化"));
        list->setCurrentRow(1);
        answer("我已知晓");
        apply->click();
        QTRY_VERIFY(history->toPlainText().contains("set 22.5 114.5"));
        QTRY_VERIFY(apply->isEnabled());
        auto tabs = window.findChildren<QTabBar *>();
        for (auto bar : tabs) {
            if (bar->tabText(0) == "地点") {
                bar->setCurrentIndex(0);
            }
        }
        capture(window, "place");
        field(window, "纬度")->setText("23.25");
        answer("我已知晓");
        apply->click();
        QTRY_VERIFY(history->toPlainText().contains("set 23.25 114.5"));
        auto clear = findButton(window, "恢复原始定位");
        QTRY_VERIFY(clear->isEnabled());
        clear->click();
        QTRY_VERIFY(history->toPlainText().contains("clear"));
        QTRY_VERIFY(apply->isEnabled());
        auto settings = QSettings();
        QCOMPARE(QJsonDocument::fromJson(settings.value("recent").toByteArray()).array().size(), 2);
        findButton(window, "切换模式")->click();
        QTRY_VERIFY(window.findChild<QPushButton *>("bluetoothCard")->isVisible());
        window.findChild<QPushButton *>("bluetoothCard")->click();
        auto devices = window.findChild<Dropdown *>();
        for (auto d : window.findChildren<Dropdown *>()) {
            if (d->accessibleName() == "已有iPhone连接") {
                devices = d;
            }
        }
        QTRY_COMPARE(devices->count(), 2);
        QCOMPARE(devices->currentIndex(), -1);
        capture(window, "classic");
        auto guide = map->findChild<QToolButton *>("guideHeading");
        QVERIFY(guide->isChecked());
        guide->click();
        QVERIFY(!guide->isChecked());
        window.close();
        QTRY_VERIFY(!window.isVisible());
    }
    void mobile() {
        auto driver = std::make_unique<FakeAccessory>();
        auto fake = driver.get();
        Mobile window(std::move(driver), QUuid::createUuid().toString());
        localMap(window);
        window.resize(390, 800);
        window.show();
        QTest::qWait(50);
        auto map = window.findChild<MapView *>();
        QVERIFY(map->guide->isVisible());
        QVERIFY(!map->inspector->isVisible());
        QTest::mouseClick(map, Qt::LeftButton, {}, {195, 400});
        capture(window, "phone");
        auto settings = findButton(window, "设置");
        QVERIFY(settings);
        settings->click();
        QVERIFY(!map->guide->isVisible());
        QCOMPARE(map->inspector->geometry(), QRect(12, 12, 366, 748));
        capture(window, "phone-open");
        QTest::mouseClick(map, Qt::LeftButton, {}, {5, 250});
        QVERIFY(!map->inspector->isVisible());
        QCOMPARE(field(window, "纬度")->text(), "31.23040000");
        settings->click();
        auto tabs = window.findChild<QTabBar *>();
        tabs->setCurrentIndex(1);
        auto connectButton = findButton(window, "连接所选 iPhone");
        QVERIFY(connectButton && connectButton->isEnabled());
        connectButton->click();
        emit map->picked({22.5, 114.5}, "深圳");
        auto apply = findButton(window, "发送地图选点");
        QVERIFY(!apply->isEnabled());
        emit fake->progress("认证通过", true);
        QVERIFY(apply->isEnabled());
        answer("取消");
        apply->click();
        QCOMPARE(fake->commands, 0);
        answer("我已知晓");
        apply->click();
        QCOMPARE(fake->commands, 1);
        QTest::keyClick(field(window, "纬度"), Qt::Key_Backspace);
        QVERIFY(!apply->isEnabled());
        window.resize(860, 520);
        QTest::qWait(20);
        QVERIFY(!settings->isVisible());
        capture(window, "phone-wide");
        window.resize(720, 360);
        QTRY_VERIFY(map->guide->height() < 60);
        QVERIFY(!map->guide->geometry().intersects(map->inspector->geometry()));
        auto scroll = map->inspector->findChild<QScrollArea *>();
        QVERIFY(scroll && scroll->viewport()->height() >= 90);
        QVERIFY(scroll->verticalScrollBar()->maximum() > 0);
        capture(window, "phone-compact");
        findButton(window, "恢复原始定位")->click();
        QVERIFY(!apply->isEnabled());
        window.close();
    }
};
QTEST_MAIN(ConsoleTest)
#include "console_test.moc"
