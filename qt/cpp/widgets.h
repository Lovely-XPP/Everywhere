#pragma once
#include <QtWidgets>
#include <functional>

/// 给顶层窗口安装一次主题监听。尺寸为逻辑像素，图标按绘制设备的缩放比例重绘。
void applyTheme(QWidget *root);
void drawSymbol(QPainter &p, QRectF box, const QString &name, QColor tint);
QIcon icon(const QString &name, QColor tint = {});
QWidget *symbol(const QString &name, int size, QColor tint = {}, bool badge = false);
QLabel *label(const QString &text, const QString &role = {}, bool wrap = false);
QPushButton *button(const QString &text, std::function<void()> action, const QString &image = {},
                    const QString &role = {});
QVBoxLayout *column(QWidget *parent, int margin, int spacing);
QScrollArea *scrollPage(QWidget *page);
/// 键盘上方可见的窗口高度，单位为 Qt 逻辑像素。未弹出时返回完整窗口高度。
int visibleInputHeight(const QWidget *window);
struct Panel {
    QFrame *frame;
    QVBoxLayout *box;
    QLabel *heading;
};
Panel group(QVBoxLayout *parent, const QString &title);
struct Tab {
    QString text, image, key;
};
QTabBar *segment(QVBoxLayout *parent, std::initializer_list<Tab> tabs);

class ElidingLabel final : public QLabel {
  public:
    explicit ElidingLabel(const QString &role = {});
    void setText(const QString &value);

  private:
    void paintEvent(QPaintEvent *) override;
};
class Switch final : public QCheckBox {
  public:
    using QCheckBox::QCheckBox;

  private:
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }
    void paintEvent(QPaintEvent *) override;
};
class Destination final : public QFrame {
  public:
    Destination() { setObjectName("destination"); }

  private:
    void paintEvent(QPaintEvent *) override;
};
class DeviceRow final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {160, 52}; }
    void paint(QPainter *, const QStyleOptionViewItem &, const QModelIndex &) const override;
};

/// 下拉框的高亮与已提交的设备分离，滚动操作栏时不触发连接。
class Dropdown final : public QComboBox {
    Q_OBJECT
  public:
    Dropdown(const QString &title, const QString &image);
    void addDevice(const QString &name, const QString &id, const QString &summary);
    void showPopup() override;

  private:
    QString image;
    bool event(QEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void wheelEvent(QWheelEvent *e) override { e->ignore(); }
    void paintEvent(QPaintEvent *) override;
};

/// 两个平台分别保存开关和半径。关闭不清空半径，本次提交后修改只影响下次发送。
class JitterSettings final : public QWidget {
  public:
    explicit JitterSettings(QSettings &settings, bool mobile = false);
    Switch *toggle;
    QDoubleSpinBox *radius;
};
