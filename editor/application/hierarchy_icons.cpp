#include "hierarchy_icons.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <array>
#include <functional>
#include <map>
#include <utility>

namespace foundation::ui {
namespace {

// Drawn on a 16 x 16 grid at three times the size, which stays sharp on dense displays.
QIcon draw(QColor color, const std::function<void(QPainter&)>& shape) {
    constexpr int size = 16, scale = 3;
    QPixmap pixmap(size * scale, size * scale);
    pixmap.setDevicePixelRatio(scale);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    shape(painter);
    painter.end();
    QIcon icon(pixmap);
    // A selected row keeps the same colors.
    icon.addPixmap(pixmap, QIcon::Selected);
    return icon;
}

struct Kind {
    QRgb color;
    void (*shape)(QPainter&);
};

void fill(QPainter& p, const QPainterPath& path) { p.fillPath(path, p.pen().color()); }
void dot(QPainter& p, QPointF at, qreal radius) {
    p.save();
    p.setBrush(p.pen().color());
    p.setPen(Qt::NoPen);
    p.drawEllipse(at, radius, radius);
    p.restore();
}

void object(QPainter& p) { p.drawEllipse(QPointF(8, 8), 4.5, 4.5); }
void skeleton(QPainter& p) {
    dot(p, {8, 3.4}, 2.1);
    p.drawLine(QPointF(8, 5), QPointF(8, 10));
    p.drawLine(QPointF(3.5, 7.2), QPointF(12.5, 7.2));
    p.drawPolyline(QPolygonF({{4.8, 14}, {8, 10}, {11.2, 14}}));
}
void bone(QPainter& p) {
    QPainterPath path(QPointF(3.6, 12.4));
    path.lineTo(3.4, 7.8);
    path.lineTo(13.6, 2.4);
    path.lineTo(8.2, 12.6);
    path.closeSubpath();
    fill(p, path);
    dot(p, {3.8, 12.2}, 2);
}
void slot(QPainter& p) {
    p.drawEllipse(QPointF(8, 8), 5, 5);
    dot(p, {8, 8}, 1.8);
}
void image(QPainter& p) {
    p.drawRoundedRect(QRectF(2.2, 3.2, 11.6, 9.6), 1.5, 1.5);
    dot(p, {5.4, 6.2}, 1.1);
    p.drawPolyline(QPolygonF({{3, 11.6}, {6.6, 8.6}, {8.6, 10.2}, {11, 7.4}, {13.2, 9.8}}));
}
void skin(QPainter& p) {
    p.drawPolygon(QPolygonF({{5.6, 2.8}, {2.2, 5}, {3.6, 7.8}, {5, 7.2}, {5, 13.2}, {11, 13.2}, {11, 7.2},
                             {12.4, 7.8}, {13.8, 5}, {10.4, 2.8}, {8, 4.4}}));
}
void constraint(QPainter& p) {
    p.drawEllipse(QPointF(4.4, 11.6), 2.4, 2.4);
    p.drawEllipse(QPointF(11.6, 4.4), 2.4, 2.4);
    p.drawLine(QPointF(6.2, 9.8), QPointF(9.8, 6.2));
}
void character(QPainter& p) {
    p.drawEllipse(QPointF(8, 5), 2.7, 2.7);
    QPainterPath path(QPointF(2.8, 13.6));
    path.cubicTo(3, 9, 13, 9, 13.2, 13.6);
    p.drawPath(path);
}
void animation(QPainter& p) {
    QPainterPath path(QPointF(4.4, 2.8));
    path.lineTo(13, 8);
    path.lineTo(4.4, 13.2);
    path.closeSubpath();
    fill(p, path);
}
void mesh(QPainter& p) {
    p.drawPolygon(QPolygonF({{8, 2.4}, {14, 12.8}, {2, 12.8}}));
    p.drawPolyline(QPolygonF({{8, 2.4}, {8, 9.2}, {2, 12.8}}));
    p.drawLine(QPointF(8, 9.2), QPointF(14, 12.8));
}
void vertex(QPainter& p) {
    p.drawPolyline(QPolygonF({{2.4, 12.8}, {8, 4.4}, {13.6, 12.8}}));
    dot(p, {8, 4.4}, 2.3);
}
void warp(QPainter& p) {
    for (const qreal at : {3.0, 8.0, 13.0}) {
        QPainterPath across(QPointF(2.6, at));
        across.quadTo(8, at - 2, 13.4, at);
        p.drawPath(across);
        p.drawLine(QPointF(at, 2.6), QPointF(at, 13.2));
    }
}
void control(QPainter& p) {
    p.drawLine(QPointF(2.4, 5), QPointF(13.6, 5));
    p.drawLine(QPointF(2.4, 11), QPointF(13.6, 11));
    dot(p, {10.4, 5}, 2.2);
    dot(p, {5.4, 11}, 2.2);
}
void driven(QPainter& p) {
    QPainterPath path(QPointF(2.6, 13));
    path.cubicTo(8, 13, 7.6, 3.2, 13.4, 3.2);
    p.drawPath(path);
    dot(p, {2.8, 13}, 1.6);
    dot(p, {13.2, 3.2}, 1.6);
}
void point(QPainter& p) {
    p.drawEllipse(QPointF(8, 8), 3, 3);
    for (const auto& [a, b] : {std::pair{QPointF(8, 1.8), QPointF(8, 5)}, {QPointF(8, 11), QPointF(8, 14.2)},
                               {QPointF(1.8, 8), QPointF(5, 8)}, {QPointF(11, 8), QPointF(14.2, 8)}})
        p.drawLine(a, b);
}
void reference(QPainter& p) {
    auto pen = p.pen();
    pen.setDashPattern({1.6, 1.8});
    p.save();
    p.setPen(pen);
    p.drawRoundedRect(QRectF(2.2, 3.2, 11.6, 9.6), 1.5, 1.5);
    p.restore();
    p.drawPolyline(QPolygonF({{4.2, 11}, {7.2, 7.6}, {9.4, 9.8}, {11.8, 7}}));
}
void hitbox(QPainter& p) {
    p.drawPolygon(QPolygonF({{8, 2.2}, {13.6, 6}, {11.6, 13}, {4.4, 13}, {2.4, 6}}));
}
void clipping(QPainter& p) {
    p.drawPolyline(QPolygonF({{4.6, 1.8}, {4.6, 11.4}, {14.2, 11.4}}));
    p.drawPolyline(QPolygonF({{1.8, 4.6}, {11.4, 4.6}, {11.4, 14.2}}));
}
void curve(QPainter& p) {
    QPainterPath path(QPointF(2.6, 11.6));
    path.cubicTo(4.6, 1.6, 11.4, 14.4, 13.4, 4.4);
    p.drawPath(path);
    p.drawRect(QRectF(1.4, 10.6, 2.4, 2.4));
    p.drawRect(QRectF(12.2, 3, 2.4, 2.4));
}

// The order follows RigDefinition.
constexpr std::array kinds{
    Kind{0xffa9b4c2, object},  Kind{0xffc7d4e2, skeleton}, Kind{0xff64d4dc, bone},      Kind{0xfff2a65a, slot},
    Kind{0xff8fd18a, image},   Kind{0xffe39ad6, skin},     Kind{0xffff7eb0, constraint}, Kind{0xffffd166, character},
    Kind{0xffb79cff, animation}, Kind{0xffb6d95e, mesh},   Kind{0xffb6d95e, mesh},      Kind{0xffd9c25e, vertex},
    Kind{0xffd9a05e, warp},    Kind{0xffd9a05e, vertex},   Kind{0xff6fb1ff, control},   Kind{0xff8fc3ff, driven},
    Kind{0xffd9a05e, driven},  Kind{0xffffd166, point},    Kind{0xffa9b4c2, reference}, Kind{0xff5ce0a4, hitbox},
    Kind{0xffc79cff, clipping}, Kind{0xffff9f7a, curve}};

} // namespace

QIcon hierarchy_icon(std::size_t kind, std::uint32_t bone_rgb) {
    static std::map<std::pair<std::size_t, std::uint32_t>, QIcon> cache;
    if (kind >= kinds.size()) kind = 0;
    // A project can hold any number of bone colors.
    if (cache.size() > 256) cache.clear();
    auto& icon = cache[{kind, bone_rgb}];
    if (icon.isNull()) {
        auto color = QColor::fromRgb(bone_rgb ? 0xff000000U | bone_rgb : kinds[kind].color);
        // Dark bone colors would vanish on the dark panel.
        if (color.lightness() < 90) color = color.lighter(100 + (90 - color.lightness()) * 3);
        icon = draw(color, kinds[kind].shape);
    }
    return icon;
}

QIcon hierarchy_folder_icon() {
    static const auto icon = draw(QColor(0x8f, 0x9c, 0xac), [](QPainter& p) {
        QPainterPath path(QPointF(2, 12.6));
        path.lineTo(2, 3.6);
        path.lineTo(6.4, 3.6);
        path.lineTo(7.8, 5.4);
        path.lineTo(14, 5.4);
        path.lineTo(14, 12.6);
        path.closeSubpath();
        p.drawPath(path);
    });
    return icon;
}

QIcon hierarchy_filter_icon() {
    static const auto icon = draw(QColor(0x94, 0xa0, 0xaf), [](QPainter& p) {
        p.drawLine(QPointF(2.5, 4.5), QPointF(13.5, 4.5));
        p.drawLine(QPointF(4.8, 8.2), QPointF(11.2, 8.2));
        p.drawLine(QPointF(6.9, 11.9), QPointF(9.1, 11.9));
    });
    return icon;
}

QIcon hierarchy_eye_icon(bool visible, bool editable) {
    static std::array<QIcon, 4> cache;
    auto& icon = cache[(visible ? 2U : 0U) + (editable ? 1U : 0U)];
    if (icon.isNull())
        icon = draw(!editable ? QColor(0x4c, 0x56, 0x63) : visible ? QColor(0xb6, 0xc0, 0xcd) : QColor(0xff, 0xa6, 0x57),
                    [visible](QPainter& p) {
            QPainterPath eye(QPointF(1.8, 8));
            eye.quadTo(8, 1.8, 14.2, 8);
            eye.quadTo(8, 14.2, 1.8, 8);
            p.drawPath(eye);
            dot(p, {8, 8}, 1.9);
            if (!visible) p.drawLine(QPointF(3, 13.4), QPointF(13, 2.6));
        });
    return icon;
}

} // namespace foundation::ui
