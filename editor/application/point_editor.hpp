#pragma once

#include "property_rows.hpp"

#include <array>
#include <functional>

namespace foundation::inspector {

/// Two number fields for one position. Each edit reports a single axis, so the other keeps its full precision.
class PointEditor final : public QWidget {
  public:
    enum class Axis { x, y };
    PointEditor(const QString& name, const QString& label, std::function<void(Axis, double)> commit, QWidget* parent);

    void set(Vector2 value);
    [[nodiscard]] PropertySpinBox& field(Axis axis) const { return *fields_[static_cast<std::size_t>(axis)]; }

  private:
    std::array<PropertySpinBox*, 2> fields_{};
    std::array<double, 2> displayed_{};
};

/// The polygon with a new point halfway between `after` and the next point.
[[nodiscard]] std::vector<Vector2> insert_polygon_point(std::vector<Vector2> polygon, std::size_t after);

/// The path with a new knot behind `after`. Inside a path the curve keeps its shape. At an open end it continues
/// in the direction of the last handle.
[[nodiscard]] PathAttachmentDefinition insert_path_knot(PathAttachmentDefinition path, std::size_t after);

} // namespace foundation::inspector
