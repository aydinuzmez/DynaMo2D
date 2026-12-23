#pragma once

#include <QIcon>
#include <cstddef>
#include <cstdint>

namespace foundation::ui {

/// Icon of a hierarchy row. `kind` is the index of the object's type in RigDefinition. Shapes differ as well as
/// colors, so a type stays recognizable without color. Bones pass their own display color.
QIcon hierarchy_icon(std::size_t kind, std::uint32_t bone_rgb = 0);
/// Icon of a group of rows, which is not a project object.
QIcon hierarchy_folder_icon();
/// Funnel of the type filter.
QIcon hierarchy_filter_icon();
/// Open or crossed eye of the visibility column.
QIcon hierarchy_eye_icon(bool visible, bool editable);

} // namespace foundation::ui
