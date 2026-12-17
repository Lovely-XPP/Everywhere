#include "desktop.h"

Desktop::Desktop(QString service) : backend(service) {
    setWindowTitle("Everywhere");
    resize(1120, 720);
    setMinimumSize(800, 560);
    setCentralWidget(stack = new QStackedWidget);
    applyTheme(this);
    stack->addWidget(chooser());
    stack->addWidget(workspace());
    datum->setEnabled(false); // 默认 OpenStreetMap 使用 WGS 84，只有自定义图层才需要选择坐标系。
    connect(datum, &QComboBox::currentIndexChanged, this,
            [this] {
                map->setOffsetLayer(datum->currentData().toBool());
                if (datum->isEnabled()) settings.setValue("map/gcj", datum->currentData());
            });
    map->showFavorites = settings.value("map/favoritesVisible", true).toBool();
    connect(places, &Places::changed, this, [this] {
        favorites->setText(QString("%1 个地点").arg(map->favorites.size()));
        auto rows = places->records("recent");
        recent->setText(rows.isEmpty() ? QString("暂无记录") : rows.first().name);
        destination();
    });
    places->refresh();

    connect(devices, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index >= 0) preferred = device();
        controls();
    });
    connect(devices, &QComboBox::activated, this, [this](int index) {
        if (index >= 0 && mode == "classic") {
            connectDevice();
        }
    });
    connect(roles, &QTabBar::currentChanged, this, [this](int i) {
        if (mode == "software" || busy) {
            return;
        }
        ++epoch;
        auto next = roles->tabData(i).toString();
        job({{"op", "disconnect"}}, [this, next](QJsonValue, QString error) {
            if (error.isEmpty()) {
                enter(next);
            } else {
                QSignalBlocker block(roles);
                for (int i = 0; i < roles->count(); ++i) {
                    if (roles->tabData(i) == mode) {
                        roles->setCurrentIndex(i);
                    }
                }
            }
        });
    });
    for (auto field : {lat, lon}) {
        connect(field, &QLineEdit::textChanged, this, [this] {
            if (auto p = coords()) map->choose(*p, false);
            else map->clearDraft();
            controls();
        });
        connect(field, &QLineEdit::returnPressed, this, [this] { view->click(); });
    }
    for (auto field : {code, port}) {
        connect(field, &QLineEdit::textChanged, this, &Desktop::controls);
    }
    connect(transport, &QComboBox::currentIndexChanged, this, &Desktop::controls);
    connect(&backend, &DeviceProcess::notice, this, &Desktop::log);
    connect(&backend, &DeviceProcess::changed, this, &Desktop::controls);
    timer.setInterval(9000);
    connect(&timer, &QTimer::timeout, this, [this] {
        if (stack->currentIndex() && !pairing && mode != "central") {
            scan(true);
        }
    });
}
void Desktop::log(const QString &msg) {
    status->setText(msg);
    history->appendPlainText(QTime::currentTime().toString("HH:mm:ss") + "  " + msg);
}
std::optional<Point> Desktop::coords() const {
    return Point::parse(lat->text(), lon->text());
}
void Desktop::draft(Point point, const QString &name, bool center) {
    if (!point.valid()) {
        return;
    }
    named = Place{name, point};
    {
        QSignalBlocker a(lat), b(lon);
        lat->setText(QString::number(point.lat, 'f', 8));
        lon->setText(QString::number(point.lon, 'f', 8));
    }
    map->choose(point, center, name.isEmpty() ? .05 : .025);
    controls();
}
void Desktop::destination() {
    auto p = coords();
    save->setVisible(bool(p));
    waypoint->setVisible(bool(p));
    view->setEnabled(bool(p));
    if (!p) {
        placeTitle->setText("选择目的地");
        placeCoord->setText("点按地图，或搜索地点名称");
        return;
    }
    auto favorite = std::find_if(map->favorites.cbegin(), map->favorites.cend(),
                                 [&](const Place &r) { return r.point == *p; });
    bool saved = favorite != map->favorites.cend();
    QString name = named && named->point.near(*p, 6e-9) ? named->name : QString();
    placeTitle->setText(saved ? favorite->name : name.isEmpty() ? QString("地图选点") : name);
    placeCoord->setText(p->display());
    save->setText(saved ? "已收藏" : "收藏");
}
QJsonObject Desktop::session() const {
    auto key = device().remove('-').toCaseFolded();
    return backend.state["sessions"].toObject()[key].toObject();
}
bool Desktop::ready(bool recover) const {
    auto dev = device();
    if (!catalog.contains(dev)) {
        return false;
    }
    auto row = catalog.value(dev);
    const auto &s = backend.state;
    if (mode == "software") {
        auto link = transport->currentData().toString();
        auto current = session();
        if (current.isEmpty()) {
            return false;
        }
        const auto attached = current["transport"].toString();
        if (!attached.isEmpty()) {
            // 与 Software::run 一致，恢复沿用已打开的链路，改点不能隐式切换链路。
            if (recover) return true;
            if (link != "auto" && link != attached) return false;
            link = attached;
        }
        bool available =
            (row["usb"].toBool() && link != "Network") || (row["wifi"].toBool() && link != "USB");
        return available && (recover || !current["unknown"].toBool());
    }
    if (mode == "classic") {
        return s["classic"].toString() == dev && (recover ? s["hasTarget"].toBool() : s["ready"].toBool());
    }
    static const QRegularExpression digits("^[0-9]{6}$");
    return digits.match(code->text()).hasMatch() &&
           (mode == "reverse" ? s["reverse"].toBool() : s["central"].toString() == dev);
}
void Desktop::controls() {
    bool sw = mode == "software", classic = mode == "classic", reverse = mode == "reverse";
    // 六位接收码仅属于当前手机和蓝牙角色，不能跟随列表行号切换到其他设备。
    if (codeDevice != device()) {
        codeDevice = device();
        const QSignalBlocker block(code);
        code->clear();
    }
    bool selected = devices->currentIndex() >= 0 && !busy;
    const auto &s = backend.state;
    bool linked = !s["classic"].toString().isEmpty() || !s["central"].toString().isEmpty();
    bool broadcasting = s["reverse"].toBool(), net = s["network"].toBool(), wired = s["usb"].toBool();
    const auto row = catalog.value(device());
    title->setText(sw ? "软件模拟模式" : "蓝牙模式");
    btGroup->setVisible(!sw);
    advanced->setVisible(sw);
    transportGroup->setVisible(sw && advanced->isChecked());
    remoteGroup->setVisible(sw);
    targetRow->setVisible(!classic);
    summary->setVisible(!classic);
    deviceTitle->setText(classic ? (pairing ? "连接新 iPhone" : "iAP2 配件会话") : "目标设备");
    deviceControls->setVisible(!pairing);
    pairBox->setVisible(pairing);
    retry->setEnabled(!busy);
    hint->setText(
        classic
            ? "选择已配对的 iPhone 可检测 iAP2 握手。手机 Everywhere 的「手机扫描 Mac」可查看配件会话状态。"
        : reverse ? "先开启电脑蓝牙广播，再用手机 Everywhere 扫描并连接本机。输入手机显示的六位接收码。"
                  : "在手机 Everywhere 开启蓝牙接收，连接手机并输入六位接收码，即可更新手机 App 地图标记。");
    transport->setVisible(sw);
    wifi->setVisible(sw && transport->currentData() == "Network");
    wifi->setEnabled(!busy && !scanning);
    remoteGroup->setEnabled(!busy);
    network->setText(net ? "网络遥控已开启" : "开启网络遥控");
    network->setEnabled(!net && port->hasAcceptableInput());
    port->setEnabled(!net);
    bonjour->setEnabled(!net);
    usb->setEnabled(!wired && row["usb"].toBool());
    usb->setText(wired ? "USB 遥控已开启" : "连接 USB 手机");
    remoteStop->setVisible(net || wired);
    reveal->setVisible(net || wired);
    bool visible = (net || wired) && reveal->isChecked();
    reveal->setText(visible ? "隐藏配对码" : "显示配对码");
    remoteCode->setVisible(visible);
    if (!visible) {
        remoteCode->clear();
    }
    prepare->setVisible(sw && row["usb"].toBool());
    const bool activeLocation = sw && session()["active"].toBool();
    prepare->setEnabled(selected && row["usb"].toBool() && !activeLocation);
    prepare->setToolTip(activeLocation ? "请先恢复定位，再启用 Wi-Fi。" : QString());
    devices->setAccessibleName(classic ? "已有iPhone连接" : "目标设备");
    devices->setPlaceholderText(classic ? (catalog.isEmpty() ? "暂无设备" : "选择 iPhone") : "请选择设备");
    targetName->setText(row["name"].toString("尚未选择"));
    targetName->setToolTip(devices->currentText());
    sessionTarget->setText(row["name"].toString("尚未选定设备。"));
    destination();
    devices->setVisible(!sw);
    software->setVisible(sw && !catalog.isEmpty());
    noDevices->setVisible(sw && catalog.isEmpty());
    software->setEnabled(!busy);
    {
        QSignalBlocker block(software);
        software->setCurrentRow(sw ? devices->currentIndex() : -1);
    }
    auth->setVisible(classic);
    authBox->setVisible(classic && auth->isChecked());
    auto path = settings.value("iap2/authProvider").toString();
    reset->setVisible(!path.isEmpty());
    if (path.isEmpty()) {
        path = qEnvironmentVariable("EVERYWHERE_AUTH_PROVIDER");
    }
    provider->setText(path.isEmpty() ? QString("使用内置 MFi 认证程序") : path);
    authBox->setEnabled(!busy && !linked);
    pair->setVisible(classic);
    pair->setEnabled(!busy && !scanning && !linked);
    connectButton->setVisible(!sw && !classic);
    connectButton->setText(reverse ? "开启电脑蓝牙广播" : "连接手机");
    connectButton->setEnabled(reverse ? !busy && !broadcasting : selected && !linked);
    jitter->setVisible(classic);
    map->guide->configure(!classic && !sw);
    code->setVisible(!sw && !classic);
    stopDevice->setVisible(!sw);
    stopDevice->setText(reverse ? "停止广播" : "断开连接");
    stopDevice->setEnabled(!busy && (linked || broadcasting));
    devices->setEnabled(!catalog.isEmpty() && !busy && !linked);
    roles->setEnabled(!busy && !linked);
    refresh->setEnabled(!busy && !scanning && !linked && (!reverse || broadcasting));
    refresh->setText(scanning ? "刷新中" : "刷新");
    scanResult->setVisible(!scanResult->text().isEmpty());
    bool valid = coords().has_value(), canSend = ready();
    static const QStringList prompts = {"请选择目标设备", "等待发送地图选点", "请在地图上选择目的地",
                                        "已选择设备", "当前连接方式不可用"};
    if (prompts.contains(status->text())) {
        status->setText(row.isEmpty() ? prompts[0]
                        : !canSend    ? (sw ? prompts[4] : prompts[3])
                        : valid       ? prompts[1]
                                      : prompts[2]);
    }
    apply->setEnabled(selected && valid && canSend);
    apply->setToolTip(activeLocation && !canSend ? "请先恢复原始定位，或切回当前会话使用的连接方式。" : QString());
    clear->setEnabled(selected && ready(true));
    clear->setText(sw || classic ? "恢复原始定位" : "清除蓝牙位置");
    back->setEnabled(!busy);
}
void Desktop::enter(const QString &next) {
    ++epoch;
    pairing = false;
    mode = next;
    {
        QSignalBlocker block(roles);
        for (int i = 0; i < roles->count(); ++i) {
            if (roles->tabData(i) == mode) {
                roles->setCurrentIndex(i);
            }
        }
    }
    populate({});
    preferred.clear();
    reveal->setChecked(false);
    tabs->setCurrentIndex(1);
    scanResult->clear();
    status->setText("请选择目标设备");
    stack->setCurrentIndex(1);
    controls();
    scan();
    timer.start();
}
void Desktop::job(QJsonObject request, Reply done) {
    if (busy) {
        return;
    }
    busy = true;
    controls();
    backend.call(request, [this, done](QJsonValue result, QString error) {
        busy = false;
        if (!error.isEmpty()) {
            log(error);
        }
        if (done) {
            done(result, error);
        }
        controls();
    });
}

void Desktop::populate(const QJsonArray &list) {
    QSignalBlocker a(devices), b(software);
    // 连续刷新时保留原设备 ID，直到明确选择另一台或切换模式。名称相同也不能自动换机。
    if (preferred.isEmpty()) preferred = device();
    if (list != rows || list.size() != catalog.size()) {
        if (devices->view()->isVisible()) {
            devices->hidePopup();
        }
        devices->clear();
        software->clear();
        catalog.clear();
        rows = list;
        for (auto item : list) {
            auto row = item.toObject();
            auto id = row["id"].toString(), name = row["name"].toString();
            catalog.insert(id, row);
            QStringList links;
            if (row["usb"].toBool()) {
                links << "USB";
            }
            if (row["wifi"].toBool()) {
                links << "Wi-Fi";
            }
            auto link = links.join(" / ");
            QStringList details{name};
            if (!link.isEmpty()) {
                details << link;
            }
            if (mode == "software") {
                details << id.right(8);
                auto entry =
                    new QListWidgetItem(icon("phone"), name + "\n" + link + " · " + id.right(8), software);
                entry->setData(Qt::UserRole, id);
                entry->setToolTip(id);
            } else if (mode == "classic") {
                details << id;
            }
            devices->addDevice(name, id, details.join(" · "));
        }
        software->setFixedHeight(qBound(1, int(list.size()), 3) * 52 + 2);
    }
    int index = preferred.isEmpty() ? (list.size() == 1 && mode != "classic" ? 0 : -1) : devices->findData(preferred);
    if (index >= 0) preferred = devices->itemData(index).toString();
    if (devices->currentIndex() != index) {
        devices->setCurrentIndex(index);
    }
}
void Desktop::scan(bool automatic) {
    if (scanning || busy || closing || !backend.state["classic"].toString().isEmpty() ||
        !backend.state["central"].toString().isEmpty() ||
        (mode == "reverse" && !backend.state["reverse"].toBool())) {
        return;
    }
    scanning = true;
    controls();
    backend.call({{"op", "scan"}, {"mode", mode}}, [this, automatic, current = epoch](QJsonValue value,
                                                                                      QString error) {
        scanning = false;
        if (current != epoch) {
            controls();
            if (stack->currentIndex()) {
                scan();
            }
            return;
        }
        auto list = value["rows"].toArray();
        auto message = error.isEmpty() ? value["message"].toString() : error;
        if (!automatic) {
            QString change = list == rows ? "列表无变化 · " : "";
            scanResult->setText(error.isEmpty() ? QTime::currentTime().toString("HH:mm:ss") + " 已刷新 · " +
                                                      change + QString::number(list.size()) + " 台设备"
                                                : "刷新失败 · " + error);
        }
        populate(list);
        if (!message.isEmpty() && message != lastScan) {
            log(message);
        }
        lastScan = message;
        controls();
    });
}
void Desktop::discover() {
    if (busy || mode != "classic" || !backend.state["classic"].toString().isEmpty()) {
        return;
    }
    pairing = true;
    nearby->clear();
    nearby->hide();
    pairStatus->setText("正在搜索附近的经典蓝牙设备…");
    job({{"op", "scan"}, {"mode", "nearby"}}, [this](QJsonValue value, QString err) {
        if (!pairing) {
            return;
        }
        for (auto r : value["rows"].toArray()) {
            auto row = r.toObject();
            auto item = new QListWidgetItem(icon("phone"),
                                            row["name"].toString() + " · " + row["id"].toString(), nearby);
            item->setData(Qt::UserRole, row);
        }
        nearby->setVisible(nearby->count() > 0);
        pairStatus->setText(
            err.isEmpty()
                ? QString(nearby->count() ? "选择要配对的 iPhone。"
                                          : "未发现设备，请让 iPhone 停留在「设置 → 蓝牙」，然后重新搜索。")
                : err);
    });
}
void Desktop::connectDevice() {
    if (busy || (mode != "reverse" && device().isEmpty())) {
        return;
    }
    if (mode != "reverse") {
        log("正在连接 " + devices->currentText());
    }
    job({{"op", "connect"},
         {"device", device()},
         {"target", devices->currentText()},
         {"mode", mode},
         {"provider", settings.value("iap2/authProvider").toString()}},
        [this](QJsonValue, QString err) {
            if (!err.isEmpty()) {
                return;
            }
            if (mode == "reverse") {
                log("广播已开启，请用手机 Everywhere 扫描并连接这台电脑");
                scan();
            }
            if (mode == "central") {
                log("手机接收服务已连接");
            }
        });
}
void Desktop::remote(const QString &op) {
    reveal->setChecked(false);
    if (op == "network") {
        if (!port->hasAcceptableInput()) {
            return;
        }
        settings.setValue("port", port->text().toInt());
    }
    job({{"op", op}, {"device", device()}, {"port", port->text().toInt()}, {"bonjour", bonjour->isChecked()}},
        [this, op](QJsonValue, QString err) {
            if (err.isEmpty()) {
                log(op == "network" ? "网络遥控已开启"
                    : op == "usb"   ? "USB 遥控已开启"
                    : op == "stop"  ? "遥控已停止"
                                    : "已撤销遥控配对");
            }
        });
}
void Desktop::send(bool recover) {
    if (busy || !ready(recover)) {
        return;
    }
    // 弹窗期间仍可能收到扫描或断线事件，冻结目标、会话和发送参数并在提交前重新核对。
    auto revision = [this] {
        return mode == "software" ? session()["revision"].toString() : backend.state["link"].toString();
    };
    auto id = device(), version = revision(), name = placeTitle->text();
    int current = epoch;
    auto point = recover ? std::optional<Point>{} : coords();
    QJsonObject request{{"op", recover ? "clear" : "apply"},
                        {"device", id},
                        {"revision", version},
                        {"mode", mode},
                        {"transport", transport->currentData().toString()},
                        {"code", code->text()},
                        {"jitter", jitter->toggle->isChecked()},
                        {"radius", jitter->radius->value()}};
    if (!recover) {
        if (!point) {
            return;
        }
        request["coords"] = QJsonArray{point->lat, point->lon};
        QString text = mode == "classic" || mode == "software"
                           ? "请确认已在目标手机的「设置 → 隐私与安全性 → "
                             "定位服务」关闭定位。发送后，请重新打开手机定位服务，查看新的位置。"
                           : "本次将更新手机应用内的蓝牙位置标记。";
        text.prepend(QString("目标设备：%1\n选点：%2\n\n").arg(devices->currentText(), point->display()));
        if (!confirm(this, "发送选点前请确认", text, "我已知晓",
                     "需要恢复时，点击「" + clear->text() + "」。")) {
            return;
        }
    }
    if (current != epoch || device() != id || !ready(recover) || version != revision()) {
        log("连接已变化，请重新选择设备");
        return;
    }
    request["expires"] = QDateTime::currentMSecsSinceEpoch() + 180000;
    job(request, [this, name, point, recover](QJsonValue, QString err) {
        if (!err.isEmpty()) {
            return;
        }
        if (mode == "software") {
            log(recover ? "已收到清除模拟定位的回执，请在手机地图核对新样本。"
                        : "开发定位调用已返回，请在手机核对最新系统位置");
        } else if (mode == "classic") {
            log(recover ? "配件位置输出已结束，请在 iPhone 地图核对新的定位样本。"
                        : "选点已提交，等待手机订阅和链路回执");
        } else {
            log(recover ? "手机 App 已确认清除蓝牙位置标记" : "手机 App 已确认更新标记");
        }
        if (point) {
            places->remember("recent", {name, *point});
        }
    });
}
void Desktop::leave(bool exit) {
    if (busy || closing) {
        log("正在处理请求，请稍候");
        return;
    }
    closing = exit;
    timer.stop();
    ++epoch;
    job({{"op", "leave"}}, [this, exit](QJsonValue, QString err) {
        if (!err.isEmpty() &&
            (!exit || !confirm(this, "恢复结果未知", "无法确认设备恢复。仍退出 Everywhere？",
                               "退出 Everywhere", {}, "phone", "留在应用", true))) {
            closing = false;
            timer.start();
            return;
        }
        stack->setCurrentIndex(0);
        if (exit) {
            close();
        }
    });
}
void Desktop::closeEvent(QCloseEvent *event) {
    if (stack->currentIndex() == 0) {
        event->accept();
        return;
    }
    event->ignore();
    leave(true);
}
