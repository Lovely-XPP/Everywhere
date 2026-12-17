#include "widgets.h"
#include "symbols.inc"

static bool dark() {
    return QApplication::palette().color(QPalette::Window).lightness() < 128;
}

static void refreshTheme(QWidget *root) {
    QFile file(":/console.qss");
    if (!file.open(QIODevice::ReadOnly)) {
        qFatal("Missing console.qss");
    }
    QString css = QString::fromUtf8(file.readAll());
    const QStringList names = {"wash", "workspace", "surface", "inset", "ink", "muted", "border", "track"};
    const QStringList colors = dark() ? QStringList{"#292546", "#14182b", "#232840", "#30344d",
                                                    "#f3f2fa", "#b7bacf", "#3f435c", "#303248"}
                                      : QStringList{"#e4e6ff", "#f7f7ff", "#ffffff", "#eff0fc",
                                                    "#242437", "#626476", "#dcdde8", "#e3e4ef"};
    for (int i = 0; i < names.size(); ++i) {
        css.replace("@" + names[i], colors[i]);
    }
    css.replace("@glassCard", dark() ? "rgba(56,63,89,147)" : "rgba(255,255,255,148)");
    css.replace("@glassBar", dark() ? "rgba(49,55,80,207)" : "rgba(255,255,255,200)");
    css.replace("@glassLine", dark() ? "rgba(255,255,255,27)" : "rgba(67,77,125,26)");
    css.replace("@glassTrack", dark() ? "rgba(9,13,29,93)" : "rgba(77,84,135,23)");
    css.replace("@accent", dark() ? "#c5baff" : "#5346bf");
    root->setStyleSheet(css);
}

// 带样式表的控件会保留局部调色板，需在应用调色板变化时为整个窗口重新生成样式。
class ThemeWatcher final : public QObject {
  public:
    explicit ThemeWatcher(QWidget *window) : QObject(window) { window->installEventFilter(this); }

  private:
    bool eventFilter(QObject *target, QEvent *event) override {
        if (event->type() == QEvent::ApplicationPaletteChange) {
            refreshTheme(static_cast<QWidget *>(target));
        }
        return false;
    }
};

void applyTheme(QWidget *root) {
    new ThemeWatcher(root);
    refreshTheme(root);
}

void drawSymbol(QPainter &p, QRectF box, const QString &name, QColor tint) {
    p.save();
    p.translate(box.topLeft());
    p.scale(box.width() / 24, box.height() / 24);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(tint, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    for (const auto &line : paths.value(name)) {
        p.drawPolyline(line);
        if (name == "location") {
            p.setBrush(tint);
            p.drawPolygon(line);
        }
    }
    if (name == "sidebar") {
        p.drawRoundedRect(QRectF(2, 4, 20, 16), 3, 3);
        p.drawLine(QPointF(14, 4), QPointF(14, 20));
    } else if (name == "radio") {
        for (int r : {6, 10}) {
            for (int start : {-45, 135}) {
                p.drawArc(QRect(12 - r, 10 - r, 2 * r, 2 * r), start * 16, 90 * 16);
            }
        }
        p.setBrush(tint);
        p.drawEllipse(QPointF(12, 10), 1.5, 1.5);
    } else if (name == "wifi") {
        for (int r : {6, 11, 16}) {
            p.drawArc(QRect(12 - r, 20 - r, 2 * r, 2 * r), 48 * 16, 84 * 16);
        }
        p.setBrush(tint);
        p.drawEllipse(QPointF(12, 20), 1.4, 1.4);
    } else if (name == "search") {
        p.drawEllipse(QRectF(3, 3, 14, 14));
    } else if (name == "clock") {
        p.drawEllipse(QRectF(3, 3, 18, 18));
    } else if (name == "refresh") {
        p.drawArc(QRectF(4, 4, 16, 16), 55 * 16, 310 * 16);
    }
    p.restore();
}

class SymbolEngine final : public QIconEngine {
    QString name;
    QColor tint;

  public:
    SymbolEngine(QString name, QColor tint) : name(name), tint(tint) {}
    QIconEngine *clone() const override { return new SymbolEngine(name, tint); }
    void paint(QPainter *p, const QRect &r, QIcon::Mode mode, QIcon::State) override {
        QColor color = tint.isValid() ? tint : QColor(dark() ? "#c7c9df" : "#616178");
        drawSymbol(*p, r, name, mode == QIcon::Disabled ? QColor("#9293a5") : color);
    }
    QPixmap pixmap(const QSize &sz, QIcon::Mode mode, QIcon::State state) override {
        QPixmap pm(sz);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, pm.rect(), mode, state);
        p.end();
        return pm;
    }
};

QIcon icon(const QString &name, QColor tint) {
    return QIcon(new SymbolEngine(name, tint));
}

QWidget *symbol(const QString &name, int size, QColor tint, bool badge) {
    class Symbol final : public QWidget {
      public:
        QString name;
        QColor tint;
        bool badge;
        void paintEvent(QPaintEvent *) override {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing);
            QRectF r(rect());
            if (badge) {
                QLinearGradient g(r.topLeft(), r.bottomRight());
                g.setColorAt(0, QColor("#8172e6"));
                g.setColorAt(1, QColor("#513dbd"));
                p.setBrush(g);
                p.setPen(Qt::NoPen);
                p.drawRoundedRect(r, 9, 9);
                r.adjust(7, 7, -7, -7);
            }
            drawSymbol(p, r, name, tint.isValid() ? tint : QColor(dark() ? "#f0eff9" : "#53536a"));
        }
    };
    auto w = new Symbol;
    w->name = name;
    w->tint = tint;
    w->badge = badge;
    w->setFixedSize(size, size);
    w->setAttribute(Qt::WA_TransparentForMouseEvents);
    return w;
}

QLabel *label(const QString &text, const QString &role, bool wrap) {
    auto w = new QLabel(text);
    w->setTextFormat(Qt::PlainText);
    w->setObjectName(role);
    w->setWordWrap(wrap);
    return w;
}
QPushButton *button(const QString &text, std::function<void()> action, const QString &image,
                    const QString &role) {
    auto w = new QPushButton(text);
    w->setCursor(Qt::PointingHandCursor);
    w->setObjectName(role);
    if (!image.isEmpty()) {
        w->setIconSize({16, 16});
        w->setIcon(icon(image));
    }
    QObject::connect(w, &QPushButton::clicked, w, std::move(action));
    return w;
}
QVBoxLayout *column(QWidget *parent, int margin, int spacing) {
    auto box = new QVBoxLayout(parent);
    box->setContentsMargins(margin, margin, margin, margin);
    box->setSpacing(spacing);
    return box;
}
QScrollArea *scrollPage(QWidget *page) {
    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(page);
    page->setAutoFillBackground(false);
    scroll->viewport()->setAutoFillBackground(false);
    return scroll;
}
int visibleInputHeight(const QWidget *window) {
    auto keyboard = QGuiApplication::inputMethod();
    if (!keyboard->isVisible()) return window->height();
    const auto keys = keyboard->keyboardRectangle();
    if (keys.isEmpty()) return window->height() / 2;
    // 部分 Android Qt 版本返回物理像素。只有宽度匹配物理窗口时才换算，避免重复缩放。
    const qreal ratio = window->devicePixelRatioF();
    const bool physical = keys.width() > window->width() + 1 && qAbs(keys.width() / ratio - window->width()) <= 1;
    return qBound(0, qRound(keys.top() / (physical ? ratio : 1.)), window->height());
}
Panel group(QVBoxLayout *parent, const QString &title) {
    auto frame = new QFrame;
    frame->setObjectName("panel");
    auto box = column(frame, 16, 10);
    auto heading = label(title, "panelTitle");
    box->addWidget(heading);
    parent->addWidget(frame);
    return {frame, box, heading};
}

class Segments final : public QTabBar {
    QSize tabSizeHint(int) const override { return {80, 32}; }
    void paintEvent(QPaintEvent *) override {
        QStylePainter p(this);
        for (int i = 0; i < count(); ++i) {
            QStyleOptionTab opt;
            initStyleOption(&opt, i);
            p.drawControl(QStyle::CE_TabBarTabShape, opt);
            bool selected = i == currentIndex();
            auto f = font();
            f.setWeight(selected ? QFont::DemiBold : QFont::Normal);
            p.setFont(f);
            p.setPen(QColor(selected ? (dark() ? "#c5baff" : "#5346bf") : (dark() ? "#bbbed0" : "#616377")));
            if (!isEnabled()) {
                p.setOpacity(.55);
            }
            int width = p.fontMetrics().horizontalAdvance(tabText(i));
            auto rect = tabRect(i);
            int x = rect.center().x() - (width + 20) / 2;
            tabIcon(i).paint(&p, QRect(x, rect.center().y() - 7, 15, 15));
            p.drawText(QRect(x + 20, rect.y(), width + 2, rect.height()), Qt::AlignVCenter, tabText(i));
            p.setOpacity(1);
            if (selected && hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange)) {
                p.setBrush(Qt::NoBrush);
                p.setPen(QColor("#8174cd"));
                p.drawRoundedRect(rect.adjusted(1, 1, -1, -1), 8, 8);
            }
        }
    }
};
QTabBar *segment(QVBoxLayout *parent, std::initializer_list<Tab> tabs) {
    auto frame = new QFrame;
    frame->setObjectName("segments");
    auto bar = new Segments;
    bar->setExpanding(true);
    bar->setDrawBase(false);
    bar->setUsesScrollButtons(false);
    bar->setIconSize({15, 15});
    bar->setCursor(Qt::PointingHandCursor);
    for (const auto &t : tabs) {
        bar->setTabData(bar->addTab(icon(t.image), t.text), t.key);
    }
    column(frame, 3, 0)->addWidget(bar);
    parent->addWidget(frame);
    return bar;
}
ElidingLabel::ElidingLabel(const QString &role) {
    setObjectName(role);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    setTextFormat(Qt::PlainText);
}
void ElidingLabel::setText(const QString &value) {
    QLabel::setText(value);
    setToolTip(value);
}
void ElidingLabel::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setPen(palette().color(QPalette::WindowText));
    auto r = contentsRect();
    p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter,
               fontMetrics().elidedText(text(), Qt::ElideRight, r.width()));
}
void Switch::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) {
        p.setOpacity(.5);
    }
    p.setPen(QColor(dark() ? "#f3f2fa" : "#242437"));
    p.drawText(rect().adjusted(0, 0, -40, 0), Qt::AlignLeft | Qt::AlignVCenter, text());
    QRectF box(width() - 33, (height() - 19) / 2., 32, 19);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(isChecked() ? "#6756ca" : "#828395"));
    p.drawRoundedRect(box, 9.5, 9.5);
    p.setBrush(Qt::white);
    p.drawEllipse(QRectF(box.x() + (isChecked() ? 16 : 3), box.y() + 3, 13, 13));
    if (hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange)) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QColor("#8174cd"));
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 4, 4);
    }
}
void Destination::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QRectF r(rect());
    QPainterPath path;
    path.addRoundedRect(r, 20, 20);
    p.setClipPath(path);
    QLinearGradient g(r.topLeft(), r.topRight());
    g.setColorAt(0, QColor("#17133b"));
    g.setColorAt(.5, QColor("#2b1f63"));
    g.setColorAt(1, QColor("#523dbd"));
    p.fillPath(path, g);
    QPointF c(r.width() * .89, r.height() * .72);
    double radius = qMin(r.width() * .21, r.height() * .6);
    p.setPen(QPen(QColor(255, 255, 255, 36), .8));
    for (int i = 1; i < 6; ++i) {
        p.drawEllipse(c, radius * i / 3, radius * i / 3);
    }
    p.setPen(QPen(QColor(255, 255, 255, 64), 1, Qt::DotLine));
    p.drawLine(QPointF(c.x(), 0), QPointF(c.x(), r.height()));
    p.drawLine(QPointF(r.width() * .64, c.y()), QPointF(r.right(), c.y()));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#ff962e"));
    p.drawEllipse(c, 3., 3.);
}

JitterSettings::JitterSettings(QSettings &settings, bool mobile) {
    auto box = column(this, 0, 10);
    toggle = new Switch("精度随机抖动");
    toggle->setMinimumHeight(mobile ? 42 : 24);
    toggle->setMinimumWidth(toggle->fontMetrics().horizontalAdvance(toggle->text()) + 44);
    toggle->setChecked(settings.value("iap2/jitterEnabled", false).toBool());
    radius = new QDoubleSpinBox;
    radius->setDecimals(2);
    radius->setRange(0, 20015114);
    radius->setSingleStep(.5);
    radius->setSuffix(" m");
    radius->setAccessibleName("随机抖动半径（米）");
    bool ok;
    auto v = settings.value("iap2/jitterRadiusMeters", 2.).toDouble(&ok);
    radius->setValue(ok && v >= 0 && v <= radius->maximum() ? v : 2.);
    connect(toggle, &QCheckBox::toggled, &settings,
            [&settings](bool on) { settings.setValue("iap2/jitterEnabled", on); });
    connect(radius, &QDoubleSpinBox::valueChanged, &settings,
            [&settings](double v) { settings.setValue("iap2/jitterRadiusMeters", v); });
    box->addWidget(toggle);
    auto row = new QHBoxLayout;
    box->addLayout(row);
    row->addWidget(label("抖动半径"));
    row->addStretch();
    QWidget *editor = radius;
    if (mobile) {
        // 触屏使用独立的加减按钮，步长、范围和手动输入仍由同一个数值框管理。
        editor = new QWidget;
        auto controls = new QHBoxLayout(editor);
        controls->setContentsMargins(0, 0, 0, 0);
        controls->setSpacing(6);
        auto stepButton = [this](int delta) {
            auto step = button(delta > 0 ? "+" : "−", [this, delta] { radius->stepBy(delta); }, {}, "secondary");
            step->setAccessibleName(delta > 0 ? "增大抖动半径" : "减小抖动半径");
            step->setFixedSize(40, 42);
            return step;
        };
        radius->setButtonSymbols(QAbstractSpinBox::NoButtons);
        radius->setObjectName("mobileRadius");
        radius->setAlignment(Qt::AlignCenter);
        radius->setMinimumHeight(42);
        radius->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        editor->setMaximumWidth(214);
        controls->addWidget(stepButton(-1));
        controls->addWidget(radius, 1);
        controls->addWidget(stepButton(1));
    }
    row->addWidget(editor, mobile ? 1 : 0);
    editor->setEnabled(toggle->isChecked());
    connect(toggle, &QCheckBox::toggled, editor, &QWidget::setEnabled);
    setToolTip("下次发送位置时生效；关闭后发送原选点。");
}

namespace {
constexpr int TitleRole = Qt::UserRole + 1, DetailRole = Qt::UserRole + 2;
class DropdownRows final : public QStyledItemDelegate {
    Dropdown *field;
    static QString title(const QModelIndex &index) {
        return index.data(TitleRole).isValid() ? index.data(TitleRole).toString() : index.data().toString();
    }

  public:
    explicit DropdownRows(Dropdown *w) : QStyledItemDelegate(w), field(w) {}
    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &index) const override {
        QFontMetrics m(opt.font);
        auto detail = index.data(DetailRole).toString();
        return {qMax(m.horizontalAdvance(title(index)), m.horizontalAdvance(detail)) + 56,
                detail.isEmpty() ? 34 : 48};
    }
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        bool chosen = index.row() == field->currentIndex(),
             active = opt.state.testAnyFlags(QStyle::State_Selected | QStyle::State_MouseOver);
        auto box = opt.rect.adjusted(3, 1, -3, -1);
        if (active || chosen) {
            p->setBrush(QColor(active ? (dark() ? "#40395e" : "#ebe8fb") : (dark() ? "#303049" : "#f5f3fc")));
            p->setPen(Qt::NoPen);
            p->drawRoundedRect(box, 7, 7);
        }
        QString detail = index.data(DetailRole).toString();
        auto area = box.adjusted(10, 0, -30, 0);
        auto font = opt.font;
        font.setPixelSize(13);
        font.setWeight(chosen ? QFont::DemiBold : QFont::Medium);
        p->setFont(font);
        p->setPen(QColor(dark() ? "#f1f0fa" : "#28253d"));
        auto line = detail.isEmpty() ? area : QRect(area.x(), area.y() + 4, area.width(), 21);
        p->drawText(line, Qt::AlignVCenter,
                    p->fontMetrics().elidedText(title(index), Qt::ElideMiddle, line.width()));
        if (!detail.isEmpty()) {
            font.setWeight(QFont::Normal);
            font.setPixelSize(11);
            p->setFont(font);
            p->setPen(QColor(dark() ? "#bbb8d1" : "#676378"));
            line = QRect(area.x(), line.bottom(), area.width(), 18);
            p->drawText(line, Qt::AlignVCenter,
                        p->fontMetrics().elidedText(detail, Qt::ElideMiddle, line.width()));
        }
        if (chosen) {
            drawSymbol(*p, QRectF(box.right() - 22, box.center().y() - 7, 15, 15), "check",
                       QColor(dark() ? "#b0a3ff" : "#6653be"));
        }
        p->restore();
    }
};
} // namespace
Dropdown::Dropdown(const QString &title, const QString &image) : image(image) {
    setAccessibleName(title);
    setFixedHeight(46);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    setCursor(Qt::PointingHandCursor);
    auto list = new QListView;
    list->setObjectName("dropdownOptions");
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setMouseTracking(true);
    setView(list);
    list->window()->setObjectName("dropdownPopup");
    list->window()->setAttribute(Qt::WA_TranslucentBackground);
    setItemDelegate(new DropdownRows(this));
    setMaxVisibleItems(7);
    list->installEventFilter(this);
}
void Dropdown::addDevice(const QString &name, const QString &id, const QString &summary) {
    addItem(summary, id);
    int i = count() - 1;
    setItemData(i, name, TitleRole);
    setItemData(i, id, DetailRole);
    setItemData(i, name + " · " + id, Qt::ToolTipRole);
}
bool Dropdown::event(QEvent *e) {
    if (e->type() == QEvent::ToolTip) {
        auto text = currentData(Qt::ToolTipRole).toString();
        if (text.isEmpty()) {
            text = currentText();
        }
        if (text.isEmpty()) {
            text = placeholderText();
        }
        if (!text.isEmpty()) {
            QToolTip::showText(static_cast<QHelpEvent *>(e)->globalPos(), text, this);
        }
        return true;
    }
    return QComboBox::event(e);
}
bool Dropdown::eventFilter(QObject *o, QEvent *e) {
    if (e->type() == QEvent::Show || e->type() == QEvent::Hide) {
        update();
    }
    return QComboBox::eventFilter(o, e);
}
void Dropdown::showPopup() {
    if (!isEnabled() || !count()) {
        return;
    }
    int content = qMin(410, view()->sizeHintForColumn(0) + 24);
    view()->setMinimumWidth(qMin(screen()->availableGeometry().width() - 12, qMax(width() - 2, content)));
    QComboBox::showPopup();
}
void Dropdown::keyPressEvent(QKeyEvent *e) {
    auto key = e->key();
    if (key == Qt::Key_Space || key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Down ||
        key == Qt::Key_Up) {
        showPopup();
    } else if ((!e->text().isEmpty() && e->text().front().isPrint() &&
                !(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) ||
               key == Qt::Key_Home || key == Qt::Key_End || key == Qt::Key_PageUp ||
               key == Qt::Key_PageDown) {
        showPopup();
        if (view()->isVisible()) {
            QApplication::sendEvent(view(), e);
        }
    } else {
        QComboBox::keyPressEvent(e);
    }
}
void Dropdown::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    bool opened = view()->isVisible(), focused = hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange);
    bool active = isEnabled() && (opened || focused || underMouse());
    if (!isEnabled()) {
        p.setOpacity(.6);
    }
    QColor accent(dark() ? "#ad9cfa" : "#6753ba"), muted(dark() ? "#bab8ce" : "#696679");
    p.setBrush(QColor(active ? (dark() ? "#333249" : "#f2f0fb") : (dark() ? "#2c2e43" : "#f5f5fc")));
    p.setPen(QPen(active ? accent : QColor(dark() ? "#49465d" : "#d9d7e5"), focused || opened ? 1.5 : 1));
    p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 10, 10);
    QRectF badge(10, (height() - 26) / 2., 26, 26);
    p.setBrush(QColor(dark() ? "#403852" : "#eae5f8"));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(badge, 7, 7);
    drawSymbol(p, badge.adjusted(5, 5, -5, -5), image, accent);
    drawSymbol(p, QRectF(width() - 23, (height() - 12) / 2., 12, 12), opened ? "up" : "down",
               active ? accent : muted);
    int w = qMax(0, width() - 73);
    const auto text = currentText().isEmpty() ? placeholderText() : currentText();
    auto f = font();
    f.setPixelSize(11);
    p.setFont(f);
    p.setPen(muted);
    // 没有选中项和占位内容时，标题单独居中，不保留第二行。
    const QRect title = text.isEmpty() ? QRect(44, 0, w, height()) : QRect(44, 4, w, 17);
    p.drawText(title, Qt::AlignVCenter, p.fontMetrics().elidedText(accessibleName(), Qt::ElideRight, w));
    if (text.isEmpty()) return;
    f.setPixelSize(13);
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    p.setPen(currentIndex() >= 0 ? QColor(dark() ? "#f2f1fa" : "#28253a") : muted);
    p.drawText(QRect(44, 21, w, 20), Qt::AlignVCenter, p.fontMetrics().elidedText(text, Qt::ElideMiddle, w));
}

void DeviceRow::paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const {
    p->save();
    bool selected = opt.state.testFlag(QStyle::State_Selected);
    QColor accent(dark() ? "#a298fa" : "#6453be"), ink(dark() ? "#f3f2fa" : "#242437"),
        muted(dark() ? "#b7bacf" : "#626476");
    auto box = QRectF(opt.rect).adjusted(1, 2, -1, -2);
    p->setRenderHint(QPainter::Antialiasing);
    p->setBrush(QColor(selected ? (dark() ? "#383450" : "#ecebfc") : (dark() ? "#2b2f47" : "#f6f6fd")));
    p->setPen(selected ? accent : QColor(dark() ? "#3f435c" : "#dcdde8"));
    p->drawRoundedRect(box, 9, 9);
    auto parts = idx.data().toString().split('\n');
    drawSymbol(*p, QRectF(box.left() + 10, box.center().y() - 9, 18, 18),
               parts.value(1).contains("USB") ? "cable" : "wifi", accent);
    auto text = box.toRect().adjusted(38, 4, -34, -4);
    auto font = opt.font;
    for (int i = 0; i < 2; ++i) {
        font.setPixelSize(i ? 11 : 13);
        font.setWeight(i ? QFont::Normal : QFont::DemiBold);
        p->setFont(font);
        p->setPen(i ? muted : ink);
        QRect line(text.x(), text.y() + i * 20, text.width(), 20);
        p->drawText(line, Qt::AlignVCenter,
                    p->fontMetrics().elidedText(parts.value(i), Qt::ElideRight, line.width()));
    }
    QPointF c(box.right() - 16, box.center().y());
    p->setPen(selected ? accent : muted);
    p->setBrush(selected ? QBrush(accent) : QBrush(Qt::NoBrush));
    p->drawEllipse(c, 7., 7.);
    if (selected) {
        p->setPen(QPen(Qt::white, 1.5));
        p->drawPolyline(QPolygonF{c + QPointF(-3, 0), c + QPointF(-.5, 2.5), c + QPointF(4, -3)});
    }
    p->restore();
}
