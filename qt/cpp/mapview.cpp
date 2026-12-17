#include "mapview.h"

MapGlass::MapGlass(QWidget *parent) : QFrame(parent) {
    setAttribute(Qt::WA_NoMousePropagation);
    setAutoFillBackground(false);
}

// 在父控件的画布上绘制阴影和玻璃，避免离屏绘制整棵子控件树。
void MapGlass::draw(QPainter &p, const QImage &surface, bool dark) {
    const auto area = geometry();
    if (isHidden() || area.isEmpty()) {
        return;
    }
    if (key != surface.cacheKey() || area != sampleRect) {
        key = surface.cacheKey();
        sampleRect = area;
        backdrop = surface.copy(area).scaled(qMax(1, width() / 10), qMax(1, height() / 10),
                                             Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        // 拖动、缩放和加载瓦片时底图持续变化，只在第二次使用同一背景时才分配缓存。
        background = {};
        drawBackground(p, dark);
        return;
    }
    const auto bounds = area.adjusted(-14, -14, 14, 18);
    const auto scale = p.device()->devicePixelRatioF();
    const QSize pixels(qCeil(bounds.width() * scale), qCeil(bounds.height() * scale));
    // 高分屏上限制每个浮窗的缓存为 16 MiB，控件、文字和地图标记始终实时绘制。
    if (qint64(pixels.width()) * pixels.height() > 4 * 1024 * 1024) {
        background = {};
        drawBackground(p, dark);
        return;
    }
    if (background.isNull() || background.devicePixelRatio() != scale) {
        background = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
        background.setDevicePixelRatio(scale);
        background.fill(Qt::transparent);
        QPainter layer(&background);
        layer.translate(-bounds.topLeft());
        drawBackground(layer, dark);
    }
    p.drawImage(bounds.topLeft(), background);
}

void MapGlass::drawBackground(QPainter &p, bool dark) {
    p.save();
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const auto r = QRectF(sampleRect).adjusted(.5, .5, -.5, -.5);
    const auto radius = qMin(22., r.height() / 2.);
    p.setPen(Qt::NoPen);
    for (int i = 12; i > 0; --i) {
        p.setBrush(QColor(12, 22, 54, i > 8 ? 1 : i > 3 ? 2 : 4));
        p.drawRoundedRect(r.adjusted(-i, -i, i, i).translated(0, 4), radius + i, radius + i);
    }
    QPainterPath path;
    path.addRoundedRect(r, radius, radius);
    p.setClipPath(path);
    p.drawImage(r, backdrop, backdrop.rect());
    QLinearGradient wash(r.topLeft(), r.bottomRight());
    wash.setColorAt(0, dark ? QColor(27, 32, 53, 236) : QColor(255, 255, 255, 190));
    wash.setColorAt(1, dark ? QColor(20, 24, 44, 216) : QColor(240, 244, 255, 157));
    p.fillPath(path, wash);
    p.setClipping(false);
    p.setBrush(Qt::NoBrush);
    p.setPen(QColor(255, 255, 255, dark ? 47 : 215));
    p.drawPath(path);
    p.restore();
}

LocationGuide::LocationGuide(QWidget *parent) : MapGlass(parent) {
    setObjectName("mapGuide");
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Maximum);
    setFixedWidth(252);
    auto box = column(this, 16, 12);
    heading = new QToolButton;
    heading->setObjectName("guideHeading");
    heading->setAccessibleName("定位操作指引");
    heading->setCursor(Qt::PointingHandCursor);
    heading->setFocusPolicy(Qt::TabFocus);
    heading->setCheckable(true);
    heading->setChecked(true);
    heading->setFixedHeight(30);
    heading->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto head = new QHBoxLayout(heading);
    head->setContentsMargins(0, 0, 4, 0);
    head->setSpacing(9);
    head->addWidget(symbol("map", 19, QColor("#7466da")));
    head->addWidget(label("定位操作指引", "guideTitle"), 1);
    auto up = symbol("up", 16);
    auto down = symbol("down", 16);
    head->addWidget(up);
    head->addWidget(down);
    for (auto child : heading->findChildren<QWidget *>()) {
        child->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    box->addWidget(heading);
    auto content = new QWidget;
    auto rows = column(content, 0, 10);
    box->addWidget(content);
    auto toggle = [this, content, up, down](bool on) {
        content->setVisible(on);
        up->setVisible(on);
        down->setVisible(!on);
        heading->setToolTip(on ? "收起操作指引" : "展开操作指引");
        layout()->setContentsMargins(16, on ? 12 : 9, 16, on ? 16 : 9);
        parentWidget()->update();
    };
    connect(heading, &QToolButton::toggled, this, toggle);
    toggle(true);
    constexpr int iconSize = 22;
    const auto margins = box->contentsMargins();
    const int rowWidth = maximumWidth() - margins.left() - margins.right();
    for (int index = 1; index <= 5; ++index) {
        if (index == 5) {
            auto line = new QFrame;
            line->setFixedHeight(1);
            line->setObjectName("separator");
            rows->addWidget(line);
        }
        auto row = new QHBoxLayout;
        row->setSpacing(9);
        if (index < 5) {
            auto number = label(QString::number(index), "guideIndex");
            number->setAlignment(Qt::AlignCenter);
            number->setFixedSize(iconSize, iconSize);
            row->addWidget(number, 0, Qt::AlignVCenter);
        } else {
            row->addWidget(symbol("refresh", iconSize, QColor("#796bd8")));
        }
        auto caption = label("", index == 5 ? "recovery" : "guideStep", true);
        // 按实际可用宽度换行，让 Qt 在字体或样式变化后重新计算行高。
        caption->setFixedWidth(rowWidth - iconSize - row->spacing());
        caption->setMinimumHeight(iconSize);
        caption->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Minimum);
        caption->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        steps.append(caption);
        row->addWidget(caption, 1);
        rows->addLayout(row);
    }
    configure(false);
}

QSize LocationGuide::sizeHint() const {
    return {maximumWidth(), layout()->sizeHint().height()};
}

void LocationGuide::setCompact(bool next) {
    if (compact != next) {
        compact = next;
        heading->setChecked(!compact);
    }
}

void LocationGuide::configure(bool marker) {
    const QStringList rows = {
        "选择 / 连接设备", marker ? "无需关闭手机定位" : "关闭手机定位",
        "选择需要定位的地点", marker ? "发送位置" : "发送位置后，重新打开手机定位",
        marker ? "清除标记 · 点击「清除蓝牙位置」" : "恢复定位 · 点击「恢复原始定位」"};
    if (steps[1]->text() == rows[1]) {
        return;
    }
    for (int i = 0; i < steps.size(); ++i) {
        steps[i]->setText(rows[i]);
        steps[i]->setAccessibleName(i < 4 ? QString("第 %1 步  ").arg(i + 1) + rows[i] : rows[i]);
    }
    updateGeometry();
    parentWidget()->update();
}

// 仅用于桌面。手柄位于浮窗左沿，拖动时不向下方地图发送鼠标操作。
class ResizeGrip final : public QWidget {
  public:
    explicit ResizeGrip(QWidget *parent) : QWidget(parent) {
        setObjectName("resizeGrip");
        setCursor(Qt::SplitHCursor);
        setToolTip("拖动调整控制台宽度");
    }
    std::function<void(int)> resizePanel;

  private:
    int startX = 0, startWidth = 0;
    void mousePressEvent(QMouseEvent *e) override {
        startX = e->globalPosition().toPoint().x();
        startWidth = parentWidget()->width();
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (e->buttons() & Qt::LeftButton) {
            resizePanel(startWidth + startX - e->globalPosition().toPoint().x());
        }
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(126, 132, 164, underMouse() ? 175 : 85));
        p.drawRoundedRect(QRectF(4, height() / 2 - 19, 3, 38), 1.5, 1.5);
    }
};

MapView::MapView(bool mobile) : mobile(mobile) {
    clock.start();
    scheduler.setSingleShot(true);
    connect(&scheduler, &QTimer::timeout, this, &MapView::loadVisible);
    auto dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/tiles";
    if (QDir().mkpath(dir) && QFileInfo(dir).isWritable()) {
        cache = new QNetworkDiskCache;
        cache->setCacheDirectory(dir);
        cache->setMaximumCacheSize(96 * 1024 * 1024);
        network.setCache(cache);
    }
    setMinimumSize(320, 280);
    setFocusPolicy(Qt::StrongFocus);
    guide = new LocationGuide(this);
    auto overlay = column(this, 18, 0);
    overlay->addWidget(guide, 0, Qt::AlignLeft | Qt::AlignTop);
    overlay->addStretch();

    inspector = new MapGlass(this);
    inspector->setObjectName("inspector");
    collapse = button("", [this] { showInspector(false); }, "sidebar", "panelToggle");
    collapse->setAccessibleName(mobile ? "收起设置" : "收起控制台");
    collapse->setToolTip(collapse->accessibleName());
    collapse->setFocusPolicy(Qt::TabFocus);
    collapse->setFixedSize(mobile ? 40 : 32, mobile ? 40 : 32);
    collapse->setIconSize({19, 19});
    if (!mobile) {
        auto handle = new ResizeGrip(inspector);
        handle->resizePanel = [this](int width) {
            panelWidth = qBound(350, width, 470);
            arrange();
        };
        grip = handle;
    }
    launcher = new MapGlass(this);
    auto tools = new QHBoxLayout(launcher);
    tools->setContentsMargins(6, 4, 6, 4);
    if (mobile) {
        compactStatus = label("", "muted");
        tools->addSpacing(8);
        tools->addWidget(compactStatus);
    }
    auto open = button(mobile ? "设置" : "控制台", [this] { showInspector(true); }, "sidebar", "panelToggle");
    open->setFocusPolicy(Qt::TabFocus);
    open->setMinimumHeight(mobile ? 42 : 34);
    tools->addWidget(open);
    launcher->hide();
}

void MapView::showInspector(bool show) {
    auto open = launcher->findChild<QPushButton *>();
    const bool moveFocus = (show ? open : collapse)->hasFocus();
    expanded = show;
    arrange();
    if (moveFocus) {
        (show ? collapse : open)->setFocus(Qt::OtherFocusReason);
    } else {
        setFocus(Qt::OtherFocusReason);
    }
}

void MapView::arrange() {
    const bool next = mobile && width() < 680;
    if (next != narrow) {
        narrow = next;
        expanded = !narrow;
    }
    const int margin = mobile ? 12 : 18;
    const int w = narrow ? qMin(390, width() - 2 * margin)
                         : mobile ? qMin(390, int(width() * .46)) : qMin(panelWidth, width() - 420);
    layout()->setContentsMargins(margin, margin, margin, margin);
    guide->setCompact(height() < 450 || (narrow && height() < 620));
    guide->setVisible(!narrow || !expanded);
    // 窄屏设置窗下方保留地图署名，点击这条空隙只会关闭设置。
    inspector->setGeometry(width() - margin - w, margin, w, height() - 2 * margin - (narrow ? 28 : 0));
    inspector->setVisible(expanded);
    if (grip) {
        grip->setGeometry(0, 32, 11, inspector->height() - 64);
        grip->raise();
    }
    launcher->adjustSize();
    launcher->move(width() - margin - launcher->width(),
                   mobile ? height() - margin - launcher->height() - 28 : margin);
    launcher->setVisible(!expanded);
    changed();
}

// 地图始终铺满窗口，镜头中心避开浮窗；缩放、拖动、点击使用同一坐标基准。
QPointF MapView::focusPoint() const {
    const int freeWidth = expanded && !narrow ? inspector->x() : width();
    double x = freeWidth / 2.;
    if (expanded && !narrow && height() < 620) {
        x = qMax(x, qMin(310., freeWidth - 48.));
    }
    return {x, height() / 2.};
}
QNetworkRequest MapView::request(const QUrl &url) {
    QNetworkRequest r(url);
    r.setHeader(QNetworkRequest::UserAgentHeader,
                "EverywhereDesktop/" EVERYWHERE_VERSION " (+https://github.com/Lovely-XPP/Everywhere)");
    r.setTransferTimeout(12000);
    return r;
}
QPointF MapView::project(Point p, int level) {
    double scale = 256. * (1 << level), rad = qDegreesToRadians(qBound(-85.05112878, p.lat, 85.05112878));
    return {(p.lon + 180) / 360 * scale, (1 - std::asinh(std::tan(rad)) / M_PI) / 2 * scale};
}
Point MapView::unproject(QPointF p, int level) {
    double scale = 256. * (1 << level), x = p.x() / scale;
    return {qRadiansToDegrees(std::atan(std::sinh(M_PI * (1 - 2 * qBound(0., p.y() / scale, 1.))))),
            (x - std::floor(x)) * 360 - 180};
}
void MapView::setOffsetLayer(bool enabled) {
    const bool useOffset = enabled && pattern != osm;
    if (offsetLayer == useOffset) return;
    offsetLayer = useOffset;
    changed();
}

// 与 Swift PlaceKit.MapDatum 使用相同的 GCJ-02 近似公式及适用范围。
Point MapView::displayPoint(Point wgs) const {
    if (!offsetLayer || wgs.lat < 0.8293 || wgs.lat > 55.8271 || wgs.lon < 72.004 || wgs.lon > 137.8347)
        return wgs;
    const double x = wgs.lon - 105, y = wgs.lat - 35;
    auto waves = [](double v, double a, double b, double c, double d) {
        return (a * std::sin(v * b * M_PI) + c * std::sin(v * d * M_PI)) * 2 / 3;
    };
    const double common = waves(x, 20, 6, 20, 2);
    const double dy = -100 + 2*x + 3*y + 0.2*y*y + 0.1*x*y + 0.2*std::sqrt(std::abs(x)) + common
                      + waves(y, 20, 1, 40, 1./3) + waves(y, 160, 1./12, 320, 1./30);
    const double dx = 300 + x + 2*y + 0.1*x*x + 0.1*x*y + 0.1*std::sqrt(std::abs(x)) + common
                      + waves(x, 20, 1, 40, 1./3) + waves(x, 150, 1./12, 300, 1./30);
    constexpr double e = 0.006693421622965943, radius = 6378245.;
    const double radians = qDegreesToRadians(wgs.lat);
    const double factor = 1 - e * std::pow(std::sin(radians), 2);
    return {wgs.lat + dy * 180 * factor * std::sqrt(factor) / (radius * (1-e) * M_PI),
            wgs.lon + dx * 180 * std::sqrt(factor) / (radius * std::cos(radians) * M_PI)};
}

Point MapView::worldPoint(Point displayed) const {
    if (!offsetLayer) return displayed;
    auto point = displayed;
    for (int i = 0; i < 8; ++i) {
        auto projected = displayPoint(point);
        if (projected.near(displayed, 1e-9)) break;
        point.lat += displayed.lat - projected.lat;
        point.lon += displayed.lon - projected.lon;
    }
    return point;
}
QPointF MapView::origin() const {
    return project(displayPoint(center), z) - focusPoint();
}
QString MapView::url(int level, int x, int y) const {
    return QString(pattern)
        .replace("{z}", QString::number(level))
        .replace("{x}", QString::number(x))
        .replace("{y}", QString::number(y));
}
QList<MapView::Tile> MapView::visible() const {
    auto base = origin();
    int count = 1 << z;
    QList<Tile> result;
    for (int x = qFloor(base.x() / 256); x < qCeil((base.x() + width()) / 256); ++x) {
        int wrapped = (x % count + count) % count;
        for (int y = qMax(0, qFloor(base.y() / 256)); y < qMin(count, qCeil((base.y() + height()) / 256));
             ++y) {
            result.append({url(z, wrapped, y), wrapped, y,
                           QRect(int(std::nearbyint(256 * x - base.x())),
                                 int(std::nearbyint(256 * y - base.y())), 256, 256)});
        }
    }
    return result;
}
void MapView::layer(const QString &source, const QString &credit) {
    pattern = source;
    offsetLayer = false;
    attribution = credit;
    changed();
}
void MapView::schedule(int delay) {
    if (isVisible() && (!scheduler.isActive() || scheduler.remainingTime() > delay)) {
        scheduler.start(delay);
    }
}
void MapView::invalidate() {
    update();
    if (mobile && isVisible()) {
        window()->update();
    }
}
void MapView::changed() {
    dirty = true;
    invalidate();
    schedule(16);
}
void MapView::showEvent(QShowEvent *e) {
    QWidget::showEvent(e);
    schedule();
}
void MapView::resizeEvent(QResizeEvent *e) {
    QWidget::resizeEvent(e);
    arrange();
}
void MapView::hideEvent(QHideEvent *e) {
    scheduler.stop();
    cancelExcept({});
    QWidget::hideEvent(e);
}
void MapView::cancelExcept(const QSet<QString> &keep) {
    for (const auto &key : pending.keys()) {
        if (!keep.contains(key)) {
            pending.take(key)->abort();
        }
    }
}
void MapView::refresh() {
    for (const auto &t : visible()) {
        reload.insert(t.url);
        failed.remove(t.url);
    }
    schedule();
}
void MapView::loadVisible() {
    if (!isVisible()) {
        return;
    }
    auto ordered = visible();
    auto mid = rect().center();
    std::stable_sort(ordered.begin(), ordered.end(), [mid](const Tile &a, const Tile &b) {
        return (a.box.center() - mid).manhattanLength() < (b.box.center() - mid).manhattanLength();
    });
    QSet<QString> keep;
    for (const auto &tile : std::as_const(ordered)) {
        keep.insert(tile.url);
    }
    cancelExcept(keep);
    reload.intersect(keep);
    tiles.setMaxCost(qMax(200, ((width() + 255) / 256 + 1) * ((height() + 255) / 256 + 1)));
    auto now = clock.elapsed();
    for (const auto &tile : std::as_const(ordered)) {
        const auto &key = tile.url;
        if ((tiles.object(key) && !reload.contains(key)) || pending.contains(key)) {
            continue;
        }
        auto wait = failed.value(key).deadline - now;
        if (wait > 0) {
            schedule(int(wait));
        } else if (pending.size() < 4) {
            fetch(key);
        }
    }
}
void MapView::fetch(const QString &key) {
    auto r = request(QUrl(key));
    if (reload.contains(key)) {
        r.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    } else if (cache && cache->metaData(r.url()).expirationDate() > QDateTime::currentDateTimeUtc()) {
        r.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
    }
    auto reply = network.get(r);
    pending.insert(key, reply);
    connect(reply, &QNetworkReply::finished, this, [this, key, reply] {
        reply->deleteLater();
        if (pending.value(key) != reply) {
            return;
        }
        pending.remove(key);
        QImage image;
        bool success = reply->error() == QNetworkReply::NoError;
        if (success && image.loadFromData(reply->readAll())) {
            tiles.insert(key, new QImage(std::move(image)));
            failed.remove(key);
            reload.remove(key);
        } else {
            if (success && cache) {
                cache->remove(QUrl(key));
            }
            int delay = qBound(2, failed.value(key).delay * 2, 60);
            delay = qMax(delay, qMin(86400, reply->rawHeader("Retry-After").toInt()));
            if (failed.size() >= 512) {
                failed.erase(failed.begin());
            }
            failed.insert(key, {clock.elapsed() + delay * 1000, delay,
                                success ? QString("响应不是有效地图图片") : reply->errorString()});
        }
        dirty = true;
        invalidate();
        schedule();
    });
}
void MapView::preview(QPainter &p, const Tile &t) {
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    for (int depth = 1; depth <= qMin(3, z); ++depth) {
        int n = 1 << depth;
        if (auto parent = tiles.object(url(z - depth, t.x / n, t.y / n))) {
            double w = double(parent->width()) / n, h = double(parent->height()) / n;
            p.drawImage(QRectF(t.box), *parent, QRectF(t.x % n * w, t.y % n * h, w, h));
            break;
        }
    }
    for (int dx : {0, 1}) {
        for (int dy : {0, 1}) {
            if (auto child = tiles.object(url(z + 1, 2 * t.x + dx, 2 * t.y + dy))) {
                p.drawImage(QRect(t.box.x() + 128 * dx, t.box.y() + 128 * dy, 128, 128), *child,
                            child->rect());
            }
        }
    }
    p.restore();
}

// 只有底图、视口或主题变化才拼接瓦片。标记和指引重绘直接复用已合成的底图。
void MapView::compose(bool dark) {
    if (surface.size() != size()) {
        surface = QImage(size(), QImage::Format_RGB32);
    }
    surface.fill(QColor(dark ? "#202637" : "#e9edf0"));
    QPainter base(&surface);
    ready = total = 0;
    reason.clear();
    for (const auto &t : visible()) {
        ++total;
        if (reason.isEmpty()) {
            reason = failed.value(t.url).error;
        }
        if (auto tile = tiles.object(t.url)) {
            ++ready;
            base.drawImage(t.box, *tile, tile->rect());
        } else {
            base.setPen(QColor(dark ? "#2b3245" : "#dbe2e7"));
            base.drawRect(t.box);
            preview(base, t);
        }
    }
    dirty = false;
    darkSurface = dark;
}
void MapView::paintEvent(QPaintEvent *e) {
    bool dark = QApplication::palette().color(QPalette::Window).lightness() < 128;
    if (dirty || surface.size() != size() || dark != darkSurface) {
        compose(dark);
    }
    QPainter p(this);
    p.drawImage(rect(), surface, surface.rect());
    hits.clear();
    auto position = [this, base = origin()](Point point) {
        auto v = project(displayPoint(point), z) - base;
        double world = 256. * (1 << z);
        v.rx() -= world * std::floor((v.x() - width() / 2.) / world + .5);
        return v;
    };
    if (showFavorites) {
        p.setRenderHint(QPainter::Antialiasing);
        for (const auto &place : std::as_const(favorites)) {
            if (marker && marker->near(place.point, 1e-7)) {
                continue;
            }
            QRectF r(position(place.point) - QPointF(12, 12), QSizeF(24, 24));
            if (!r.intersects(rect())) {
                continue;
            }
            p.setBrush(QColor(dark ? "#32354a" : "#ffffff"));
            p.setPen(QColor("#8075b9"));
            p.drawEllipse(r);
            drawSymbol(p, r.adjusted(5, 5, -5, -5), "bookmark", QColor(dark ? "#a99cf4" : "#6859b9"));
            hits.append({r, place});
        }
    }
    if (marker) {
        p.setRenderHint(QPainter::Antialiasing);
        p.save();
        p.translate(position(*marker));
        QPainterPath path(QPointF(0, 0));
        path.cubicTo(-2, -6, -13, -13, -13, -22);
        path.cubicTo(-13, -39, 13, -39, 13, -22);
        path.cubicTo(13, -13, 2, -6, 0, 0);
        p.setPen(QPen(Qt::white, 1.5));
        p.setBrush(QColor("#f59131"));
        p.drawPath(path);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(0, -22), 4., 4.);
        p.restore();
    }
    if (narrow && expanded) {
        p.fillRect(rect(), QColor(13, 18, 45, 30));
    }
    for (auto pane : {static_cast<MapGlass *>(guide), inspector, launcher}) {
        if (e->region().intersects(pane->geometry().adjusted(-14, -14, 14, 18))) {
            pane->draw(p, surface, dark);
        }
    }
    const int edge = expanded && !narrow ? inspector->x() - 10 : width() - 8;
    QString text = attribution;
    if (!reason.isEmpty()) {
        int budget = qMax(0, edge - p.fontMetrics().horizontalAdvance(text) - 24);
        text = p.fontMetrics().elidedText("底图加载失败 · " + reason, Qt::ElideRight, budget) + "    " + text;
    } else if (ready < total) {
        text = QString("加载 %1/%2   ").arg(ready).arg(total) + text;
    }
    int w = p.fontMetrics().horizontalAdvance(text) + 12;
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(dark ? QColor(26, 31, 50, 218) : QColor(255, 255, 255, 224));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(QRect(edge - w, height() - 30, w, 22), 8, 8);
    p.setPen(QColor(dark ? "#e0e2ed" : "#27343a"));
    p.drawText(edge - w + 6, height() - 14, text);
}
void MapView::choose(Point point, bool recenter, double span) {
    if (!point.valid()) {
        return;
    }
    marker = point;
    if (!recenter) {
        invalidate();
        return;
    }
    // 手机上从手输坐标或地点簿预览时，让选点露出，宽屏仍保留并排的控制台。
    if (narrow && expanded) showInspector(false);
    center = point;
    double pixels = qMax(1., qMin(double(width()), height() * std::cos(qDegreesToRadians(point.lat))));
    z = qBound(1, int(std::nearbyint(std::log2(360 * pixels / (256 * span)))), 19);
    changed();
}
void MapView::clearDraft() {
    if (!marker) return;
    marker.reset();
    invalidate();
}
void MapView::mousePressEvent(QMouseEvent *e) {
    if (narrow && expanded) {
        showInspector(false);
        return;
    }
    if (e->button() == Qt::LeftButton) {
        press = e->position().toPoint();
        initial = origin();
        moved = false;
    }
}
void MapView::mouseMoveEvent(QMouseEvent *e) {
    if (!press) {
        return;
    }
    auto delta = e->position().toPoint() - *press;
    moved |= delta.manhattanLength() > 4;
    if (moved) {
        center = worldPoint(unproject(initial + focusPoint() - delta, z));
        changed();
    }
}
void MapView::mouseReleaseEvent(QMouseEvent *e) {
    if (!std::exchange(press, {}) || moved) {
        return;
    }
    for (auto it = hits.crbegin(); it != hits.crend(); ++it) {
        if (it->first.contains(e->position())) {
            emit picked(it->second.point, it->second.name);
            return;
        }
    }
    emit picked(worldPoint(unproject(origin() + e->position().toPoint(), z)), {});
}
void MapView::zoom(int step, std::optional<QPointF> anchor) {
    int next = qBound(1, z + step, 19);
    if (next == z) {
        return;
    }
    if (anchor) {
        center = worldPoint(unproject((origin() + *anchor) * std::exp2(next - z) + focusPoint() - *anchor, next));
    }
    z = next;
    changed();
}
void MapView::wheelEvent(QWheelEvent *e) {
    wheelDelta += e->angleDelta().y();
    int steps = wheelDelta / 120;
    wheelDelta %= 120;
    if (steps) {
        zoom(steps, e->position());
    }
    e->accept();
}
