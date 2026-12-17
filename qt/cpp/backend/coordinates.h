#pragma once
#include "common.h"
#include "point.h"

namespace Backend {
/// 将 JSON 数值解码为 WGS 84 十进制度。拒绝缺失字段、非数值和超出范围的坐标。
inline Point point(QJsonValue a, QJsonValue b) {
    Point p{a.toDouble(), b.toDouble()};
    require(a.isDouble() && b.isDouble() && p.valid(), "WGS 84 纬度应在 ±90°，经度应在 ±180°");
    return p;
}
} // namespace Backend
