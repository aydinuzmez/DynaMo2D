#include "point_editor.hpp"

#include <QHBoxLayout>
#include <algorithm>

namespace foundation::inspector {

PointEditor::PointEditor(const QString& name, const QString& label, std::function<void(Axis, double)> commit, QWidget* parent)
    : QWidget(parent) {
    setObjectName(name);
    auto* line = new QHBoxLayout(this);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(4);
    for (const auto axis : {Axis::x, Axis::y}) {
        const auto index = static_cast<std::size_t>(axis);
        const auto suffix = axis == Axis::x ? QStringLiteral("X") : QStringLiteral("Y");
        auto* number = fields_[index] = new PropertySpinBox(this);
        number->setObjectName(name + "." + suffix.toLower());
        number->setAccessibleName(label + " " + suffix);
        number->setToolTip(label + " " + suffix);
        number->setKeyboardTracking(false);
        // Digits and signs are text here, not editor shortcuts.
        number->setProperty("dynamo.localInput", true);
        number->setDecimals(10);
        number->setRange(-1e12, 1e12);
        number->setMinimumWidth(56);
        number->setFocusPolicy(Qt::StrongFocus);
        guard_wheel(*number);
        connect(number, &QDoubleSpinBox::editingFinished, this, [this, number, index, axis, commit] {
            if (number->value() == displayed_[index]) return;
            displayed_[index] = number->value();
            commit(axis, number->value());
        });
        line->addWidget(number, 1);
    }
}

void PointEditor::set(Vector2 value) {
    const std::array values{value.x, value.y};
    for (std::size_t i = 0; i < fields_.size(); ++i) {
        const QSignalBlocker blocked(fields_[i]);
        fields_[i]->setValue(values[i]);
        displayed_[i] = fields_[i]->value();
        fields_[i]->clear_modified();
    }
}

std::vector<Vector2> insert_polygon_point(std::vector<Vector2> polygon, std::size_t after) {
    if (after >= polygon.size()) return polygon;
    const auto a = polygon[after], b = polygon[(after + 1) % polygon.size()];
    polygon.insert(polygon.begin() + static_cast<std::ptrdiff_t>(after) + 1, (a + b) * 0.5);
    return polygon;
}

PathAttachmentDefinition insert_path_knot(PathAttachmentDefinition path, std::size_t after) {
    if (after >= path.knots.size()) return path;
    std::uint64_t last = 0;
    for (const auto& knot : path.knots) last = std::max(last, knot.id.sequence);
    auto& from = path.knots[after];
    // The new knot follows the same bones as the knot before it.
    PathKnot added = from;
    added.id = {1, last + 1};
    if (after + 1 < path.knots.size() || path.closed) {
        // Splitting the curve at its middle keeps the shape.
        auto& to = path.knots[(after + 1) % path.knots.size()];
        const auto middle = [](Vector2 a, Vector2 b) { return (a + b) * 0.5; };
        const auto a = middle(from.position.position, from.outgoing.position);
        const auto b = middle(from.outgoing.position, to.incoming.position);
        const auto c = middle(to.incoming.position, to.position.position);
        added.incoming.position = middle(a, b);
        added.outgoing.position = middle(b, c);
        added.position.position = middle(added.incoming.position, added.outgoing.position);
        from.outgoing.position = a;
        to.incoming.position = c;
    } else {
        auto handle = from.outgoing.position - from.position.position;
        if (handle == Vector2{}) handle = {10, 0};
        added.position.position = from.position.position + handle * 3;
        added.incoming.position = added.position.position - handle;
        added.outgoing.position = added.position.position + handle;
    }
    path.knots.insert(path.knots.begin() + static_cast<std::ptrdiff_t>(after) + 1, std::move(added));
    return path;
}

} // namespace foundation::inspector
