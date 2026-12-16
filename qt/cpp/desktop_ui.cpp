#include "desktop.h"

QWidget *Desktop::chooser() {
    auto page = new QWidget;
    page->setObjectName("chooser");
    auto outer = column(page, 30, 0);
    auto content = new QWidget;
    content->setMaximumWidth(738);
    content->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto box = column(content, 0, 28);
    box->addWidget(label("选择定位模式", "chooserTitle"));
    auto row = new QHBoxLayout;
    row->setSpacing(18);
    for (bool bluetooth : {true, false}) {
        QString name = bluetooth ? "蓝牙模式" : "软件模拟模式";
        QString detail = bluetooth ? "连接 iAP2 配件会话或手机 Everywhere App" : "自动识别 USB 和 Wi-Fi 设备";
        auto card = button(
            "", [this, bluetooth] { enter(bluetooth ? "classic" : "software"); }, {},
            bluetooth ? "bluetoothCard" : "softwareCard");
        card->setAccessibleName(name);
        card->setAccessibleDescription(detail);
        card->setFixedHeight(176);
        card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        QColor tint(bluetooth ? "#6761d5" : "#229b9c");
        auto layout = column(card, 24, 10);
        layout->addWidget(symbol(bluetooth ? "radio" : "cable", 32, tint));
        layout->addStretch();
        auto line = new QHBoxLayout;
        line->addWidget(label(name, "modeTitle"));
        line->addStretch();
        line->addWidget(symbol("arrow", 20, tint));
        layout->addLayout(line);
        layout->addWidget(label(detail, "modeDetail"));
        for (auto child : card->findChildren<QWidget *>()) {
            child->setAttribute(Qt::WA_TransparentForMouseEvents);
        }
        row->addWidget(card, 1);
    }
    box->addLayout(row);
    outer->addStretch();
    auto center = new QHBoxLayout;
    center->addStretch();
    center->addWidget(content, 100);
    center->addStretch();
    outer->addLayout(center);
    outer->addStretch();
    return page;
}
QWidget *Desktop::workspace() {
    map = new MapView;
    places = new Places(this, settings, map);
    places->setParent(this);
    connect(map, &MapView::picked, this, [this](Point p, QString name) { draft(p, name, !name.isEmpty()); });
    connect(places, &Places::chosen, this, [this](Point p, QString name) { draft(p, name); });
    for (int n : {1, -1}) {
        auto a = map->addAction(n > 0 ? "放大" : "缩小");
        a->setShortcut(QKeySequence(n > 0 ? "+" : "-"));
        connect(a, &QAction::triggered, map, [this, n] { map->zoom(n); });
    }
    map->addAction("刷新当前地图", map, &MapView::refresh)->setShortcuts(QKeySequence::Refresh);
    map->setContextMenuPolicy(Qt::ActionsContextMenu);
    auto side = column(map->inspector, 0, 0);
    auto header = new QWidget;
    auto box = column(header, 16, 12);
    auto head = new QHBoxLayout;
    head->setSpacing(9);
    head->addWidget(symbol("location", 32, Qt::white, true));
    head->addWidget(title = label("", "heading"));
    head->addStretch();
    head->addWidget(back = button("切换模式", [this] { leave(false); }));
    head->addWidget(map->collapse);
    box->addLayout(head);
    auto nav =
        segment(box, {{"地点", "map", "place"}, {"设备", "device", "devices"}, {"会话", "wave", "session"}});
    side->addWidget(header);
    side->addWidget(tabs = new QStackedWidget, 1);
    side->addSpacing(12);
    connect(nav, &QTabBar::currentChanged, tabs, &QStackedWidget::setCurrentIndex);
    connect(tabs, &QStackedWidget::currentChanged, nav, &QTabBar::setCurrentIndex);
    for (auto init : {&Desktop::placePage, &Desktop::devicePage, &Desktop::sessionPage}) {
        auto page = new QWidget;
        page->setObjectName("page");
        auto layout = column(page, 16, 14);
        layout->setContentsMargins(16, 0, 16, 12);
        layout->setAlignment(Qt::AlignTop);
        tabs->addWidget(scrollPage(page));
        (this->*init)(layout);
    }
    footer(side);
    return map;
}

void Desktop::placePage(QVBoxLayout *page) {
    auto tools = new QFrame;
    tools->setObjectName("mapTools");
    tools->setMinimumHeight(46);
    page->addWidget(tools);
    auto row = new QHBoxLayout(tools);
    row->setContentsMargins(9, 4, 6, 4);
    row->setSpacing(2);
    row->addWidget(button("搜索地点或地址", [this] { places->browse("search"); }, "search", "searchPill"), 1);
    auto divider = new QFrame;
    divider->setFixedSize(1, 22);
    divider->setObjectName("separator");
    row->addWidget(divider);
    auto layers = new QPushButton(icon("layers"), "");
    layers->setObjectName("mapIcon");
    layers->setIconSize({16, 16});
    layers->setCursor(Qt::PointingHandCursor);
    layers->setAccessibleName("地图图层");
    layers->setToolTip("地图图层");
    row->addWidget(layers);
    connect(layers, &QPushButton::clicked, this, [this, layers] { places->layers(layers, datum); });
    auto dest = new Destination;
    auto card = column(dest, 16, 8);
    auto top = new QHBoxLayout;
    top->addWidget(symbol("location", 14, Qt::white));
    top->addWidget(label("目的地"));
    top->addStretch();
    top->addWidget(save = button(
                       "收藏",
                       [this] {
                           if (auto p = coords()) {
                               places->save({placeTitle->text(), *p});
                           }
                       },
                       {}, "save"));
    save->setIcon(icon("bookmark", QColor("#302753")));
    card->addLayout(top);
    card->addWidget(placeTitle = new ElidingLabel("destinationTitle"));
    auto coordinateLine = new QHBoxLayout;
    coordinateLine->setSpacing(7);
    waypoint = new QFrame;
    waypoint->setObjectName("waypoint");
    waypoint->setFixedSize(7, 7);
    coordinateLine->addWidget(waypoint);
    coordinateLine->addWidget(placeCoord = label("点按地图，或搜索地点名称"), 1);
    card->addLayout(coordinateLine);
    page->addWidget(dest);
    auto shortcuts = new QHBoxLayout;
    shortcuts->setSpacing(9);
    for (bool fav : {true, false}) {
        QString name = fav ? "收藏" : "最近使用";
        auto w = button("", [this, fav] { places->browse(fav ? "favorites" : "recent"); }, {}, "shortcut");
        w->setMinimumHeight(52);
        w->setAccessibleName(name);
        auto layout = new QHBoxLayout(w);
        layout->setContentsMargins(10, 8, 8, 8);
        auto badge = new QFrame;
        badge->setObjectName(fav ? "favoriteBadge" : "recentBadge");
        badge->setAttribute(Qt::WA_TransparentForMouseEvents);
        column(badge, 6, 0)->addWidget(symbol(fav ? "bookmark" : "clock", 18,
                                              QColor(fav ? "#8174e2" : "#ef8b27")));
        layout->addWidget(badge, 0, Qt::AlignVCenter);
        auto info = new QVBoxLayout;
        info->setSpacing(2);
        info->addWidget(label(name, "panelTitle"));
        auto detail = new ElidingLabel("caption");
        info->addWidget(detail);
        layout->addLayout(info, 1);
        shortcuts->addWidget(w, 1);
        (fav ? favorites : recent) = detail;
    }
    page->addLayout(shortcuts);
    auto box = group(page, "坐标 · WGS 84").box;
    box->addWidget(datum = datumPicker("选点底图"));
    auto fields = new QHBoxLayout;
    for (bool latitude : {true, false}) {
        QString caption = latitude ? "纬度" : "经度";
        auto v = new QVBoxLayout;
        v->setSpacing(3);
        v->addWidget(label(caption, "caption"));
        auto field = new QLineEdit;
        field->setAccessibleName(caption);
        field->setPlaceholderText(caption);
        (latitude ? lat : lon) = field;
        v->addWidget(field);
        fields->addLayout(v, 1);
    }
    box->addLayout(fields);
    box->addWidget(view = button("在地图上查看草稿", [this] {
                       if (auto p = coords()) {
                           draft(*p);
                       }
                   }));
}
void Desktop::devicePage(QVBoxLayout *page) {
    auto bluetooth = group(page, "蓝牙连接方式");
    btGroup = bluetooth.frame;
#ifdef Q_OS_MACOS
    const QString reverseTitle = "扫Mac";
#else
    const QString reverseTitle = "扫电脑";
#endif
    roles = segment(
        bluetooth.box,
        {{"iAP2", "radio", "classic"}, {"扫手机", "phone", "central"}, {reverseTitle, "laptop", "reverse"}});
    bluetooth.box->addWidget(hint = label("", "muted", true));
    auto target = group(page, "目标设备");
    deviceTitle = target.heading;
    target.box->addWidget(deviceControls = new QWidget);
    pairBox = new QWidget;
    auto pairingLayout = column(pairBox, 0, 10);
    pairingLayout->addWidget(label("解锁 iPhone，打开「设置 → 蓝牙」并停留在该页面。", "muted", true));
    pairingLayout->addWidget(pairStatus = label("", "caption", true));
    pairingLayout->addWidget(nearby = new QListWidget);
    nearby->setAccessibleName("附近的经典蓝牙设备");
    nearby->setMaximumHeight(155);
    auto choose = [this](QListWidgetItem *item) {
        if (!pairing || busy) {
            return;
        }
        auto row = item->data(Qt::UserRole).toJsonObject();
        auto id = row["id"].toString(), name = row["name"].toString();
        catalog.insert(id, row);
        if (devices->findData(id) < 0) {
            devices->addDevice(name, id, name + " · " + id);
        }
        devices->setCurrentIndex(devices->findData(id));
        pairing = false;
        controls();
        connectDevice();
    };
    connect(nearby, &QListWidget::itemClicked, this, choose);
    connect(nearby, &QListWidget::itemActivated, this, choose);
    auto tools = new QHBoxLayout;
    tools->addWidget(retry = button("重新搜索", [this] { discover(); }, "refresh"));
    tools->addStretch();
    tools->addWidget(button("返回", [this] {
        pairing = false;
        controls();
    }));
    pairingLayout->addLayout(tools);
    target.box->addWidget(pairBox);
    page->addWidget(advanced = button("高级连接设置", [this] { controls(); }, "down", "disclosure"));
    advanced->setCheckable(true);
    auto link = group(page, "执行后端");
    transportGroup = link.frame;
    transport = new Dropdown("连接方式", "cable");
    transport->addItem("自动 · 优先 USB", "auto");
    transport->addItem("仅 USB", "USB");
    transport->addItem("仅 Wi-Fi", "Network");
    link.box->addWidget(transport);
    link.box->addWidget(label("同一设备有两种连接时优先使用 USB。", "caption", true));
    auto box = column(deviceControls, 0, 10);
    pair = button("", [this] { discover(); }, {}, "deviceCard");
    pair->setAccessibleName("连接新 iPhone");
    pair->setMinimumHeight(58);
    auto row = new QHBoxLayout(pair);
    row->setContentsMargins(10, 10, 10, 10);
    row->addWidget(symbol("phone", 32, Qt::white, true));
    auto words = new QVBoxLayout;
    words->setSpacing(2);
    words->addWidget(label("连接新 iPhone", "panelTitle"));
    words->addWidget(label("搜索附近设备并验证 iAP2 配件身份", "caption", true));
    row->addLayout(words, 1);
    row->addWidget(symbol("next", 12));
    box->addWidget(pair);
    auto select = new QHBoxLayout;
    select->addWidget(devices = new Dropdown("已有iPhone连接", "phone"), 1);
    select->addWidget(refresh = button("刷新", [this] { scan(); }, "refresh"));
    refresh->setAccessibleName("刷新设备");
    software = new QListWidget;
    software->setObjectName("softwareDevices");
    software->setItemDelegate(new DeviceRow(software));
    software->setAccessibleName("可用 USB 和 Wi-Fi 设备");
    software->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    software->setMinimumHeight(64);
    software->setMaximumHeight(170);
    connect(software, &QListWidget::currentRowChanged, devices, &QComboBox::setCurrentIndex);
    box->addWidget(software);
    box->addWidget(noDevices = label("未发现设备。连接并解锁 iPhone 后可刷新列表。", "caption", true));
    box->addLayout(select);
    box->addWidget(scanResult = label("", "caption", true));
    box->addWidget(auth = button("认证程序", [this] { controls(); }, "down", "disclosure"));
    auth->setCheckable(true);
    authBox = new QWidget;
    auto providers = column(authBox, 2, 6);
    providers->addWidget(provider = label("", "caption", true));
    providers->addWidget(button("选择外部程序…", [this] {
        auto path = chooseProgram(this);
        if (path.isEmpty()) {
            return;
        }
        if (!QFileInfo(path).isExecutable()) {
            log("所选认证程序不可执行");
            return;
        }
        settings.setValue("iap2/authProvider", path);
        controls();
    }));
    providers->addWidget(reset = button("使用内置程序", [this] {
                             settings.remove("iap2/authProvider");
                             controls();
                         }));
    box->addWidget(authBox);
    box->addWidget(
        wifi = button("通过 Wi-Fi IP 验证设备", [this] {
            auto address =
                prompt(this, "验证 Wi-Fi 设备", "已信任 iPhone 的 IPv4 或 IPv6 地址", "验证连接", "wifi");
            if (!address.isEmpty()) {
                job({{"op", "address"}, {"address", address}}, [this](QJsonValue result, QString err) {
                    if (err.isEmpty()) {
                        preferred = result.toString();
                        scan();
                    }
                });
            }
        }));
    box->addWidget(prepare = button("信任设备并启用 Wi-Fi", [this] {
                       job({{"op", "prepare"}, {"device", device()}}, [this](QJsonValue, QString err) {
                           if (err.isEmpty()) {
                               log("设备已确认 Wi-Fi 设置，可以拔线后刷新");
                           }
                       });
                   }));
    box->addWidget(connectButton = button("连接手机", [this] { connectDevice(); }));
    box->addWidget(stopDevice = button("断开蓝牙", [this] {
                       job({{"op", "disconnect"}}, [this](QJsonValue, QString err) {
                           if (!err.isEmpty()) {
                               return;
                           }
                           if (mode == "reverse") {
                               populate({});
                           }
                           log("蓝牙会话已结束，请在手机核对最新位置");
                       });
                   }));
    box->addWidget(code = new QLineEdit);
    code->setPlaceholderText("手机显示的六位蓝牙接收码");
    code->setMaxLength(6);
    code->setEchoMode(QLineEdit::Password);
    remotePage(page);
}
void Desktop::remotePage(QVBoxLayout *page) {
    auto panel = group(page, "手机遥控");
    remoteGroup = panel.frame;
    auto box = panel.box;
    box->addWidget(label("网络遥控 · 局域网与公网", "panelTitle"));
    auto ports = new QHBoxLayout;
    ports->addWidget(label("TCP 监听端口"));
    ports->addStretch();
    port = new QLineEdit(settings.value("port", 49372).toString());
    port->setAccessibleName("TCP 监听端口");
    port->setValidator(new QIntValidator(1, 65535, port));
    port->setMaximumWidth(92);
    ports->addWidget(port);
    box->addLayout(ports);
    bonjour = new Switch("通过 Bonjour 在局域网发现");
    bonjour->setMinimumHeight(24);
    bonjour->setChecked(settings.value("remote/bonjour", true).toBool());
    connect(bonjour, &QCheckBox::toggled, this, [this](bool on) { settings.setValue("remote/bonjour", on); });
    box->addWidget(bonjour);
    box->addWidget(network = button("开启网络遥控", [this] { remote("network"); }, "wifi"));
    box->addWidget(label("USB 手机连接", "panelTitle"));
    box->addWidget(usb = button("连接 USB 手机", [this] { remote("usb"); }, "cable"));
    auto actions = new QHBoxLayout;
    actions->addWidget(reveal = button("显示配对码", [this] {
                           controls();
                           if (reveal->isChecked()) {
                               backend.call({{"op", "reveal"}}, [this](QJsonValue key, QString error) {
                                   if (!error.isEmpty()) {
                                       log(error);
                                   }
                                   if (reveal->isChecked()) {
                                       remoteCode->setText(key.toString());
                                   }
                               });
                           }
                       }));
    reveal->setCheckable(true);
    actions->addWidget(button("撤销配对", [this] { remote("revoke"); }));
    box->addLayout(actions);
    box->addWidget(remoteCode = label("", "", true));
    remoteCode->setTextInteractionFlags(Qt::TextSelectableByMouse);
    box->addWidget(remoteStop = button("停止遥控", [this] { remote("stop"); }));
}
void Desktop::sessionPage(QVBoxLayout *page) {
    auto panel = group(page, "会话状态");
    summary = panel.frame;
    panel.box->addWidget(sessionTarget = label("尚未选定设备。", "panelTitle", true));
    for (QString name : {"独立真机定位", "实际位置恢复", "其他 App 的位置"}) {
        auto row = new QHBoxLayout;
        row->addWidget(label(name));
        row->addStretch();
        row->addWidget(label(name == "其他 App 的位置" ? "未观察" : "未确认", "caption"));
        panel.box->addLayout(row);
    }
    auto box = group(page, "会话回执").box;
    box->addWidget(history = new QPlainTextEdit);
    history->setReadOnly(true);
    history->document()->setMaximumBlockCount(100);
}
void Desktop::footer(QVBoxLayout *side) {
    auto frame = new QFrame;
    frame->setObjectName("footer");
    auto command = column(frame, 14, 8);
    targetRow = new QWidget;
    auto targets = new QHBoxLayout(targetRow);
    targets->setContentsMargins(0, 0, 0, 0);
    auto meta = new QVBoxLayout;
    meta->setSpacing(2);
    meta->addWidget(label("命令目标", "caption"));
    meta->addWidget(targetName = new ElidingLabel);
    targets->addLayout(meta, 1);
    targets->addWidget(button("选择设备", [this] { tabs->setCurrentIndex(1); }));
    command->addWidget(targetRow);
    command->addWidget(status = label("请选择设备", "", true));
    command->addWidget(jitter = new JitterSettings(settings));
    auto actions = new QHBoxLayout;
    actions->addWidget(apply = button("发送地图选点", [this] { send(false); }, {}, "primary"), 1);
    apply->setIconSize({16, 16});
    apply->setIcon(icon("location", Qt::white));
    actions->addWidget(clear = button("恢复原始定位", [this] { send(true); }, {}, "secondary"), 1);
    command->addLayout(actions);
    auto outer = new QHBoxLayout;
    outer->setContentsMargins(14, 0, 14, 14);
    outer->addWidget(frame);
    side->addLayout(outer);
}
