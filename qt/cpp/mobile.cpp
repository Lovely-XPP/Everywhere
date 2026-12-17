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
    setProperty("inlineDialogs", true);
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
    navigation = new QVBoxLayout;
    navigation->setSpacing(10);
    side->addLayout(navigation);
    auto header = new QHBoxLayout;
    header->setSpacing(6);
    brand = new QWidget;
    auto name = new QHBoxLayout(brand);
    name->setContentsMargins(0, 0, 0, 0);
    name->setSpacing(6);
    name->addWidget(symbol("location", 32, Qt::white, true));
    auto headings = new QVBoxLayout;
    headings->setSpacing(0);
    headings->addWidget(label("Everywhere", "heading"));
    headings->addWidget(label("iPhone 配件定位 · Android", "caption"));
    name->addLayout(headings, 1);
    header->addWidget(brand, 1);
    header->addWidget(connection = label("未连接", "caption"));
    header->addWidget(map->collapse);
    navigation->addLayout(header);
    tabs = segment(navigation, {{"地点", "map", "place"}, {"设备", "device", "devices"}});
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
    column(options, 14, 0)->addWidget(jitter = new JitterSettings(settings, true));
    body->addWidget(options);
    auto scroll = scrollPage(content);
    scroll->setObjectName("mobileEditors");
    QScroller::grabGesture(scroll->viewport(), QScroller::TouchGesture);
    auto editorArea = new QWidget;
    editorArea->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);
    auto editors = column(editorArea, 0, 0);
    editors->setSizeConstraint(QLayout::SetNoConstraint);
    editors->addWidget(scroll);
    side->addWidget(editorArea, 1);
    // Android 有时将键盘覆盖在窗口上。只扣除实际遮住编辑区的高度，避免系统已缩窗时重复让位。
    auto keyboard = QGuiApplication::inputMethod();
    auto revealField = [this, keyboard, editorArea, editors, scroll, content] {
        auto field = QApplication::focusWidget();
        const bool editing = keyboard->isVisible() && field && content->isAncestorOf(field);
        const QRect area(editorArea->mapTo(this, QPoint()), editorArea->size());
        const int covered = editing ? qBound(0, area.bottom() + 1 - visibleInputHeight(this),
                                             qMax(0, area.height() - 64)) : 0;
        editors->setContentsMargins(0, 0, 0, covered);
        if (editing) {
            editors->activate();
            // 等滚动条按新视口更新范围，再定位到整个输入框。
            QTimer::singleShot(0, scroll, [scroll, content] {
                auto current = QApplication::focusWidget();
                if (current && content->isAncestorOf(current)) {
                    const int y = current->mapTo(content, QPoint()).y();
                    scroll->ensureVisible(0, y + current->height() / 2, 0, current->height() / 2 + 8);
                }
            });
        }
    };
    connect(keyboard, &QInputMethod::keyboardRectangleChanged, this, revealField, Qt::QueuedConnection);
    connect(keyboard, &QInputMethod::visibleChanged, this, revealField, Qt::QueuedConnection);
    connect(qApp, &QApplication::focusChanged, this, revealField, Qt::QueuedConnection);
    connect(tabs, &QTabBar::currentChanged, this, [place, device, scroll](int index) {
        place->setVisible(index == 0);
        device->setVisible(index == 1);
        scroll->verticalScrollBar()->setValue(0);
    });
    footer(side);
    applyTheme(this);
    connect(devices, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index >= 0 && !active && !scanning) {
            selectedDevice = devices->currentData().toString();
            status->setText(Iap2::localAddress(address->text()).isEmpty()
                                ? "请从 Android 系统状态页查看并填写本机蓝牙地址。"
                                : "请核对所选 iPhone 和本机蓝牙地址后连接。");
        }
        controls();
    });
    connect(platform.get(), &Accessory::devices, this, &Mobile::results);
    connect(platform.get(), &Accessory::accepted, this, [this](Place place) {
        if (active && submitted) places->remember("recent", place);
    });
    connect(platform.get(), &Accessory::progress, this, [this](QString text, bool allowed) {
        if (!active || stopping) {
            return;
        }
        // 新连接须重新确认选点，不能沿用断线前已经打开的确认框。
        const bool changed = ready != allowed;
        if (ready && !allowed) ++epoch;
        if (!ready && allowed && submitted) text = "已重新认证，请重新确认选点。上次定位结果未知。";
        ready = allowed;
        status->setText(submitted && !ready ? "上次定位结果未知 · " + text : text);
        statusArea->verticalScrollBar()->setValue(0);
        if (changed) controls();
    });
    connect(platform.get(), &Accessory::ended, this, [this](QString error) {
        active = ready = stopping = false;
        if (error.isEmpty()) status->setText(submitted ? "配件连接已结束，请在 iPhone 确认真实定位恢复。" : "连接已停止。");
        else status->setText(submitted ? error + " · 上次定位结果未知，请在 iPhone 核对。" : error);
        submitted = false;
        controls();
        if (closing) {
            close();
        }
    });
    controls();
    QTimer::singleShot(0, this, [this] { discover(); });
}
void Mobile::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    // 矮横屏把分页、连接状态和收起按钮并排。长错误可单独滚动，不能把输入区挤出屏幕。
    const bool shortScreen = height() < 400 && width() > height();
    const int lines = height() < 400 ? 2 : 4;
    statusArea->setMaximumHeight(lines * status->fontMetrics().lineSpacing() + 4);
    brand->setVisible(!shortScreen);
    navigation->setDirection(shortScreen ? QBoxLayout::RightToLeft : QBoxLayout::TopToBottom);
    navigation->setStretch(1, shortScreen ? 1 : 0);
}
void Mobile::keyPressEvent(QKeyEvent *event) {
    // 先关闭当前表单，再收起设置。主窗口仍有焦点时也遵守相同顺序。
    if (event->key() == Qt::Key_Back) {
        const auto dialogs = findChildren<QDialog *>("consoleDialog", Qt::FindDirectChildrenOnly);
        for (auto it = dialogs.crbegin(); it != dialogs.crend(); ++it) {
            if ((*it)->isVisible()) {
                event->accept();
                (*it)->reject();
                return;
            }
        }
    }
    if (event->key() == Qt::Key_Back && map->inspector->isVisible()) {
        map->collapse->click();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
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
        connect(field, &QLineEdit::returnPressed, this, [this, latitude] {
            if (latitude && lon->text().trimmed().isEmpty()) {
                lon->setFocus();
            } else {
                showEntry();
            }
        });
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
    shortcuts->addWidget(save = touch(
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
    local->addWidget(automatic = touch("自动获取", [this] { discover(true); }));
    box->addLayout(local);
    box->addWidget(connectButton = touch("连接所选 iPhone", [this] { connectDevice(); }, {}, "primary"));
    return page;
}
void Mobile::footer(QVBoxLayout *side) {
    auto frame = new QFrame;
    frame->setObjectName("footer");
    auto box = column(frame, 10, 6);
    box->setContentsMargins(10, 8, 10, 8);
    status = label("先在 Android 系统蓝牙设置中配对 iPhone，然后刷新设备。", "muted", true);
    status->setObjectName("accessoryStatus");
    status->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    statusArea = scrollPage(status);
    statusArea->setSizeAdjustPolicy(QAbstractScrollArea::AdjustToContents);
    statusArea->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    statusArea->setMinimumHeight(status->fontMetrics().lineSpacing() + 4);
    QScroller::grabGesture(statusArea->viewport(), QScroller::TouchGesture);
    box->addWidget(statusArea);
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
    QGuiApplication::inputMethod()->hide();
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
        // 输入错误只影响草稿，不覆盖正在进行的设备会话提示。
        position->setText("请输入有效坐标，纬度 ±90°，经度 ±180°。");
        auto invalid = Point::parse(lat->text(), "0") ? lon : lat;
        invalid->setFocus();
        invalid->selectAll();
    }
}
void Mobile::controls() {
    bool idle = !scanning && !active, live = active && !stopping;
    devices->setEnabled(idle);
    address->setEnabled(idle);
    refresh->setEnabled(idle);
    automatic->setEnabled(idle);
    connectButton->setEnabled(idle && !devices->currentData().toString().isEmpty());
    save->setEnabled(point.has_value());
    connection->setText(stopping ? "停止中" : live ? (ready ? "已连接" : "连接中") : scanning ? "查询中" : "未连接");
    map->compactStatus->setText(connection->text());
    end->setEnabled(live);
    end->setText(active && !submitted ? "断开连接" : "恢复原始定位");
    apply->setEnabled(live && ready && point.has_value());
}
void Mobile::discover(bool requestAddress) {
    if (scanning || active || closing) {
        return;
    }
    replaceAddress = requestAddress || address->text().trimmed().isEmpty();
    scanning = true;
    controls();
    platform->scan();
}
void Mobile::results(QJsonArray list, QString local, QString error) {
    if (!scanning) {
        return;
    }
    // 列表清空和首项插入都会改变 QComboBox 的当前行。仅按蓝牙地址恢复原来的选择。
    if (devices->currentIndex() >= 0) selectedDevice = devices->currentData().toString();
    {
        const QSignalBlocker block(devices);
        devices->clear();
        for (const auto &v : std::as_const(list)) {
            const auto r = v.toObject();
            const auto id = r["id"].toString().trimmed().toUpper();
            if (id.isEmpty() || devices->findData(id) >= 0) continue;
            auto name = r["name"].toString().trimmed();
            if (name.isEmpty()) name = id;
            devices->addDevice(name, id, name);
        }
        const int index = selectedDevice.isEmpty() && devices->count() == 1 ? 0 : devices->findData(selectedDevice);
        devices->setCurrentIndex(index);
    }
    if (replaceAddress && !Iap2::localAddress(local).isEmpty()) {
        address->setText(local);
    }
    if (!error.isEmpty()) status->setText(error);
    else if (!devices->count()) status->setText("没有已配对设备，请先在系统蓝牙设置中配对 iPhone。");
    else if (!selectedDevice.isEmpty() && devices->currentIndex() < 0)
        status->setText("原设备不在列表中，请重新选择 iPhone。");
    else if (Iap2::localAddress(address->text()).isEmpty())
        status->setText("请从 Android 系统状态页查看并填写本机蓝牙地址。");
    else if (replaceAddress && Iap2::localAddress(local).isEmpty())
        status->setText("系统未提供本机蓝牙地址，已保留填写的地址。");
    else if (devices->currentIndex() < 0) status->setText("请选择已配对的 iPhone。");
    else status->setText("请核对所选 iPhone 和本机蓝牙地址后连接。");
    scanning = false;
    controls();
    if (closing) {
        close();
    }
}
void Mobile::connectDevice() {
    if (active || scanning || closing || devices->currentIndex() < 0) return;
    auto value = address->text().trimmed();
    auto raw = Iap2::localAddress(value);
    if (raw.isEmpty()) {
        status->setText("请输入本机的六组十六进制蓝牙地址，例如从 Android 系统状态页抄录。");
        return;
    }
    settings.setValue("localAddress", value);
    ++epoch;
    active = true;
    ready = submitted = false;
    status->setText("正在连接所选 iPhone…");
    controls();
    platform->open(devices->currentData().toString(), raw);
}
void Mobile::sendPoint() {
    if (!point || !apply->isEnabled()) {
        return;
    }
    const int current = epoch;
    const auto name = title->text();
    const Iap2::Target target{*point, jitter->toggle->isChecked(), jitter->radius->value()};
    auto message = QString("目标设备：%1（%2）\n选点：%3\n\n"
                           "请确认已在目标 iPhone 的「设置 → 隐私与安全性 → 定位服务」关闭定位。"
                           "发送后，请重新打开手机定位服务查看位置。需要恢复时，点击「恢复原始定位」。")
                       .arg(devices->currentText(), devices->currentData().toString(), target.point.display());
    if (confirm(this, "发送地图选点", message, "我已知晓") && current == epoch && apply->isEnabled()) {
        submitted = true;
        controls();
        platform->send(target, name);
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
