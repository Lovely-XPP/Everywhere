#pragma once
#include "widgets.h"
#include "point.h"
#include <QtNetwork>

/// 两侧浮窗只模糊缓存的地图底图，文字和控件始终按原始分辨率绘制。
class MapGlass : public QFrame {
  public:
    explicit MapGlass(QWidget *parent);
    void draw(QPainter &painter, const QImage &surface, bool dark);

  private:
    void wheelEvent(QWheelEvent *event) override { event->accept(); }
    void contextMenuEvent(QContextMenuEvent *event) override { event->accept(); }
    void drawBackground(QPainter &painter, bool dark);
    QImage backdrop, background;
    QRect sampleRect;
    qint64 key = 0;
};

class LocationGuide final : public MapGlass {
  public:
    explicit LocationGuide(QWidget *parent);
    void configure(bool appMarker);
    void setCompact(bool compact);
    QSize sizeHint() const override;

  private:
    QList<QLabel *> steps;
    QToolButton *heading;
    bool compact = false;
};

/// XYZ 底图，共用 WGS 84。请求仅针对可见区域，取消过时回调后不再改变视口。
class MapView final : public QWidget {
    Q_OBJECT
  public:
    explicit MapView(bool mobile = false);
    MapGlass *inspector;
    QPushButton *collapse;
    QLabel *compactStatus = nullptr;
    inline static const QString osm = "https://tile.openstreetmap.org/{z}/{x}/{y}.png";
    LocationGuide *guide;
    QList<Place> favorites;
    bool showFavorites = true;
    QNetworkAccessManager network;
    QElapsedTimer lastQuery;
    static QNetworkRequest request(const QUrl &url);
    static QPointF project(Point p, int z);
    static Point unproject(QPointF p, int z);
    /// 自定义偏移图层在地图边界转换，手输、搜索、收藏、协议仍为 WGS 84 十进制度。
    void setOffsetLayer(bool enabled);
    Point displayPoint(Point wgs) const;
    Point worldPoint(Point displayed) const;
    void layer(const QString &url, const QString &credit);
    void choose(Point p, bool center = true, double span = .05);
    void clearDraft();
    void refresh();
    void zoom(int step, std::optional<QPointF> anchor = {});
  signals:
    void picked(Point point, QString name);

  private:
    struct Tile {
        QString url;
        int x, y;
        QRect box;
    };
    struct Failure {
        qint64 deadline;
        int delay;
        QString error;
    };
    QString pattern = osm, attribution = "© OpenStreetMap contributors";
    const bool mobile;
    bool narrow = false, expanded = true;
    int panelWidth = 390;
    MapGlass *launcher;
    QWidget *grip = nullptr;
    void arrange();
    void showInspector(bool show);
    QPointF focusPoint() const;
    int z = 11, wheelDelta = 0;
    Point center{31.2304, 121.4737};
    bool offsetLayer = false;
    std::optional<Point> marker;
    QList<QPair<QRectF, Place>> hits;
    QImage surface;
    bool dirty = true, darkSurface = false;
    QString reason;
    int ready = 0, total = 0;
    void compose(bool dark);
    QCache<QString, QImage> tiles{200};
    QHash<QString, QNetworkReply *> pending;
    QSet<QString> reload;
    QHash<QString, Failure> failed;
    QTimer scheduler;
    QElapsedTimer clock;
    QNetworkDiskCache *cache = nullptr;
    std::optional<QPoint> press;
    QPointF initial;
    bool moved = false;
    void schedule(int delay = 0);
    void invalidate();
    void changed();
    void cancelExcept(const QSet<QString> &);
    QPointF origin() const;
    QString url(int level, int x, int y) const;
    QList<Tile> visible() const;
    void loadVisible();
    void fetch(const QString &);
    void preview(QPainter &, const Tile &);
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
};
