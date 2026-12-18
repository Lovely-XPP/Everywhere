#include "desktop.h"
#include "mobile.h"
#include <QtTest>

/// 不访问无线电、手机或公网。真实窗口使用临时配置和本地底图。
class FakeAccessory final : public Accessory {
  public:
    int commands = 0;
    QJsonArray paired{QJsonObject{{"id", "AA:BB:CC:DD:EE:FF"}, {"name", "Phone"}}};
    void scan() override { emit devices(paired, "11:22:33:44:55:66", {}); }
    void open(QString, QByteArray) override { emit progress("等待认证", false); }
    void send(Iap2::Target target, QString name) override {
        ++commands;
        emit accepted({name, target.point});
    }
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
            if (!d && QApplication::activeWindow())
                d = QApplication::activeWindow()->findChild<QDialog *>("consoleDialog");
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
        auto map = qobject_cast<MapView *>(&window);
        if (!map) map = window.findChild<MapView *>();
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
    void mapDatum() {
        // 与 Swift PlaceKit 使用同一北京参考点。默认图层不能因上一次的自定义设置发生偏移。
        MapView map;
        const Point beijing{39.908823, 116.397470}, overseas{-33.86, 151.2};
        map.setOffsetLayer(true);
        QVERIFY(map.displayPoint(beijing) == beijing);
        localMap(map);
        map.setOffsetLayer(true);
        auto projected = map.displayPoint(beijing);
        QVERIFY(projected.near({39.910226, 116.403714}, 1e-5));
        QVERIFY(map.worldPoint(projected).near(beijing, 1e-8));
        QVERIFY(map.displayPoint(overseas) == overseas);
        map.layer(MapView::osm, "© OpenStreetMap contributors");
        QVERIFY(map.displayPoint(beijing) == beijing);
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
        QVERIFY(!link.submit({p, false, 2}));
        auto joined = message(0x1d02) + message(0xaa05) + message(0xfffa, parameter(1) + parameter(2));
        auto first = frame(64, 255, syn[5], 1, joined.left(4));
        link.feed(first);
        link.feed(first);
        link.feed(frame(64, 0, syn[5], 1, joined.mid(4)));
        QCOMPARE(writes.size(), 3);
        QVERIFY(events.last()[1].toBool());
        QVERIFY(!link.submit({{91, 0}, false, 2}));
        QVERIFY(link.submit({p, false, 2}));
        QJsonObject acknowledged;
        connect(&link, &Link::protocolEvent, this, [&](QJsonObject event) {
            if (event["event"] == "location_link_acknowledged") acknowledged = event;
        });
        auto packet = writes.last();
        QVERIFY(packet.contains("$GPGGA"));
        QVERIFY(packet.contains("$GPRMC"));
        // 替换草稿不应改变尚在路上的回执坐标。
        link.submit({{1, -1}, false, 0});
        QVERIFY(acknowledged.isEmpty());
        link.feed(frame(64, 1, packet[5], 1, message(0xfffc)));
        QCOMPARE(acknowledged["count"].toInt(), 1);
        QCOMPARE(acknowledged["latitude"].toDouble(), p.lat);
        QCOMPARE(acknowledged["longitude"].toDouble(), p.lon);
        QVERIFY(events.last()[0].toString().contains("暂停"));
        writes.clear();
        link.submit({p, false, 2});
        QVERIFY(writes.isEmpty());
        QVERIFY(errors.isEmpty());
        // 恢复订阅立即发送。只有确认前一包后才为下一周期排期，取消订阅同时撤掉排期。
        link.feed(frame(64, 2, packet[5], 1, message(0xfffa, parameter(1))));
        QVERIFY(writes.last().contains("$GPGGA"));
        link.feed(frame(64, 2, writes.last()[5]));
        writes.clear();
        QTRY_VERIFY_WITH_TIMEOUT(!writes.isEmpty(), 1800);
        QVERIFY(writes.last().contains("$GPGGA"));
        link.feed(frame(64, 2, writes.last()[5]));
        link.feed(frame(64, 3, writes.last()[5], 1, message(0xfffc)));
        writes.clear();
        QTest::qWait(1100);
        QVERIFY(writes.isEmpty());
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
    // 覆盖手机指引中最容易额外占行的第 4 步和恢复提示，以及切换字体后的重新排版。
    void guideRows() {
        MapView map(true);
        localMap(map);
        applyTheme(&map);
        map.resize(412, 866);
        map.show();
        auto guide = map.guide;
        const auto numbers = guide->findChildren<QLabel *>("guideIndex");
        const auto captions = guide->findChildren<QLabel *>("guideStep");
        auto recovery = guide->findChild<QLabel *>("recovery");
        QCOMPARE(numbers.size(), 4);
        QCOMPARE(captions.size(), 4);
        QVERIFY(recovery);
        auto check = [&] {
            for (int i = 0; i < captions.size(); ++i) {
                auto text = captions[i];
                auto number = numbers[i];
                QTRY_VERIFY(qAbs(number->geometry().center().y() - text->geometry().center().y()) <= 1);
                QVERIFY(text->geometry().left() > number->geometry().right());
                QTRY_VERIFY(text->height() >= text->heightForWidth(text->width()));
                if (text->fontMetrics().horizontalAdvance(text->text()) <= text->width())
                    QVERIFY(text->height() <= captions.front()->height() + 2);
            }
            QTRY_VERIFY(recovery->height() >= recovery->heightForWidth(recovery->width()));
            QTRY_VERIFY(recovery->mapTo(guide, recovery->rect().bottomLeft()).y() < guide->height());
        };
        QTRY_VERIFY(guide->isVisible() && captions.last()->width() > 0);
        check();
        const int original = guide->height();
        guide->setStyleSheet("QLabel#guideStep, QLabel#recovery { font-size: 19px; }");
        auto last = captions.last();
        QTRY_COMPARE(last->font().pixelSize(), 19);
        check();
        capture(map, "guide-large");
        // Linux 上的替代字体可能让原文仍能放下。按实测字宽构造换行，保留原文和字号。
        const int width = last->width();
        const int advance = last->fontMetrics().horizontalAdvance(last->text());
        last->setFixedWidth(qMin(width, advance / 2));
        QTRY_VERIFY(last->height() > captions.front()->height());
        QTRY_VERIFY(guide->height() > original);
        check();
        last->setFixedWidth(width);
        guide->configure(true);
        guide->setStyleSheet({});
        QTRY_VERIFY(guide->height() <= original);
        check();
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
    void desktopDeviceSelection() {
        Desktop window(fixture);
        localMap(window);
        window.show();
        qputenv("EVERYWHERE_TEST_DISAPPEAR", "1");
        window.findChild<QPushButton *>("softwareCard")->click();
        qunsetenv("EVERYWHERE_TEST_DISAPPEAR");
        auto list = window.findChild<QListWidget *>("softwareDevices");
        QVERIFY(list);
        QTRY_COMPARE(list->count(), 2);
        auto refresh = findButton(window, "刷新");
        QVERIFY(refresh);
        list->setCurrentRow(1);
        for (int i = 0; i < 2; ++i) {
            refresh->click();
            QTRY_VERIFY(refresh->isEnabled());
            QCOMPARE(list->count(), 1);
            QCOMPARE(list->currentRow(), -1);
        }
        refresh->click();
        QTRY_COMPARE(list->currentRow(), 1);
        QCOMPARE(list->currentItem()->data(Qt::UserRole).toString(), "TEST-B");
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
            auto dialog = QApplication::activeModalWidget();
            QVERIFY(dialog);
            bool summary = false;
            for (auto label : dialog->findChildren<QLabel *>()) {
                summary |= label->text().contains("TEST-B") && label->text().contains("22.5000000, 114.5000000");
            }
            list->setCurrentRow(0);
            findButton(*dialog, "我已知晓")->click();
            QVERIFY(summary);
        });
        apply->click();
        QVERIFY(history->toPlainText().contains("连接已变化"));
        list->setCurrentRow(1);
        answer("我已知晓");
        apply->click();
        QTRY_VERIFY(history->toPlainText().contains("set 22.5 114.5"));
        QTRY_VERIFY(apply->isEnabled());
        Dropdown *transport = nullptr;
        for (auto item : window.findChildren<Dropdown *>())
            if (item->accessibleName() == "连接方式") transport = item;
        QVERIFY(transport);
        transport->setCurrentIndex(transport->findData("Network"));
        QVERIFY(!apply->isEnabled());
        QVERIFY(findButton(window, "恢复原始定位")->isEnabled());
        transport->setCurrentIndex(transport->findData("auto"));
        QVERIFY(apply->isEnabled());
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
    void mobilePreview() {
        Mobile window(std::make_unique<FakeAccessory>(), QUuid::createUuid().toString());
        localMap(window);
        window.resize(320, 660);
        window.show();
        auto map = window.findChild<MapView *>();
        auto places = window.findChild<Places *>();
        QTRY_VERIFY(findButton(window, "设置"));
        findButton(window, "设置")->click();
        auto save = findButton(window, "收藏地点");
        auto preview = findButton(window, "在地图上查看草稿");
        auto status = window.findChild<QLabel *>("accessoryStatus");
        QVERIFY(save && preview && status && map && places);
        QVERIFY(!save->isEnabled());
        const auto message = status->text();
        auto lat = field(window, "纬度"), lon = field(window, "经度");
        QTest::keyClicks(lat, "91");
        QTest::keyClicks(lon, "120.1");
        preview->click();
        QVERIFY(map->inspector->isVisible());
        QCOMPARE(status->text(), message);
        QVERIFY(!save->isEnabled());
        lat->selectAll();
        QTest::keyClicks(lat, "30.2");
        preview->click();
        QVERIFY(!map->inspector->isVisible());
        QCOMPARE(lat->text(), "30.20000000");
        findButton(window, "设置")->click();
        QVERIFY(save->isEnabled());
        QTest::keyClick(lon, Qt::Key_Backspace);
        QVERIFY(!save->isEnabled());
        places->remember("favorites", {"人民广场", {31.2304, 121.4737}});
        findButton(window, "地点簿")->click();
        auto dialog = window.findChild<QDialog *>("consoleDialog");
        QVERIFY(dialog && dialog->isVisible());
        auto list = dialog->findChild<QListWidget *>();
        QCOMPARE(list->count(), 1);
        for (const auto size : {QSize(320, 660), QSize(711, 272), QSize(411, 864)}) {
            window.resize(size);
            QTRY_VERIFY(window.rect().contains(dialog->geometry()));
            auto close = findButton(*dialog, "关闭");
            QVERIFY(close && dialog->rect().contains(close->geometry()));
            QVERIFY(list->viewport()->height() > 40);
            capture(*dialog, QString("browser-%1").arg(size.width()));
        }
        emit list->itemClicked(list->item(0));
        QCOMPARE(lon->text(), "121.47370000");
        QVERIFY(!map->inspector->isVisible());
        window.resize(860, 412);
        QTRY_VERIFY(map->inspector->isVisible());
        preview->click();
        QVERIFY(map->inspector->isVisible());
    }
    void mobileDevices() {
        auto driver = std::make_unique<FakeAccessory>();
        auto fake = driver.get();
        const QJsonObject other{{"id", "00:11:22:33:44:55"}, {"name", "Phone"}};
        fake->paired.append(other);
        Mobile window(std::move(driver), QUuid::createUuid().toString());
        localMap(window);
        window.resize(390, 800);
        window.show();
        findButton(window, "设置")->click();
        window.findChild<QTabBar *>()->setCurrentIndex(1);
        auto devices = window.findChild<Dropdown *>();
        auto refresh = findButton(window, "刷新设备");
        auto connect = findButton(window, "连接所选 iPhone");
        auto address = field(window, "安卓本机蓝牙地址");
        QVERIFY(devices && refresh && connect && address);
        QTRY_COMPARE(devices->count(), 2);
        QCOMPARE(devices->currentIndex(), -1);
        QVERIFY(!connect->isEnabled());
        devices->setCurrentIndex(0);
        address->setText("22:33:44:55:66:77");
        fake->paired = {other};
        refresh->click();
        refresh->click();
        QCOMPARE(address->text(), "22:33:44:55:66:77");
        QCOMPARE(devices->currentIndex(), -1);
        QVERIFY(!connect->isEnabled());
        fake->paired.append(QJsonObject{{"id", "aa:bb:cc:dd:ee:ff"}, {"name", "Phone"}});
        refresh->click();
        QCOMPARE(devices->currentIndex(), 1);
        QVERIFY(connect->isEnabled());
        fake->paired = {other};
        refresh->click();
        auto status = window.findChild<QLabel *>("accessoryStatus");
        QVERIFY(status && status->text().contains("重新选择"));
        devices->setCurrentIndex(0);
        QVERIFY(!status->text().contains("重新选择"));
        findButton(window, "自动获取")->click();
        QCOMPARE(address->text(), "11:22:33:44:55:66");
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
        window.resize(320, 660);
        auto radius = window.findChild<QDoubleSpinBox *>("mobileRadius");
        auto address = field(window, "安卓本机蓝牙地址");
        auto dropdown = window.findChild<Dropdown *>();
        auto toggle = window.findChild<QCheckBox *>();
        QVERIFY(radius && address && dropdown && toggle);
        QTRY_VERIFY(radius->height() >= address->minimumHeight());
        auto more = findButton(*radius->parentWidget(), "+");
        auto less = findButton(*radius->parentWidget(), "−");
        QVERIFY(more && less && !more->isEnabled() && !less->isEnabled());
        QVERIFY(more->mapTo(map->inspector, more->rect().topRight()).x() < map->inspector->width());
        QVERIFY(radius->width() > radius->fontMetrics().horizontalAdvance(radius->text()));
        dropdown->setCurrentIndex(-1);
        capture(window, "phone-no-device");
        toggle->click();
        more->click();
        QCOMPARE(radius->value(), 2.5);
        less->click();
        QCOMPARE(radius->value(), 2.);
        toggle->click();
        dropdown->setCurrentIndex(0);
        window.resize(390, 800);
        auto connectButton = findButton(window, "连接所选 iPhone");
        QVERIFY(connectButton && connectButton->isEnabled());
        connectButton->click();
        auto status = window.findChild<QLabel *>("accessoryStatus");
        QVERIFY(status);
        QVERIFY(findButton(window, "断开连接"));
        emit fake->ended("未发现 iAP2 服务");
        QCOMPARE(status->text(), "未发现 iAP2 服务");
        connectButton->click();
        QTest::keyClick(&window, Qt::Key_Back);
        QVERIFY(window.isVisible() && !map->inspector->isVisible());
        emit map->picked({22.5, 114.5}, "深圳");
        QVERIFY(settings->isVisible());
        settings->click();
        auto apply = findButton(window, "发送地图选点");
        QVERIFY(apply && !apply->isEnabled());
        auto places = window.findChild<Places *>();
        QVERIFY(places && places->records("recent").isEmpty());
        auto save = findButton(window, "收藏地点");
        QVERIFY(save);
        QTimer::singleShot(0, &window, [&window] {
            auto dialog = window.findChild<QDialog *>("consoleDialog");
            QVERIFY(dialog);
            QTest::keyClick(dialog, Qt::Key_Back);
            if (dialog->isVisible()) {
                dialog->close();
                QFAIL("返回键未关闭收藏名称弹窗");
            }
        });
        save->click();
        QVERIFY(window.isVisible() && map->inspector->isVisible());
        QVERIFY(places->records("favorites").isEmpty());
        emit fake->progress("认证通过", true);
        QVERIFY(apply->isEnabled());
        answer("取消");
        apply->click();
        QCOMPARE(fake->commands, 0);
        QTimer::singleShot(0, fake, [fake] {
            emit fake->progress("重新连接", false);
            emit fake->progress("已重新认证", true);
        });
        answer("我已知晓");
        apply->click();
        QCOMPARE(fake->commands, 0);
        QVERIFY(places->records("recent").isEmpty());
        answer("我已知晓");
        apply->click();
        QCOMPARE(fake->commands, 1);
        QVERIFY(findButton(window, "恢复原始定位"));
        const auto recent = places->records("recent");
        QCOMPARE(recent.size(), 1);
        QCOMPARE(recent.first().name, "深圳");
        QVERIFY(recent.first().point.near({22.5, 114.5}, 1e-8));
        QTest::keyClick(field(window, "纬度"), Qt::Key_Backspace);
        QVERIFY(!apply->isEnabled());
        window.resize(860, 520);
        QTest::qWait(20);
        QVERIFY(!settings->isVisible());
        capture(window, "phone-wide");
        window.resize(720, 360);
        QTRY_VERIFY(map->guide->height() < 60);
        QVERIFY(!map->guide->geometry().intersects(map->inspector->geometry()));
        auto scroll = map->inspector->findChild<QScrollArea *>("mobileEditors");
        QTRY_VERIFY(scroll && scroll->viewport()->height() >= 90);
        QVERIFY(scroll->verticalScrollBar()->maximum() > 0);
        capture(window, "phone-compact");
        window.resize(711, 272);
        emit fake->progress("请在系统的应用权限中允许访问附近设备，然后刷新。", true);
        QTRY_VERIFY(status->height() >= status->heightForWidth(status->width()));
        QVERIFY(scroll->viewport()->height() >= 42);
        QVERIFY(map->collapse->isVisible());
        QVERIFY(tabs->mapTo(&window, tabs->rect().topRight()).x() < map->collapse->mapTo(&window, QPoint()).x());
        capture(window, "phone-short");
        emit fake->progress("RFCOMM 通信失败 · 蓝牙连接已中断，请确认配对状态并保持目标手机解锁。"
                            "5 秒后重试同一台 iPhone（第 2/2 次）", false);
        capture(window, "phone-short-error");
        QTRY_VERIFY(status->height() >= status->heightForWidth(status->width()));
        QTRY_VERIFY(scroll->viewport()->height() >= 42);
        emit fake->progress("RFCOMM 通信失败 · java.io.IOException: read failed, socket might closed or timeout, "
                            "read ret: -1. Connection reset by peer. 5 秒后重试同一台 iPhone（第 2/2 次）", false);
        QTRY_VERIFY(status->height() >= status->heightForWidth(status->width()));
        capture(window, "phone-long-error");
        QVERIFY(scroll->viewport()->height() >= 42);
        window.resize(720, 360);
        emit fake->progress("RFCOMM 连接中断", false);
        QVERIFY(status->text().contains("结果未知"));
        findButton(window, "恢复原始定位")->click();
        QVERIFY(!apply->isEnabled());
        window.close();
    }
};
QTEST_MAIN(ConsoleTest)
#include "console_test.moc"
