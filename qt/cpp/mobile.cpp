#include "mobile.h"

static QPushButton *touch(const QString &name, std::function<void()> action, const QString &image = {},
                          const QString &role = "secondary") {
    auto w = button(name, std::move(action), image, role);
    w->setMinimumHeight(42);
    return w;
}
Mobile::Mobile(std::unique_ptr<Accessory> driver, QString profile)
    : platform(std::move(driver)), settings(QCoreApplication::organizationName(), profile) {
    setWindowTitle("Everywhere");
    map = new MapView(true);
    map->setMinimumSize(160, 90);
    column(this, 0, 0)->addWidget(map);
    places = new Places(this, settings, map);
    places->setParent(this);
    places->refresh();
    connect(map, &MapView::picked, this, [this](Point p, QString name) { draft(p, name, !name.isEmpty()); });
    connect(places, &Places::chosen, this, [this](Point p, QString name) { draft(p, name); });
    auto side = column(map->inspector, 12, 10);
    side->setSizeConstraint(QLayout::SetNoConstraint);
    auto header = new QHBoxLayout;
    header->addWidget(symbol("location", 32, Qt::white, true));
    auto headings = new QVBoxLayout;
    headings->setSpacing(0);
    headings->addWidget(label("Everywhere", "heading"));
    headings->addWidget(label("iPhone 配件定位 · Android", "caption"));
    header->addLayout(headings, 1);
    header->addWidget(connection = label("未连接", "caption"));
    header->addWidget(map->collapse);
    side->addLayout(header);
    tabs = segment(side, {{"地点", "map", "place"}, {"设备", "device", "devices"}});
    // 只固定状态和操作按钮。横屏或键盘弹出时，编辑项和抖动设置可一起滚动。
    auto content = new QWidget;
    auto body = column(content, 0, 12);
    body->setAlignment(Qt::AlignTop);
    auto place = placePage();
    auto device = devicePage();
    body->addWidget(place);
    body->addWidget(device);
    device->hide();
    auto options = new QFrame;
    options->setObjectName("panel");
    column(options, 14, 0)->addWidget(jitter = new JitterSettings(settings));
    body->addWidget(options);
    auto scroll = scrollPage(content);
    QScroller::grabGesture(scroll->viewport(), QScroller::TouchGesture);
    side->addWidget(scroll, 1);
    connect(tabs, &QTabBar::currentChanged, this, [place, device, scroll](int index) {
        place->setVisible(index == 0);
        device->setVisible(index == 1);
        scroll->verticalScrollBar()->setValue(0);
    });
    footer(side);
    applyTheme(this);
    connect(devices, &QComboBox::currentIndexChanged, this, &Mobile::controls);
    connect(platform.get(), &Accessory::devices, this, &Mobile::results);
    connect(platform.get(), &Accessory::progress, this, [this](QString text, bool allowed) {
        if (!active || stopping) {
            return;
        }
        ready = allowed;
        status->setText(text);
        controls();
    });
    connect(platform.get(), &Accessory::ended, this, [this](QString error) {
        active = ready = stopping = false;
        status->setText(error.isEmpty() ? QString("配件连接已结束，请在 iPhone 确认真实定位恢复。")
                                        : "会话中断，设备状态未知：" + error);
        controls();
        if (closing) {
            close();
        }
    });
    controls();
    QTimer::singleShot(0, this, &Mobile::discover);
}
QWidget *Mobile::placePage() {
    auto page = new QWidget;
    auto box = column(page, 0, 12);
    box->setAlignment(Qt::AlignTop);
    auto tools = new QHBoxLayout;
    tools->setSpacing(6);
    tools->addWidget(touch("搜索地点", [this] { places->browse("search", true); }, "search"), 1);
    tools->addWidget(touch("刷新", [this] { map->refresh(); }, "refresh"));
    for (int n : {-1, 1}) {
        auto zoom = touch(n > 0 ? "+" : "−", [this, n] { map->zoom(n); });
        zoom->setAccessibleName(n > 0 ? "放大地图" : "缩小地图");
        zoom->setFixedWidth(40);
        tools->addWidget(zoom);
    }
    box->addLayout(tools);
    auto dest = new Destination;
    auto card = new QVBoxLayout(dest);
    card->setContentsMargins(16, 12, 16, 12);
    card->addWidget(title = new ElidingLabel("destinationTitle"));
    title->setText("选择目的地");
    card->addWidget(position = label("请在地图上选点或输入坐标", "", true));
    box->addWidget(dest);
    auto coords = group(box, "坐标 · WGS 84").box;
    auto fields = new QHBoxLayout;
    for (bool latitude : {true, false}) {
        QString name = latitude ? "纬度" : "经度";
        auto col = new QVBoxLayout;
        col->addWidget(label(name, "caption"));
        auto field = new QLineEdit;
        field->setPlaceholderText(name);
        field->setAccessibleName(name);
        field->setInputMethodHints(Qt::ImhFormattedNumbersOnly);
        field->setMinimumHeight(42);
        connect(field, &QLineEdit::returnPressed, this, &Mobile::showEntry);
        connect(field, &QLineEdit::textEdited, this, [this] {
            point.reset();
            map->clearDraft();
            title->setText("编辑坐标");
            position->setText("点击「在地图上查看草稿」确认。");
            controls();
        });
        (latitude ? lat : lon) = field;
        col->addWidget(field);
        fields->addLayout(col, 1);
    }
    coords->addLayout(fields);
    coords->addWidget(touch("在地图上查看草稿", [this] { showEntry(); }));
    auto shortcuts = new QHBoxLayout;
    shortcuts->addWidget(touch(
        "收藏地点",
        [this] {
            if (point) {
                places->save({title->text(), *point});
            }
        },
        "bookmark"));
    shortcuts->addWidget(touch("地点簿", [this] { places->browse("favorites", true); }, "map"));
    box->addLayout(shortcuts);
    return page;
}
QWidget *Mobile::devicePage() {
    auto page = new QWidget;
    auto outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setAlignment(Qt::AlignTop);
    auto box = group(outer, "目标设备").box;
    auto row = new QHBoxLayout;
    row->addWidget(devices = new Dropdown("选择已配对设备", "phone"), 1);
    row->addWidget(refresh = touch("刷新设备", [this] { discover(); }));
    box->addLayout(row);
    address = new QLineEdit(settings.value("localAddress").toString());
    address->setPlaceholderText("00:00:00:00:00:00");
    address->setAccessibleName("安卓本机蓝牙地址");
    address->setMinimumHeight(42);
    box->addWidget(label("本机蓝牙地址", "caption"));
    auto local = new QHBoxLayout;
    local->addWidget(address, 1);
    local->addWidget(automatic = touch("自动获取", [this] { discover(); }));
    box->addLayout(local);
    box->addWidget(connectButton = touch("连接所选 iPhone", [this] { connectDevice(); }, {}, "primary"));
    return page;
}
void Mobile::footer(QVBoxLayout *side) {
    auto frame = new QFrame;
    frame->setObjectName("footer");
    auto box = column(frame, 10, 6);
    box->setContentsMargins(10, 8, 10, 8);
    box->addWidget(status = label("先在 Android 系统蓝牙设置中配对 iPhone，然后刷新设备。", "muted", true));
    auto row = new QHBoxLayout;
    row->addWidget(apply = touch("发送地图选点", [this] { sendPoint(); }, {}, "primary"), 3);
    row->addWidget(end = touch("恢复原始定位", [this] { stop(); }), 2);
    box->addLayout(row);
    side->addWidget(frame);
}
void Mobile::draft(Point p, const QString &name, bool center) {
    if (!p.valid()) {
        return;
    }
    point = p;
    lat->setText(QString::number(p.lat, 'f', 8));
    lon->setText(QString::number(p.lon, 'f', 8));
    map->choose(p, center);
    title->setText(name.isEmpty() ? QString("地图选点") : name);
    position->setText(p.display());
    tabs->setCurrentIndex(0);
    controls();
}
void Mobile::showEntry() {
    if (auto p = Point::parse(lat->text(), lon->text())) {
        draft(*p);
    } else {
        status->setText("请输入有效坐标：纬度 ±90°，经度 ±180°。");
    }
}
void Mobile::controls() {
    bool idle = !scanning && !active, live = active && !stopping;
    devices->setEnabled(idle);
    address->setEnabled(idle);
    refresh->setEnabled(idle);
    automatic->setEnabled(idle);
    connectButton->setEnabled(idle && devices->currentData().isValid());
    connection->setText(live ? (ready ? "已连接" : "连接中") : scanning ? "查询中" : "未连接");
    map->compactStatus->setText(connection->text());
    end->setEnabled(live);
    apply->setEnabled(live && ready && point.has_value());
}
void Mobile::discover() {
    if (scanning || active || closing) {
        return;
    }
    scanning = true;
    controls();
    platform->scan();
}
void Mobile::results(QJsonArray list, QString local, QString error) {
    if (!scanning) {
        return;
    }
    auto previous = devices->currentData();
    devices->clear();
    for (auto v : list) {
        auto r = v.toObject();
        devices->addDevice(r["name"].toString(), r["id"].toString(), r["name"].toString());
    }
    if (previous.isValid() && devices->findData(previous) >= 0) {
        devices->setCurrentIndex(devices->findData(previous));
    }
    if (!Iap2::localAddress(local).isEmpty()) {
        address->setText(local);
    } else {
        local.clear();
    }
    QString text = local.isEmpty() ? "系统未提供本机蓝牙地址，请在系统状态页查看并手动填写。"
                                   : "已自动获取本机蓝牙地址。";
    status->setText(error.isEmpty() ? text + (list.isEmpty() ? "没有已配对设备。" : "请选择已配对的 iPhone。")
                                    : error);
    scanning = false;
    controls();
    if (closing) {
        close();
    }
}
void Mobile::connectDevice() {
    auto value = address->text().trimmed();
    auto raw = Iap2::localAddress(value);
    if (raw.isEmpty()) {
        status->setText("请输入本机的六组十六进制蓝牙地址，例如从 Android 系统状态页抄录。");
        return;
    }
    settings.setValue("localAddress", value);
    ++epoch;
    active = true;
    ready = false;
    status->setText("正在查询 iPhone 的 iAP2 服务并连接…");
    controls();
    platform->open(devices->currentData().toString(), raw);
}
void Mobile::sendPoint() {
    if (!point || !apply->isEnabled()) {
        return;
    }
    const int current = epoch;
    const Iap2::Target target{*point, jitter->toggle->isChecked(), jitter->radius->value()};
    QMessageBox box(this);
    box.setWindowTitle("发送地图选点");
    box.setText(
        "请确认已在目标 iPhone 的「设置 → 隐私与安全性 → "
        "定位服务」关闭定位。发送后，请重新打开手机定位服务查看位置。需要恢复时，点击「恢复原始定位」。");
    auto ok = box.addButton("我已知晓", QMessageBox::AcceptRole);
    box.addButton("取消", QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == ok && current == epoch && apply->isEnabled()) {
        platform->send(target);
    }
}
void Mobile::stop() {
    if (active && !stopping) {
        stopping = true;
        controls();
        platform->stop();
    }
}
void Mobile::closeEvent(QCloseEvent *e) {
    if (active || scanning) {
        closing = true;
        stop();
        e->ignore();
    } else {
        e->accept();
    }
}
