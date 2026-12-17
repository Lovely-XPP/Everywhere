#include "places.h"

/// 随所属窗口调整大小，显示对话框期间覆盖父窗口。
class Backdrop final : public QWidget {
  public:
    explicit Backdrop(QDialog *dialog) : QWidget(dialog->parentWidget()->window()) {
        setObjectName("modalBackdrop");
        setAttribute(Qt::WA_StyledBackground);
        hide();
        parentWidget()->installEventFilter(this);
        dialog->installEventFilter(this);
        connect(dialog, &QObject::destroyed, this, &QObject::deleteLater);
    }
    bool eventFilter(QObject *o, QEvent *e) override {
        if (o == parentWidget()) {
            if (e->type() == QEvent::Resize) {
                setGeometry(parentWidget()->rect());
            }
        } else if (e->type() == QEvent::Show) {
            setGeometry(parentWidget()->rect());
            show();
            raise();
            if (auto dialog = qobject_cast<QDialog *>(o); dialog && !dialog->isWindow()) dialog->raise();
        } else if (e->type() == QEvent::Hide) {
            hide();
        }
        return false;
    }
};
static void configure(QDialog *dialog, const QString &title) {
    dialog->setWindowTitle(title);
    if (dialog->isWindow()) {
        dialog->setWindowModality(Qt::ApplicationModal);
        dialog->setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    }
    new Backdrop(dialog);
}
class Modal : public QDialog {
    QWidget *host = nullptr, *heading;
    QSize preferred;

    // Android 返回键只取消最上层表单，不退出 Activity，也不触发默认的保存按钮。
    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Back) {
            event->accept();
            reject();
            return;
        }
        QDialog::keyPressEvent(event);
    }

    // 始终在宿主的可见区域内居中，不沿用旧屏幕的坐标。
    void fitMobile() {
        const int height = visibleInputHeight(host);
        const int gap = height < 320 ? 6 : 12;
        const int w = qMin(preferred.width(), qMax(1, host->width() - 2 * gap));
        const int room = qMax(1, height - 2 * gap);
        // 地点簿留出可滚动的列表，短表单只占标题、输入项和操作按钮所需的高度。
        const bool form = preferred.height() < 0;
        heading->setVisible(room >= (form ? 210 : 290));
        const int h = qMin(room, form ? qMax(shell->totalHeightForWidth(w), sizeHint().height())
                                      : preferred.height());
        const QPoint topLeft((host->width() - w) / 2, (height - h) / 2);
        setGeometry(QRect(isWindow() ? host->mapToGlobal(topLeft) : topLeft, QSize(w, h)));
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == host && event->type() == QEvent::Resize) fitMobile();
        return QDialog::eventFilter(object, event);
    }

  public:
    QVBoxLayout *shell, *body;
    Modal(QWidget *parent, const QString &title, const QString &image) : QDialog(parent) {
        // Android 预测性返回由 Activity 主窗口接收。使用同窗遮罩，避免独立原生窗口绕过 Qt 的按键处理。
        if (parent->window()->property("inlineDialogs").toBool()) {
            setParent(parent->window(), Qt::Widget);
            setAttribute(Qt::WA_StyledBackground);
            setFocusPolicy(Qt::StrongFocus);
        }
        configure(this, title);
        setObjectName("consoleDialog");
        setMinimumWidth(390);
        resize(440, 200);
        shell = column(this, 20, 16);
        shell->setContentsMargins(20, 20, 20, 18);
        heading = new QWidget;
        auto header = new QHBoxLayout(heading);
        header->setContentsMargins(0, 0, 0, 0);
        header->setSpacing(11);
        header->addWidget(symbol(image, 38, Qt::white, true));
        header->addWidget(label(title, "dialogTitle", true), 1);
        shell->addWidget(heading);
        auto panel = new QFrame;
        panel->setObjectName("dialogPanel");
        body = column(panel, 15, 10);
        body->setContentsMargins(15, 14, 15, 14);
        shell->addWidget(panel, 1);
    }
    void adaptToPhone(QSize size) {
        host = parentWidget()->window();
        while (host->parentWidget()) host = host->parentWidget()->window();
        preferred = size;
        setMinimumSize(0, 0);
        shell->setSizeConstraint(QLayout::SetNoConstraint);
        shell->setContentsMargins(12, 10, 12, 10);
        shell->setSpacing(8);
        body->setContentsMargins(10, 8, 10, 8);
        body->setSpacing(8);
        for (auto button : findChildren<QPushButton *>()) button->setMinimumHeight(40);
        host->installEventFilter(this);
        auto keyboard = QGuiApplication::inputMethod();
        connect(keyboard, &QInputMethod::keyboardRectangleChanged, this, &Modal::fitMobile, Qt::QueuedConnection);
        connect(keyboard, &QInputMethod::visibleChanged, this, &Modal::fitMobile, Qt::QueuedConnection);
        fitMobile();
    }
    QPushButton *actions(const QString &ok, const QString &cancel = "取消", bool defaultCancel = false,
                         bool destructive = false) {
        auto row = new QHBoxLayout;
        row->setSpacing(8);
        row->addStretch();
        auto no = button(cancel, [this] { reject(); }, {}, "dialogCancel");
        auto yes = button(ok, [this] { accept(); }, {}, destructive ? "dialogDestructive" : "dialogPrimary");
        for (auto w : {no, yes}) {
            w->setAutoDefault(false);
            row->addWidget(w);
        }
        (defaultCancel ? no : yes)->setDefault(true);
        if (defaultCancel) {
            no->setFocus();
        }
        shell->addLayout(row);
        return yes;
    }
    bool run() {
        if (!isWindow()) adaptToPhone({440, -1});
        else resize(width(), sizeHint().height());
        return exec() == Accepted;
    }
};
QString prompt(QWidget *parent, const QString &title, const QString &caption, const QString &action,
               const QString &image, const QString &value) {
    Modal d(parent, title, image);
    auto field = new QLineEdit(value);
    field->setObjectName("dialogField");
    field->setAccessibleName(caption);
    auto heading = label(caption, "panelTitle", true);
    heading->setBuddy(field);
    d.body->addWidget(heading);
    d.body->addWidget(field);
    auto ok = d.actions(action);
    QObject::connect(field, &QLineEdit::textChanged, ok,
                     [ok](const QString &s) { ok->setEnabled(!s.trimmed().isEmpty()); });
    ok->setEnabled(!value.trimmed().isEmpty());
    field->selectAll();
    field->setFocus();
    return d.run() ? field->text().trimmed() : QString();
}
bool confirm(QWidget *parent, const QString &title, const QString &message, const QString &action,
             const QString &detail, const QString &image, const QString &cancel, bool destructive) {
    Modal d(parent, title, image);
    d.body->addWidget(label(message, "dialogMessage", true));
    if (!detail.isEmpty()) {
        d.body->addWidget(label(detail, "muted", true));
    }
    d.actions(action, cancel, true, destructive);
    return d.run();
}
QString chooseProgram(QWidget *parent) {
    QFileDialog d(parent);
    d.setOption(QFileDialog::DontUseNativeDialog);
    configure(&d, "选择外部认证程序");
    d.setObjectName("programPicker");
    d.setFileMode(QFileDialog::ExistingFile);
    d.setAcceptMode(QFileDialog::AcceptOpen);
    d.setViewMode(QFileDialog::Detail);
    d.setNameFilter("所有文件 (*)");
    d.setLabelText(QFileDialog::LookIn, "位置");
    d.setLabelText(QFileDialog::FileName, "文件名");
    d.setLabelText(QFileDialog::FileType, "文件类型");
    d.setLabelText(QFileDialog::Accept, "选择程序");
    d.setLabelText(QFileDialog::Reject, "取消");
    d.resize(680, 440);
    return d.exec() == QDialog::Accepted ? d.selectedFiles().value(0) : QString();
}
Dropdown *datumPicker(const QString &title) {
    auto w = new Dropdown(title, "map");
    w->addItem("WGS 84", false);
    w->addItem("GCJ-02（大陆偏移底图）", true);
    w->setAccessibleDescription("按图层提供方的坐标系显示。手输和发送均使用 WGS 84。");
    return w;
}
void Places::layers(QWidget *anchor, Dropdown *datum) {
    QMenu menu(owner);
    for (int i = 0; i < datum->count(); ++i) {
        auto a = menu.addAction(datum->itemText(i));
        a->setCheckable(true);
        a->setEnabled(datum->isEnabled() || i == 0);
        a->setChecked(i == datum->currentIndex());
        connect(a, &QAction::triggered, datum, [datum, i] { datum->setCurrentIndex(i); });
    }
    menu.addSeparator();
    auto pins = menu.addAction("在地图上显示收藏");
    pins->setCheckable(true);
    pins->setChecked(map->showFavorites);
    menu.addSeparator();
    menu.addAction("刷新当前地图", map, &MapView::refresh);
    auto osm = menu.addAction("OpenStreetMap"), custom = menu.addAction("自定义 HTTPS 图层…");
    auto selected = menu.exec(anchor->mapToGlobal(QPoint(0, anchor->height())));
    if (selected == pins) {
        map->showFavorites = pins->isChecked();
        settings.setValue("map/favoritesVisible", map->showFavorites);
        map->update();
    }
    if (selected == osm) {
        datum->setEnabled(false);
        datum->setCurrentIndex(0);
        map->layer(MapView::osm, "© OpenStreetMap contributors");
    }
    if (selected != custom) {
        return;
    }
    Modal d(owner, "自定义地图图层", "layers");
    auto url = new QLineEdit, credit = new QLineEdit;
    url->setAccessibleName("XYZ 图层地址");
    url->setPlaceholderText("https://…/{z}/{x}/{y}.png");
    credit->setAccessibleName("地图提供方署名");
    auto type = datumPicker("底图坐标系");
    type->setCurrentIndex(settings.value("map/gcj", false).toBool() ? 1 : 0);
    d.body->addWidget(label("XYZ 图层地址", "panelTitle"));
    d.body->addWidget(url);
    d.body->addWidget(
        label("HTTPS 地址须包含 {z}、{x}、{y}。请按图层提供方的说明选择底图坐标系。", "caption", true));
    d.body->addWidget(type);
    d.body->addWidget(label("地图提供方署名", "panelTitle"));
    d.body->addWidget(credit);
    auto ok = d.actions("应用图层");
    ok->setEnabled(false);
    for (auto field : {url, credit}) {
        field->setObjectName("dialogField");
        connect(field, &QLineEdit::textChanged, &d, [url, credit, ok] {
            auto s = url->text().trimmed();
            bool valid = !credit->text().trimmed().isEmpty();
            for (auto key : {"{x}", "{y}", "{z}"}) {
                valid &= s.contains(key);
                s.replace(key, "1");
            }
            QUrl u(s);
            ok->setEnabled(valid && !s.contains('{') && !s.contains('}') && u.isValid() &&
                           u.scheme() == "https" && !u.host().isEmpty());
        });
    }
    url->setFocus();
    if (d.run()) {
        const auto source = url->text().trimmed();
        map->layer(source, credit->text().trimmed());
        datum->setEnabled(source != MapView::osm);
        datum->setCurrentIndex(datum->isEnabled() ? type->currentIndex() : 0);
        map->setOffsetLayer(datum->currentData().toBool());
    }
}

Places::Places(QWidget *owner, QSettings &settings, MapView *map)
    : owner(owner), settings(settings), map(map) {
}
QList<Place> Places::records(const QString &key) const {
    QList<Place> result;
    auto rows = QJsonDocument::fromJson(settings.value(key).toString().toUtf8()).array();
    for (auto v : rows) {
        auto r = v.toArray();
        if (r.size() != 3 || !r[0].isString() || !r[1].isDouble() || !r[2].isDouble()) {
            continue;
        }
        Point point{r[1].toDouble(), r[2].toDouble()};
        if (point.valid()) {
            result.append({r[0].toString(), point});
        }
    }
    return result;
}
void Places::refresh() {
    map->favorites = records("favorites");
    map->update();
    emit changed();
}
void Places::store(const QString &key, const QList<Place> &rows) {
    QJsonArray a;
    for (const auto &r : rows) {
        a.append(QJsonArray{r.name, r.point.lat, r.point.lon});
    }
    settings.setValue(key, QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)));
    refresh();
}
void Places::remember(const QString &key, const Place &place) {
    auto rows = records(key);
    rows.removeIf([&](const Place &r) { return r.point == place.point; });
    rows.prepend(place);
    if (key == "recent" && rows.size() > 100) {
        rows.resize(100);
    }
    store(key, rows);
}
void Places::save(Place place, QWidget *parent) {
    place.name = prompt(parent ? parent : owner, "收藏名称", "地点名称", "保存", "bookmark", place.name);
    if (!place.name.isEmpty()) {
        remember("favorites", place);
    }
}

class PlaceBrowser final : public Modal {
    Places &places;
    QNetworkReply *reply = nullptr;
    QTabBar *tabs;
    QWidget *entry;
    QLineEdit *query;
    QPushButton *submit, *clear;
    QLabel *empty;
    QListWidget *items;
    QList<Place> rows;
    QString key() const { return tabs->tabData(tabs->currentIndex()).toString(); }
    void cancel() {
        if (auto old = std::exchange(reply, nullptr)) {
            old->abort();
        }
    }
    void populate(const QList<Place> &data) {
        rows = data;
        items->clear();
        auto image = icon(key() == "search" ? "location" : key() == "favorites" ? "bookmark" : "clock");
        for (const auto &place : std::as_const(rows)) {
            auto summary = place.name + "\n" + place.point.display();
            auto item = new QListWidgetItem(image, summary, items);
            item->setToolTip(summary);
        }
        items->setVisible(!rows.isEmpty());
        empty->setVisible(rows.isEmpty());
        clear->setVisible(key() == "recent" && !rows.isEmpty());
    }
    void refresh() {
        cancel();
        bool search = key() == "search";
        entry->setVisible(search);
        submit->setEnabled(!query->text().trimmed().isEmpty());
        populate(search ? QList<Place>{} : places.records(key()));
        empty->setText(search                 ? "输入地名或地址，搜索地图上的地点。"
                       : key() == "favorites" ? "在地图上选点，点“收藏”并为地点命名。"
                                              : "提交过的地点会出现在这里。");
    }
    void search() {
        auto text = query->text().trimmed();
        if (text.isEmpty() || reply) {
            return;
        }
        auto &last = places.map->lastQuery;
        if (last.isValid() && last.elapsed() < 1000) {
            empty->setText("请稍候再搜索。");
            return;
        }
        last.start();
        populate({});
        empty->setText("正在搜索…");
        auto url = QUrl::fromEncoded("https://nominatim.openstreetmap.org/search?q=" +
                                     QUrl::toPercentEncoding(text) + "&format=jsonv2&limit=7");
        reply = places.map->network.get(MapView::request(url));
        connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
        connect(reply, &QNetworkReply::finished, this, [this, r = reply] {
            if (r != reply) {
                return;
            }
            reply = nullptr;
            if (r->error() != QNetworkReply::NoError) {
                int code = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (code == 429) {
                    empty->setText("搜索请求过于频繁，请稍后重试。");
                } else if (code) {
                    empty->setText(QString("地点服务返回 HTTP %1，请稍后重试。").arg(code));
                } else if (r->error() == QNetworkReply::TimeoutError) {
                    empty->setText("搜索超时，请检查网络后重试。");
                } else {
                    empty->setText("无法连接地点服务 · " + r->errorString());
                }
                return;
            }
            auto doc = QJsonDocument::fromJson(r->readAll());
            QList<Place> results;
            for (auto value : doc.array()) {
                auto row = value.toObject();
                auto name = row["display_name"].toString();
                auto p = Point::parse(row["lat"].toVariant().toString(), row["lon"].toVariant().toString());
                if (p && !name.trimmed().isEmpty()) {
                    results.append({name, *p});
                }
            }
            populate(results);
            if (!doc.isArray() || (!doc.array().isEmpty() && rows.isEmpty())) {
                empty->setText("无法读取搜索结果，请重试。");
            } else if (rows.isEmpty()) {
                empty->setText("未找到地点，请更换关键词。");
            }
        });
    }
    void choose(QListWidgetItem *item) {
        if (!isVisible() || !item) {
            return;
        }
        const auto place = rows.at(items->row(item));
        emit places.chosen(place.point, place.name);
        accept();
    }
    void manage(QPoint pos) {
        auto item = items->itemAt(pos);
        if (!item || key() != "favorites") {
            return;
        }
        auto place = rows.at(items->row(item));
        QMenu menu(this);
        auto rename = menu.addAction("重命名"), remove = menu.addAction("移除收藏");
        auto action = menu.exec(items->viewport()->mapToGlobal(pos));
        if (action == rename) {
            places.save(place, this);
        }
        if (action == remove) {
            rows.removeIf([&](const Place &r) { return r.point == place.point; });
            places.store("favorites", rows);
        }
        refresh();
    }

  public:
    PlaceBrowser(Places &places, const QString &initial, bool mobile)
        : Modal(places.owner, "地点簿", "map"), places(places) {
        setAttribute(Qt::WA_DeleteOnClose);
        if (!mobile) {
            resize(460, 450);
            setMinimumSize(420, 380);
        }
        tabs = segment(
            body,
            {{"搜索", "search", "search"}, {"收藏", "bookmark", "favorites"}, {"最近", "clock", "recent"}});
        entry = new QWidget;
        auto row = new QHBoxLayout(entry);
        row->setContentsMargins(0, 0, 0, 0);
        query = new QLineEdit;
        query->setAccessibleName("搜索地点");
        query->setPlaceholderText("地点、地址或地标");
        submit = button("搜索", [this] { search(); });
        row->addWidget(query, 1);
        row->addWidget(submit);
        body->addWidget(entry);
        empty = label("", "muted", true);
        empty->setAlignment(Qt::AlignCenter);
        body->addWidget(empty, 1);
        items = new QListWidget;
        items->setAccessibleName("地点列表");
        items->setTextElideMode(Qt::ElideRight);
        items->setContextMenuPolicy(Qt::CustomContextMenu);
        body->addWidget(items, 1);
        connect(items, &QListWidget::itemClicked, this, &PlaceBrowser::choose);
        connect(items, &QListWidget::itemActivated, this, &PlaceBrowser::choose);
        connect(items, &QListWidget::customContextMenuRequested, this, &PlaceBrowser::manage);
        clear = button(
            "清空最近使用",
            [this] {
                if (confirm(this, "清空最近使用", "清空本机最近使用的地点？", "清空记录", {}, "clock", "取消",
                            true)) {
                    this->places.settings.remove("recent");
                    this->places.refresh();
                    refresh();
                }
            },
            {}, "dialogQuiet");
        auto footer = new QHBoxLayout;
        footer->addWidget(clear);
        footer->addStretch();
        footer->addWidget(button("关闭", [this] { reject(); }, {}, "dialogCancel"));
        shell->addLayout(footer);
        for (auto control : findChildren<QPushButton *>()) {
            control->setAutoDefault(false);
        }
        tabs->setCurrentIndex(initial == "search" ? 0 : initial == "favorites" ? 1 : 2);
        connect(tabs, &QTabBar::currentChanged, this, &PlaceBrowser::refresh);
        connect(query, &QLineEdit::returnPressed, this, &PlaceBrowser::search);
        connect(query, &QLineEdit::textChanged, this, &PlaceBrowser::refresh);
        connect(this, &QDialog::finished, this, &PlaceBrowser::cancel);
        refresh();
        if (mobile) {
            query->setMinimumHeight(40);
            items->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            items->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
            QScroller::grabGesture(items->viewport(), QScroller::TouchGesture);
            adaptToPhone({460, 450});
        }
        if (initial == "search") {
            query->setFocus();
        }
    }
};
void Places::browse(const QString &key, bool mobile) {
    auto dialog = new PlaceBrowser(*this, key, mobile);
    dialog->show();
}
