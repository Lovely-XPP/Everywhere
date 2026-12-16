#pragma once
#include "mapview.h"

QString prompt(QWidget *parent, const QString &title, const QString &caption, const QString &action,
               const QString &image, const QString &value = {});
bool confirm(QWidget *parent, const QString &title, const QString &message, const QString &action,
             const QString &detail = {}, const QString &image = "phone", const QString &cancel = "取消",
             bool destructive = false);
QString chooseProgram(QWidget *parent);
Dropdown *datumPicker(const QString &title);

/// 读写旧版 QSettings 中的 [名称, 纬度, 经度] 数组，选取记录只更新草稿。
class Places final : public QObject {
    Q_OBJECT
  public:
    Places(QWidget *owner, QSettings &settings, MapView *map);
    QList<Place> records(const QString &key) const;
    void remember(const QString &key, const Place &place);
    void save(Place place, QWidget *parent = nullptr);
    void refresh();
    void browse(const QString &key, bool mobile = false);
    void layers(QWidget *anchor, Dropdown *datum);
  signals:
    void changed();
    void chosen(Point point, QString name);

  private:
    QWidget *owner;
    QSettings &settings;
    MapView *map;
    void store(const QString &key, const QList<Place> &records);
    friend class PlaceBrowser;
};
