#include "viewport.hpp"

#include <foundation/deformation.hpp>

#include <QMouseEvent>
#include <algorithm>
#include <cmath>

namespace foundation {
namespace {
constexpr double point_reach = 9, line_reach = 6, snap_reach = 12, drag_reach = 4;

double cross(Vector2 a, Vector2 b) { return a.x * b.y - a.y * b.x; }

/// The picture is drawn as two triangles, which meet on the line from the lower left to the upper right corner.
Vector2 in_picture(const std::array<Vector2, 4>& corner, Vector2 at) {
    return at.x >= at.y ? corner[0] + (corner[1] - corner[0]) * at.x + (corner[2] - corner[1]) * at.y
                        : corner[0] + (corner[2] - corner[3]) * at.x + (corner[3] - corner[0]) * at.y;
}

std::optional<Vector2> from_picture(const std::array<Vector2, 4>& corner, Vector2 world) {
    const auto solve = [&](Vector2 across, Vector2 up) -> std::optional<Vector2> {
        const auto whole = cross(across, up);
        const auto way = world - corner[0];
        const Vector2 at{cross(way, up) / whole, cross(across, way) / whole};
        return std::isfinite(at.x) && std::isfinite(at.y) ? std::optional{at} : std::nullopt;
    };
    const auto lower = solve(corner[1] - corner[0], corner[2] - corner[1]);
    if (lower && lower->x >= lower->y) return lower;
    const auto upper = solve(corner[2] - corner[3], corner[3] - corner[0]);
    return upper ? upper : lower;
}
} // namespace

bool Viewport::has_outline_drawing() const {
    return outline_ && outline_->session == project_session() && scene_.document()->object(outline_->item);
}

bool Viewport::keeps_outline() const {
    return outline_ && outline_->session == project_session() && !outline_->now.points.empty();
}

std::size_t Viewport::drawn_outline_points() const { return has_outline_drawing() ? outline_->now.points.size() : 0; }

bool Viewport::drawing_outline() const {
    if (!has_outline_drawing() || tab_ != input::EditorTab::mesh || !editing_setup() ||
        outline_->character != previewed_character() || outline_->selection != selected_object()) return false;
    // Nothing is drawn on a hidden picture, such as the image of a slot that shows its mesh now.
    const auto item = std::ranges::find(scene_.items, outline_->item, &render::Item::id);
    return item != scene_.items.end() && item->visible && item->mesh;
}

bool Viewport::dragging_outline() const { return outline_ && outline_->press; }

bool Viewport::begin_outline() {
    scene_.prepare();
    const auto target = shape_target();
    const auto image = target || !can_generate_alpha_mesh() ? ObjectId{} : selected_image();
    if (!target && !image) return false;
    if (mesh_tool_ != MeshTool::none) activate_mesh_tool(MeshTool::none, {}, {});
    OutlineDrawing drawing;
    drawing.item = target ? target->attachment.id : image;
    drawing.mesh = target ? target->mesh.id : ObjectId{};
    drawing.selection = selected_object();
    drawing.character = previewed_character();
    drawing.session = project_session();
    outline_ = std::move(drawing);
    availability_dirty_ = true;
    return true;
}

void Viewport::resume_outline() {
    if (!has_outline_drawing()) return;
    if (outline_->character != previewed_character()) preview_character(outline_->character);
    if (outline_->selection != selected_object()) select_object(outline_->selection);
}

void Viewport::drop_outline() {
    if (!outline_) return;
    outline_.reset();
    scene_.preview_mesh_rest();
    scene_.preview_ffd_points({});
    availability_dirty_ = true;
    schedule_draw();
}

void Viewport::frame_outline() {
    scene_.prepare();
    const auto corners = picture_corners();
    if (!corners || size().isEmpty()) return;
    update_camera_size();
    BoundingBox2D picture;
    bool inside = true;
    for (const auto corner : *corners) {
        const auto at = camera_.screen(corner);
        inside = inside && at.x >= 8 && at.y >= 8 && at.x <= width() - 8 && at.y <= height() - 8;
        picture.expand(corner);
    }
    if (!inside) camera_.frame(picture);
    schedule_draw();
}

void Viewport::show_whole_picture() {
    if (!outline_) return;
    scene_.preview_ffd_points({});
    outline_->old_points.clear();
    outline_->old_lines.clear();
    const auto target = outline_->mesh && drawing_outline() ? shape_target() : std::nullopt;
    if (!target || target->mesh.id != outline_->mesh) return scene_.preview_mesh_rest();
    const auto& mesh = std::get<MeshDefinition>(target->mesh.rig);
    const auto picture = mesh_picture(*target);
    std::map<MeshVertexId, std::size_t> places;
    std::map<std::pair<MeshVertexId, MeshVertexId>, int> uses;
    for (const auto& face : mesh.triangles)
        for (std::size_t i = 0; i < 3; ++i) ++uses[std::minmax(face.vertices[i], face.vertices[(i + 1) % 3])];
    const auto place = [&](MeshVertexId id) {
        const auto [entry, fresh] = places.try_emplace(id, outline_->old_points.size());
        if (fresh) {
            const auto at = std::ranges::find(picture.spread, id, &MeshVertex::id)->position;
            outline_->old_points.push_back({(at.x - picture.crop[0]) / (picture.crop[2] - picture.crop[0]),
                                            1 - (at.y - picture.crop[1]) / (picture.crop[3] - picture.crop[1])});
        }
        return entry->second;
    };
    for (const auto& [line, count] : uses)
        if (count == 1) outline_->old_lines.push_back({place(line.first), place(line.second)});
    // Four of the points carry the whole picture. A smaller mesh stays as it is.
    if (mesh.vertices.size() < 4) return scene_.preview_mesh_rest();
    RigPose::RestPositions rest, texture;
    constexpr std::array corners{Vector2{0, 1}, Vector2{1, 1}, Vector2{1, 0}, Vector2{0, 0}};
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const Vector2 at{std::lerp(picture.crop[0], picture.crop[2], corners[i].x),
                         std::lerp(picture.crop[1], picture.crop[3], corners[i].y)};
        const auto map = mesh_uv_map(picture.spread, mesh.triangles, at);
        if (!map) return scene_.preview_mesh_rest();
        const auto position = map->local_to_world(at);
        rest.emplace(mesh.vertices[i].id, position);
        texture.emplace(mesh.vertices[i].id, mesh_uv_map(mesh.vertices, mesh.triangles, position)->local_to_world(position));
    }
    // Offsets of these points would bend the picture.
    std::map<ObjectId, Vector2> still;
    for (const auto id : document().children(outline_->mesh)) {
        const auto child = document().object(id);
        const auto* point = std::get_if<FfdVertexDefinition>(&child->rig);
        if (point && point->offset != Vector2{} && rest.contains(point->vertex)) still.emplace(id, Vector2{});
    }
    if (!still.empty()) scene_.preview_ffd_points(std::move(still));
    scene_.preview_mesh_rest(outline_->mesh, std::move(rest), {0, 1, 2, 0, 2, 3}, std::move(texture));
}

std::optional<std::array<Vector2, 4>> Viewport::picture_corners() const {
    if (!drawing_outline()) return {};
    const auto item = std::ranges::find(scene_.items, outline_->item, &render::Item::id);
    if (item == scene_.items.end() || !item->visible || !item->mesh || item->mesh->vertices.size() < 3) return {};
    const auto& vertices = item->mesh->vertices;
    const auto world = [&](double x, double y) { return item->transform.local_to_world({x, y}); };
    if (!outline_->mesh) {
        // An image without a mesh is a rectangle.
        BoundingBox2D sides;
        for (const auto& vertex : vertices) sides.expand({vertex.x, vertex.y});
        return std::array{world(sides.minimum.x, sides.minimum.y), world(sides.maximum.x, sides.minimum.y),
                          world(sides.maximum.x, sides.maximum.y), world(sides.minimum.x, sides.maximum.y)};
    }
    if (vertices.size() >= 4)
        return std::array{world(vertices[0].x, vertices[0].y), world(vertices[1].x, vertices[1].y),
                          world(vertices[2].x, vertices[2].y), world(vertices[3].x, vertices[3].y)};
    // The only triangle says where the rest of its picture lies.
    if (outline_->old_points.size() != 3) return {};
    const auto target = shape_target();
    if (!target) return {};
    const auto picture = mesh_picture(*target);
    std::array<Vector2, 3> at, drawn;
    for (std::size_t i = 0; i < 3; ++i) {
        at[i] = {(picture.spread[i].position.x - picture.crop[0]) / (picture.crop[2] - picture.crop[0]),
                 1 - (picture.spread[i].position.y - picture.crop[1]) / (picture.crop[3] - picture.crop[1])};
        drawn[i] = world(vertices[i].x, vertices[i].y);
    }
    const auto one = at[1] - at[0], two = at[2] - at[0];
    const auto whole = cross(one, two);
    if (whole == 0) return {};
    std::array<Vector2, 4> result;
    constexpr std::array corners{Vector2{0, 0}, Vector2{1, 0}, Vector2{1, 1}, Vector2{0, 1}};
    for (std::size_t i = 0; i < 4; ++i) {
        const auto way = corners[i] - at[0];
        result[i] = drawn[0] + (drawn[1] - drawn[0]) * (cross(way, two) / whole) + (drawn[2] - drawn[0]) * (cross(one, way) / whole);
    }
    return result;
}

std::optional<Viewport::OutlinePlace> Viewport::outline_place(Vector2 screen, bool free, std::optional<std::size_t> moved) const {
    const auto corners = picture_corners();
    if (!corners) return {};
    const auto& points = outline_->now.points;
    if (!free) {
        std::optional<Vector2> nearest;
        double best = snap_reach;
        for (const auto old : outline_->old_points) {
            bool taken = false;
            for (std::size_t i = 0; i < points.size(); ++i) taken |= points[i] == old && moved != i;
            const auto away = camera_.screen(in_picture(*corners, old)) - screen;
            if (taken || old.x < 0 || old.x > 1 || old.y < 0 || old.y > 1 || std::hypot(away.x, away.y) >= best) continue;
            best = std::hypot(away.x, away.y);
            nearest = old;
        }
        if (nearest) return OutlinePlace{*nearest, true};
    }
    const auto at = from_picture(*corners, camera_.world(screen));
    if (!at) return {};
    return OutlinePlace{{std::clamp(at->x, 0.0, 1.0), std::clamp(at->y, 0.0, 1.0)}, false};
}

std::optional<std::size_t> Viewport::outline_point_at(Vector2 screen) const {
    const auto corners = picture_corners();
    if (!corners) return {};
    std::optional<std::size_t> result;
    double best = point_reach;
    for (std::size_t i = 0; i < outline_->now.points.size(); ++i) {
        const auto away = camera_.screen(in_picture(*corners, outline_->now.points[i])) - screen;
        if (std::hypot(away.x, away.y) >= best) continue;
        best = std::hypot(away.x, away.y);
        result = i;
    }
    return result;
}

std::optional<std::size_t> Viewport::outline_line_at(Vector2 screen) const {
    const auto corners = picture_corners();
    const auto& points = outline_->now.points;
    if (!corners || points.size() < 2) return {};
    std::optional<std::size_t> result;
    double best = line_reach;
    for (std::size_t i = 0; i < points.size() - !outline_->now.closed; ++i) {
        const auto a = camera_.screen(in_picture(*corners, points[i]));
        const auto along = camera_.screen(in_picture(*corners, points[(i + 1) % points.size()])) - a, offset = screen - a;
        const auto share = (offset.x * along.x + offset.y * along.y) / (along.x * along.x + along.y * along.y);
        const auto away = offset - along * share;
        if (!(share > 0 && share < 1) || std::hypot(away.x, away.y) >= best) continue;
        best = std::hypot(away.x, away.y);
        result = i;
    }
    return result;
}

void Viewport::outline_step(OutlineState before) {
    outline_->undo.push_back(std::move(before));
    outline_->redo.clear();
    outline_edited();
}

void Viewport::outline_edited() {
    ++outline_version_;
    availability_dirty_ = true;
    schedule_draw();
    if (outline_changed_) outline_changed_(false);
}

void Viewport::press_outline(Vector2 screen, bool free) {
    constexpr std::size_t most_points = 256;
    scene_.prepare();
    show_whole_picture();
    auto& drawing = *outline_;
    OutlinePress press{drawing.now, {}, false};
    if (const auto hit = outline_point_at(screen)) {
        press.point = *hit;
        press.held = true;
    } else {
        const auto line = outline_line_at(screen);
        if (!line && drawing.now.closed) {
            drawing.now.selected.reset();
            return;
        }
        if (drawing.now.points.size() >= most_points)
            return show_notice(QStringLiteral("An outline has at most %1 points").arg(most_points));
        const auto place = outline_place(screen, free, {});
        if (!place || std::ranges::contains(drawing.now.points, place->at)) return;
        press.point = line ? *line + 1 : drawing.now.points.size();
        drawing.now.points.insert(drawing.now.points.begin() + static_cast<std::ptrdiff_t>(press.point), place->at);
    }
    drawing.now.selected = press.point;
    drawing.press = std::move(press);
    if (!drawing.press->held) outline_edited();
}

void Viewport::drag_outline(Vector2 screen, bool free) {
    auto& drawing = *outline_;
    const auto way = screen - press_at_;
    if (!moved_ && std::hypot(way.x, way.y) < drag_reach) return;
    moved_ = true;
    const auto place = outline_place(screen, free, drawing.press->point);
    if (!place || drawing.press->point >= drawing.now.points.size() || std::ranges::contains(drawing.now.points, place->at)) return;
    drawing.now.points[drawing.press->point] = place->at;
    outline_edited();
}

void Viewport::release_outline() {
    auto press = *std::exchange(outline_->press, std::nullopt);
    // A click on the first point closes the shape. A drag only moves it.
    if (press.held && !moved_) {
        if (press.point == 0) close_outline();
        return;
    }
    if (outline_->now.points != press.before.points) outline_step(std::move(press.before));
}

void Viewport::cancel_outline_drag() {
    if (!dragging_outline()) return;
    outline_->now = std::exchange(outline_->press, std::nullopt)->before;
    outline_edited();
}

bool Viewport::close_outline() {
    if (!drawing_outline() || outline_->press || outline_->now.closed || outline_->now.points.size() < 3) return false;
    auto before = outline_->now;
    outline_->now.closed = true;
    outline_->now.selected.reset();
    outline_step(std::move(before));
    return true;
}

bool Viewport::can_step_outline(bool redo) const {
    return drawing_outline() && !(redo ? outline_->redo : outline_->undo).empty();
}

bool Viewport::step_outline(bool redo) {
    if (!can_step_outline(redo)) return false;
    auto& from = redo ? outline_->redo : outline_->undo;
    auto& to = redo ? outline_->undo : outline_->redo;
    to.push_back(std::exchange(outline_->now, std::move(from.back())));
    from.pop_back();
    outline_edited();
    return true;
}

void Viewport::remove_outline_point() {
    auto& now = outline_->now;
    if (now.points.empty() || outline_->press) return;
    auto before = now;
    const auto row = now.selected && *now.selected < now.points.size() ? *now.selected : now.points.size() - 1;
    now.points.erase(now.points.begin() + static_cast<std::ptrdiff_t>(row));
    now.selected.reset();
    if (now.points.size() < 3) now.closed = false;
    outline_step(std::move(before));
}

QString Viewport::stage_drawn_outline() {
    scene_.prepare();
    if (!has_outline_drawing() && !begin_outline()) return QStringLiteral("Select a visible image or mesh.");
    outline_->faces.clear();
    outline_->crossing.clear();
    show_whole_picture();
    if (!drawing_outline()) {
        const auto name = QString::fromStdString(document().object(outline_->selection ? outline_->selection : outline_->item)->name);
        return outline_->selection == selected_object() && outline_->character == previewed_character()
            ? QStringLiteral("%1 is hidden. Show it to go on drawing.").arg(name)
            : QStringLiteral("Select %1 again to go on drawing.").arg(name);
    }
    const auto& [points, closed, selected] = outline_->now;
    const auto count = points.size();
    if (!count) return QStringLiteral("Click around the picture to draw the outline.");
    const auto have = count == 1 ? QStringLiteral("1 point") : QStringLiteral("%1 points").arg(count);
    outline_->crossing = crossing_outline_lines(points, closed);
    if (!outline_->crossing.empty()) return have + QStringLiteral(" · The red lines cross. Move a point or take one back.");
    if (count < 3) return have + QStringLiteral(" · Click the next point.");
    const auto corners = picture_corners();
    if (!corners) return QStringLiteral("The picture is not visible.");
    if (!closed && !crossing_outline_lines(points, true).empty())
        return have + QStringLiteral(" · Click the next point. The dashed line still crosses another one.");
    const auto across = (*corners)[1] - (*corners)[0], up = (*corners)[3] - (*corners)[0];
    auto outline = mesh_from_outline(points, {std::hypot(across.x, across.y), std::hypot(up.x, up.y)});
    if (!outline) return have + QStringLiteral(" · ") + QString::fromStdString(outline.error().detail);
    for (const auto& face : outline->triangles) {
        std::array<std::size_t, 3> rows;
        for (std::size_t i = 0; i < 3; ++i) rows[i] = static_cast<std::size_t>(face.vertices[i].sequence) - 1;
        outline_->faces.push_back(rows);
    }
    QString text;
    if (outline_->mesh) {
        const auto target = shape_target();
        text = target ? stage_mesh_shape(*target, *outline) : QStringLiteral("Select a visible mesh.");
    } else {
        text = stage_image_shape(outline_->item, std::move(*outline));
    }
    return closed ? text : QStringLiteral("Click the first point to close · ") + text;
}

void Viewport::draw_outline_drawing(double unit) {
    const auto corners = picture_corners();
    if (!corners) return;
    const auto fringe = unit * 0.7;
    constexpr render::Color teal{0.055f, 0.76f, 0.62f, 1}, red{1, 0.25f, 0.2f, 1}, dark{0.004f, 0.006f, 0.01f, 0.9f},
        orange{1, 0.39f, 0.035f, 1};
    const auto world = [&](Vector2 at) { return in_picture(*corners, at); };
    for (std::size_t i = 0; i < 4; ++i)
        geometry_.antialiased_line((*corners)[i], (*corners)[(i + 1) % 4], unit, fringe, {1, 1, 1, 0.45f});
    for (const auto& line : outline_->old_lines)
        for (const auto& [thick, color] : {std::pair{2.5, render::Color{0.004f, 0.006f, 0.01f, 0.3f}}, std::pair{1.0, render::Color{1, 1, 1, 0.45f}}})
            geometry_.antialiased_line(world(outline_->old_points[line[0]]), world(outline_->old_points[line[1]]), thick * unit, fringe, color);
    // A dark rim keeps them visible on light artwork.
    for (const auto point : outline_->old_points) {
        geometry_.disc(world(point), 4 * unit, fringe, {0.004f, 0.006f, 0.01f, 0.65f});
        geometry_.disc(world(point), 2.5 * unit, fringe, {0.8f, 0.85f, 0.9f, 0.9f});
    }

    const auto& [points, closed, selected] = outline_->now;
    std::vector<MeshLine> lines;
    if (closed)
        for (const auto& face : outline_->faces)
            for (std::size_t i = 0; i < 3; ++i) {
                const auto a = face[i], b = face[(i + 1) % 3];
                if (a < b && b < points.size() && b - a != 1 && b - a != points.size() - 1)
                    lines.push_back({world(points[a]), world(points[b]), MeshLineKind::automatic});
            }
    draw_mesh_lines(lines, unit);
    for (std::size_t i = 0; i + !closed < points.size(); ++i)
        geometry_.antialiased_line(world(points[i]), world(points[(i + 1) % points.size()]), 2 * unit, fringe,
                                   std::ranges::contains(outline_->crossing, i) ? red : teal);
    if (!closed && points.size() > 2) {
        const auto from = world(points.back()), way = world(points.front()) - from;
        const auto dashes = std::clamp(std::round(std::hypot(way.x, way.y) / (5 * unit)), 3.0, 300.0);
        for (double at = 0; at < dashes; at += 2)
            geometry_.antialiased_line(from + way * (at / dashes), from + way * (std::min(at + 1, dashes) / dashes), 1.5 * unit, fringe, teal);
    }
    const bool over = outline_pointer_ && pressed_button_ == Qt::NoButton;
    const auto hit = over ? outline_point_at(*outline_pointer_) : std::nullopt;
    const auto line = over && !hit ? outline_line_at(*outline_pointer_) : std::nullopt;
    if (over && !hit && (line || !closed))
        if (const auto next = outline_place(*outline_pointer_, command_key_, {})) {
            const auto at = world(next->at);
            if (!line && !points.empty()) geometry_.antialiased_line(world(points.back()), at, 1.25 * unit, fringe, {0.055f, 0.76f, 0.62f, 0.5f});
            geometry_.disc(at, 3 * unit, fringe, {1, 1, 1, 0.6f});
            if (next->snapped) geometry_.ring(at, 7 * unit, 1.5 * unit, fringe, render::white);
        }
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto at = world(points[i]);
        const bool chosen = selected == i;
        geometry_.disc(at, (chosen ? 5.75 : 4.5) * unit, fringe, dark);
        geometry_.disc(at, (chosen ? 4.5 : 3.25) * unit, fringe, chosen ? orange : render::white);
        const bool kept = outline_->press && outline_->press->point == i && std::ranges::contains(outline_->old_points, points[i]);
        if (hit == i || kept || (!closed && i == 0 && points.size() > 2))
            geometry_.ring(at, (hit == i ? 8 : 7) * unit, 1.5 * unit, fringe, hit == i || kept ? render::white : teal);
    }
}

} // namespace foundation
