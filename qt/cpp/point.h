#pragma once
#include <QtCore>
#include <optional>
#include <cmath>

/// WGS 84 十进制度，纬度 ±90，经度 ±180。显示投影的纬度限制不影响原始坐标。
struct Point {
    double lat, lon;
    bool valid() const { return std::abs(lat) <= 90 && std::abs(lon) <= 180; }
    static std::optional<Point> parse(const QString &a, const QString &b) {
        bool okA, okB;
        Point p{a.trimmed().toDouble(&okA), b.trimmed().toDouble(&okB)};
        if (okA && okB && p.valid()) {
            return p;
        }
        return {};
    }
    bool operator==(const Point &p) const { return lat == p.lat && lon == p.lon; }
    bool near(Point p, double tolerance) const {
        return std::abs(lat - p.lat) < tolerance && std::abs(lon - p.lon) < tolerance;
    }
    QString display() const { return QString::number(lat, 'f', 7) + ", " + QString::number(lon, 'f', 7); }
};
struct Place {
    QString name;
    Point point;
};
