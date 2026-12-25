#include "viewport.hpp"
#include "renderer/png.hpp"
#include "renderer/scene_renderer.hpp"
#include "../application/animation_panel.hpp"
#include "../application/row_notes.hpp"
#ifdef FOUNDATION_VIEWPORT_FORMAT
#include <foundation/project_format.hpp>
#endif

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QListWidget>
#include <QMenu>
#include <QDir>
#include <QDataStream>
#include <QEventLoop>
#include <QFile>
#include <QFocusEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTimer>
#include <QToolButton>

#include <algorithm>
#include <utility>

namespace foundation {
namespace {
// Test access to the Inspector, which another part of the editor owns.
template <class Widget>
Widget* inspector_widget(const QString& name) {
    for (auto* widget : QApplication::allWidgets())
        if (widget->objectName() == name)
            if (auto* found = qobject_cast<Widget*>(widget)) return found;
    return nullptr;
}
QListWidget* inspector_list(const QString& name) {
    return inspector_widget<QListWidget>("dynamo.inspector." + name + ".list");
}
} // namespace

const render::Item* Viewport::mesh_item() const {
    const auto found = std::ranges::find(scene_.items, mesh_attachment_, &render::Item::id);
    return found == scene_.items.end() || !found->visible || !found->mesh ? nullptr : &*found;
}

std::optional<MeshDefinition> Viewport::vertex_tool_geometry(ObjectId mesh) const {
    if (mesh_tool_ != MeshTool::vertex && mesh_tool_ != MeshTool::weights) return std::nullopt;
    const auto attachment = scene_.document()->object(mesh_attachment_);
    const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
    const auto record = binding && binding->mesh == mesh ? scene_.document()->object(mesh) : std::nullopt;
    const auto* geometry = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
    return geometry ? std::optional{*geometry} : std::nullopt;
}

std::optional<MeshVertexId> Viewport::selected_mesh_vertex(ObjectId mesh) const {
    if (mesh_selection_.size() != 1) return std::nullopt;
    const auto geometry = vertex_tool_geometry(mesh);
    const auto element = *mesh_selection_.begin();
    if (!geometry || geometry->topology_revision != mesh_selection_topology_ || element[0] != element[1] ||
        element[0] != element[2] || element[0] >= geometry->vertices.size()) return std::nullopt;
    return geometry->vertices[element[0]].id;
}

void Viewport::select_mesh_vertex(ObjectId mesh, MeshVertexId vertex) {
    const auto geometry = vertex_tool_geometry(mesh);
    if (!geometry || mesh_gesture_ || paint_gesture_) return;
    const auto found = std::ranges::find(geometry->vertices, vertex, &MeshVertex::id);
    if (found == geometry->vertices.end()) return;
    const auto index = static_cast<std::uint32_t>(found - geometry->vertices.begin());
    if (mesh_selection_ == decltype(mesh_selection_){{index, index, index}} &&
        mesh_selection_topology_ == geometry->topology_revision) return;
    // A staged weight preview belongs to the vertices that were selected when it was made.
    cancel_weight_cleanup();
    cancel_weight_copy();
    cancel_boundary_weld();
    mesh_selection_ = {{index, index, index}};
    mesh_selection_topology_ = geometry->topology_revision;
    availability_dirty_ = true;
    schedule_draw();
}

ObjectId Viewport::warp_tool_target() const {
    const auto& project = *scene_.document();
    const auto record = project.object(selected_object());
    if (!record) return {};
    if (std::holds_alternative<WarpDefinition>(record->rig)) return record->id;
    if (std::holds_alternative<WarpPointDefinition>(record->rig)) return record->parent;
    const auto* binding = std::get_if<MeshAttachmentDefinition>(&record->rig);
    if (!binding && !std::holds_alternative<MeshDefinition>(record->rig)) return {};
    const auto warps = mesh_warps(binding ? binding->mesh : record->id);
    if (std::ranges::contains(warps, mesh_warp_, &ObjectRecord::id)) return mesh_warp_;
    return warps.empty() ? ObjectId{} : warps.front().id;
}

const render::Item* Viewport::mesh_tool_target(MeshTool tool) const {
    const auto& project = *scene_.document();
    const auto character = project.object(previewed_character());
    const auto* link = character ? std::get_if<CharacterDefinition>(&character->rig) : nullptr;
    if (link && link->external && tool != MeshTool::weights) return nullptr;
    const auto source_record = [&](ObjectId id) {
        return tool == MeshTool::weights ? weight_source_record(id) : project.object(id);
    };
    const auto selected = selected_object();
    auto owner = source_record(selected);
    if (!owner) return nullptr;
    if (tool == MeshTool::warp) {
        if (!warp_tool_target()) return nullptr;
        while (owner && (std::holds_alternative<WarpDefinition>(owner->rig) ||
                         std::holds_alternative<WarpPointDefinition>(owner->rig)))
            owner = project.object(owner->parent);
        if (!owner) return nullptr;
    }
    if (tool == MeshTool::weights && std::holds_alternative<BoneDefinition>(owner->rig)) {
        // Posing a bone to check its weights keeps the painted mesh. Otherwise the front mesh of the bone is used.
        if (tab_ != input::EditorTab::weights) return nullptr;
        const render::Item* front = nullptr;
        for (const auto& item : scene_.items) {
            if (!item.visible || !item.mesh) continue;
            const auto attachment = source_record(item.id);
            const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
            const auto mesh = binding ? source_record(binding->mesh) : std::nullopt;
            const auto* geometry = mesh ? std::get_if<MeshDefinition>(&mesh->rig) : nullptr;
            if (!geometry || std::ranges::find(geometry->bones, selected, &MeshBindBone::id) == geometry->bones.end()) continue;
            if (item.id == weight_attachment_) return &item;
            front = &item;
        }
        return front;
    }
    const auto found = std::ranges::find_if(scene_.items, [&](const render::Item& item) {
        if (!item.visible || !item.mesh) return false;
        if (std::holds_alternative<MeshAttachmentDefinition>(owner->rig) && item.id != selected)
            return false;
        const auto attachment = source_record(item.id);
        const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
        if (!binding || (item.id != selected && binding->mesh != owner->id)) return false;
        if (tool != MeshTool::weights) return true;
        const auto mesh = source_record(binding->mesh);
        const auto* geometry = mesh ? std::get_if<MeshDefinition>(&mesh->rig) : nullptr;
        return geometry && (!link || !geometry->bones.empty());
    });
    return found == scene_.items.end() ? nullptr : &*found;
}

void Viewport::activate_mesh_tool(MeshTool tool, ObjectId attachment, ObjectId warp) {
    if (tool != MeshTool::none && drawing_outline()) {
        if (drawn_outline_points()) return show_notice(QStringLiteral("Apply or cancel the drawing first"));
        drop_outline();
        if (outline_changed_) outline_changed_(false);
    }
    ++mesh_edit_context_epoch_;
    cancel_input();
    mesh_selection_.clear();
    warp_selection_.clear();
    mesh_attachment_ = attachment;
    if (tool == MeshTool::weights) weight_attachment_ = attachment;
    mesh_warp_ = warp;
    // Every visit to the tool starts with plain movement.
    ffd_setup_ = false;
    if (tool != MeshTool::warp || mesh_tool_ != MeshTool::warp) warp_transform_ = FfdTransform::translate;
    mesh_tool_ = tool;
    transform_chosen_ = false;
    availability_dirty_ = true;
    if (input_actions_) input_actions_->refresh_availability();
}

void Viewport::start_mesh_points() {
    if (tab_ != input::EditorTab::mesh || mesh_tool_ == MeshTool::vertex) return;
    scene_.prepare();
    if (const auto* target = mesh_tool_target(MeshTool::vertex)) activate_mesh_tool(MeshTool::vertex, target->id, {});
}

void Viewport::edit_stack_viewport_controls() {
    const auto reject = [this](const char* reason) { mesh_edit_message_ = QString::fromUtf8(reason); };
    if (!stack_selection_) return;
    const auto& project = *scene_.document();
    const auto record = project.object(stack_selection_->mesh);
    const auto* mesh = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
    if (!mesh) return;
    const auto stage = std::ranges::find(mesh->stack, stack_selection_->operation, &DeformerOperation::id);
    if (stack_selection_->implicit_kind ? !mesh->stack.empty() : stage == mesh->stack.end()) return;
    const auto kind = stack_selection_->implicit_kind ? *stack_selection_->implicit_kind : stage->kind;
    if (kind != DeformerKind::ffd && kind != DeformerKind::warp)
        return reject("This stage has no editable viewport control points");

    const auto actor = project.object(previewed_character());
    const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
    if (link && (link->external || link->skeleton != record->parent))
        return reject("The current character cannot edit this mesh's master controls");

    if (kind == DeformerKind::ffd) {
        if (!deformation_animation_ || !deformation_animation_->is_animating())
            return reject("Switch to Animate to edit FFD offsets in the viewport");
        if (!deformation_animation_->can_edit_mesh_shape(record->id))
            return reject("Open a clip of this rig before editing this stage");
    }

    scene_.prepare();
    const auto* target = stack_viewport_target(record->id);
    if (!target) return reject("Select a visible mesh attachment before editing this stage");
    const bool reuse_active = target->id == mesh_attachment_;

    ObjectId warp;
    if (kind == DeformerKind::warp) {
        const auto warps = mesh_warps(record->id);
        const auto selected = project.object(selected_object());
        const auto lattice = selected && std::holds_alternative<WarpPointDefinition>(selected->rig)
            ? selected->parent : selected_object();
        if (selected_objects().size() == 1 &&
            std::ranges::find(warps, lattice, &ObjectRecord::id) != warps.end()) {
            warp = lattice;
        } else if (reuse_active && std::ranges::find(warps, mesh_warp_, &ObjectRecord::id) != warps.end()) {
            warp = mesh_warp_;
        } else {
            for (const auto& candidate : warps) {
                if (candidate.parent != record->id) continue;
                if (warp) return reject("Select a Warp lattice in the hierarchy first");
                warp = candidate.id;
            }
        }
        if (!warp) return reject("Add a Warp lattice to the mesh first");
    }
    const auto tool = warp ? MeshTool::warp : MeshTool::vertex;
    const auto attachment = target->id;
    if (mesh_tool_ != tool || mesh_attachment_ != attachment || mesh_warp_ != warp)
        activate_mesh_tool(tool, attachment, warp);
    mesh_edit_message_ = warp ? QStringLiteral("Warp stage controls · %1").arg(
        QString::fromStdString(project.object(warp)->name)) : QStringLiteral("FFD stage controls");
}

const render::Item* Viewport::stack_viewport_target(ObjectId mesh) const {
    const auto& project = *scene_.document();
    const auto matches = [&](const render::Item& item) {
        const auto attachment = project.object(item.id);
        const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
        return item.visible && item.mesh && binding && binding->mesh == mesh;
    };
    if (selected_objects().size() == 1) {
        const auto selected = project.object(selected_object());
        const auto* binding = selected ? std::get_if<MeshAttachmentDefinition>(&selected->rig) : nullptr;
        if (binding && binding->mesh == mesh) {
            const auto found = std::ranges::find(scene_.items, selected->id, &render::Item::id);
            return found != scene_.items.end() && matches(*found) ? &*found : nullptr;
        }
    }
    if (const auto* active = mesh_item(); active && matches(*active)) return active;
    const auto found = std::ranges::find_if(scene_.items, matches);
    if (found == scene_.items.end() || std::ranges::find_if(std::next(found), scene_.items.end(), matches) != scene_.items.end())
        return nullptr;
    return &*found;
}

bool Viewport::stack_preview_current() const {
    return stack_preview_ && stack_selection_ == stack_preview_->selection &&
        stack_preview_->session == project_session() && stack_preview_->revision == scene_.document()->revision() &&
        stack_preview_->pose == scene_.pose_generation();
}

void Viewport::toggle_stack_preview() {
    if (stack_preview_current()) {
        stack_preview_.reset();
        return;
    }
    stack_preview_.reset();
    if (!stack_selection_) return;
    scene_.prepare();
    const auto* target = stack_viewport_target(stack_selection_->mesh);
    if (!target) {
        mesh_edit_message_ = QStringLiteral("Select a visible mesh attachment before inspecting this stage");
        return;
    }
    auto stage = scene_.inspect_viewport_stage(target->id, stack_selection_->operation, stack_selection_->implicit_kind);
    if (!stage) {
        mesh_edit_message_ = QString::fromStdString(stage.error().detail);
        return;
    }
    mesh_edit_message_.clear();
    stack_preview_ = StackPreview{.selection = *stack_selection_, .attachment = target->id,
        .session = project_session(), .pose = scene_.pose_generation(),
        .revision = document().revision(), .stage = std::move(*stage)};
}

void Viewport::draw_stack_preview() {
    if (!stack_preview_current()) return;
    const auto item = std::ranges::find(scene_.items, stack_preview_->attachment, &render::Item::id);
    if (item == scene_.items.end() || !item->visible || !item->mesh) return;
    const auto& points = stack_preview_->stage.positions;
    if (points.size() != item->mesh->vertices.size()) return;
    constexpr render::Color stage_color{0.98f, 0.32f, 0.70f, 1};
    const auto unit = 1 / camera_.zoom;
    const auto& indices = item->mesh->indices;
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
        for (std::size_t edge = 0; edge < 3; ++edge)
            geometry_.line(points[indices[i + edge]], points[indices[i + (edge + 1) % 3]], 2 * unit, stage_color);
}

namespace {
using MeshElement = std::array<std::uint32_t, 3>;
Vector2 mesh_world(const render::Item& item, std::uint32_t index) {
    const auto& vertex = item.mesh->vertices[index];
    return item.transform.local_to_world({vertex.x, vertex.y});
}
void raise_fixture_host(QWidget& window) {
    window.show();
    window.raise();
    window.activateWindow();
    QT_WARNING_PUSH
    QT_WARNING_DISABLE_DEPRECATED
    QApplication::setActiveWindow(&window);
    QT_WARNING_POP
}
bool ensure_fixture_exposed(QWidget& window, QWindow& viewport) {
    if (viewport.isExposed()) return true;
    raise_fixture_host(window);
    QEventLoop wait;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
        if (viewport.isExposed()) wait.quit();
    });
    poll.start(10);
    QTimer::singleShot(1000, &wait, &QEventLoop::quit);
    wait.exec();
    return viewport.isExposed();
}
void watch_fixture_exposure(QWidget& window, QWindow& viewport, QTimer& timer) {
    QObject::connect(&timer, &QTimer::timeout, &timer, [&window, &viewport] {
        if (!viewport.isExposed()) raise_fixture_host(window);
    });
    timer.start(100);
}
constexpr render::Color own_edge_color{1, 0.39f, 0.035f, 1};
std::set<MeshElement> mesh_elements(const render::Mesh& mesh, bool edges, bool faces) {
    std::set<MeshElement> result;
    if (faces) {
        for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
            result.insert({mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]});
    } else if (edges) {
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3)
            for (std::size_t j = 0; j < 3; ++j) {
                const auto pair = std::minmax(mesh.indices[i + j], mesh.indices[i + (j + 1) % 3]);
                result.insert({pair.first, pair.second, pair.second});
            }
    } else {
        for (std::uint32_t index = 0; index < mesh.vertices.size(); ++index)
            result.insert({index, index, index});
    }
    return result;
}

std::optional<MeshElement> mesh_element_at(const render::Item& item, const auto& camera,
    Vector2 screen, const std::set<MeshElement>& elements, bool faces) {
    std::optional<MeshElement> hit;
    double best = 9;
    for (const auto& element : elements) {
        const auto a = camera.screen(mesh_world(item, element[0]));
        const auto b = camera.screen(mesh_world(item, element[1]));
        if (faces) {
            const auto c = camera.screen(mesh_world(item, element[2]));
            const auto turn = [](Vector2 first, Vector2 second) { return first.x * second.y - first.y * second.x; };
            const auto side1 = turn(b - a, screen - a);
            const auto side2 = turn(c - b, screen - b);
            const auto side3 = turn(a - c, screen - c);
            if (std::abs(turn(b - a, c - a)) > 1e-8 &&
                ((side1 >= 0 && side2 >= 0 && side3 >= 0) || (side1 <= 0 && side2 <= 0 && side3 <= 0))) {
                hit = element;
                break;
            }
            continue;
        }
        const auto direction = b - a;
        const auto length = direction.x * direction.x + direction.y * direction.y;
        const auto offset = screen - a;
        const auto t = length == 0 ? 0.0 : std::clamp((offset.x * direction.x + offset.y * direction.y) / length, 0.0, 1.0);
        const auto difference = offset - direction * t;
        const auto distance = std::hypot(difference.x, difference.y);
        if (distance < best) {
            best = distance;
            hit = element;
        }
    }
    return hit;
}

}

std::optional<ObjectRecord> Viewport::viewport_mesh_record() const {
    if (mesh_tool_ != MeshTool::vertex && mesh_tool_ != MeshTool::edge && mesh_tool_ != MeshTool::face)
        return {};
    const auto* item = mesh_item();
    if (!item) return {};
    const auto& project = *scene_.document();
    const auto row = project.object(item->id);
    const auto* attachment = row ? std::get_if<MeshAttachmentDefinition>(&row->rig) : nullptr;
    const auto mesh = attachment ? project.object(attachment->mesh) : std::nullopt;
    const auto character = project.object(previewed_character());
    const auto* link = character ? std::get_if<CharacterDefinition>(&character->rig) : nullptr;
    if (!mesh || (link && (link->external || link->skeleton != mesh->parent)) ||
        (selected_object() != row->id && selected_object() != mesh->id))
        return {};
    return mesh;
}

bool Viewport::adding_points() const {
    return mesh_tool_ == MeshTool::vertex && !ffd_setup_ && input_actions_ &&
        input_actions_->mode() == input::EditorMode::setup;
}

std::optional<Viewport::NewMeshPoint> Viewport::new_mesh_point(Vector2 screen) const {
    const auto* item = mesh_item();
    if (!item || !adding_points() || !viewport_mesh_record()) return std::nullopt;
    const auto corner = [&](std::uint32_t index) { return camera_.screen(mesh_world(*item, index)); };
    if (const auto edge = mesh_element_at(*item, camera_, screen, mesh_elements(*item->mesh, true, false), false)) {
        const auto a = corner((*edge)[0]), along = corner((*edge)[1]) - a, offset = screen - a;
        const auto share = (offset.x * along.x + offset.y * along.y) / (along.x * along.x + along.y * along.y);
        const auto away = offset - along * share;
        if (share > 0 && share < 1 && std::hypot(away.x, away.y) <= 6)
            return NewMeshPoint{camera_.world(a + along * share), {{(*edge)[0], 1 - share}, {(*edge)[1], share}}};
    }
    const auto cross = [](Vector2 a, Vector2 b) { return a.x * b.y - a.y * b.x; };
    const auto& indices = item->mesh->indices;
    // The last face is drawn on top.
    for (auto end = indices.size(); end >= 3; end -= 3) {
        const std::array face{indices[end - 3], indices[end - 2], indices[end - 1]};
        const auto a = corner(face[0]), one = corner(face[1]) - a, two = corner(face[2]) - a, offset = screen - a;
        const auto whole = cross(one, two);
        const auto second = cross(offset, two) / whole, third = cross(one, offset) / whole;
        if (std::isfinite(second) && std::isfinite(third) && second > 0 && third > 0 && second + third < 1)
            return NewMeshPoint{camera_.world(screen),
                {{face[0], 1 - second - third}, {face[1], second}, {face[2], third}}, face};
    }
    return std::nullopt;
}

namespace {
bool mesh_can_refresh(const MeshDefinition& mesh) {
    return refresh_mesh_triangles(mesh.vertices, mesh.triangles, mesh.vertices, mesh.edges).has_value();
}
}

std::vector<std::uint32_t> Viewport::joined_points(const NewMeshPoint& point) const {
    const auto record = viewport_mesh_record();
    if (!record) return {};
    const auto& mesh = std::get<MeshDefinition>(record->rig);
    std::vector<std::uint32_t> result;
    const bool on_edge = point.corners.size() == 2;
    // Rebuilding a large mesh for every move of the pointer would be slow. There the lines show the clicked triangle.
    constexpr std::size_t most_points = 400;
    if (mesh.vertices.size() <= most_points) {
        MeshVertex added;
        added.id = {std::numeric_limits<std::uint64_t>::max(), 1};
        for (const auto& [row, share] : point.corners) {
            if (row >= mesh.vertices.size()) return {};
            added.position = added.position + mesh.vertices[row].position * share;
        }
        auto vertices = mesh.vertices;
        vertices.push_back(added);
        std::vector<MeshTriangle> triangles;
        const auto id = [&](std::size_t corner) { return mesh.vertices[point.corners[corner].first].id; };
        for (const auto& face : mesh.triangles) {
            bool split = false;
            for (std::size_t i = 0; i < 3 && !split; ++i) {
                const auto a = face.vertices[i], b = face.vertices[(i + 1) % 3], c = face.vertices[(i + 2) % 3];
                if (on_edge) {
                    split = (a == id(0) && b == id(1)) || (a == id(1) && b == id(0));
                    if (split) triangles.insert(triangles.end(), {{face.id, {a, added.id, c}}, {face.id, {added.id, b, c}}});
                } else if (std::ranges::is_permutation(face.vertices, std::array{id(0), id(1), id(2)})) {
                    split = true;
                    triangles.insert(triangles.end(),
                        {{face.id, {a, b, added.id}}, {face.id, {b, c, added.id}}, {face.id, {c, a, added.id}}});
                }
            }
            if (!split) triangles.push_back(face);
        }
        auto edges = mesh.edges;
        if (on_edge)
            for (auto& edge : edges)
                if (std::ranges::is_permutation(edge, std::array{id(0), id(1)})) {
                    edge = {id(0), added.id};
                    edges.push_back({id(1), added.id});
                    break;
                }
        if (const auto refreshed = refresh_mesh_triangles(vertices, triangles, vertices, edges)) {
            std::set<MeshVertexId> around;
            for (const auto& corners : *refreshed)
                if (std::ranges::contains(corners, added.id)) around.insert(corners.begin(), corners.end());
            for (std::uint32_t row = 0; row < mesh.vertices.size(); ++row)
                if (around.contains(mesh.vertices[row].id)) result.push_back(row);
            return result;
        }
    }
    if (!on_edge) return {point.face.begin(), point.face.end()};
    for (const auto& face : mesh.triangles) {
        const auto holds = [&](std::size_t corner) {
            return std::ranges::contains(face.vertices, mesh.vertices[point.corners[corner].first].id);
        };
        if (!holds(0) || !holds(1)) continue;
        for (std::uint32_t row = 0; row < mesh.vertices.size(); ++row)
            if (std::ranges::contains(face.vertices, mesh.vertices[row].id)) result.push_back(row);
    }
    return result;
}

void Viewport::remove_mesh_points(std::span<const std::uint32_t> rows) {
    const auto record = viewport_mesh_record();
    if (!record || rows.empty()) return;
    const auto& mesh = std::get<MeshDefinition>(record->rig);
    RemoveMeshElements removal{record->id, mesh.topology_revision, {}, {}, mesh_can_refresh(mesh)};
    for (const auto row : rows)
        if (row < mesh.vertices.size()) removal.vertices.push_back(mesh.vertices[row].id);
    const auto result = document().execute(removal, {document().id(), document().revision(),
        rows.size() == 1 ? "Remove Mesh Point" : "Remove Mesh Points"});
    availability_dirty_ = true;
    if (!result) {
        const auto reason = QString::fromStdString(result.error().detail);
        show_notice((rows.size() == 1 ? QStringLiteral("The point stays: %1") : QStringLiteral("The points stay: %1")).arg(reason));
        return;
    }
    mesh_selection_.clear();
    mesh_edit_message_.clear();
}

bool Viewport::delete_mesh_selection() {
    if (drawing_outline()) {
        remove_outline_point();
        return true;
    }
    if (tab_ != input::EditorTab::mesh || !viewport_mesh_record()) return false;
    if (can_edit_mesh(MeshEdit::remove)) edit_viewport_mesh(MeshEdit::remove);
    else show_notice(mesh_tool_ == MeshTool::edge ? QStringLiteral("Select an edge that you have drawn to remove it")
                                                  : QStringLiteral("Select a point to remove it"));
    schedule_draw();
    return true;
}

bool Viewport::remove_clicked_point(Vector2 screen) {
    const auto* item = mesh_item();
    const auto record = viewport_mesh_record();
    if (!item || !record || !adding_points()) return false;
    const auto& mesh = std::get<MeshDefinition>(record->rig);
    const auto hit = mesh_element_at(*item, camera_, screen, mesh_elements(*item->mesh, false, false), false);
    if (!hit || (*hit)[0] >= mesh.vertices.size() || mesh.vertices[(*hit)[0]].id == fresh_point_) return false;
    remove_mesh_points(std::array{(*hit)[0]});
    return true;
}

void Viewport::insert_mesh_point(const NewMeshPoint& point) {
    const auto record = viewport_mesh_record();
    if (!record) return;
    const auto& mesh = std::get<MeshDefinition>(record->rig);
    if (std::ranges::any_of(point.corners, [&](const auto& corner) { return corner.first >= mesh.vertices.size(); })) return;
    const auto id = [&](std::size_t corner) { return mesh.vertices[point.corners[corner].first].id; };
    const bool refresh = mesh_can_refresh(mesh);
    std::optional<ProjectCommand> command;
    if (point.corners.size() == 2) {
        command = SplitMeshEdge{record->id, mesh.topology_revision, id(0), id(1), point.corners[1].second, refresh};
    } else {
        const auto face = std::ranges::find_if(mesh.triangles, [&](const MeshTriangle& triangle) {
            return std::ranges::is_permutation(triangle.vertices, std::array{id(0), id(1), id(2)});
        });
        if (face == mesh.triangles.end()) return;
        Vector2 rest;
        for (const auto& [index, share] : point.corners) rest = rest + mesh.vertices[index].position * share;
        command = SplitMeshFace{record->id, mesh.topology_revision, face->id, rest, refresh};
    }
    const auto result = document().execute(*command, {document().id(), document().revision(), "Add Mesh Point"});
    if (!result) {
        mesh_edit_message_ = QString::fromStdString(result.error().detail);
        show_notice(QStringLiteral("No point added: %1").arg(mesh_edit_message_));
        return;
    }
    mesh_edit_message_.clear();
    const auto updated = std::get<MeshDefinition>(document().object(record->id)->rig);
    const auto added = static_cast<std::uint32_t>(updated.vertices.size() - 1);
    mesh_selection_ = {{added, added, added}};
    mesh_selection_topology_ = updated.topology_revision;
    fresh_point_ = updated.vertices.back().id;
    availability_dirty_ = true;
}

bool Viewport::can_edit_mesh(MeshEdit operation) const {
    const auto record = viewport_mesh_record();
    if (!record || mesh_gesture_) return false;
    const auto& mesh = std::get<MeshDefinition>(record->rig);
    if (operation == MeshEdit::triangulate) return true;
    if (operation == MeshEdit::triangulate_outline) return !mesh.triangles.empty();
    if (mesh_selection_topology_ != mesh.topology_revision || mesh_selection_.empty()) return false;
    switch (operation) {
    case MeshEdit::face: return mesh_tool_ == MeshTool::vertex && mesh_selection_.size() == 3;
    case MeshEdit::split:
    case MeshEdit::flip: return mesh_tool_ == MeshTool::edge && mesh_selection_.size() == 1;
    case MeshEdit::uv: return mesh_tool_ == MeshTool::vertex && mesh_selection_.size() == 1;
    default: return true;
    }
}

void Viewport::select_mesh_boundary_loop() {
    if (!can_edit_mesh(MeshEdit::split)) return;
    const auto* item = mesh_item();
    if (!item) return;

    const auto seed = *mesh_selection_.begin();
    const auto edges = render::mesh_boundary(item->mesh->indices);
    if (!std::ranges::binary_search(edges, render::BoundaryEdge{seed[0], seed[1]})) return;

    std::map<std::uint32_t, unsigned> degree;
    for (const auto& edge : edges)
        for (const auto vertex : edge) ++degree[vertex];
    for (const auto& path : render::boundary_paths(edges)) {
        if (path.size() < 4 || path.front() != path.back() ||
            !std::ranges::all_of(path, [&](auto vertex) { return degree.at(vertex) == 2; }))
            continue;
        std::set<MeshElement> loop;
        for (std::size_t i = 1; i < path.size(); ++i) {
            const auto [a, b] = std::minmax(path[i - 1], path[i]);
            loop.insert({a, b, b});
        }
        if (!loop.contains(seed)) continue;
        mesh_selection_ = std::move(loop);
        availability_dirty_ = true;
        return;
    }
}

void Viewport::edit_viewport_mesh(MeshEdit operation) {
    if (!can_edit_mesh(operation)) return;
    const auto record = viewport_mesh_record();
    const auto& mesh = std::get<MeshDefinition>(record->rig);
    const auto target = record->id;
    const auto topology = mesh.topology_revision;
    const EditContext context{document().id(), document().revision()};
    const auto session = project_session();
    const auto epoch = mesh_edit_context_epoch_;
    const auto attachment = mesh_attachment_;
    const auto character = previewed_character();
    const auto tool = mesh_tool_;
    const auto selection = mesh_selection_;
    auto* parent = QApplication::activeWindow();
    const auto scope = write_scope(target);
    ProjectCommand command;
    if (operation == MeshEdit::split || operation == MeshEdit::flip) {
        const auto edge = *selection.begin();
        if (edge[1] >= mesh.vertices.size()) return;
        const auto first = mesh.vertices[edge[0]].id;
        const auto second = mesh.vertices[edge[1]].id;
        if (operation == MeshEdit::split) command = SplitMeshEdge{target, topology, first, second};
        else command = FlipMeshEdge{target, topology, first, second};
    } else if (operation == MeshEdit::triangulate_outline) {
        // The displayed mesh can lag an undo or a topology edit. Read the authoritative faces.
        std::map<MeshVertexId, std::uint32_t> indices;
        for (std::uint32_t i = 0; i < mesh.vertices.size(); ++i)
            indices.emplace(mesh.vertices[i].id, i);
        std::vector<std::uint32_t> corners;
        corners.reserve(mesh.triangles.size() * 3);
        for (const auto& face : mesh.triangles)
            for (const auto vertex : face.vertices)
                corners.push_back(indices.at(vertex));
        const auto paths = render::boundary_paths(render::mesh_boundary(corners));
        TriangulateMesh rebuild{target, topology, {}};
        for (const auto& path : paths) {
            if (path.size() < 4 || path.front() != path.back()) {
                mesh_edit_message_ = QStringLiteral("Mesh contours must be closed rings.");
                return;
            }
            auto& ring = rebuild.contours.emplace_back();
            for (const auto index : std::span(path).first(path.size() - 1))
                ring.push_back(mesh.vertices[index].id);
        }
        if (tool == MeshTool::edge && mesh_selection_topology_ == topology)
            for (const auto& element : selection)
                if (element[1] < mesh.vertices.size())
                    rebuild.constraints.push_back({mesh.vertices[element[0]].id, mesh.vertices[element[1]].id});
        if (QMessageBox::question(parent, QStringLiteral("Triangulate Mesh Outline"),
                scope + QStringLiteral("\nRebuild the faces from the contours and preserve selected edges?")) !=
            QMessageBox::Yes) return;
        command = std::move(rebuild);
    } else if (operation == MeshEdit::remove) {
        RemoveMeshElements removal{target, topology, {}, {}};
        if (tool == MeshTool::vertex) {
            std::vector<std::uint32_t> rows;
            for (const auto& vertex : selection) rows.push_back(vertex[0]);
            return remove_mesh_points(rows);
        } else if (tool == MeshTool::edge) {
            return remove_own_edges();
        } else {
            for (const auto& face : mesh.triangles) {
                const auto selected = [&](const MeshElement& element) {
                    for (unsigned i = 0; i < 3; ++i)
                        if (element[i] >= mesh.vertices.size() ||
                            std::ranges::find(face.vertices, mesh.vertices[element[i]].id) == face.vertices.end())
                            return false;
                    return true;
                };
                if (std::ranges::any_of(selection, selected)) removal.faces.push_back(face.id);
            }
        }
        command = std::move(removal);
    } else if (operation == MeshEdit::face) {
        AddMeshFace face{target, topology, {}};
        std::array<Vector2, 3> positions;
        std::size_t index = 0;
        for (const auto& element : selection) {
            if (element[0] >= mesh.vertices.size()) return;
            const auto& vertex = mesh.vertices[element[0]];
            positions[index] = vertex.position;
            face.vertices[index++] = vertex.id;
        }
        const auto a = positions[1] - positions[0], b = positions[2] - positions[0];
        if (a.x * b.y - a.y * b.x < 0) std::swap(face.vertices[1], face.vertices[2]);
        command = face;
    } else {
        const auto uv_index = selection.empty() ? 0U : selection.begin()->front();
        if (operation == MeshEdit::uv && uv_index >= mesh.vertices.size()) return;
        const auto title = operation == MeshEdit::uv ? QStringLiteral("Edit Mesh UV") :
            QStringLiteral("Triangulate Boundary");
        const auto prompt = operation == MeshEdit::uv ? QStringLiteral("U, V") :
                QStringLiteral("Enter ordered vertex numbers starting at 1. Separate contour rings with ';'. "
                               "After '|', enter constraint endpoint pairs separated by ';'. Replaces existing faces.");
        QString initial;
        if (operation == MeshEdit::uv) {
            const auto uv = mesh.vertices[uv_index].uv;
            initial = QStringLiteral("%1, %2").arg(uv.x, 0, 'g', 17).arg(uv.y, 0, 'g', 17);
        }
        bool ok = false;
        const auto text = QInputDialog::getText(parent, title, scope + QStringLiteral("\n") + prompt,
                                               QLineEdit::Normal, initial, &ok);
        if (!ok) return;
        const auto fields = text.split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
        const auto invalid = [&] { mesh_edit_message_ = QStringLiteral("Invalid mesh coordinates or boundary indices."); };
        if (operation == MeshEdit::triangulate) {
            TriangulateMesh triangulate{target, topology, {}};
            const auto sections = text.split('|');
            if (sections.size() > 2) return invalid();
            const auto read_vertices = [&](const QString& group, std::vector<MeshVertexId>& ids) {
                for (const auto& field : group.split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts)) {
                    bool numeric = false;
                    const auto row = field.toULongLong(&numeric);
                    if (!numeric || row == 0 || row > mesh.vertices.size()) return false;
                    ids.push_back(mesh.vertices[static_cast<std::size_t>(row - 1)].id);
                }
                return !ids.empty();
            };
            const auto rings = sections.front().split(';');
            if (rings.size() == 1 && sections.size() == 1) {
                if (!read_vertices(rings.front(), triangulate.boundary)) return invalid();
            } else {
                for (const auto& ring : rings)
                    if (!read_vertices(ring, triangulate.contours.emplace_back())) return invalid();
                if (sections.size() == 2) {
                    for (const auto& pair : sections.back().split(';')) {
                        std::vector<MeshVertexId> endpoints;
                        if (!read_vertices(pair, endpoints) || endpoints.size() != 2) return invalid();
                        triangulate.constraints.push_back({endpoints[0], endpoints[1]});
                    }
                }
            }
            command = std::move(triangulate);
        } else {
            if (fields.size() != 2) return invalid();
            std::array<double, 2> values{};
            for (int i = 0; i < 2; ++i) {
                const auto value = fields[i].toDouble(&ok);
                if (!ok || !std::isfinite(value)) return invalid();
                values[static_cast<std::size_t>(i)] = value;
            }
            command = EditMeshVertices{target, topology, {{mesh.vertices[uv_index].id, {}, Vector2{values[0], values[1]}}}};
        }
    }
    if (project_session() != session || mesh_edit_context_epoch_ != epoch ||
        previewed_character() != character || mesh_attachment_ != attachment ||
        mesh_tool_ != tool || mesh_selection_ != selection ||
        input_actions_->mode() != input::EditorMode::setup || viewport_mesh_record() != record) {
        mesh_edit_message_ = QStringLiteral("Mesh edit cancelled because its authoring context changed.");
        return;
    }
    const auto result = document().execute(command, context);
    if (!result) {
        mesh_edit_message_ = QString::fromStdString(result.error().detail);
        return;
    }
    if (const auto updated = document().object(target);
        updated && std::get<MeshDefinition>(updated->rig).topology_revision != topology)
        mesh_selection_.clear();
    mesh_edit_message_.clear();
    availability_dirty_ = true;
}

bool Viewport::can_adjust_attachment_uv() const {
    const auto selected = scene_.document()->object(selected_object());
    const auto owner = scene_.document()->object(previewed_character());
    const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
    if (!selected || selected_.size() != 1 || !std::holds_alternative<MeshAttachmentDefinition>(selected->rig) ||
        (link && link->external)) return false;
    if (link) {
        auto root = selected;
        while (root && root->parent) root = scene_.document()->object(root->parent);
        if (!root || root->id != link->skeleton) return false;
    }
    const auto item = std::ranges::find(scene_.items, selected->id, &render::Item::id);
    return item != scene_.items.end() && item->visible;
}

namespace {
class AttachmentUvCanvas final : public QWidget {
public:
    AttachmentUvCanvas(render::Mesh mesh, QImage texture, QWidget* parent)
        : QWidget(parent), mesh_(std::move(mesh)), texture_(std::move(texture)) {
        setObjectName(QStringLiteral("mesh.attachment_uv_canvas"));
        setAccessibleName(QStringLiteral("Texture and attachment UV wireframe"));
        setMinimumSize(240, 200);
        setFocusPolicy(Qt::StrongFocus);
    }
    /// The place of the texture, with its proportions.
    [[nodiscard]] QRectF plot() const {
        const auto area = QRectF(rect()).adjusted(24, 24, -24, -24);
        const auto size = QSizeF(texture_.isNull() ? QSize(1, 1) : texture_.size()).scaled(area.size(), Qt::KeepAspectRatio);
        return {area.center() - QPointF(size.width(), size.height()) / 2, size};
    }
    [[nodiscard]] Vector2 offset() const { return offset_; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(30, 38, 47));
        const auto area = plot();
        if (!texture_.isNull()) painter.drawImage(area, texture_);
        painter.setPen(QColor(85, 214, 209));
        for (std::size_t i = 0; i < mesh_.indices.size(); i += 3) {
            QPolygonF face;
            for (std::size_t j = 0; j < 3; ++j) {
                const auto& vertex = mesh_.vertices[mesh_.indices[i + j]];
                face << QPointF(area.left() + (vertex.u + offset_.x) * area.width(),
                               area.top() + (vertex.v + offset_.y) * area.height());
            }
            painter.drawPolygon(face);
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        anchor_ = event->position();
        initial_ = offset_;
        event->accept();
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (!anchor_ || !(event->buttons() & Qt::LeftButton)) return;
        const auto delta = event->position() - *anchor_;
        const auto area = plot();
        offset_ = initial_ + Vector2{delta.x() / area.width(), delta.y() / area.height()};
        update();
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        anchor_.reset();
        event->accept();
    }

private:
    render::Mesh mesh_;
    QImage texture_;
    std::optional<QPointF> anchor_;
    Vector2 initial_{};
    Vector2 offset_{};
};

/// Picks vertices of a mesh over its texture and drags their coordinates.
class VertexUvCanvas final : public QWidget {
public:
    VertexUvCanvas(const MeshDefinition& mesh, const Transform2D& mapping, QImage texture, std::set<std::uint32_t> selected,
                   QWidget* parent)
        : QWidget(parent), mapping_(mapping), texture_(std::move(texture)), selected_(std::move(selected)) {
        setObjectName(QStringLiteral("mesh.vertex_uv_canvas"));
        setAccessibleName(QStringLiteral("Texture and vertex texture coordinates"));
        setMinimumSize(240, 200);
        setFocusPolicy(Qt::StrongFocus);
        bounds_.expand(Vector2{0, 0});
        bounds_.expand(Vector2{1, 1});
        std::map<MeshVertexId, std::uint32_t> rows;
        for (const auto& vertex : mesh.vertices) {
            rows.emplace(vertex.id, static_cast<std::uint32_t>(uv_.size()));
            uv_.push_back(mapping_.local_to_world(vertex.uv));
            bounds_.expand(uv_.back());
        }
        for (const auto& face : mesh.triangles)
            faces_.push_back({rows.at(face.vertices[0]), rows.at(face.vertices[1]), rows.at(face.vertices[2])});
        original_ = uv_;
    }
    /// The moved vertices in the coordinates that the mesh stores.
    [[nodiscard]] std::map<std::uint32_t, Vector2> changes() const {
        std::map<std::uint32_t, Vector2> result;
        if (const auto inverse = mapping_.inverse())
            for (std::uint32_t row = 0; row < uv_.size(); ++row)
                if (uv_[row] != original_[row]) result.emplace(row, inverse->local_to_world(uv_[row]));
        return result;
    }
    [[nodiscard]] QPointF location(std::uint32_t row) const { return display(uv_.at(row)); }
    [[nodiscard]] const std::set<std::uint32_t>& selected() const { return selected_; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(30, 38, 47));
        painter.setRenderHint(QPainter::Antialiasing);
        if (!texture_.isNull()) painter.drawImage(QRectF(display({0, 0}), display({1, 1})), texture_);
        painter.setPen(QColor(85, 214, 209));
        for (const auto& face : faces_) {
            QPolygonF outline;
            for (const auto row : face) outline << display(uv_[row]);
            painter.drawPolygon(outline);
        }
        for (std::uint32_t row = 0; row < uv_.size(); ++row) {
            const bool picked = selected_.contains(row);
            painter.setPen(QColor(20, 26, 33));
            painter.setBrush(picked ? QColor(255, 191, 64) : QColor(85, 214, 209));
            painter.drawEllipse(display(uv_[row]), picked ? 5 : 3, picked ? 5 : 3);
        }
        if (box_) {
            painter.setPen(QColor(255, 191, 64));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(*box_);
        }
        if (hasFocus()) {
            painter.setPen(QColor(255, 191, 64));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(rect().adjusted(0, 0, -1, -1));
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        event->accept();
        const bool additive = event->modifiers().testAnyFlags(Qt::ShiftModifier | Qt::ControlModifier);
        std::optional<std::uint32_t> hit;
        double best = 9;
        for (std::uint32_t row = 0; row < uv_.size(); ++row) {
            const auto delta = display(uv_[row]) - event->position();
            // A selected vertex wins over another one at the same place.
            const auto distance = std::hypot(delta.x(), delta.y()) - (selected_.contains(row) ? 0.5 : 0);
            if (distance < best) best = distance, hit = row;
        }
        anchor_ = event->position();
        before_ = uv_;
        if (!hit) {
            if (!additive) selected_.clear();
            box_ = QRectF(*anchor_, *anchor_);
        } else if (additive && selected_.erase(*hit)) {
            anchor_.reset();
        } else {
            if (!additive && !selected_.contains(*hit)) selected_.clear();
            selected_.insert(*hit);
        }
        update();
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (!anchor_ || !(event->buttons() & Qt::LeftButton)) return;
        event->accept();
        const auto moved = event->position() - *anchor_;
        if (box_) box_ = QRectF(*anchor_, event->position()).normalized();
        else if (dragging_ || std::hypot(moved.x(), moved.y()) >= 3) {
            dragging_ = true;
            shift({moved.x() / scale(), moved.y() / scale()}, before_);
        }
        update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        event->accept();
        if (box_)
            for (std::uint32_t row = 0; row < uv_.size(); ++row)
                if (box_->contains(display(uv_[row]))) selected_.insert(row);
        finish();
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape && anchor_) {
            uv_ = before_;
            finish();
            return;
        }
        if (event->matches(QKeySequence::SelectAll)) {
            for (std::uint32_t row = 0; row < uv_.size(); ++row) selected_.insert(row);
            update();
            return;
        }
        const auto step = (event->modifiers().testFlag(Qt::ShiftModifier) ? 10 : 1) / scale();
        const auto direction = event->key() == Qt::Key_Left ? Vector2{-step, 0} : event->key() == Qt::Key_Right ? Vector2{step, 0} :
            event->key() == Qt::Key_Up ? Vector2{0, -step} : event->key() == Qt::Key_Down ? Vector2{0, step} : Vector2{};
        if (direction == Vector2{} || anchor_) return QWidget::keyPressEvent(event);
        shift(direction, std::vector(uv_));
        update();
    }

private:
    void finish() {
        anchor_.reset();
        box_.reset();
        dragging_ = false;
        update();
    }
    void shift(Vector2 delta, const std::vector<Vector2>& from) {
        for (const auto row : selected_) uv_[row] = from[row] + delta;
    }
    // One scale for both axes keeps the drag direction and the texture proportions of the UV square.
    [[nodiscard]] double scale() const {
        const auto size = bounds_.maximum - bounds_.minimum;
        return std::max(1.0, std::min((width() - 32) / size.x, (height() - 32) / size.y));
    }
    [[nodiscard]] QPointF display(Vector2 uv) const {
        const auto from_center = (uv - (bounds_.minimum + bounds_.maximum) * 0.5) * scale();
        return {width() * 0.5 + from_center.x, height() * 0.5 + from_center.y};
    }
    Transform2D mapping_;
    QImage texture_;
    std::set<std::uint32_t> selected_;
    BoundingBox2D bounds_;
    std::vector<Vector2> uv_, original_, before_;
    std::vector<std::array<std::uint32_t, 3>> faces_;
    std::optional<QPointF> anchor_;
    std::optional<QRectF> box_;
    bool dragging_ = false;
};
}

bool Viewport::can_drag_vertex_uv() const {
    const auto record = viewport_mesh_record();
    return record && mesh_tool_ == MeshTool::vertex && !mesh_gesture_ && mesh_item() &&
        !std::get<MeshDefinition>(record->rig).vertices.empty();
}

void Viewport::drag_vertex_uv() {
    if (!can_drag_vertex_uv() || !uv_opener_) return;
    const auto record = viewport_mesh_record();
    const auto& mesh = std::get<MeshDefinition>(record->rig);
    const auto attachment = mesh_attachment_;
    const auto character = previewed_character();
    const auto session = project_session();
    const auto epoch = mesh_edit_context_epoch_;
    const EditContext context{document().id(), document().revision()};
    const auto attached = document().object(attachment);
    if (!attached) return;
    auto mapping = std::get<MeshAttachmentDefinition>(attached->rig).uv_transform;
    const auto owner = document().object(character);
    if (const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr)
        if (const auto found = link->regions.find(attachment); found != link->regions.end() && found->second.uv_transform)
            mapping = *found->second.uv_transform;
    if (!mapping.inverse()) {
        mesh_edit_message_ = QStringLiteral("The texture mapping of this attachment is flat. Change it before dragging vertex UVs.");
        return;
    }
    std::set<std::uint32_t> selected;
    if (mesh_selection_topology_ == mesh.topology_revision)
        for (const auto& element : mesh_selection_)
            if (element[0] < mesh.vertices.size()) selected.insert(element[0]);
    QImage texture;
    if (const auto found = scene_.images.find(mesh_item()->texture); found != scene_.images.end()) {
        const auto& image = *found->second;
        texture = QImage(image.rgba.data(), static_cast<int>(image.width), static_cast<int>(image.height),
            static_cast<qsizetype>(image.width) * 4, QImage::Format_RGBA8888).copy();
    }
    const auto help = write_scope(record->id) +
        QStringLiteral("\nClick or box-select vertices. Hold Shift to add or remove one. Drag them, or use the arrow keys.");
    auto* canvas = new VertexUvCanvas(mesh, mapping, std::move(texture), std::move(selected), nullptr);
    uv_opener_(help, canvas, [this, canvas, record, attachment, character, session, epoch, context] {
        const auto& mesh = std::get<MeshDefinition>(record->rig);
        EditMeshVertices command{record->id, mesh.topology_revision, {}};
        for (const auto& [row, uv] : canvas->changes()) command.edits.push_back({mesh.vertices[row].id, {}, uv, {}});
        if (command.edits.empty()) return;
        if (session != project_session() || epoch != mesh_edit_context_epoch_ || character != previewed_character() ||
            attachment != mesh_attachment_ || input_actions_->mode() != input::EditorMode::setup || !can_drag_vertex_uv()) {
            mesh_edit_message_ = QStringLiteral("Vertex UV edit cancelled because its authoring context changed.");
            return;
        }
        const auto result = document().execute(command, context);
        mesh_edit_message_ = result ? QString{} : QString::fromStdString(result.error().detail);
        schedule_draw();
    }, [this] { refuse_uv(); });
}

void Viewport::refuse_uv() {
    mesh_edit_message_ = QStringLiteral("UV edit cancelled because its authoring context changed.");
    schedule_draw();
}

void Viewport::drag_attachment_uv() {
    if (!can_adjust_attachment_uv() || !uv_opener_) return;
    const auto record = document().object(selected_object());
    auto attachment = std::get<MeshAttachmentDefinition>(record->rig);
    const auto character = previewed_character();
    const auto owner = document().object(character);
    const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
    const auto session = project_session();
    const auto epoch = mesh_edit_context_epoch_;
    const EditContext context{document().id(), document().revision()};
    auto value = attachment.uv_transform;
    if (link) {
        const auto found = link->regions.find(record->id);
        if (found != link->regions.end() && found->second.uv_transform) value = *found->second.uv_transform;
    }
    const auto item = std::ranges::find(scene_.items, record->id, &render::Item::id);
    if (item == scene_.items.end() || !item->mesh) return;
    QImage texture;
    if (const auto found = scene_.images.find(item->texture); found != scene_.images.end()) {
        const auto& image = *found->second;
        texture = QImage(image.rgba.data(), static_cast<int>(image.width), static_cast<int>(image.height),
            static_cast<qsizetype>(image.width) * 4, QImage::Format_RGBA8888).copy();
    }
    const auto help = write_scope(link ? character : record->id) +
        QStringLiteral("\nDrag the wireframe to shift the texture coordinates.");
    auto* canvas = new AttachmentUvCanvas(*item->mesh, std::move(texture), nullptr);
    uv_opener_(help, canvas, [this, canvas, record, owner, start = value, attachment, character, session, epoch, context]() mutable {
        if (canvas->offset() == Vector2{}) return;
        const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
        auto value = start;
        value.translation = value.translation + canvas->offset();
        if (session != project_session() || epoch != mesh_edit_context_epoch_ || selected_object() != record->id ||
            character != previewed_character() || input_actions_->mode() != input::EditorMode::setup ||
            !can_adjust_attachment_uv()) {
            mesh_edit_message_ = QStringLiteral("Attachment UV edit cancelled because its authoring context changed.");
            return;
        }
        UpdateRig command{record->id, attachment};
        if (link) {
            auto changed = *link;
            auto& appearance = changed.regions[record->id];
            appearance.uv_transform = value;
            command = {owner->id, std::move(changed)};
        } else {
            attachment.uv_transform = value;
            command.definition = attachment;
        }
        const auto result = document().execute(command, context);
        mesh_edit_message_ = result ? QString{} : QString::fromStdString(result.error().detail);
        schedule_draw();
    }, [this] { refuse_uv(); });
}

ObjectId Viewport::selected_image() const {
    const auto& project = *scene_.document();
    const auto is_image = [](const std::optional<ObjectRecord>& record) {
        return record && std::holds_alternative<RegionDefinition>(record->rig);
    };
    const auto record = project.object(selected_object());
    if (is_image(record)) return record->id;
    if (!record || !std::holds_alternative<SlotDefinition>(record->rig)) return {};
    for (const auto& item : scene_.items)
        if (const auto image = item.visible ? project.object(item.id) : std::nullopt;
            is_image(image) && image->parent == record->id) return image->id;
    return {};
}

bool Viewport::can_generate_alpha_mesh() const {
    const auto record = scene_.document()->object(selected_image());
    const auto character = scene_.document()->object(previewed_character());
    const auto* link = character ? std::get_if<CharacterDefinition>(&character->rig) : nullptr;
    if (!record || !std::holds_alternative<RegionDefinition>(record->rig) || (link && link->external))
        return false;
    if (link) {
        const auto appearance = link->regions.find(record->id);
        if (appearance != link->regions.end() && appearance->second.image &&
            appearance->second.image != record->asset) return false;
    }
    const auto item = std::ranges::find(scene_.items, record->id, &render::Item::id);
    return item != scene_.items.end() && item->visible && item->texture >= 5 &&
        scene_.images.contains(item->texture);
}

bool Viewport::editing_setup() const { return input_actions_ && input_actions_->mode() == input::EditorMode::setup; }

QString Viewport::stage_image_trace(MeshShape shape, int alpha_threshold, int detail) {
    cancel_image_trace();
    if (shape == MeshShape::draw) return stage_drawn_outline();
    if (shape == MeshShape::fill) return stage_mesh_fill(detail);
    if (shape == MeshShape::retrace || shape == MeshShape::reset) return stage_mesh_outline(shape, alpha_threshold, detail);
    scene_.prepare();
    if (!editing_setup() || !can_generate_alpha_mesh())
        return QStringLiteral("Select a visible image without a mesh.");
    const auto target = selected_image();
    const auto item = std::ranges::find(scene_.items, target, &render::Item::id);
    const auto& image = *scene_.images.at(item->texture);
    const auto record = document().object(target);
    auto generated = mesh_from_alpha(image.rgba, image.width, image.height, std::get<RegionDefinition>(record->rig).uv,
                                     static_cast<std::uint32_t>(detail), static_cast<std::uint8_t>(alpha_threshold), shape == MeshShape::hull, false);
    if (!generated) return QString::fromStdString(generated.error().detail);
    return stage_image_shape(target, std::move(*generated));
}

QString Viewport::stage_image_shape(ObjectId target, MeshGeometry geometry) {
    ImageTrace trace{{document().id(), document().revision()}, project_session(), target, previewed_character(),
                     std::move(geometry), {}, {}};
    std::map<MeshVertexId, std::size_t> indices;
    for (const auto& vertex : trace.geometry.vertices) {
        indices.emplace(vertex.id, trace.points.size());
        trace.points.push_back(vertex.position);
    }
    std::map<std::pair<std::size_t, std::size_t>, int> uses;
    for (const auto& face : trace.geometry.triangles)
        for (std::size_t corner = 0; corner < 3; ++corner)
            ++uses[std::minmax({indices.at(face.vertices[corner]), indices.at(face.vertices[(corner + 1) % 3])})];
    for (const auto& [edge, count] : uses) trace.edges.push_back({edge.first, edge.second, count == 1});
    const auto text = QStringLiteral("%1 points · %2 %3").arg(trace.points.size()).arg(trace.geometry.triangles.size())
        .arg(trace.geometry.triangles.size() == 1 ? QStringLiteral("triangle") : QStringLiteral("triangles"));
    trace.count = trace.points.size();
    image_trace_ = std::move(trace);
    const auto scope = write_scope(target);
    return scope.isEmpty() ? text : text + QStringLiteral(" · ") + scope;
}

QString Viewport::stage_mesh_fill(int detail) {
    scene_.prepare();
    const auto target = shape_target();
    if (!target) return QStringLiteral("Select a visible mesh.");
    const auto* mesh = &std::get<MeshDefinition>(target->mesh.rig);
    const auto points = mesh_fill_points(mesh->vertices, mesh->triangles, static_cast<std::uint32_t>(detail), mesh->edges);
    if (points.empty()) return QStringLiteral("No room for more points. More detail makes room.");
    auto vertices = mesh->vertices;
    for (const auto point : points) vertices.push_back({{0, vertices.size() + 1}, point, {}, {}});
    const auto edges = split_mesh_edges(vertices, mesh->edges);
    const auto triangles = refresh_mesh_triangles(mesh->vertices, mesh->triangles, vertices, edges);
    if (!triangles) return QString::fromStdString(triangles.error().detail);
    stage_reshape(*target->item, target->mesh, vertices, *triangles, edges);
    if (image_trace_) image_trace_->count = points.size();
    const auto text = QStringLiteral("%1 more points · %2 triangles").arg(points.size()).arg(triangles->size());
    const auto scope = write_scope(target->mesh.id);
    return scope.isEmpty() ? text : text + QStringLiteral(" · ") + scope;
}

std::optional<Viewport::ShapeTarget> Viewport::shape_target() const {
    const auto* item = editing_setup() ? mesh_tool_target(MeshTool::vertex) : nullptr;
    const auto& project = *scene_.document();
    auto attachment = item ? project.object(item->id) : std::nullopt;
    const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
    auto mesh = binding ? project.object(binding->mesh) : std::nullopt;
    if (!mesh || !std::holds_alternative<MeshDefinition>(mesh->rig)) return {};
    return ShapeTarget{item, std::move(*attachment), std::move(*mesh)};
}

QString Viewport::mesh_losses(const ObjectRecord& mesh, std::span<const MeshVertex> vertices,
                              std::span<const std::array<MeshVertexId, 3>> triangles) const {
    const auto& before = std::get<MeshDefinition>(mesh.rig);
    std::set<MeshVertexId> dropped;
    for (const auto& vertex : before.vertices)
        if (std::ranges::find(vertices, vertex.id, &MeshVertex::id) == vertices.end()) dropped.insert(vertex.id);
    const auto& project = *scene_.document();
    std::set<ObjectId> bindings;
    int offsets = 0;
    for (const auto id : project.children(mesh.id)) {
        const auto child = project.object(id);
        const auto* point = std::get_if<FfdVertexDefinition>(&child->rig);
        if (!point || !dropped.contains(point->vertex)) continue;
        bindings.insert(id);
        offsets += point->offset != Vector2{};
    }
    int clips = 0;
    if (!bindings.empty())
        for (const auto id : project.traversal()) {
            const auto record = project.object(id);
            const auto* clip = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr;
            clips += clip && std::ranges::any_of(clip->tracks, [&](const AnimationTrack& track) {
                return bindings.contains(track.target) && !track.keys.empty();
            });
        }
    const auto edges = before.edges.size() - inner_mesh_edges(triangles, before.edges).size();
    QStringList lost;
    if (clips) lost.push_back(clips == 1 ? QStringLiteral("mesh point keys in 1 animation")
                                         : QStringLiteral("mesh point keys in %1 animations").arg(clips));
    if (offsets) lost.push_back(offsets == 1 ? QStringLiteral("1 point offset") : QStringLiteral("%1 point offsets").arg(offsets));
    if (edges) lost.push_back(edges == 1 ? QStringLiteral("1 own edge") : QStringLiteral("%1 own edges").arg(edges));
    if (lost.isEmpty()) return {};
    const auto last = lost.takeLast();
    return lost.isEmpty() ? last : lost.join(QStringLiteral(", ")) + QStringLiteral(" and ") + last;
}

QString Viewport::stage_mesh_outline(MeshShape shape, int alpha_threshold, int detail) {
    scene_.prepare();
    const auto target = shape_target();
    if (!target) return QStringLiteral("Select a visible mesh.");
    MeshGeometry outline;
    if (shape == MeshShape::reset) {
        for (const auto uv : std::array{Vector2{0, 1}, Vector2{1, 1}, Vector2{1, 0}, Vector2{0, 0}})
            outline.vertices.push_back({{1, outline.vertices.size() + 1}, {}, uv, {}});
        outline.triangles = {{{1, 1}, {{{1, 1}, {1, 2}, {1, 3}}}}, {{1, 2}, {{{1, 1}, {1, 3}, {1, 4}}}}};
    } else {
        const auto image = scene_.images.find(target->item->texture);
        if (target->item->texture < 5 || image == scene_.images.end()) return QStringLiteral("The picture of this mesh is missing.");
        auto traced = mesh_from_alpha(image->second->rgba, image->second->width, image->second->height, mesh_picture(*target).crop,
            static_cast<std::uint32_t>(detail), static_cast<std::uint8_t>(alpha_threshold), false, false);
        if (!traced) return QString::fromStdString(traced.error().detail);
        outline = std::move(*traced);
    }
    return stage_mesh_shape(*target, outline);
}

Viewport::MeshPicture Viewport::mesh_picture(const ShapeTarget& target) const {
    const auto& mesh = std::get<MeshDefinition>(target.mesh.rig);
    // The mesh as it lies on its picture. Read there, its UV are the places in the mesh.
    const auto& texture = std::get<MeshAttachmentDefinition>(target.attachment.rig).uv_transform;
    MeshPicture result{mesh.vertices};
    BoundingBox2D used;
    for (auto& vertex : result.spread) {
        vertex.uv = std::exchange(vertex.position, texture.local_to_world(vertex.uv));
        used.expand(vertex.position);
    }
    // An image of the same slot can show a part of its file. Without one the picture is the whole file.
    for (const auto id : scene_.document()->children(target.attachment.parent)) {
        const auto image = scene_.document()->object(id);
        const auto* region = std::get_if<RegionDefinition>(&image->rig);
        if (!region || image->asset != target.attachment.asset) continue;
        BoundingBox2D part;
        part.expand({region->uv[0], region->uv[1]});
        part.expand({region->uv[2], region->uv[3]});
        constexpr double margin = 1e-6;
        if (used.minimum.x < part.minimum.x - margin || used.minimum.y < part.minimum.y - margin ||
            used.maximum.x > part.maximum.x + margin || used.maximum.y > part.maximum.y + margin) continue;
        result.crop = region->uv;
        break;
    }
    return result;
}

QString Viewport::stage_mesh_shape(const ShapeTarget& target, const MeshGeometry& outline) {
    const auto& mesh = std::get<MeshDefinition>(target.mesh.rig);
    const auto [spread, crop] = mesh_picture(target);
    BoundingBox2D size;
    for (const auto& vertex : mesh.vertices) size.expand(vertex.position);
    const auto way = size.maximum - size.minimum;
    const auto near_by = 1e-6 * std::max(way.x, way.y);
    std::vector<MeshVertex> kept, fresh;
    std::map<MeshVertexId, MeshVertexId> ids;
    std::set<MeshVertexId> dropped;
    for (const auto& vertex : mesh.vertices) dropped.insert(vertex.id);
    for (const auto& vertex : outline.vertices) {
        const Vector2 at{std::lerp(crop[0], crop[2], vertex.uv.x), std::lerp(crop[1], crop[3], vertex.uv.y)};
        const auto map = mesh_uv_map(spread, mesh.triangles, at);
        if (!map) return QStringLiteral("The texture coordinates of this mesh do not cover an area.");
        const auto place = map->local_to_world(at);
        // A point that is there already stays, with its keys.
        const auto same = std::ranges::find_if(mesh.vertices, [&](const MeshVertex& entry) {
            const auto away = entry.position - place;
            return dropped.contains(entry.id) && std::hypot(away.x, away.y) <= near_by;
        });
        if (same != mesh.vertices.end()) {
            dropped.erase(same->id);
            kept.push_back(*same);
        } else {
            fresh.push_back({{0, fresh.size() + 1}, place, {}, {}});
        }
        ids.emplace(vertex.id, same != mesh.vertices.end() ? kept.back().id : fresh.back().id);
    }
    if (fresh.empty() && dropped.empty()) return QStringLiteral("The mesh has this shape already.");
    auto& vertices = kept;
    const auto added = fresh.size();
    vertices.insert(vertices.end(), fresh.begin(), fresh.end());
    std::vector<std::array<MeshVertexId, 3>> triangles;
    for (const auto& face : outline.triangles)
        triangles.push_back({ids.at(face.vertices[0]), ids.at(face.vertices[1]), ids.at(face.vertices[2])});
    // An own edge between two points that stay is worth another diagonal.
    triangles = fit_mesh_edges(vertices, std::move(triangles), {}, mesh.edges);
    {
        // Texture coordinates that were bent by hand can fold the new outline.
        MeshGeometry check{target.mesh.id, 1, vertices, {}};
        for (std::size_t i = 0; i < check.vertices.size(); ++i) {
            check.vertices[i].influences.clear();
            if (i >= check.vertices.size() - added) check.vertices[i].id = {std::numeric_limits<std::uint64_t>::max(), i + 1};
        }
        const auto checked_id = [&](MeshVertexId id) {
            return id.scope ? id : check.vertices[check.vertices.size() - added + static_cast<std::size_t>(id.sequence) - 1].id;
        };
        for (const auto& face : triangles)
            check.triangles.push_back({{1, check.triangles.size() + 1}, {checked_id(face[0]), checked_id(face[1]), checked_id(face[2])}});
        if (const auto valid = compile_mesh(check, {}, {}); !valid) return QString::fromStdString(valid.error().detail);
    }
    stage_reshape(*target.item, target.mesh, vertices, triangles, mesh.edges);
    if (image_trace_) image_trace_->count = vertices.size();
    auto text = QStringLiteral("%1 to %2 points · %3 %4").arg(mesh.vertices.size()).arg(vertices.size()).arg(triangles.size())
        .arg(triangles.size() == 1 ? QStringLiteral("triangle") : QStringLiteral("triangles"));
    if (std::ranges::any_of(mesh.vertices, [](const MeshVertex& vertex) { return !vertex.influences.empty(); }))
        text += QStringLiteral(" · Keeps the weights");
    const auto lost = mesh_losses(target.mesh, vertices, triangles);
    if (!lost.isEmpty()) text += QStringLiteral(" · Removes ") + lost;
    // Between the points that are left the picture lies flat again.
    for (auto& vertex : vertices)
        if (!vertex.id.scope) vertex.uv = mesh_uv_map(mesh.vertices, mesh.triangles, vertex.position)->local_to_world(vertex.position);
    std::vector<MeshTriangle> faces;
    for (const auto& corners : triangles) faces.push_back({{1, faces.size() + 1}, corners});
    const bool bent = std::ranges::any_of(mesh.vertices, [&](const MeshVertex& vertex) {
        if (!dropped.contains(vertex.id)) return false;
        const auto shares = mesh_shares(vertices, faces, vertex.position);
        if (!shares) return false;
        Vector2 at, uv;
        for (const auto& [id, share] : *shares) {
            const auto& corner = *std::ranges::find(vertices, id, &MeshVertex::id);
            at = at + corner.position * share;
            uv = uv + corner.uv * share;
        }
        const auto away = at - vertex.position, shift = uv - vertex.uv;
        return std::hypot(away.x, away.y) <= near_by && std::hypot(shift.x, shift.y) > 1e-3;
    });
    if (bent) text += QStringLiteral(" · Straightens the bent picture");
    const auto scope = write_scope(target.mesh.id);
    return scope.isEmpty() ? text : text + QStringLiteral(" · ") + scope;
}

void Viewport::stage_reshape(const render::Item& item, const ObjectRecord& record, std::span<const MeshVertex> vertices,
                             std::span<const std::array<MeshVertexId, 3>> triangles,
                             std::span<const std::array<MeshVertexId, 2>> edges) {
    const auto& mesh = std::get<MeshDefinition>(record.rig);
    ImageTrace trace{{document().id(), document().revision(), "Reshape Mesh"}, project_session(), item.id, previewed_character(),
                     {}, {}, {}};
    trace.selection = selected_object();
    trace.reshape = ReshapeMesh{record.id, mesh.topology_revision, {}, {}};
    std::map<MeshVertexId, std::uint32_t> rows;
    for (const auto& vertex : mesh.vertices) rows.emplace(vertex.id, static_cast<std::uint32_t>(rows.size()));
    std::map<MeshVertexId, std::size_t> indices;
    for (const auto& vertex : vertices) {
        indices.emplace(vertex.id, trace.places.size());
        const bool kept = vertex.id.scope != 0;
        trace.reshape->points.push_back(kept ? MeshShapePoint{vertex.id, {}} : MeshShapePoint{{}, vertex.position});
        if (kept) {
            trace.places.push_back({{rows.at(vertex.id), 0, 0}, {1, 0, 0}});
            continue;
        }
        ++trace.fresh;
        const auto shares = mesh_shares(mesh.vertices, mesh.triangles, vertex.position);
        if (!shares) return;
        ImageTrace::Place place{};
        std::array<Vector2, 3> corner;
        for (std::size_t i = 0; i < 3; ++i) {
            place.rows[i] = rows.at((*shares)[i].first);
            corner[i] = mesh.vertices[place.rows[i]].position;
        }
        // Outside the mesh the shares go below zero, so that the point is drawn at its place and not on the border.
        const auto one = corner[1] - corner[0], two = corner[2] - corner[0], way = vertex.position - corner[0];
        const auto whole = one.x * two.y - one.y * two.x;
        place.shares[1] = (way.x * two.y - way.y * two.x) / whole;
        place.shares[2] = (one.x * way.y - one.y * way.x) / whole;
        place.shares[0] = 1 - place.shares[1] - place.shares[2];
        trace.places.push_back(place);
    }
    std::map<std::pair<std::size_t, std::size_t>, int> uses;
    for (const auto& face : triangles) {
        const std::array corners{indices.at(face[0]), indices.at(face[1]), indices.at(face[2])};
        trace.reshape->triangles.push_back(corners);
        for (std::size_t i = 0; i < 3; ++i) ++uses[std::minmax(corners[i], corners[(i + 1) % 3])];
    }
    std::set<std::pair<std::size_t, std::size_t>> own;
    for (const auto& edge : edges)
        if (indices.contains(edge[0]) && indices.contains(edge[1]))
            own.insert(std::minmax(indices.at(edge[0]), indices.at(edge[1])));
    for (const auto& [edge, count] : uses) trace.edges.push_back({edge.first, edge.second, count == 1, own.contains(edge)});
    image_trace_ = std::move(trace);
    schedule_draw();
}

bool Viewport::image_trace_ready() const {
    return image_trace_ && editing_setup() && image_trace_->session == project_session() &&
        image_trace_->context.document == scene_.document()->id() &&
        image_trace_->context.revision == scene_.document()->revision() &&
        (image_trace_->reshape ? image_trace_->selection == selected_object() : image_trace_->image == selected_image()) &&
        image_trace_->character == previewed_character();
}

QString Viewport::apply_image_trace() {
    if (!image_trace_ready()) return QStringLiteral("The image or project changed. Check the new result first.");
    // A rejected result is dropped too, so that the bar keeps showing the reason.
    const auto trace = std::move(*image_trace_);
    cancel_image_trace();
    if (trace.reshape) {
        const auto changed = document().execute(*trace.reshape, trace.context);
        availability_dirty_ = true;
        return changed ? QString{} : QString::fromStdString(changed.error().detail);
    }
    const auto commands = mesh_from_region(document(), trace.image, &trace.geometry);
    if (!commands) return QString::fromStdString(commands.error().detail);
    const auto created = document().execute(*commands, trace.context);
    if (!created) return QString::fromStdString(created.error().detail);
    select_object(created->created_objects.front());
    return {};
}

void Viewport::cancel_image_trace() {
    if (!image_trace_) return;
    image_trace_.reset();
    schedule_draw();
}

void Viewport::draw_image_trace(double unit) {
    if (drawing_outline()) return draw_outline_drawing(unit);
    if (!image_trace_ready()) return;
    const auto item = std::ranges::find(scene_.items, image_trace_->image, &render::Item::id);
    if (item == scene_.items.end() || !item->visible || !item->mesh || item->mesh->vertices.empty()) return;
    const auto draw_points = [&](std::span<const Vector2> places) {
        for (const auto place : places) {
            geometry_.disc(place, 4.5 * unit, unit * 0.7, {0.004f, 0.006f, 0.01f, 0.9f});
            geometry_.disc(place, 3.25 * unit, unit * 0.7, render::white);
        }
    };
    if (image_trace_->reshape) {
        std::vector<Vector2> points;
        points.reserve(image_trace_->places.size());
        for (const auto& place : image_trace_->places) {
            Vector2 point;
            for (std::size_t i = 0; i < 3; ++i) {
                if (place.rows[i] >= item->mesh->vertices.size()) return;
                point = point + mesh_world(*item, place.rows[i]) * place.shares[i];
            }
            points.push_back(point);
        }
        std::vector<MeshLine> lines;
        for (const auto& edge : image_trace_->edges) lines.push_back({points[edge.from], points[edge.to],
            edge.border ? MeshLineKind::border : edge.own ? MeshLineKind::own : MeshLineKind::automatic});
        draw_mesh_lines(lines, unit);
        draw_points(std::span(points).last(image_trace_->fresh));
        return;
    }
    // The drawn image is a rectangle, and the points are fractions of its sides.
    BoundingBox2D sides;
    for (const auto& vertex : item->mesh->vertices) sides.expand({vertex.x, vertex.y});
    std::vector<Vector2> points;
    points.reserve(image_trace_->points.size());
    for (const auto point : image_trace_->points)
        points.push_back(item->transform.local_to_world({std::lerp(sides.minimum.x, sides.maximum.x, point.x),
                                                         std::lerp(sides.minimum.y, sides.maximum.y, point.y)}));
    for (const auto& edge : image_trace_->edges)
        if (!edge.border) geometry_.line(points[edge.from], points[edge.to], unit, {0.4f, 0.84f, 0.98f, 0.5f});
    for (const auto& edge : image_trace_->edges)
        if (edge.border) geometry_.antialiased_line(points[edge.from], points[edge.to], 2 * unit, unit * 0.7, {1, 0.75f, 0.25f, 1});
    draw_points(points);
}

std::vector<Viewport::LatticePoint> Viewport::lattice_points(ObjectId warp_id, bool editable_only) const {
    std::vector<LatticePoint> points;
    auto& project = *scene_.document();
    const auto warp_record = project.object(warp_id);
    const auto* warp = warp_record ? std::get_if<WarpDefinition>(&warp_record->rig) : nullptr;
    if (!warp)
        return points;
    const auto& grid = warp->grid;
    const bool animate = deformation_animation_ && deformation_animation_->is_animating();
    std::map<std::pair<std::uint32_t, std::uint32_t>, LatticePoint> existing;
    for (const auto id : project.children(warp_id)) {
        const auto record = project.object(id);
        const auto* point = record ? std::get_if<WarpPointDefinition>(&record->rig) : nullptr;
        if (!point) continue;
        auto definition = *point;
        if (animate) {
            definition.offset.x = deformation_animation_->deformation_value(id, AnimationChannel::warp_point_x, point->offset.x);
            definition.offset.y = deformation_animation_->deformation_value(id, AnimationChannel::warp_point_y, point->offset.y);
        }
        existing.emplace(std::pair{point->column, point->row}, LatticePoint{id, definition, {}});
    }
    for (std::uint32_t row = 0; row < grid.rows; ++row)
        for (std::uint32_t column = 0; column < grid.columns; ++column) {
            const auto authored = existing.find({column, row});
            if (editable_only && animate && authored == existing.end()) continue;
            auto point = authored == existing.end() ? LatticePoint{{}, {column, row, {}}, {}} : authored->second;
            point.base = {
                std::lerp(grid.minimum.x, grid.maximum.x, static_cast<double>(column) / (grid.columns - 1)),
                std::lerp(grid.minimum.y, grid.maximum.y, static_cast<double>(row) / (grid.rows - 1))};
            points.push_back(point);
        }
    return points;
}

std::vector<ObjectRecord> Viewport::mesh_warps(ObjectId mesh) const {
    std::vector<ObjectRecord> warps;
    auto children = scene_.document()->ordered_children(mesh);
    std::ranges::reverse(children);
    while (!children.empty()) {
        const auto id = children.back();
        children.pop_back();
        const auto record = scene_.document()->object(id);
        if (!record || !std::holds_alternative<WarpDefinition>(record->rig)) continue;
        warps.push_back(*record);
        auto nested = scene_.document()->ordered_children(id);
        children.insert(children.end(), nested.rbegin(), nested.rend());
    }
    return warps;
}

std::vector<Vector2> Viewport::warp_selector_positions(std::size_t count, Transform2D affine) const {
    std::vector<Vector2> selectors;
    if (count < 2) return selectors;
    std::vector<Vector2> controls;
    for (const auto& point : lattice_points(mesh_warp_))
        controls.push_back(camera_.screen(affine.local_to_world(point.base + point.definition.offset)));
    for (int x = 22; x < width() - 10 && selectors.size() < count; x += 22) {
        for (int y = 30; y < height() - 10 && selectors.size() < count; y += 22) {
            const Vector2 center{static_cast<double>(x), static_cast<double>(y)};
            if (std::ranges::none_of(controls, [&](Vector2 control) {
                const auto delta = control - center;
                return std::hypot(delta.x, delta.y) <= 18;
            }))
                selectors.push_back(center);
        }
    }
    return selectors;
}

std::optional<ObjectId> Viewport::hovered_warp_selector() const {
    const auto* item = mesh_item();
    if (!outline_pointer_ || !item) return std::nullopt;
    const auto attachment = scene_.document()->object(item->id);
    const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
    const auto record = binding ? scene_.document()->object(binding->mesh) : std::nullopt;
    const auto* mesh = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
    if (!mesh) return std::nullopt;
    const auto warps = mesh_warps(record->id);
    const auto centers = warp_selector_positions(warps.size(), item->transform * mesh->mesh_to_bind * attachment->local);
    for (std::size_t index = 0; index < centers.size(); ++index) {
        const auto delta = centers[index] - *outline_pointer_;
        if (std::hypot(delta.x, delta.y) < 9) return warps[index].id;
    }
    return std::nullopt;
}

bool Viewport::begin_warp_transform(Vector2 screen) {
    auto& gesture = *mesh_gesture_;
    const auto* active = mesh_item();
    const auto mesh = document().object(gesture.mesh);
    const auto attachment = document().object(gesture.attachment);
    if (!active || !mesh || !attachment) return false;
    const auto affine = active->transform * std::get<MeshDefinition>(mesh->rig).mesh_to_bind * attachment->local;
    std::size_t count = 0;
    Vector2 center;
    for (const auto& point : lattice_points(mesh_warp_)) {
        if (!warp_selection_.contains(point.selection_key())) continue;
        center = center + affine.local_to_world(point.base + point.definition.offset);
        ++count;
    }
    // One point can still turn or scale its soft neighbours. The point is the center, so the drag
    // starts on a handle beside it.
    if (count == 0 || (count == 1 && gesture.warp_influences.empty())) return false;
    gesture.transform = warp_transform_;
    gesture.pivot = center * (1.0 / static_cast<double>(count));
    gesture.pointer_start = count == 1 ? gesture.pivot + Vector2{40 / camera_.zoom, 0} : camera_.world(screen);
    return true;
}

std::optional<Vector2> Viewport::warp_displacement(Vector2 world, Vector2 delta, double weight) const {
    const auto& gesture = *mesh_gesture_;
    if (delta == Vector2{} || gesture.transform == FfdTransform::translate) return delta * weight;
    const auto start = gesture.pointer_start - gesture.pivot;
    // One logical pixel is the minimum stable pointer lever arm.
    const auto matrix = ffd_transform_matrix(gesture.transform, start, start + delta, 1 / camera_.zoom);
    if (!matrix) return std::nullopt;
    const auto moved = gesture.pivot + *matrix * (world - gesture.pivot) - world;
    // Rounding must not store a value for a point that stays in place.
    return std::hypot(moved.x, moved.y) <= 1e-9 ? Vector2{} : moved * weight;
}

void Viewport::apply_lattice_gesture(Vector2 delta, bool commit) {
    if (!mesh_gesture_ || mesh_gesture_->context.revision != document().revision())
        return;
    const auto* active = mesh_item();
    const auto mesh = document().object(mesh_gesture_->mesh);
    const auto attachment = document().object(mesh_gesture_->attachment);
    if (!active || !mesh || !attachment)
        return;
    const auto affine = active->transform * std::get<MeshDefinition>(mesh->rig).mesh_to_bind * attachment->local;
    const auto inverse = affine.linear.inverse();
    if (!inverse)
        return;
    if (!warp_displacement(mesh_gesture_->pivot, delta, 1)) {
        scene_.preview_warp_points({});
        mesh_edit_message_ = QStringLiteral("Drag a warp point farther from the center of the selection");
        return;
    }
    if (mesh_gesture_->transform != FfdTransform::translate) mesh_edit_message_.clear();
    const auto points = lattice_points(mesh_warp_);
    if (mesh_gesture_->animate && std::ranges::any_of(points, [&](const auto& point) {
            return warp_selection_.contains(point.selection_key()) &&
                (!deformation_animation_->can_edit_inspector_channel(point.id, AnimationChannel::warp_point_x) ||
                 !deformation_animation_->can_edit_inspector_channel(point.id, AnimationChannel::warp_point_y));
        })) {
        scene_.preview_warp_points({});
        mesh_edit_message_ = QStringLiteral("The current animation cannot edit the selected Warp points");
        return;
    }
    std::map<ObjectId, Vector2> preview;
    RigPose::WarpCellPreview cells;
    const auto warp = document().object(mesh_warp_);
    const auto* grid = warp ? std::get_if<WarpDefinition>(&warp->rig) : nullptr;
    if (!grid) return;
    std::vector<ProjectCommand> commands;
    std::vector<AnimationPreviewValue> values;
    for (const auto& point : points) {
        const auto key = point.selection_key();
        const auto influence = mesh_gesture_->warp_influences.find(key);
        const auto weight = warp_selection_.contains(key) ? 1.0 :
            influence == mesh_gesture_->warp_influences.end() ? 0.0 : influence->second;
        if (weight == 0) continue;
        auto displacement = *inverse *
            *warp_displacement(affine.local_to_world(point.base + point.definition.offset), delta, weight);
        if (mesh_gesture_->transform != FfdTransform::translate) {
            if (std::abs(displacement.x) <= 1e-9) displacement.x = 0;
            if (std::abs(displacement.y) <= 1e-9) displacement.y = 0;
        }
        auto definition = point.definition;
        definition.offset = definition.offset + displacement;
        if (!commit) {
            if (point.id)
                preview.emplace(point.id, definition.offset);
            else
                cells.emplace(std::pair{mesh_warp_, static_cast<std::size_t>(definition.row) * grid->grid.columns + definition.column},
                              definition.offset);
        } else if (mesh_gesture_->animate) {
            if (displacement.x != 0) values.push_back({point.id, AnimationChannel::warp_point_x, definition.offset.x});
            if (displacement.y != 0) values.push_back({point.id, AnimationChannel::warp_point_y, definition.offset.y});
        } else if (displacement != Vector2{}) {
            if (point.id) commands.emplace_back(UpdateRig{point.id, definition});
            else commands.emplace_back(CreateObject{"Warp Control Point", mesh_warp_, {}, {}, definition});
        }
    }
    scene_.preview_warp_points(std::move(preview), std::move(cells));
    if (!commands.empty()) {
        const auto applied = document().execute(commands, mesh_gesture_->context);
        if (!applied) qWarning() << QString::fromStdString(applied.error().detail);
        else if (!applied->created_objects.empty()) {
            for (const auto id : applied->created_objects) {
                const auto authored = document().object(id);
                const auto* point = authored ? std::get_if<WarpPointDefinition>(&authored->rig) : nullptr;
                if (!point) continue;
                if (warp_selection_.erase({ObjectId{}, point->column, point->row}))
                    warp_selection_.emplace(id, 0, 0);
            }
            synchronize_warp_objects();
        }
    }
    if (!values.empty())
        deformation_animation_->stage_deformation(values, true);
}

void Viewport::reset_selected_warp(bool animate) {
    const auto* item = mesh_item();
    if (mesh_tool_ != MeshTool::warp || mesh_gesture_ || !item || warp_selection_.empty() ||
        !deformation_animation_ || animate != deformation_animation_->is_animating()) return;
    auto& project = document();
    const auto attachment = project.object(item->id);
    const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
    const auto mesh = binding ? project.object(binding->mesh) : std::nullopt;
    const auto actor = project.object(previewed_character());
    const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
    if (!mesh || (link && (link->external || link->skeleton != mesh->parent))) return;
    const auto warps = mesh_warps(mesh->id);
    if (std::ranges::find(warps, mesh_warp_, &ObjectRecord::id) == warps.end()) return;
    const EditContext context{project.id(), project.revision()};
    std::vector<ProjectCommand> setup;
    std::vector<AnimationPreviewValue> keys;
    for (const auto& point : lattice_points(mesh_warp_)) {
        if (!point.id || !warp_selection_.contains(point.selection_key())) continue;
        const auto record = project.object(point.id);
        const auto& authored = std::get<WarpPointDefinition>(record->rig);
        if (!animate) {
            if (authored.offset != Vector2{})
                setup.emplace_back(UpdateRig{point.id, WarpPointDefinition{authored.column, authored.row, {}}});
            continue;
        }
        for (const auto& [channel, value, original] : {
                 std::tuple{AnimationChannel::warp_point_x, point.definition.offset.x, authored.offset.x},
                 std::tuple{AnimationChannel::warp_point_y, point.definition.offset.y, authored.offset.y}}) {
            if (!deformation_animation_->can_edit_inspector_channel(point.id, channel)) {
                mesh_edit_message_ = QStringLiteral("The current animation cannot reset the selected Warp points");
                schedule_draw();
                return;
            }
            if (value != original) keys.push_back({point.id, channel, original});
        }
    }
    mesh_edit_message_ = QStringLiteral("Selected Warp points already match");
    if (!setup.empty()) {
        if (const auto result = project.execute(setup, context); !result)
            mesh_edit_message_ = QString::fromStdString(result.error().detail);
        else
            mesh_edit_message_ = QStringLiteral("Selected Warp offsets cleared · %1").arg(write_scope(mesh->id));
    } else if (!keys.empty()) {
        deformation_animation_->pause_deformation_playback();
        deformation_animation_->stage_deformation(keys, true);
        mesh_edit_message_ = QStringLiteral("Selected Warp points reset to Setup");
    }
    schedule_draw();
}

std::optional<ObjectRecord> Viewport::weight_source_record(ObjectId id) const {
    const auto owner = scene_.document()->object(previewed_character());
    const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
    return link && link->external ? scene_.pinned_source_record(id) : scene_.document()->object(id);
}

QString Viewport::weight_influence_name(ObjectId bone) const {
    const auto record = weight_source_record(bone);
    return QString::fromStdString(record ? record->name : id_string(bone));
}

QStringList Viewport::weight_bone_names(std::span<const ObjectId> bones) const {
    QStringList names;
    for (const auto bone : bones) names.append(weight_influence_name(bone));
    for (qsizetype first = 0; first < names.size(); ++first) {
        const auto name = names[first];
        if (names.count(name) < 2) continue;
        std::vector<qsizetype> same;
        std::vector<std::vector<std::string>> parents;
        for (auto at = first; at < names.size(); ++at) {
            if (names[at] != name) continue;
            same.push_back(at);
            auto& path = parents.emplace_back();
            auto record = weight_source_record(bones[static_cast<std::size_t>(at)]);
            for (record = record ? weight_source_record(record->parent) : std::nullopt;
                 record && std::holds_alternative<BoneDefinition>(record->rig); record = weight_source_record(record->parent))
                path.push_back(record->name);
            std::ranges::reverse(path);
        }
        std::vector<ui::RowPath> paths;
        for (const auto& path : parents) paths.emplace_back(path.begin(), path.end());
        const auto notes = ui::duplicate_row_notes(paths);
        for (std::size_t i = 0; i < same.size(); ++i)
            if (!notes[i].empty()) names[same[i]] = QStringLiteral("%1 (%2)").arg(name, QString::fromStdString(notes[i]));
    }
    return names;
}

bool Viewport::weight_tool_active() const {
    return mesh_tool_ == MeshTool::weights && mesh_item();
}

void Viewport::follow_weight_selection() {
    if (tab_ != input::EditorTab::weights || selected_.size() != 1) return;
    const auto id = selected_.front();
    const auto record = weight_source_record(id);
    if (!record) return;
    if (!std::holds_alternative<BoneDefinition>(record->rig)) {
        if (const auto* item = mesh_tool_target(MeshTool::weights)) weight_attachment_ = item->id;
        return;
    }
    const auto target = weight_target();
    if (target && id != paint_bone_ &&
        std::ranges::find(target->geometry.bones, id, &MeshBindBone::id) != target->geometry.bones.end())
        configure_weight_brush(weight_brush_, id);
}

void Viewport::hold_command_key(bool held) {
    if (std::exchange(command_key_, held) != held && (mesh_tool_ == MeshTool::weights || outline_)) schedule_draw();
}
bool Viewport::picks_paint_bone() const {
    return command_key_ && !weight_vertex_selection_ && !bone_picked_ && !paint_gesture_ && !pan_key_ && !zoom_key_ &&
        weight_tool_active();
}
ObjectId Viewport::pick_paint_bone(Vector2 world) const {
    const auto reach = 8 / camera_.zoom;
    const auto target = weight_target();
    std::vector<ObjectId> bound;
    if (target)
        for (const auto& bone : target->geometry.bones) bound.push_back(bone.id);
    if (const auto bone = scene_.pick_bone(world, reach, {}, bound)) return bone;
    return scene_.pick_bone(world, reach, scene_.rig_of(mesh_attachment_));
}
bool Viewport::brush_reaches(Vector2 screen) const {
    const auto* item = mesh_item();
    if (!item) return false;
    const auto& mesh = *item->mesh;
    const auto at = [&](std::size_t vertex) { return camera_.screen(mesh_world(*item, static_cast<std::uint32_t>(vertex))) - screen; };
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
        if (const auto away = at(i); std::hypot(away.x, away.y) <= weight_brush_.radius) return true;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const std::array corners{at(mesh.indices[i]), at(mesh.indices[i + 1]), at(mesh.indices[i + 2])};
        int left = 0, right = 0;
        for (std::size_t side = 0; side < 3; ++side) {
            const auto a = corners[side], b = corners[(side + 1) % 3];
            const auto turn = a.x * b.y - a.y * b.x;
            left += turn >= 0;
            right += turn <= 0;
        }
        if (left == 3 || right == 3) return true;
    }
    return false;
}
ObjectId Viewport::bone_beside_brush(Vector2 screen) const {
    if (!show_bones_ || !overlays_ || !weight_tool_active() || weight_vertex_selection_ || bone_picked_ || pan_key_ || zoom_key_ ||
        (deformation_animation_ && deformation_animation_->is_animating()) || brush_reaches(screen)) return {};
    return pick_paint_bone(camera_.world(screen));
}
void Viewport::choose_paint_bone(Vector2 world) {
    const auto target = weight_target();
    const auto bone = pick_paint_bone(world);
    if (!target || !bone) return show_notice(QStringLiteral("Click a bone to paint its weights."));
    if (!std::ranges::contains(target->geometry.bones, bone, &MeshBindBone::id))
        return show_notice(QStringLiteral("%1 is not bound to this mesh. Bind bones adds it.").arg(weight_influence_name(bone)));
    configure_weight_brush(weight_brush_, bone);
}

std::optional<Viewport::WeightTarget> Viewport::weight_target() const {
    const auto* item = mesh_tool_ == MeshTool::weights ? mesh_item() : mesh_tool_target(MeshTool::weights);
    return item ? weight_target(item->id) : std::nullopt;
}

std::optional<Viewport::WeightTarget> Viewport::weight_target(ObjectId attachment_id) const {
    const auto attachment = weight_source_record(attachment_id);
    const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
    const auto mesh = binding ? weight_source_record(binding->mesh) : std::nullopt;
    const auto* geometry = mesh ? std::get_if<MeshDefinition>(&mesh->rig) : nullptr;
    const auto owner = scene_.document()->object(previewed_character());
    const auto* character = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
    if (!geometry || (character && character->skeleton != mesh->parent)) return {};
    WeightTarget target{attachment_id, mesh->id, character ? owner->id : ObjectId{}, *geometry};
    if (character) {
        const auto rows = character->mesh_weights.find(mesh->id);
        if (rows != character->mesh_weights.end()) {
            if (rows->second.topology_revision != geometry->topology_revision) return {};
            for (auto& vertex : target.geometry.vertices) {
                const auto row = rows->second.vertices.find(vertex.id);
                if (row != rows->second.vertices.end()) vertex.influences = row->second;
            }
        }
    }
    return target;
}

void Viewport::configure_weight_brush(WeightBrush brush, ObjectId bone) {
    if (weight_brush_.locked != brush.locked || paint_bone_ != bone) {
        cancel_weight_cleanup();
        cancel_weight_copy();
    }
    if (paint_gesture_ && paint_gesture_->bone != bone) cancel_input();
    weight_brush_ = std::move(brush);
    paint_bone_ = bone;
    schedule_draw();
}

void Viewport::select_weight_vertices(bool enabled) {
    cancel_weight_cleanup();
    cancel_weight_copy();
    cancel_boundary_weld();
    if (paint_gesture_) cancel_input();
    weight_vertex_selection_ = enabled;
    schedule_draw();
}

QString Viewport::inspect_weight_selection() const {
    const auto target = weight_target();
    if (!target) return {};
    std::optional<double> weight;
    for (const auto& element : mesh_selection_) {
        if (element[0] >= target->geometry.vertices.size()) continue;
        const auto& influences = target->geometry.vertices[element[0]].influences;
        const auto value = std::ranges::find(influences, paint_bone_, &MeshInfluence::bone);
        const auto amount = value == influences.end() ? 0.0 : value->weight;
        if (weight && *weight != amount) return QStringLiteral("Mixed");
        weight = amount;
    }
    return weight ? QString::number(*weight, 'g', 12) : QStringLiteral("No vertices selected");
}

bool Viewport::weight_stroke_current(const PaintGesture& stroke) const {
    const auto mesh = weight_source_record(stroke.mesh);
    const auto* geometry = mesh ? std::get_if<MeshDefinition>(&mesh->rig) : nullptr;
    return project_session() == stroke.session && scene_.document()->id() == stroke.context.document &&
        scene_.document()->revision() == stroke.context.revision && previewed_character() == stroke.preview_owner &&
        mesh_attachment_ == stroke.attachment && mesh_tool_ == MeshTool::weights &&
        (!input_actions_ || input_actions_->mode() == input::EditorMode::setup) && geometry &&
        geometry->topology_revision == stroke.geometry.topology_revision;
}

ProjectResult<std::unique_ptr<Project>> Viewport::load_weight_pin(ObjectId character) const {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto directory = QFileInfo(project_path()).absolutePath().toUtf8();
    return ProjectFormat::load_rig_dependency(*scene_.document(), character,
        std::filesystem::path(std::u8string(directory.cbegin(), directory.cend())));
#else
    static_cast<void>(character);
    return std::unexpected(ProjectError{ProjectErrorCode::invalid_reference, "Pinned weight sources require project format support"});
#endif
}

QString Viewport::commit_weight_rows(const WeightTarget& target, ViewportScene::BrushWeights rows,
                                     EditContext context, const Project* fresh_pin) {
    if (rows.empty()) return {};
    EditMeshVertices edits{target.mesh, target.geometry.topology_revision, {}};
    if (!target.character) {
        for (auto& [vertex, influences] : rows)
            edits.edits.push_back({vertex, {}, {}, std::move(influences)});
        const auto result = document().execute(std::move(edits), context);
        return result ? QString{} : QString::fromStdString(result.error().detail);
    }
    const auto owner = document().object(target.character);
    const auto mesh = weight_source_record(target.mesh);
    const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
    const auto* inherited = mesh ? std::get_if<MeshDefinition>(&mesh->rig) : nullptr;
    if (!link || !inherited || inherited->topology_revision != edits.topology_revision)
        return QStringLiteral("Weight ownership or topology changed.");
    if (link->external) {
        std::unique_ptr<Project> loaded;
        if (!fresh_pin) {
            auto source = load_weight_pin(target.character);
            if (!source)
                return QStringLiteral("Pinned weight source changed: %1").arg(QString::fromStdString(source.error().detail));
            loaded = std::move(*source);
            fresh_pin = loaded.get();
        }
        if (ExternalRigPin{fresh_pin->id(), fresh_pin->revision()} != *link->external ||
            fresh_pin->object(target.mesh) != mesh)
            return QStringLiteral("Pinned weight source geometry changed.");
    }
    auto updated = *link;
    auto& weights = updated.mesh_weights[target.mesh];
    weights.topology_revision = edits.topology_revision;
    for (auto& [id, influences] : rows) {
        const auto vertex = std::ranges::find(inherited->vertices, id, &MeshVertex::id);
        if (vertex == inherited->vertices.end()) return QStringLiteral("Unknown weight vertex.");
        if (vertex->influences == influences) weights.vertices.erase(id);
        else weights.vertices.insert_or_assign(id, std::move(influences));
    }
    if (weights.vertices.empty()) updated.mesh_weights.erase(target.mesh);
    if (updated == *link) return {};
    const auto result = document().execute(UpdateRig{target.character, std::move(updated)}, context);
    return result ? QString{} : QString::fromStdString(result.error().detail);
}

void Viewport::cancel_weight_cleanup() {
    if (weight_cleanup_) clear_weight_preview();
}

bool Viewport::weight_cleanup_ready() const {
    if (!weight_cleanup_ || !input_actions_ || input_actions_->mode() != input::EditorMode::setup ||
        paint_gesture_ || !weight_tool_active())
        return false;
    const auto& staged = *weight_cleanup_;
    return project_session() == staged.session && mesh_edit_context_epoch_ == staged.epoch &&
        scene_.document()->id() == staged.context.document && scene_.document()->revision() == staged.context.revision &&
        mesh_attachment_ == staged.target.attachment &&
        previewed_character() == staged.target.character && weight_brush_.locked == staged.locks;
}

QString Viewport::stage_weight_cleanup(WeightCleanupOptions options, bool all_when_empty) {
    return stage_weight_plan([&](const WeightTarget& target, std::span<const MeshVertexId> vertices) {
        return clean_mesh_weights(target.mesh, target.geometry, vertices, options, weight_brush_.locked);
    }, all_when_empty, QStringLiteral("Selected weights are already clean."));
}

QString Viewport::stage_smooth_weights(double blend, bool all_when_empty) {
    return stage_weight_plan([&](const WeightTarget& target, std::span<const MeshVertexId> vertices)
                                 -> ProjectResult<EditMeshVertices> {
        if (target.geometry.bones.size() < 2)
            return std::unexpected(ProjectError{ProjectErrorCode::invalid_reference,
                "This mesh follows one bone. Use Bind bones to add more."});
        const auto mesh = weight_source_record(target.mesh);
        const auto attachment = weight_source_record(target.attachment);
        const auto rig = compile_rig(*weight_copy_project(), mesh->parent);
        if (!rig) return std::unexpected(rig.error());
        return plan_smooth_weights(target.mesh, target.geometry, **rig, attachment->local, vertices, blend,
                                   weight_brush_.locked);
    }, all_when_empty, QStringLiteral("These points already have automatic weights."));
}

QString Viewport::stage_weight_plan(const WeightPlan& plan, bool all_when_empty, const QString& unchanged) {
    cancel_boundary_weld();
    cancel_weight_cleanup();
    cancel_weight_copy();
    if (!input_actions_ || input_actions_->mode() != input::EditorMode::setup || paint_gesture_ || !weight_tool_active())
        return QStringLiteral("Weight cleanup requires an idle Setup Weights tool.");
    const bool all = all_when_empty && weight_fix_vertices().empty();
    if (mesh_selection_.empty() && !all) return QStringLiteral("Select vertices before previewing weight cleanup.");
    auto target = weight_target();
    if (!target) return QStringLiteral("The selected weight source is unavailable.");
    if (!all && mesh_selection_topology_ != target->geometry.topology_revision)
        return QStringLiteral("The selected vertices belong to an older mesh topology.");
    std::vector<MeshVertexId> selected;
    if (all) for (const auto& vertex : target->geometry.vertices) selected.push_back(vertex.id);
    else for (const auto& element : mesh_selection_) {
        if (element[0] >= target->geometry.vertices.size() || element[0] != element[1] || element[0] != element[2])
            return QStringLiteral("Weight cleanup requires a current vertex selection.");
        selected.push_back(target->geometry.vertices[element[0]].id);
    }
    auto edits = plan(*target, selected);
    if (!edits) return QString::fromStdString(edits.error().detail);
    if (edits->edits.empty()) return unchanged;
    ViewportScene::BrushWeights rows;
    for (auto& edit : edits->edits) rows.emplace(edit.vertex, std::move(*edit.influences));
    weight_cleanup_ = WeightCleanupPreview{std::move(*target), {document().id(), document().revision()},
        project_session(), mesh_edit_context_epoch_, weight_brush_.locked, std::move(rows)};
    const auto& staged = *weight_cleanup_;
    preview_weights(staged.target.mesh, staged.target.geometry.topology_revision, paint_bone_, staged.rows);
    const auto owner = staged.target.character ? staged.target.character : staged.target.mesh;
    return QStringLiteral("%1 affected vertices · %2").arg(staged.rows.size()).arg(write_scope(owner));
}

QString Viewport::apply_weight_cleanup() {
    if (!weight_cleanup_ready()) {
        cancel_weight_cleanup();
        return QStringLiteral("Weight cleanup context changed. Preview again before applying.");
    }
    auto staged = std::exchange(weight_cleanup_, {});
    clear_weight_preview();
    if (staged->target.character) {
        // Compare effective weights independently of authored ordering and unlocked zeros.
        // Locked entries must still match in authored presence and value.
        const auto source = weight_source_record(staged->target.mesh);
        const auto* inherited = source ? std::get_if<MeshDefinition>(&source->rig) : nullptr;
        if (!inherited) return QStringLiteral("The inherited weight source is unavailable.");
        const auto normalized = [](const auto& influences) {
            std::map<ObjectId, double> masses;
            for (const auto& value : influences)
                if (value.weight > 0) masses.emplace(value.bone, value.weight);
            double total = 0;
            for (const auto& [bone, weight] : masses) total += weight;
            for (auto& [bone, weight] : masses) weight /= total;
            return masses;
        };
        for (auto& [id, row] : staged->rows) {
            const auto original = std::ranges::find(inherited->vertices, id, &MeshVertex::id);
            if (original == inherited->vertices.end()) return QStringLiteral("A weight vertex is stale.");
            const auto locked_entry = [](const auto& values, ObjectId bone) -> std::optional<double> {
                const auto found = std::ranges::find(values, bone, &MeshInfluence::bone);
                return found == values.end() ? std::nullopt : std::optional{found->weight};
            };
            if (std::ranges::all_of(staged->locks, [&](ObjectId bone) {
                    return locked_entry(row, bone) == locked_entry(original->influences, bone);
                }) && normalized(row) == normalized(original->influences))
                row = original->influences;
        }
    }
    return commit_weight_rows(staged->target, std::move(staged->rows), staged->context);
}

const Project* Viewport::weight_copy_project() const {
    const auto owner = scene_.document()->object(previewed_character());
    const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
    return link && link->external ? scene_.pinned_source() : scene_.document();
}

std::vector<std::pair<ObjectId, QString>> Viewport::weight_copy_sources() const {
    std::vector<std::pair<ObjectId, QString>> choices;
    const auto* item = mesh_item();
    const auto* source = weight_copy_project();
    if (!item || !source) return choices;
    const auto target = source->object(item->id);
    const auto* binding = target ? std::get_if<MeshAttachmentDefinition>(&target->rig) : nullptr;
    const auto mesh = binding ? source->object(binding->mesh) : std::nullopt;
    if (!mesh) return choices;
    for (const auto id : source->traversal()) {
        const auto attachment = source->object(id);
        const auto* other = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
        if (!other || other->mesh == mesh->id) continue;
        const auto asset = source->object(other->mesh);
        if (asset && asset->parent == mesh->parent)
            choices.emplace_back(id, QStringLiteral("%1 · %2 · %3")
                .arg(QString::fromStdString(attachment->name), QString::fromStdString(asset->name),
                     QString::fromStdString(id_string(id))));
    }
    return choices;
}

std::vector<MeshVertexId> Viewport::selected_weight_vertices(const WeightTarget& target) const {
    std::vector<MeshVertexId> selected;
    if (mesh_selection_topology_ != target.geometry.topology_revision) return selected;
    for (const auto& element : mesh_selection_) {
        const auto index = element[0];
        if (index >= target.geometry.vertices.size() || index != element[1] || index != element[2]) return {};
        selected.push_back(target.geometry.vertices[index].id);
    }
    return selected;
}

std::vector<std::pair<ObjectId, QString>> Viewport::weight_meshes(bool without_bones) const {
    std::vector<std::pair<ObjectId, QString>> meshes;
    for (const auto& item : scene_.items) {
        if (!item.visible || !item.mesh || std::ranges::contains(meshes, item.id, &std::pair<ObjectId, QString>::first))
            continue;
        const auto target = weight_target(item.id);
        const auto record = target && (without_bones || !target->geometry.bones.empty())
            ? weight_source_record(item.id) : std::nullopt;
        if (record) meshes.emplace_back(item.id, QString::fromStdString(record->name));
    }
    return meshes;
}

Viewport::MeshBinding Viewport::mesh_binding() const {
    const auto& project = *scene_.document();
    MeshBinding binding;
    const auto target = weight_target();
    const auto mesh = target ? project.object(target->mesh) : std::nullopt;
    const auto* geometry = mesh ? std::get_if<MeshDefinition>(&mesh->rig) : nullptr;
    if (!geometry) {
        binding.problem = target
            ? QStringLiteral("This character uses a rig from another file. Bind the bones in that file.")
            : QStringLiteral("Select a mesh to bind its bones.");
        return binding;
    }
    binding.scope = write_scope(mesh->id);
    for (const auto& bone : geometry->bones) binding.bound.push_back(bone.id);
    for (const auto id : project.traversal()) {
        const auto record = project.object(id);
        if (!record || !std::holds_alternative<BoneDefinition>(record->rig)) continue;
        auto root = record;
        while (root && root->parent && root->id != mesh->parent) root = project.object(root->parent);
        if (root && root->id == mesh->parent) binding.rig.emplace_back(id, QString::fromStdString(record->name));
    }
    ObjectId only;
    for (const auto& vertex : geometry->vertices)
        for (const auto& influence : vertex.influences) {
            if (influence.weight <= 0) continue;
            if (only && only != influence.bone) binding.unpainted = false;
            only = influence.bone;
        }
    return binding;
}

QString Viewport::bind_mesh(std::span<const ObjectId> bones, std::optional<double> blend) {
    cancel_boundary_weld();
    cancel_weight_cleanup();
    cancel_weight_copy();
    if (!input_actions_ || input_actions_->mode() != input::EditorMode::setup || paint_gesture_ || !weight_tool_active())
        return QStringLiteral("Binding bones requires an idle Setup Weights tool.");
    const auto binding = mesh_binding();
    if (!binding.problem.isEmpty()) return binding.problem;
    const auto target = weight_target();
    const EditContext context{document().id(), document().revision()};
    const auto mesh = document().object(target->mesh);
    const auto attachment = document().object(target->attachment);
    const auto rig = compile_rig(document(), mesh->parent);
    if (!rig) return QString::fromStdString(rig.error().detail);
    auto bound = bind_mesh_bones(std::get<MeshDefinition>(mesh->rig), *rig, bones);
    if (!bound) return QString::fromStdString(bound.error().detail);
    if (blend) {
        std::vector<MeshVertexId> all;
        for (const auto& vertex : bound->vertices) all.push_back(vertex.id);
        // A mesh without painted weights has nothing that a lock protects.
        const auto locks = binding.unpainted ? std::vector<ObjectId>{} : weight_brush_.locked;
        auto rows = plan_smooth_weights(mesh->id, *bound, **rig, attachment->local, all, *blend, locks);
        if (!rows) return QString::fromStdString(rows.error().detail);
        std::map<MeshVertexId, std::vector<MeshInfluence>> weights;
        for (auto& row : rows->edits) weights.emplace(row.vertex, std::move(*row.influences));
        for (auto& vertex : bound->vertices)
            if (const auto row = weights.find(vertex.id); row != weights.end()) vertex.influences = std::move(row->second);
    }
    const auto result = document().execute(UpdateRig{mesh->id, std::move(*bound)}, context);
    schedule_draw();
    return result ? QString{} : QString::fromStdString(result.error().detail);
}

std::vector<MeshVertexId> Viewport::weight_fix_vertices() const {
    const auto target = weight_target();
    return target ? selected_weight_vertices(*target) : std::vector<MeshVertexId>{};
}

std::pair<std::size_t, std::size_t> Viewport::weight_fix_counts() const {
    const auto covered = [&](const WeightTarget& target) {
        const auto selected = selected_weight_vertices(target).size();
        return selected ? selected : target.geometry.vertices.size();
    };
    if (weight_cleanup_) return {weight_cleanup_->rows.size(), covered(weight_cleanup_->target)};
    if (weight_copy_) return {weight_copy_->rows.size(), covered(weight_copy_->target)};
    return {};
}

QString Viewport::weight_copy_vertex_ids(ObjectId source) const {
    const auto target = source ? weight_target(source) : weight_target();
    if (!target) return {};
    const auto ids = source ? std::vector<MeshVertexId>{} : selected_weight_vertices(*target);
    const std::set<MeshVertexId> selected(ids.begin(), ids.end());
    QStringList labels;
    for (const auto& vertex : target->geometry.vertices) {
        if (source || selected.contains(vertex.id))
            labels.push_back(QStringLiteral("%1  (%2, %3)")
                .arg(QString::fromStdString(id_string(ObjectId{vertex.id.scope, vertex.id.sequence})))
                .arg(vertex.position.x).arg(vertex.position.y));
    }
    return labels.join(u'\n');
}

bool Viewport::WeightCopyPreview::endpoints_match(const Project& source) const {
    return (!pin || ExternalRigPin{source.id(), source.revision()} == *pin) &&
        source.object(source_attachment.id) == source_attachment && source.object(source_mesh.id) == source_mesh &&
        source.object(target_attachment.id) == target_attachment && source.object(target_mesh.id) == target_mesh;
}

Viewport::WeightCopyScope Viewport::weight_copy_scope(const WeightCopyPreview& staged, const Project& source) const {
    const auto name = [](const ObjectRecord& record) { return QString::fromStdString(record.name); };
    WeightCopyScope scope;
    for (const auto id : source.traversal()) {
        const auto attachment = source.object(id);
        const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
        if (binding && id != staged.target.attachment && binding->mesh == staged.target.mesh)
            scope.siblings.push_back(QStringLiteral("%1 (%2)").arg(name(*attachment), QString::fromStdString(id_string(id))));
    }
    if (!staged.target.character) {
        for (const auto id : source.rig_dependents(staged.target_mesh.parent)) {
            const auto record = source.object(id);
            const auto& link = std::get<CharacterDefinition>(record->rig);
            const auto overrides = link.mesh_weights.find(staged.target.mesh);
            const auto inherited = std::ranges::count_if(staged.rows, [&](const auto& row) {
                return overrides == link.mesh_weights.end() || !overrides->second.vertices.contains(row.first);
            });
            scope.dependents.push_back(QStringLiteral("%1 (%2 inherited rows)")
                .arg(name(*record)).arg(inherited));
        }
    }
    return scope;
}

QString Viewport::weight_copy_disclosure(const WeightCopyPreview& staged) const {
    const auto owner = staged.target.character ? staged.target.character : staged.target_mesh.parent;
    auto description = QStringLiteral("%1 changed vertices on %2 (%3) · %4")
        .arg(staged.rows.size()).arg(QString::fromStdString(staged.target_attachment.name),
            QString::fromStdString(staged.target_mesh.name), write_scope(owner));
    if (!staged.scope.siblings.empty())
        description += QStringLiteral("\nAlso uses these rows: %1").arg(staged.scope.siblings.join(", "));
    if (staged.projection)
        description += QStringLiteral("\nApply updates every attachment using this mesh in the write owner, including inactive skins.");
    if (!staged.scope.dependents.empty())
        description += QStringLiteral("\nLinked characters: %1").arg(staged.scope.dependents.join(", "));
    if (!staged.target.character)
        description += QStringLiteral("\nSaving this master revision can invalidate external consumers’ existing revision pins.");
    return description;
}

void Viewport::cancel_weight_copy() {
    if (weight_copy_) clear_weight_preview();
}

bool Viewport::weight_copy_ready() const {
    if (!weight_copy_ || !input_actions_ || input_actions_->mode() != input::EditorMode::setup ||
        paint_gesture_ || !weight_tool_active()) return false;
    const auto& staged = *weight_copy_;
    return project_session() == staged.session && mesh_edit_context_epoch_ == staged.epoch &&
        scene_.document()->id() == staged.context.document && scene_.document()->revision() == staged.context.revision &&
        mesh_attachment_ == staged.target.attachment && previewed_character() == staged.target.character &&
        weight_brush_.locked == staged.locks &&
        selected_weight_vertices(staged.target) == (staged.all ? std::vector<MeshVertexId>{} : staged.selection);
}

namespace {
WeightProjectionPlacement projection_placement(const ObjectRecord& attachment, const CharacterDefinition* owner) {
    WeightProjectionPlacement placement{attachment.local, {}};
    if (owner) {
        const auto change = owner->regions.find(attachment.id);
        if (change != owner->regions.end()) placement.artwork_offset = change->second.offset;
    }
    return placement;
}
} // namespace

QString Viewport::stage_weight_copy(ObjectId source_id, std::span<const WeightCopyPair> pairs) {
    return stage_weight_transfer(source_id, pairs);
}

QString Viewport::stage_weight_projection(ObjectId source_id, bool all_when_empty) {
    return stage_weight_transfer(source_id, std::nullopt, all_when_empty);
}

QString Viewport::stage_weight_transfer(ObjectId source_id, std::optional<std::span<const WeightCopyPair>> pairs,
                                         bool all_when_empty) {
    cancel_boundary_weld();
    cancel_weight_copy();
    cancel_weight_cleanup();
    if (!input_actions_ || input_actions_->mode() != input::EditorMode::setup || paint_gesture_ || !weight_tool_active())
        return pairs ? QStringLiteral("Weight copy requires an idle Setup Weights tool.")
                     : QStringLiteral("Weight projection requires an idle Setup Weights tool.");
    auto target = weight_target();
    const auto source = weight_target(source_id);
    if (!target || !source || (pairs && target->geometry.bones.empty()))
        return QStringLiteral("Choose a source attachment and select the target vertices of a bound mesh.");
    auto selection = selected_weight_vertices(*target);
    const bool all = all_when_empty && selection.empty();
    if (all) for (const auto& vertex : target->geometry.vertices) selection.push_back(vertex.id);
    if (selection.empty())
        return pairs ? QStringLiteral("Select current target vertices before previewing weight copy.")
                     : QStringLiteral("Select current target vertices before previewing weight projection.");
    const auto source_attachment = weight_source_record(source->attachment);
    const auto source_mesh = weight_source_record(source->mesh);
    const auto target_attachment = weight_source_record(target->attachment);
    const auto target_mesh = weight_source_record(target->mesh);
    if (!source_attachment || !source_mesh || !target_attachment || !target_mesh)
        return pairs ? QStringLiteral("A weight copy endpoint is unavailable.")
                     : QStringLiteral("A weight projection endpoint is unavailable.");
    const auto owner = document().object(target->character);
    const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
    const auto pin = link ? link->external : std::nullopt;
    const WeightCopyEndpoint from{source_mesh->parent, source->attachment, source->mesh, source->geometry};
    const WeightCopyEndpoint to{target_mesh->parent, target->attachment, target->mesh, target->geometry};
    std::optional<std::array<Transform2D, 2>> projection;
    auto edits = [&]() -> ProjectResult<EditMeshVertices> {
        if (pairs) return plan_weight_copy(from, to, selection, *pairs, weight_brush_.locked);
        const auto first = projection_placement(*source_attachment, link);
        const auto second = projection_placement(*target_attachment, link);
        const auto source_map = weight_projection_bind_transform(source->geometry.mesh_to_bind, first);
        if (!source_map) return std::unexpected(source_map.error());
        const auto target_map = weight_projection_bind_transform(target->geometry.mesh_to_bind, second);
        if (!target_map) return std::unexpected(target_map.error());
        projection = std::array{*source_map, *target_map};
        return plan_weight_projection(from, first, to, second, selection, weight_brush_.locked);
    }();
    if (!edits) return QString::fromStdString(edits.error().detail);
    ViewportScene::BrushWeights rows;
    const auto& inherited = std::get<MeshDefinition>(target_mesh->rig).vertices;
    for (auto& edit : edits->edits) {
        auto& row = *edit.influences;
        if (projection && target->character) {
            const auto vertex = std::ranges::find(inherited, edit.vertex, &MeshVertex::id);
            // Stage the inherited representation so the shared commit elides the override.
            if (vertex != inherited.end() && std::ranges::is_permutation(row, vertex->influences))
                row = vertex->influences;
        }
        rows.emplace(edit.vertex, std::move(row));
    }
    WeightCopyPreview staged{std::move(*target), {document().id(), document().revision()}, project_session(),
        mesh_edit_context_epoch_, weight_brush_.locked, std::move(selection), all, pin,
        *source_attachment, *source_mesh, *target_attachment, *target_mesh, std::move(rows), {}, projection};
    std::unique_ptr<Project> fresh;
    if (pin) {
        auto loaded = load_weight_pin(staged.target.character);
        if (!loaded) return QStringLiteral("Pinned weight source changed: %1").arg(QString::fromStdString(loaded.error().detail));
        fresh = std::move(*loaded);
    }
    const auto& project = fresh ? *fresh : document();
    if (!staged.endpoints_match(project))
        return pairs ? QStringLiteral("Weight copy endpoints changed. Reopen the context and preview again.")
                     : QStringLiteral("Weight projection endpoints changed. Reopen the context and preview again.");
    if (staged.rows.empty()) return QStringLiteral("Selected weights already match the source.");
    staged.scope = weight_copy_scope(staged, project);
    weight_copy_ = std::move(staged);
    const auto& pending = *weight_copy_;
    const auto& geometry = pending.target.geometry;
    const auto bone = geometry.bones.empty() ? ObjectId{} :
        std::ranges::find(geometry.bones, paint_bone_, &MeshBindBone::id) != geometry.bones.end()
            ? paint_bone_ : geometry.bones.front().id;
    scene_.preview_weights(pending.target.mesh, geometry.topology_revision, bone, pending.rows,
        ViewportScene::WeightPreviewScope{pending.target.attachment,
            pending.target.character ? pending.target.character : pending.target_mesh.parent});
    schedule_draw();
    return weight_copy_disclosure(pending);
}

QString Viewport::apply_weight_copy() {
    if (!weight_copy_ready()) {
        cancel_weight_copy();
        return QStringLiteral("Weight copy context changed. Preview again before applying.");
    }
    auto staged = std::exchange(weight_copy_, {});
    clear_weight_preview();
    std::unique_ptr<Project> fresh;
    if (staged->pin) {
        auto loaded = load_weight_pin(staged->target.character);
        if (!loaded) return QStringLiteral("Pinned weight source changed: %1").arg(QString::fromStdString(loaded.error().detail));
        fresh = std::move(*loaded);
    }
    const auto& source = fresh ? *fresh : document();
    if (!staged->endpoints_match(source))
        return staged->projection ? QStringLiteral("Weight projection endpoints changed. Preview again before applying.")
                                  : QStringLiteral("Weight copy endpoints changed. Preview again before applying.");
    if (staged->projection) {
        const auto owner = document().object(staged->target.character);
        const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
        // The freshly read endpoint records were matched above, including their bind maps.
        const auto first = weight_projection_bind_transform(std::get<MeshDefinition>(staged->source_mesh.rig).mesh_to_bind,
            projection_placement(staged->source_attachment, link));
        const auto second = weight_projection_bind_transform(std::get<MeshDefinition>(staged->target_mesh.rig).mesh_to_bind,
            projection_placement(staged->target_attachment, link));
        if (!first || !second || std::array{*first, *second} != *staged->projection)
            return QStringLiteral("Weight projection alignment changed. Preview again before applying.");
    }
    if (weight_copy_scope(*staged, source) != staged->scope)
        return staged->projection ? QStringLiteral("Weight projection affected scope changed. Preview again before applying.")
                                  : QStringLiteral("Weight copy affected scope changed. Preview again before applying.");
    return commit_weight_rows(staged->target, std::move(staged->rows), staged->context, fresh.get());
}

QString Viewport::boundary_weld_vertex_ids() const {
    if (!weight_tool_active() || previewed_character()) return {};
    const auto target = weight_target();
    if (!target) return {};
    std::map<std::pair<MeshVertexId, MeshVertexId>, int> incidences;
    for (const auto& face : target->geometry.triangles)
        for (std::size_t corner = 0; corner < face.vertices.size(); ++corner) {
            const auto from = face.vertices[corner], to = face.vertices[(corner + 1) % face.vertices.size()];
            ++incidences[{std::min(from, to), std::max(from, to)}];
        }
    std::set<MeshVertexId> boundary;
    for (const auto& [edge, count] : incidences)
        if (count == 1) boundary.insert({edge.first, edge.second});
    QStringList lines;
    for (const auto& vertex : target->geometry.vertices)
        if (boundary.contains(vertex.id))
            lines.push_back(QStringLiteral("%1  (%2, %3)")
                .arg(QString::fromStdString(id_string(ObjectId{vertex.id.scope, vertex.id.sequence})))
                .arg(vertex.position.x, 0, 'g', 17).arg(vertex.position.y, 0, 'g', 17));
    return lines.join(u'\n');
}

Viewport::BoundaryWeldScope Viewport::boundary_weld_scope(const WeldMeshBoundary& command) const {
    BoundaryWeldScope scope;
    const auto& project = *scene_.document();
    for (const auto id : project.traversal()) {
        const auto attachment = project.object(id);
        const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
        if (binding && binding->mesh == command.mesh) scope.attachments.push_back(id);
    }
    scope.dependents = project.rig_dependents(command.owner);
    return scope;
}

bool Viewport::boundary_weld_ready() const {
    if (!boundary_weld_ || !input_actions_ || input_actions_->mode() != input::EditorMode::setup ||
        paint_gesture_ || previewed_character() || !weight_tool_active()) return false;
    const auto& staged = *boundary_weld_;
    const auto& project = *scene_.document();
    return project_session() == staged.session && mesh_edit_context_epoch_ == staged.epoch &&
        project.id() == staged.context.document && project.revision() == staged.context.revision &&
        mesh_attachment_ == staged.attachment.id && mesh_selection_ == staged.selection &&
        mesh_selection_topology_ == staged.selection_topology;
}

void Viewport::cancel_boundary_weld() {
    if (boundary_weld_) {
        boundary_weld_.reset();
        schedule_draw();
    }
}

QString Viewport::stage_boundary_weld(std::vector<MeshWeldPair> pairs) {
    cancel_boundary_weld();
    cancel_weight_cleanup();
    cancel_weight_copy();
    if (!input_actions_ || input_actions_->mode() != input::EditorMode::setup || paint_gesture_ || !weight_tool_active())
        return QStringLiteral("Boundary welding requires an idle Setup Weights tool.");
    if (previewed_character())
        return QStringLiteral("Open the writable master rig to weld. Character and pinned previews cannot change topology.");
    const auto attachment = document().object(mesh_attachment_);
    const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
    const auto mesh = binding ? document().object(binding->mesh) : std::nullopt;
    const auto* geometry = mesh ? std::get_if<MeshDefinition>(&mesh->rig) : nullptr;
    if (!geometry) return QStringLiteral("Choose an attachment of the writable master mesh.");

    WeldMeshBoundary command{mesh->parent, mesh->id, geometry->topology_revision, std::move(pairs)};
    const EditContext context{document().id(), document().revision()};
    if (const auto valid = document().preview_mesh_weld(command, context); !valid)
        return QString::fromStdString(valid.error().detail);
    auto scope = boundary_weld_scope(command);
    std::map<MeshVertexId, std::uint32_t> indices;
    for (std::uint32_t i = 0; i < geometry->vertices.size(); ++i) indices.emplace(geometry->vertices[i].id, i);
    std::vector<std::array<std::uint32_t, 2>> markers;
    for (const auto& [survivor, retired] : command.pairs)
        markers.push_back({indices.at(survivor), indices.at(retired)});

    const auto names = [&](const std::vector<ObjectId>& ids) {
        QStringList labels;
        for (const auto id : ids)
            labels.push_back(QStringLiteral("%1 (%2)").arg(QString::fromStdString(document().object(id)->name),
                                                            QString::fromStdString(id_string(id))));
        return labels.isEmpty() ? QStringLiteral("None") : labels.join(QStringLiteral(", "));
    };
    const auto description = QStringLiteral("%1 pairs on %2 (%3). Turquoise marks survivors. Amber marks retired vertices.\n"
        "%4\nAffected attachments (including inactive skins)\n%5\nLinked characters\n%6\n"
        "Saving a new master revision can prevent external consumers from resolving the rig on reopen. "
        "Their pins require an exact revision match.\n"
        "The new topology can also make external sparse weight overrides incompatible with a later refresh.")
        .arg(command.pairs.size()).arg(QString::fromStdString(attachment->name), QString::fromStdString(mesh->name),
             write_scope(command.owner), names(scope.attachments), names(scope.dependents));
    boundary_weld_ = BoundaryWeldPreview{std::move(command), context, project_session(), mesh_edit_context_epoch_,
        *attachment, *mesh, mesh_selection_, mesh_selection_topology_, std::move(scope), std::move(markers)};
    schedule_draw();
    return description;
}

QString Viewport::apply_boundary_weld() {
    if (!boundary_weld_ready()) {
        cancel_boundary_weld();
        return QStringLiteral("Boundary weld context changed. Preview again before applying.");
    }
    auto staged = std::exchange(boundary_weld_, {});
    schedule_draw();
    if (document().object(staged->attachment.id) != staged->attachment ||
        document().object(staged->mesh.id) != staged->mesh || boundary_weld_scope(staged->command) != staged->scope)
        return QStringLiteral("Boundary weld topology or affected scope changed. Preview again before applying.");
    const auto applied = document().execute(staged->command, staged->context);
    if (!applied) return QString::fromStdString(applied.error().detail);
    mesh_selection_.clear();
    return {};
}

QString Viewport::assign_viewport_weights(WeightAssignment operation, double value) {
    cancel_boundary_weld();
    cancel_weight_cleanup();
    cancel_weight_copy();
    if (!input_actions_ || input_actions_->mode() != input::EditorMode::setup || paint_gesture_)
        return QStringLiteral("Weight assignment requires an idle Setup viewport.");
    const auto target = weight_target();
    if (!target || mesh_tool_ != MeshTool::weights)
        return QStringLiteral("Select a bound mesh in the Weights tool.");
    const auto inherited = weight_source_record(target->mesh);
    if (!inherited) return QStringLiteral("The mesh source is unavailable.");
    if (operation == WeightAssignment::numeric && (mesh_selection_.empty() || !std::isfinite(value) || value < 0 || value > 1))
        return QStringLiteral("Select vertices and enter a weight from zero to one.");
    if (operation == WeightAssignment::inherit && !target->character)
        return QStringLiteral("Only linked characters have inherited weights.");
    const EditContext context{document().id(), document().revision()};
    ViewportScene::BrushWeights rows;
    const auto& locks = weight_brush_.locked;
    const auto locked = [&](ObjectId id) { return std::ranges::find(locks, id) != locks.end(); };
    const auto& source = std::get<MeshDefinition>(inherited->rig);
    // The existing stroke kernel is also used for a single selected vertex.
    MeshDefinition single;
    single.bones = target->geometry.bones;
    single.topology_revision = target->geometry.topology_revision;
    single.vertices.resize(1);
    for (std::uint32_t i = 0; i < target->geometry.vertices.size(); ++i) {
        if (!mesh_selection_.empty() && !mesh_selection_.contains({i, i, i})) continue;
        const auto& vertex = target->geometry.vertices[i];
        if (operation == WeightAssignment::inherit) {
            for (const auto bone : locks) {
                const auto prior = std::ranges::find(vertex.influences, bone, &MeshInfluence::bone);
                const auto next = std::ranges::find(source.vertices[i].influences, bone, &MeshInfluence::bone);
                if ((prior == vertex.influences.end()) != (next == source.vertices[i].influences.end()) ||
                    (prior != vertex.influences.end() && prior->weight != next->weight))
                    return QStringLiteral("Reset would change a locked influence.");
            }
            if (vertex.influences != source.vertices[i].influences)
                rows.emplace(vertex.id, source.vertices[i].influences);
            continue;
        }
        auto bone = paint_bone_;
        if (operation == WeightAssignment::automatic) {
            const auto bind = target->geometry.mesh_to_bind.local_to_world(vertex.position);
            double nearest = std::numeric_limits<double>::infinity();
            bone = {};
            for (const auto& candidate : single.bones) {
                if (locked(candidate.id)) continue;
                const auto distance = bind - candidate.world.translation;
                const auto magnitude = std::hypot(distance.x, distance.y);
                if (magnitude < nearest || (magnitude == nearest && candidate.id < bone)) {
                    bone = candidate.id;
                    nearest = magnitude;
                }
            }
        }
        if (!bone || locked(bone)) return QStringLiteral("Choose an unlocked bind bone.");
        double remaining = 1, old = 0;
        for (const auto& influence : vertex.influences) {
            if (locked(influence.bone)) remaining -= influence.weight;
            if (influence.bone == bone) old = influence.weight;
        }
        const auto desired = operation == WeightAssignment::automatic ? remaining : value;
        if (desired > remaining || desired < 0)
            return QStringLiteral("The requested weight exceeds the unlocked mass.");
        if (desired == old) continue;
        const auto mode = desired > old ? WeightPaintMode::add : WeightPaintMode::subtract;
        single.vertices.front() = vertex;
        const std::array dab{WeightDab{vertex.position, 1, std::abs(desired - old), 1}};
        const auto edit = paint_mesh_weights(target->mesh, single, bone, mode, dab, locks);
        if (!edit) return QString::fromStdString(edit.error().detail);
        if (!edit->edits.empty()) rows.emplace(vertex.id, *edit->edits.front().influences);
    }
    const auto error = commit_weight_rows(*target, std::move(rows), context);
    schedule_draw();
    return error;
}

void Viewport::dab_mesh_weights(Vector2 screen) {
    if (!paint_gesture_) return;
    outline_pointer_ = screen;
    if (!weight_stroke_current(*paint_gesture_)) {
        cancel_input();
        mesh_edit_message_ = QStringLiteral("Weight stroke cancelled because its authoring context changed.");
        return;
    }
    auto& stroke = *paint_gesture_;
    if (stroke.last_screen == screen) return;
    stroke.last_screen = screen;
    const auto world = camera_.world(screen);
    auto center = stroke.world_to_rest.local_to_world(world);
    if (const auto* item = mesh_item()) {
        const auto cross = [](Vector2 a, Vector2 b) { return a.x * b.y - a.y * b.x; };
        const auto& triangles = item->mesh->indices;
        for (auto end = triangles.size(); end >= 3; end -= 3) {
            const auto a = triangles[end - 3], b = triangles[end - 2], c = triangles[end - 1];
            const auto origin = mesh_world(*item, a);
            const auto edge = mesh_world(*item, b) - origin;
            const auto other = mesh_world(*item, c) - origin;
            const auto determinant = cross(edge, other);
            if (std::abs(determinant) <= 1e-12)
                continue;
            const auto x = cross(world - origin, other) / determinant;
            const auto y = cross(edge, world - origin) / determinant;
            // A pointer exactly on an edge or corner is inside, whatever the rounding.
            constexpr double rounding = 1e-9;
            if (x < -rounding || y < -rounding || x + y > 1 + rounding)
                continue;
            center = stroke.geometry.vertices[a].position * (1 - x - y) +
                     stroke.geometry.vertices[b].position * x + stroke.geometry.vertices[c].position * y;
            break;
        }
    }
    const auto dx = stroke.world_to_rest.linear * Vector2{stroke.brush.radius / camera_.zoom, 0};
    const auto radius = std::hypot(dx.x, dx.y);
    if (stroke.last) {
        const auto difference = center - *stroke.last;
        if (std::hypot(difference.x, difference.y) < radius * 0.12)
            return;
    }
    stroke.last = center;
    const std::array dabs{WeightDab{center, radius, stroke.brush.strength, stroke.brush.falloff}};
    const auto result = paint_mesh_weights(stroke.mesh, stroke.geometry, stroke.bone, stroke.brush.mode, dabs,
                                           stroke.brush.locked);
    if (!result) {
        const auto detail = QString::fromStdString(result.error().detail);
        cancel_input();
        mesh_edit_message_ = detail;
        return;
    }
    for (const auto& edit : result->edits) {
        const auto vertex = std::ranges::find(stroke.geometry.vertices, edit.vertex, &MeshVertex::id);
        vertex->influences = *edit.influences;
        stroke.changes.insert_or_assign(edit.vertex, *edit.influences);
    }
    preview_weights(stroke.mesh, stroke.geometry.topology_revision, stroke.bone, stroke.changes);
}

void Viewport::finish_mesh_weights() {
    auto stroke = std::exchange(paint_gesture_, {});
    scene_.clear_weight_preview();
    if (!stroke || stroke->changes.empty())
        return;
    if (!weight_stroke_current(*stroke)) {
        mesh_edit_message_ = QStringLiteral("Weight stroke cancelled because its authoring context changed.");
        return;
    }
    mesh_edit_message_ = commit_weight_rows({stroke->attachment, stroke->mesh, stroke->character,
                                             std::move(stroke->geometry)},
                                            std::move(stroke->changes), stroke->context);
}

void Viewport::synchronize_warp_objects() {
    std::vector<ObjectId> ids;
    for (const auto& key : warp_selection_)
        if (const auto id = std::get<0>(key)) ids.push_back(id);
    if (ids.empty() && mesh_warp_) ids.push_back(mesh_warp_);
    const QScopedValueRollback sync(synchronizing_warp_objects_, true);
    select_objects(std::move(ids));
}
void Viewport::synchronize_mesh_selection(std::span<const ObjectId> selection) {
    if (!mesh_attachment_ || mesh_tool_ == MeshTool::weights) return;
    const auto attachment = document().object(mesh_attachment_);
    const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
    bool inside = false;
    if (mesh_tool_ == MeshTool::warp && binding && selection.size() == 1) {
        const auto record = document().object(selection.front());
        if (record) {
            const auto warp = std::holds_alternative<WarpPointDefinition>(record->rig)
                ? record->parent : record->id;
            if (warp != mesh_warp_) {
                const auto warps = mesh_warps(binding->mesh);
                if (std::ranges::find(warps, warp, &ObjectRecord::id) != warps.end())
                    mesh_warp_ = warp;
            }
        }
    }
    decltype(warp_selection_) points;
    for (const auto id : selection) {
        inside |= id == mesh_attachment_ || id == mesh_warp_ || (binding && id == binding->mesh);
        if (mesh_tool_ == MeshTool::warp && mesh_warp_) {
            const auto record = document().object(id);
            if (record && record->parent == mesh_warp_ && std::holds_alternative<WarpPointDefinition>(record->rig)) {
                points.emplace(id, 0, 0);
                inside = true;
            }
        }
    }
    if (!inside) {
        mesh_selection_.clear();
        warp_selection_.clear();
        mesh_attachment_ = {};
    } else if (mesh_tool_ == MeshTool::warp && !synchronizing_warp_objects_) {
        warp_selection_ = std::move(points);
    }
}
std::set<std::array<std::uint32_t, 3>> Viewport::pickable_elements(const render::Item& item) const {
    if (mesh_tool_ != MeshTool::edge || picks_any_edge_)
        return mesh_elements(*item.mesh, mesh_tool_ == MeshTool::edge, mesh_tool_ == MeshTool::face);
    std::set<MeshElement> result;
    for (const auto& [low, high] : own_mesh_edges(item)) result.insert({low, high, high});
    return result;
}

bool Viewport::begin_mesh_gesture(Vector2 screen, bool additive, bool subtractive) {
    const auto world = camera_.world(screen);
    // The click that opens a mesh does not add a point to it.
    const bool opened = !mesh_item();
    if (opened) {
        if (mesh_tool_ == MeshTool::warp) return false;
        // Painting starts on the rig of the paint bone when rigs overlap.
        const auto hits = scene_.images_at(world, mesh_tool_ == MeshTool::weights && paint_bone_ ? scene_.rig_of(paint_bone_) : ObjectId{});
        const auto* hit = hits.empty() ? nullptr : hits.front();
        mesh_attachment_ = hit ? hit->id : ObjectId{};
        if (hit && mesh_tool_ == MeshTool::weights) weight_attachment_ = hit->id;
        mesh_selection_.clear();
    }
    const auto* item = mesh_item();
    if (!item)
        return false;
    const auto get_record = [&](ObjectId id) {
        return mesh_tool_ == MeshTool::weights ? weight_source_record(id) : document().object(id);
    };
    const auto record = get_record(item->id);
    const auto* attachment = record ? std::get_if<MeshAttachmentDefinition>(&record->rig) : nullptr;
    const auto mesh = attachment ? get_record(attachment->mesh) : std::nullopt;
    const auto* authored = mesh ? std::get_if<MeshDefinition>(&mesh->rig) : nullptr;
    const auto character = document().object(previewed_character());
    const auto* link = character ? std::get_if<CharacterDefinition>(&character->rig) : nullptr;
    if (!authored || authored->vertices.size() != item->mesh->vertices.size() ||
        (link && (mesh->parent != link->skeleton || (link->external && mesh_tool_ != MeshTool::weights)))) {
        mesh_attachment_ = {};
        return false;
    }
    if (mesh_selection_topology_ != authored->topology_revision) {
        mesh_selection_.clear();
        mesh_selection_topology_ = authored->topology_revision;
    }
    if (mesh_tool_ != MeshTool::weights && mesh_tool_ != MeshTool::warp &&
        std::ranges::none_of(selected_objects(), [&](ObjectId id) {
            return id == item->id || id == mesh->id;
        }))
        select_object(item->id);
    if (mesh_tool_ == MeshTool::weights) {
        // Clearing the preview rebuilds the scene, so pick against the mesh the user clicked.
        const auto hit = weight_vertex_selection_
            ? mesh_element_at(*item, camera_, screen, mesh_elements(*item->mesh, false, false), false)
            : std::nullopt;
        cancel_weight_cleanup();
        cancel_weight_copy();
        cancel_boundary_weld();
        item = mesh_item();
        if (!item || (deformation_animation_ && deformation_animation_->is_animating()))
            return true;
        if (authored->bones.empty() && !weight_vertex_selection_) return true;
        const auto affine = item->transform * authored->mesh_to_bind * record->local;
        const auto inverse = affine.inverse();
        if (!inverse) return true;
        if (!authored->bones.empty() &&
            std::ranges::find(authored->bones, paint_bone_, &MeshBindBone::id) == authored->bones.end())
            paint_bone_ = authored->bones.front().id;
        if (weight_vertex_selection_) {
            if (!additive) mesh_selection_.clear();
            if (hit) {
                if (subtractive) mesh_selection_.erase(*hit);
                else mesh_selection_.insert(*hit);
            }
            schedule_draw();
            return true;
        }
        auto target = weight_target();
        if (!target) return true;
        QString scope;
        if (link) {
            scope = QStringLiteral("Linked character: %1").arg(QString::fromStdString(character->name));
        } else if (const auto master = document().object(mesh->parent)) {
            scope = QStringLiteral("Master rig: %1").arg(QString::fromStdString(master->name)) +
                linked_character_note(document().rig_dependents(master->id).size());
        }
        paint_gesture_ = PaintGesture{mesh->id, link ? character->id : ObjectId{},
            {document().id(), document().revision()}, project_session(), previewed_character(), item->id, paint_bone_,
            weight_brush_, *inverse, std::move(target->geometry), {}, {}, {}, std::move(scope)};
        dab_mesh_weights(screen);
        return true;
    }
    std::optional<MeshElement> hit;
    std::optional<decltype(warp_selection_)::value_type> warp_hit;
    std::optional<std::uint32_t> edge_from;
    double best = 9;
    if (mesh_tool_ == MeshTool::warp) {
        const auto affine = item->transform * authored->mesh_to_bind * record->local;
        const auto points = lattice_points(mesh_warp_);
        for (std::uint32_t i = 0; i < points.size(); ++i) {
            const auto delta = camera_.screen(affine.local_to_world(points[i].base + points[i].definition.offset)) - screen;
            const auto distance = std::hypot(delta.x, delta.y);
            if (distance < best) {
                best = distance;
                warp_hit = points[i].selection_key();
            }
        }
        if (!warp_hit && !additive) {
            const auto warps = mesh_warps(mesh->id);
            const auto centers = warp_selector_positions(warps.size(), affine);
            for (std::size_t index = 0; index < centers.size(); ++index) {
                const auto delta = centers[index] - screen;
                if (std::hypot(delta.x, delta.y) < 9) {
                    mesh_edit_message_.clear();
                    select_object(warps[index].id);
                    return true;
                }
            }
        }
    } else {
        if (mesh_tool_ == MeshTool::edge && !additive && !opened) edge_from = edge_end_at(screen);
        if (!edge_from)
            hit = mesh_element_at(*item, camera_, screen, pickable_elements(*item), mesh_tool_ == MeshTool::face);
    }
    if (mesh_tool_ == MeshTool::warp) {
        if (warp_hit) {
            if (additive && (warp_selection_.erase(*warp_hit) || subtractive)) {
                synchronize_warp_objects();
                schedule_draw();
                return true;
            }
            if (!additive && !warp_selection_.contains(*warp_hit)) warp_selection_.clear();
            warp_selection_.insert(*warp_hit);
            synchronize_warp_objects();
        } else if (!additive) warp_selection_.clear();
    }
    availability_dirty_ = true;
    if (hit) {
        if (additive && (mesh_selection_.erase(*hit) || subtractive)) {
            schedule_draw();
            return true;
        }
        if (!additive && !mesh_selection_.contains(*hit))
            mesh_selection_.clear();
        mesh_selection_.insert(*hit);
    } else if (!additive) {
        mesh_selection_.clear();
    }
    mesh_gesture_ = MeshGesture{item->id, mesh->id, authored->topology_revision,
        {document().id(), document().revision()}, screen, {}, !hit && !warp_hit, additive,
        deformation_animation_ && deformation_animation_->is_animating(), subtractive};
    mesh_gesture_->edge_from = edge_from;
    mesh_gesture_->adds = !opened && !hit && !additive && adding_points();
    fresh_point_ = {};
    mesh_edit_message_.clear();
    if (!mesh_gesture_->animate && !mesh_gesture_->marquee) gesture_scope_ = write_scope(mesh->id);
    if ((hit || warp_hit) && mesh_gesture_->animate)
        deformation_animation_->pause_deformation_playback();
    if (warp_hit && warp_soft_selection_ && warp_soft_radius_ > 0) {
        const auto warp = document().object(mesh_warp_);
        const auto& grid = std::get<WarpDefinition>(warp->rig).grid;
        const auto points = lattice_points(mesh_warp_);
        const auto cell = [&](std::size_t row, std::size_t column) { return row * grid.columns + column; };
        const auto spacing_x = (grid.maximum.x - grid.minimum.x) / (grid.columns - 1);
        const auto spacing_y = (grid.maximum.y - grid.minimum.y) / (grid.rows - 1);
        std::vector<double> horizontal(static_cast<std::size_t>(grid.rows) * grid.columns, 1);
        for (const auto& point : points)
            if (warp_selection_.contains(point.selection_key()))
                horizontal[cell(point.definition.row, point.definition.column)] = 0;
        // First find the nearest seed in each row, then combine with vertical
        // distance. The cost is bounded by the row count per eligible control.
        const auto step = spacing_x / warp_soft_radius_;
        for (std::size_t row = 0; row < grid.rows; ++row) {
            for (std::size_t col = 1; col < grid.columns; ++col)
                horizontal[cell(row, col)] = std::min(horizontal[cell(row, col)], horizontal[cell(row, col - 1)] + step);
            for (std::size_t col = grid.columns - 1; col > 0; --col)
                horizontal[cell(row, col - 1)] = std::min(horizontal[cell(row, col - 1)], horizontal[cell(row, col)] + step);
        }
        for (const auto& point : points) {
            if (warp_selection_.contains(point.selection_key())) continue;
            if (mesh_gesture_->animate &&
                (!deformation_animation_->can_edit_inspector_channel(point.id, AnimationChannel::warp_point_x) ||
                 !deformation_animation_->can_edit_inspector_channel(point.id, AnimationChannel::warp_point_y))) continue;
            double nearest_squared = 1;
            for (std::size_t row = 0; row < grid.rows; ++row) {
                const auto dx = horizontal[cell(row, point.definition.column)];
                const auto dy = (static_cast<double>(row) - point.definition.row) * spacing_y / warp_soft_radius_;
                nearest_squared = std::min(nearest_squared, dx * dx + dy * dy);
            }
            if (nearest_squared < 1)
                mesh_gesture_->warp_influences.emplace(point.selection_key(),
                    std::pow(1 - std::sqrt(nearest_squared), warp_soft_exponent_));
        }
    }
    if (warp_hit && warp_transform_ != FfdTransform::translate && !begin_warp_transform(screen)) {
        mesh_gesture_.reset();
        mesh_edit_message_ = QStringLiteral("Select at least two warp points, or turn on Soft Selection, to rotate or scale");
        schedule_draw();
        return true;
    }
    if (hit && mesh_tool_ != MeshTool::warp) {
        std::set<std::uint32_t> indices;
        for (const auto& element : mesh_selection_)
            indices.insert(element.begin(), element.end());
        std::map<MeshVertexId, std::pair<ObjectId, Vector2>> channels;
        mesh_gesture_->ffd = mesh_gesture_->animate || (ffd_setup_ && mesh_tool_ == MeshTool::vertex);
        if (mesh_gesture_->ffd)
            for (const auto id : document().children(mesh->id)) {
                const auto child = document().object(id);
                if (const auto* binding = child ? std::get_if<FfdVertexDefinition>(&child->rig) : nullptr)
                    channels.emplace(binding->vertex, std::pair{id, ffd_offset(id, *binding)});
            }
        // The first drag in Animate adds the missing FFD bindings, so every point can move.
        if (mesh_gesture_->animate) {
            if (!deformation_animation_->can_edit_mesh_shape(mesh->id)) {
                mesh_gesture_.reset();
                show_notice(QStringLiteral("Open a clip of this rig to move its mesh points"));
                return true;
            }
            for (const auto& vertex : authored->vertices) channels.try_emplace(vertex.id);
        }
        const auto editable_point = [this](ObjectId binding) { return !binding || can_edit_ffd(binding); };
        for (const auto index : indices) {
            if (index >= authored->vertices.size())
                continue;
            const auto& vertex = authored->vertices[index];
            const auto channel = channels.find(vertex.id);
            if (mesh_gesture_->ffd && channel == channels.end())
                continue;
            const auto input = mesh_gesture_->ffd ? channel->second.second : vertex.position;
            const auto binding = mesh_gesture_->ffd ? channel->second.first : ObjectId{};
            mesh_gesture_->vertices.push_back({vertex.id, index, input, mesh_world(*item, index), binding});
        }
        mesh_gesture_->refresh = !mesh_gesture_->ffd && mesh_can_refresh(*authored);
        if (mesh_gesture_->ffd && mesh_tool_ == MeshTool::vertex && !mesh_gesture_->vertices.empty()) {
            auto& gesture = *mesh_gesture_;
            gesture.transform = ffd_transform_;
            const bool soft = ffd_soft_selection_ && ffd_soft_radius_ > 0;
            if (!soft && gesture.transform != FfdTransform::translate &&
                !std::ranges::all_of(gesture.vertices, [&](const auto& vertex) { return editable_point(vertex.ffd); })) {
                gesture.vertices.clear();
                mesh_edit_message_ = QStringLiteral("The current animation cannot edit the selected FFD bindings");
                return true;
            }
            std::size_t pivot_vertices = 0;
            if (soft) {
                gesture.soft = true;
                std::map<MeshVertexId, std::size_t> topology_indices;
                std::vector<FfdInfluenceVertex> sources;
                for (std::size_t index = 0; index < authored->vertices.size(); ++index) {
                    const auto& vertex = authored->vertices[index];
                    topology_indices.emplace(vertex.id, index);
                    const auto binding = channels.find(vertex.id);
                    const bool editable = binding != channels.end() && editable_point(binding->second.first);
                    sources.push_back({vertex.position, indices.contains(static_cast<std::uint32_t>(index)), editable});
                }
                std::vector<std::array<std::size_t, 3>> triangles;
                for (const auto& face : authored->triangles) {
                    std::array<std::size_t, 3> triangle;
                    for (std::size_t corner = 0; corner < triangle.size(); ++corner)
                        triangle[corner] = topology_indices.at(face.vertices[corner]);
                    triangles.push_back(triangle);
                }
                const auto weights = ffd_soft_weights(sources, triangles, ffd_soft_radius_, ffd_soft_exponent_);
                gesture.vertices.clear();
                if (!weights) {
                    mesh_edit_message_ = QStringLiteral("Invalid FFD soft-selection parameters");
                    return true;
                }
                for (std::uint32_t index = 0; index < weights->size(); ++index) {
                    if ((*weights)[index] <= 0) continue;
                    const auto id = authored->vertices[index].id;
                    const auto& [binding, input] = channels.at(id);
                    const auto evaluated = mesh_world(*item, index);
                    gesture.vertices.push_back({id, index, input, evaluated, binding, (*weights)[index]});
                    if (sources[index].selected) {
                        gesture.pivot = gesture.pivot + evaluated;
                        ++pivot_vertices;
                    }
                }
            } else {
                for (const auto& vertex : gesture.vertices)
                    gesture.pivot = gesture.pivot + vertex.world;
                pivot_vertices = gesture.vertices.size();
            }
            gesture.pointer_start = camera_.world(screen);
            if (pivot_vertices)
                gesture.pivot = gesture.pivot * (1.0 / static_cast<double>(pivot_vertices));
        }
        if (mesh_gesture_->ffd && mesh_gesture_->vertices.empty())
            mesh_edit_message_ = QStringLiteral("The selection has no FFD bindings");
    }
    schedule_draw();
    return true;
}

QString Viewport::ffd_rig_scope(ObjectId rig) const {
    const auto& project = *scene_.document();
    QStringList linked;
    for (const auto id : project.rig_dependents(rig))
        if (const auto record = project.object(id))
            linked.push_back(QString::fromStdString(record->name));
    return linked.empty() ? write_scope(rig) :
        QStringLiteral("%1 · Linked characters: %2").arg(write_scope(rig), linked.join(", "));
}

void Viewport::copy_ffd_pose() {
    const auto record = viewport_mesh_record();
    if (!record || !ffd_tool_active() || mesh_gesture_) return;
    const auto& mesh = std::get<MeshDefinition>(record->rig);
    if (mesh_selection_.empty() || mesh_selection_topology_ != mesh.topology_revision) {
        mesh_edit_message_ = QStringLiteral("Select FFD vertices to copy a pose.");
        schedule_draw();
        return;
    }
    FfdPoseClipboard copy{project_session(), record->id, mesh.topology_revision, {}};
    for (const auto id : document().children(record->id)) {
        const auto child = document().object(id);
        const auto* binding = child ? std::get_if<FfdVertexDefinition>(&child->rig) : nullptr;
        if (!binding || !can_edit_ffd(id)) continue;
        const auto selected = std::ranges::any_of(mesh_selection_, [&](const auto& row) {
            return row.front() < mesh.vertices.size() && mesh.vertices[row.front()].id == binding->vertex;
        });
        if (selected)
            copy.rows.emplace(binding->vertex, ffd_offset(id, *binding));
    }
    if (deformation_animation_->is_animating() && deformation_animation_->can_edit_mesh_shape(record->id))
        for (const auto& row : mesh_selection_)
            if (row.front() < mesh.vertices.size()) copy.rows.try_emplace(mesh.vertices[row.front()].id);
    if (copy.rows.empty())
        mesh_edit_message_ = QStringLiteral("The selection has no editable FFD bindings.");
    else {
        ffd_pose_clipboard_ = std::move(copy);
        mesh_edit_message_ = QStringLiteral("FFD pose copied.");
    }
    schedule_draw();
}

void Viewport::paste_ffd_pose() {
    const auto record = viewport_mesh_record();
    const auto& copy = ffd_pose_clipboard_;
    const auto reject = [this] {
        mesh_edit_message_ = QStringLiteral("Pasting FFD requires the original mesh and compatible editable bindings.");
        schedule_draw();
    };
    if (!record || !copy || !ffd_tool_active() || mesh_gesture_ ||
        copy->session != project_session() || copy->mesh != record->id ||
        copy->topology != std::get<MeshDefinition>(record->rig).topology_revision)
        return reject();
    const bool setup = !deformation_animation_->is_animating();
    if (!setup && !deformation_animation_->can_edit_mesh_shape(record->id)) return reject();
    std::map<MeshVertexId, std::pair<ObjectId, Vector2>> current;
    for (const auto id : document().children(record->id)) {
        const auto child = document().object(id);
        if (const auto* binding = child ? std::get_if<FfdVertexDefinition>(&child->rig) : nullptr)
            current.emplace(binding->vertex, std::pair{id, ffd_offset(id, *binding)});
    }
    RigPose::RestPositions moved;
    std::vector<ProjectCommand> commands;
    for (const auto& [vertex, offset] : copy->rows) {
        const auto found = current.find(vertex);
        if (!std::isfinite(offset.x) || !std::isfinite(offset.y) ||
            (setup && (found == current.end() || !can_edit_ffd(found->second.first))))
            return reject();
        if ((found == current.end() ? Vector2{} : found->second.second) == offset) continue;
        if (setup) commands.emplace_back(UpdateRig{found->second.first, FfdVertexDefinition{vertex, offset}});
        else moved.emplace(vertex, offset);
    }
    if (!commands.empty()) {
        mesh_edit_message_ = QStringLiteral("FFD pose target · %1").arg(ffd_rig_scope(record->parent));
        if (const auto result = document().execute(commands, {document().id(), document().revision()}); !result)
            mesh_edit_message_ = QString::fromStdString(result.error().detail);
    } else if (moved.empty()) {
        mesh_edit_message_ = QStringLiteral("The FFD pose already matches.");
    } else {
        pose_mesh_points(record->id, moved);
    }
    schedule_draw();
}

void Viewport::pose_mesh_points(ObjectId mesh, const RigPose::RestPositions& offsets, bool whole) {
    const auto before = document().children(mesh).size();
    if (!deformation_animation_->stage_mesh_shape(mesh, offsets, whole)) return;
    mesh_edit_message_.clear();
    const auto record = document().object(mesh);
    const auto linked = record && record->parent ? document().rig_dependents(record->parent).size() : 0;
    if (linked && document().children(mesh).size() != before)
        show_notice(QStringLiteral("These points also move in %1 linked character%2").arg(linked)
            .arg(linked == 1 ? QString{} : QStringLiteral("s")));
}

void Viewport::reset_selected_ffd(bool animate) {
    const auto mesh_record = viewport_mesh_record();
    const auto* mesh = mesh_record ? std::get_if<MeshDefinition>(&mesh_record->rig) : nullptr;
    const auto* target = mesh_tool_target(MeshTool::vertex);
    const auto reject = [this] {
        mesh_edit_message_ = QStringLiteral("Select editable FFD vertices on the active mesh.");
        schedule_draw();
    };
    if (!mesh || !target || target->id != mesh_attachment_ || mesh_tool_ != MeshTool::vertex ||
        mesh_gesture_ || !deformation_animation_ || animate != deformation_animation_->is_animating())
        return reject();
    if (animate) {
        // One key holds the shape of the whole mesh, so Reset brings back all of it.
        if (!deformation_animation_->can_edit_mesh_shape(mesh_record->id)) return reject();
        RigPose::RestPositions rest;
        for (const auto& vertex : mesh->vertices) rest.try_emplace(vertex.id);
        for (const auto id : document().children(mesh_record->id)) {
            const auto child = document().object(id);
            if (const auto* binding = child ? std::get_if<FfdVertexDefinition>(&child->rig) : nullptr)
                rest.insert_or_assign(binding->vertex, binding->offset);
        }
        pose_mesh_points(mesh_record->id, rest, true);
        schedule_draw();
        return;
    }
    if (mesh_selection_.empty() || mesh_selection_topology_ != mesh->topology_revision) return reject();

    auto& project = document();
    const EditContext context{project.id(), project.revision()};
    std::set<MeshVertexId> selected;
    for (const auto& row : mesh_selection_) {
        if (row.front() >= mesh->vertices.size()) return reject();
        selected.insert(mesh->vertices[row.front()].id);
    }
    std::vector<ProjectCommand> setup_edits;
    for (const auto id : project.children(mesh_record->id)) {
        const auto record = project.object(id);
        const auto* binding = record ? std::get_if<FfdVertexDefinition>(&record->rig) : nullptr;
        if (!binding || !selected.contains(binding->vertex)) continue;
        if (binding->offset != Vector2{})
            setup_edits.emplace_back(UpdateRig{id, FfdVertexDefinition{binding->vertex, {}}});
    }
    mesh_edit_message_ = QStringLiteral("FFD reset target · %1").arg(ffd_rig_scope(mesh_record->parent));
    if (!setup_edits.empty()) {
        if (const auto result = project.execute(setup_edits, context); !result)
            mesh_edit_message_ = QString::fromStdString(result.error().detail);
    } else {
        mesh_edit_message_ = QStringLiteral("Selected FFD offsets already match or have no editable bindings.");
    }
    schedule_draw();
}

bool Viewport::ffd_tool_active() const {
    return mesh_tool_ == MeshTool::vertex && deformation_animation_ &&
        (ffd_setup_ || deformation_animation_->is_animating());
}

bool Viewport::can_edit_ffd(ObjectId binding) const {
    return !deformation_animation_->is_animating() ? ffd_setup_ :
        (deformation_animation_->can_edit_inspector_channel(binding, AnimationChannel::ffd_x) &&
        deformation_animation_->can_edit_inspector_channel(binding, AnimationChannel::ffd_y));
}

Vector2 Viewport::ffd_offset(ObjectId id, const FfdVertexDefinition& binding) const {
    if (!deformation_animation_->is_animating()) return binding.offset;
    return {deformation_animation_->deformation_value(id, AnimationChannel::ffd_x, binding.offset.x),
            deformation_animation_->deformation_value(id, AnimationChannel::ffd_y, binding.offset.y)};
}

bool Viewport::ffd_transform_available() const {
    if (mesh_selection_.empty() || !ffd_tool_active() || !mesh_tool_target(MeshTool::vertex)) return false;
    const auto record = viewport_mesh_record();
    const auto* mesh = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
    if (!mesh) return false;
    if (deformation_animation_->is_animating()) return deformation_animation_->can_edit_mesh_shape(record->id);
    return std::ranges::any_of(scene_.document()->children(record->id), [&](ObjectId binding_id) {
        const auto binding_record = scene_.document()->object(binding_id);
        const auto* binding = binding_record ? std::get_if<FfdVertexDefinition>(&binding_record->rig) : nullptr;
        return binding && std::ranges::any_of(mesh_selection_, [&](const auto& selected) {
            return selected[0] < mesh->vertices.size() && mesh->vertices[selected[0]].id == binding->vertex;
        }) && can_edit_ffd(binding_id);
    });
}

void Viewport::preview_mesh_gesture(MeshGesture& gesture) {
    if (gesture.vertices.empty() || gesture.context.revision != document().revision() ||
        gesture.delta == gesture.solved_delta)
        return;
    const auto display = [&](const RigPose::RestPositions& input) {
        if (gesture.ffd) {
            std::map<ObjectId, Vector2> ffd;
            RigPose::RestPositions loose;
            for (const auto& vertex : gesture.vertices)
                if (const auto found = input.find(vertex.id); found != input.end()) {
                    if (vertex.ffd) ffd.emplace(vertex.ffd, found->second);
                    else loose.emplace(vertex.id, found->second);
                }
            scene_.preview_ffd_points(std::move(ffd), loose.empty() ? ObjectId{} : gesture.mesh, std::move(loose));
        } else {
            scene_.preview_mesh_rest(input.empty() ? ObjectId{} : gesture.mesh, input,
                input.empty() ? std::vector<std::uint32_t>{} : gesture.staged_indices,
                input.empty() ? RigPose::RestPositions{} : gesture.staged_uvs);
        }
    };
    if (gesture.soft && (!std::isfinite(gesture.delta.x) || !std::isfinite(gesture.delta.y))) {
        gesture.staged_positions.clear();
        display({});
        mesh_edit_message_ = QStringLiteral("Invalid FFD soft-selection displacement");
        return;
    }
    if (gesture.delta == Vector2{}) {
        gesture.staged_positions.clear();
        gesture.solved_delta = {};
        mesh_edit_message_.clear();
        display({});
        return;
    }
    std::vector<Vector2> targets;
    targets.reserve(gesture.vertices.size());
    if (gesture.transform == FfdTransform::translate) {
        for (const auto& vertex : gesture.vertices)
            targets.push_back(vertex.world + gesture.delta * vertex.influence);
    } else {
        const auto start = gesture.pointer_start - gesture.pivot;
        // One logical pixel is the minimum stable pointer lever arm.
        const auto matrix = ffd_transform_matrix(gesture.transform, start, start + gesture.delta, 1 / camera_.zoom);
        if (!matrix) {
            gesture.staged_positions.clear();
            gesture.solved_delta = {};
            display({});
            mesh_edit_message_ = QStringLiteral("FFD transform has an unstable pointer position");
            return;
        }
        for (const auto& vertex : gesture.vertices) {
            const auto full = gesture.pivot + *matrix * (vertex.world - gesture.pivot);
            targets.push_back(gesture.soft ? ffd_weighted_target(vertex.world, full, vertex.influence) : full);
        }
        if (std::ranges::equal(gesture.vertices, targets, [](const auto& vertex, Vector2 target) {
                const auto d = target - vertex.world;
                return std::hypot(d.x, d.y) <= 1e-9;
            })) {
            gesture.staged_positions.clear();
            gesture.solved_delta = gesture.delta;
            display({});
            return;
        }
    }
    const bool trace_soft = gesture.soft && qEnvironmentVariableIsSet("DYNAMO_TRACE_FFD_RELEASE");
    if (trace_soft)
        for (std::size_t index = 0; index < targets.size(); ++index)
            qInfo() << "FFD solve target" << gesture.vertices[index].id.scope
                    << gesture.vertices[index].id.sequence << targets[index].x << targets[index].y;
    RigPose::RestPositions candidate = gesture.staged_positions;
    if (candidate.empty())
        for (const auto& vertex : gesture.vertices)
            candidate.emplace(vertex.id, vertex.input);
    const auto sample = [&](const RigPose::RestPositions& input, std::vector<Vector2>& result) {
        display(input);
        const auto* item = mesh_item();
        if (!item || item->id != gesture.attachment)
            return false;
        result.clear();
        for (const auto& vertex : gesture.vertices)
            result.push_back(mesh_world(*item, vertex.index));
        return true;
    };
    const auto authored_record = document().object(gesture.mesh);
    const auto* authored = authored_record ? std::get_if<MeshDefinition>(&authored_record->rig) : nullptr;
    if (!authored || authored->topology_revision != gesture.topology)
        return;
    QString diagnostic = QStringLiteral("Mesh drag stopped at the last stable deformation solution");
    const auto tolerance = 0.05 / camera_.zoom;
    std::vector<Vector2> value, x_probe, y_probe;
    std::vector<int> orientation(gesture.vertices.size());
    for (int iteration = 0; iteration < 6; ++iteration) {
        if (!sample(candidate, value))
            break;
        const auto within_tolerance = [&] {
            for (std::size_t i = 0; i < value.size(); ++i) {
                const auto error = targets[i] - value[i];
                if (std::hypot(error.x, error.y) > tolerance)
                    return false;
            }
            return true;
        };
        const bool converged = within_tolerance();
        auto x = candidate, y = candidate;
        std::vector<double> steps;
        steps.reserve(gesture.vertices.size());
        for (const auto& vertex : gesture.vertices) {
            const auto rest = candidate.at(vertex.id);
            const double step = std::max(1e-3, std::max(std::abs(rest.x), std::abs(rest.y)) * 1e-5);
            x.at(vertex.id).x += step;
            y.at(vertex.id).y += step;
            steps.push_back(step);
        }
        if (!sample(x, x_probe) || !sample(y, y_probe))
            break;
        bool valid = true;
        for (std::size_t i = 0; i < value.size(); ++i) {
            const auto axis_x = (x_probe[i] - value[i]) * (1 / steps[i]);
            const auto axis_y = (y_probe[i] - value[i]) * (1 / steps[i]);
            const Matrix2 jacobian{axis_x.x, axis_y.x, axis_x.y, axis_y.y};
            const auto inverse = jacobian.inverse();
            const auto determinant = jacobian.determinant();
            const auto scale = std::max(std::hypot(axis_x.x, axis_x.y), std::hypot(axis_y.x, axis_y.y));
            const int sign = determinant > 0 ? 1 : -1;
            if (!inverse || std::abs(determinant) <= 1e-6 * scale * scale ||
                (orientation[i] && orientation[i] != sign)) {
                if (trace_soft)
                    qInfo() << "FFD solve Jacobian rejected" << iteration << i << determinant << scale
                            << "inverse" << bool(inverse) << "orientation" << orientation[i] << sign;
                valid = false;
                break;
            }
            orientation[i] = sign;
            if (!converged) {
                const auto change = *inverse * (targets[i] - value[i]);
                if (!std::isfinite(change.x) || !std::isfinite(change.y)) {
                    valid = false;
                    break;
                }
                candidate.at(gesture.vertices[i].id) = candidate.at(gesture.vertices[i].id) + change;
            }
        }
        if (!valid)
            break;
        if (converged) {
            if (trace_soft) qInfo() << "FFD solve converged" << iteration;
            if (!gesture.ffd) {
                // The picture stays still while a point slides over it, and the point stays on the picture.
                BoundingBox2D picture;
                picture.expand({0, 0});
                picture.expand({1, 1});
                for (const auto& vertex : authored->vertices) picture.expand(vertex.uv);
                RigPose::RestPositions uvs;
                for (auto& [id, position] : candidate) {
                    const auto map = mesh_uv_map(authored->vertices, authored->triangles, position);
                    if (!map) continue;
                    auto uv = map->local_to_world(position);
                    const Vector2 inside{std::clamp(uv.x, picture.minimum.x, picture.maximum.x),
                                         std::clamp(uv.y, picture.minimum.y, picture.maximum.y)};
                    if (const auto back = map->inverse(); back && inside != uv) {
                        uv = inside;
                        position = back->local_to_world(uv);
                    }
                    uvs.emplace(id, uv);
                }
                auto vertices = authored->vertices;
                for (auto& vertex : vertices)
                    if (const auto changed = candidate.find(vertex.id); changed != candidate.end())
                        vertex.position = changed->second;
                auto triangles = authored->triangles;
                std::vector<std::uint32_t> refreshed;
                if (gesture.refresh) {
                    const auto rebuilt = refresh_mesh_triangles(authored->vertices, authored->triangles, vertices,
                                                                authored->edges);
                    if (!rebuilt) {
                        diagnostic = QString::fromStdString(rebuilt.error().detail);
                        break;
                    }
                    std::map<MeshVertexId, std::uint32_t> rows;
                    for (const auto& vertex : vertices) rows.emplace(vertex.id, static_cast<std::uint32_t>(rows.size()));
                    triangles.clear();
                    for (const auto& corners : *rebuilt) {
                        triangles.push_back({{1, triangles.size() + 1}, corners});
                        for (const auto corner : corners) refreshed.push_back(rows.at(corner));
                    }
                }
                const auto validated = compile_mesh({gesture.mesh, gesture.topology, vertices, triangles},
                                                    authored->mesh_to_bind, authored->bones);
                if (!validated) {
                    diagnostic = QString::fromStdString(validated.error().detail);
                    break;
                }
                gesture.staged_indices = std::move(refreshed);
                gesture.staged_uvs = std::move(uvs);
            }
            gesture.staged_positions = std::move(candidate);
            gesture.solved_delta = gesture.delta;
            display(gesture.staged_positions);
            mesh_edit_message_.clear();
            return;
        }
    }
    mesh_edit_message_ = diagnostic;
    if (trace_soft) qInfo() << "FFD solve failed" << mesh_edit_message_;
    if (gesture.soft) {
        gesture.staged_positions.clear();
        gesture.solved_delta = {};
    }
    if (gesture.staged_positions.empty())
        display({});
    else
        display(gesture.staged_positions);
}

void Viewport::finish_mesh_gesture(Vector2 screen) {
    availability_dirty_ = true;
    if (mesh_gesture_ && mesh_gesture_->soft && qEnvironmentVariableIsSet("DYNAMO_TRACE_FFD_RELEASE"))
        qInfo() << "FFD finish entered" << screen.x << screen.y << "moved" << moved_
                << "captured/current revision" << mesh_gesture_->context.revision << document().revision()
                << "topology" << mesh_gesture_->topology << "rows" << mesh_gesture_->staged_positions.size();
    if (mesh_tool_ == MeshTool::warp && mesh_gesture_ && !mesh_gesture_->marquee) {
        apply_lattice_gesture(mesh_gesture_->delta, true);
        scene_.preview_warp_points({});
        mesh_gesture_.reset();
        return;
    }
    if (moved_ && mesh_gesture_ && (mesh_gesture_->soft || mesh_gesture_->transform != FfdTransform::translate)) {
        auto& current = *mesh_gesture_;
        current.delta = camera_.world(screen) - current.pointer_start;
        preview_mesh_gesture(current);
        if (current.delta != current.solved_delta)
            current.staged_positions.clear();
    }
    const auto gesture = std::exchange(mesh_gesture_, {});
    scene_.preview_ffd_points({});
    scene_.preview_mesh_rest();
    if (!gesture || gesture->context.revision != document().revision())
        return;
    const auto* item = mesh_item();
    if (!item || item->id != gesture->attachment)
        return;
    if (gesture->edge_from) {
        if (const auto end = edge_end_at(screen); moved_ && end) join_mesh_points(*gesture->edge_from, *end);
        return;
    }
    if (gesture->marquee && !moved_) {
        if (gesture->adds)
            if (const auto point = new_mesh_point(gesture->start)) insert_mesh_point(*point);
        return;
    }
    if (gesture->marquee) {
        BoundingBox2D box;
        box.expand(gesture->start);
        box.expand(screen);
        if (mesh_tool_ == MeshTool::warp) {
            const auto mesh = document().object(gesture->mesh);
            const auto attachment = document().object(gesture->attachment);
            if (!mesh || !attachment) return;
            const auto affine = item->transform * std::get<MeshDefinition>(mesh->rig).mesh_to_bind * attachment->local;
            const auto points = lattice_points(mesh_warp_);
            for (std::uint32_t i = 0; i < points.size(); ++i)
                if (box.contains(camera_.screen(affine.local_to_world(points[i].base + points[i].definition.offset)))) {
                    if (gesture->subtractive) warp_selection_.erase(points[i].selection_key());
                    else warp_selection_.insert(points[i].selection_key());
                }
            synchronize_warp_objects();
            return;
        }
        for (const auto& element : pickable_elements(*item)) {
            const auto first = mesh_world(*item, element[0]);
            const auto second = mesh_world(*item, element[1]);
            const auto midpoint = mesh_tool_ == MeshTool::face
                ? (first + second + mesh_world(*item, element[2])) * (1.0 / 3.0)
                : (first + second) * 0.5;
            if (box.contains(camera_.screen(midpoint))) {
                if (gesture->subtractive) mesh_selection_.erase(element);
                else mesh_selection_.insert(element);
            }
        }
        return;
    }
    if (gesture->delta == Vector2{})
        return;
    if (!gesture->ffd && gesture->delta != gesture->solved_delta && !mesh_edit_message_.isEmpty())
        show_notice(QStringLiteral("The point stops here: %1").arg(mesh_edit_message_));
    const auto record = document().object(gesture->mesh);
    const auto* mesh = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
    const auto attachment = document().object(gesture->attachment);
    if (!mesh || !attachment || mesh->topology_revision != gesture->topology)
        return;
    if (gesture->animate) {
        RigPose::RestPositions moved;
        for (const auto& vertex : gesture->vertices)
            if (const auto next = gesture->staged_positions.find(vertex.id);
                next != gesture->staged_positions.end() && next->second != vertex.input)
                moved.insert(*next);
        if (!moved.empty()) pose_mesh_points(gesture->mesh, moved);
        return;
    }
    if (gesture->ffd) {
        std::vector<ProjectCommand> commands;
        for (const auto& vertex : gesture->vertices)
            if (const auto next = gesture->staged_positions.find(vertex.id);
                next != gesture->staged_positions.end() && next->second != vertex.input)
                commands.emplace_back(UpdateRig{vertex.ffd, FfdVertexDefinition{vertex.id, next->second}});
        if (commands.empty()) return;
        if (const auto result = document().execute(commands, gesture->context); !result)
            mesh_edit_message_ = QString::fromStdString(result.error().detail);
        return;
    }
    EditMeshVertices edit{gesture->mesh, gesture->topology, {}};
    for (const auto& [id, position] : gesture->staged_positions)
        edit.edits.push_back({id, position, gesture->staged_uvs.contains(id)
            ? std::optional{gesture->staged_uvs.at(id)} : std::nullopt, {}});
    if (edit.edits.empty()) return;
    edit.refresh = gesture->refresh;
    const auto result = document().execute(edit, gesture->context);
    if (!result) {
        mesh_edit_message_ = QString::fromStdString(result.error().detail);
        return;
    }
    // The points keep their places in the list when only the triangles change.
    if (const auto updated = document().object(gesture->mesh); updated && mesh_selection_topology_ == gesture->topology &&
        mesh_tool_ == MeshTool::vertex)
        mesh_selection_topology_ = std::get<MeshDefinition>(updated->rig).topology_revision;
}

std::set<std::array<std::uint32_t, 2>> Viewport::own_mesh_edges(const render::Item& item) const {
    const auto& project = *scene_.document();
    const auto row = project.object(item.id);
    const auto* attachment = row ? std::get_if<MeshAttachmentDefinition>(&row->rig) : nullptr;
    const auto record = attachment ? project.object(attachment->mesh) : std::nullopt;
    const auto* mesh = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
    std::set<std::array<std::uint32_t, 2>> result;
    if (!mesh || mesh->edges.empty() || mesh->vertices.size() != item.mesh->vertices.size()) return result;
    std::map<MeshVertexId, std::uint32_t> rows;
    for (const auto& vertex : mesh->vertices) rows.emplace(vertex.id, static_cast<std::uint32_t>(rows.size()));
    for (const auto& edge : mesh->edges) {
        std::array ends{rows.at(edge[0]), rows.at(edge[1])};
        std::ranges::sort(ends);
        result.insert(ends);
    }
    return result;
}

std::optional<std::uint32_t> Viewport::edge_end_at(Vector2 screen) const {
    const auto* item = mesh_tool_ == MeshTool::edge ? mesh_item() : nullptr;
    if (!item) return {};
    const auto hit = mesh_element_at(*item, camera_, screen, mesh_elements(*item->mesh, false, false), false);
    return hit ? std::optional{(*hit)[0]} : std::nullopt;
}

void Viewport::join_mesh_points(std::uint32_t from, std::uint32_t to) {
    const auto record = viewport_mesh_record();
    if (!record) return;
    const auto& mesh = std::get<MeshDefinition>(record->rig);
    if (from == to || std::max(from, to) >= mesh.vertices.size()) return;
    const auto result = document().execute(
        EditMeshEdges{record->id, mesh.topology_revision, {{mesh.vertices[from].id, mesh.vertices[to].id}}},
        {document().id(), document().revision(), "Add Mesh Edge"});
    availability_dirty_ = true;
    if (!result) {
        show_notice(QStringLiteral("No edge added: %1").arg(QString::fromStdString(result.error().detail)));
        return;
    }
    const auto [low, high] = std::minmax(from, to);
    mesh_selection_ = {{low, high, high}};
    mesh_selection_topology_ = std::get<MeshDefinition>(document().object(record->id)->rig).topology_revision;
}

void Viewport::remove_own_edges() {
    const auto record = viewport_mesh_record();
    if (!record) return;
    const auto& mesh = std::get<MeshDefinition>(record->rig);
    EditMeshEdges removal{record->id, mesh.topology_revision, {}, {}};
    for (const auto& edge : mesh.edges)
        if (std::ranges::any_of(mesh_selection_, [&](const MeshElement& element) {
                return element[1] < mesh.vertices.size() &&
                    std::ranges::is_permutation(edge, std::array{mesh.vertices[element[0]].id, mesh.vertices[element[1]].id});
            }))
            removal.remove.push_back(edge);
    if (removal.remove.empty()) {
        show_notice(QStringLiteral("Only an edge that you have drawn can be removed"));
        return;
    }
    const auto result = document().execute(removal, {document().id(), document().revision(),
        removal.remove.size() == 1 ? "Remove Mesh Edge" : "Remove Mesh Edges"});
    availability_dirty_ = true;
    if (!result) {
        show_notice(QStringLiteral("The edge stays: %1").arg(QString::fromStdString(result.error().detail)));
        return;
    }
    mesh_selection_.clear();
    mesh_edit_message_.clear();
}

void Viewport::draw_mesh_selection(double unit) {
    const auto* active = mesh_tool_ == MeshTool::edge ? mesh_item() : nullptr;
    if (!active || !mesh_edit_message_.isEmpty() || reshaping(active->id)) return;
    for (const auto& element : mesh_selection_)
        if (element[0] != element[1] && element[1] < active->mesh->vertices.size())
            geometry_.antialiased_line(mesh_world(*active, element[0]), mesh_world(*active, element[1]), 4 * unit,
                                       unit * 0.7, own_edge_color);
}

const render::Item* Viewport::shown_mesh() const {
    if (tab_ != input::EditorTab::mesh || mesh_tool_ != MeshTool::none || !editing_setup() || wire_) return nullptr;
    return mesh_tool_target(MeshTool::vertex);
}

void Viewport::draw_shown_mesh(double unit) {
    const auto* item = shown_mesh();
    if (!item) return;
    draw_mesh_lines(*item, unit);
}

bool Viewport::shaping_mesh() const {
    if (drawing_outline()) return true;
    return tab_ == input::EditorTab::mesh && (mesh_tool_ == MeshTool::vertex || mesh_tool_ == MeshTool::edge) &&
        !bone_picked_ && mesh_item();
}

void Viewport::draw_mesh_lines(const render::Item& item, double unit) {
    // A previewed shape draws the lines that will be there.
    if (reshaping(item.id)) return;
    const auto& indices = item.mesh->indices;
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> uses;
    for (std::size_t i = 0; i < indices.size(); ++i)
        ++uses[std::minmax(indices[i], indices[i % 3 == 2 ? i - 2 : i + 1])];
    std::vector<MeshLine> lines;
    lines.reserve(uses.size());
    const auto own = own_mesh_edges(item);
    for (const auto& [edge, count] : uses)
        lines.push_back({mesh_world(item, edge.first), mesh_world(item, edge.second), count == 1 ? MeshLineKind::border :
            own.contains({edge.first, edge.second}) ? MeshLineKind::own : MeshLineKind::automatic});
    draw_mesh_lines(lines, unit);
}

void Viewport::draw_mesh_lines(std::span<const MeshLine> lines, double unit) {
    const auto fringe = unit * 0.7;
    for (const auto kind : {MeshLineKind::automatic, MeshLineKind::own, MeshLineKind::border})
        for (const auto& line : lines) {
            if (line.kind != kind) continue;
            // The outline has the color of the outline around a selected image, as with a tool.
            if (kind != MeshLineKind::automatic) {
                geometry_.antialiased_line(line.from, line.to, 2 * unit, fringe,
                    kind == MeshLineKind::own ? own_edge_color : render::Color{0.055f, 0.76f, 0.62f, 1});
                continue;
            }
            // Dark and light dashes take turns, so that the line is readable on any artwork.
            const auto way = line.to - line.from;
            const auto dashes = std::clamp(std::round(std::hypot(way.x, way.y) / (5 * unit)), 2.0, 160.0);
            for (double at = 0; at < dashes; ++at)
                geometry_.antialiased_line(line.from + way * (at / dashes), line.from + way * ((at + 1) / dashes), 1.1 * unit, fringe,
                    static_cast<int>(at) % 2 ? render::Color{1, 1, 1, 0.5f} : render::Color{0.004f, 0.006f, 0.01f, 0.5f});
        }
}

bool Viewport::shows_one_bone() const {
    if (mesh_tool_ == MeshTool::weights) return true;
    const auto record = selected_.size() == 1 ? weight_source_record(selected_.front()) : std::nullopt;
    return record && std::holds_alternative<BoneDefinition>(record->rig);
}

const render::Item* Viewport::raised_mesh() const {
    if (!colored_attachment_ || tab_ != input::EditorTab::weights) return nullptr;
    const auto item = std::ranges::find(scene_.items, colored_attachment_, &render::Item::id);
    return item == scene_.items.end() || !item->visible || !item->mesh ? nullptr : &*item;
}

bool Viewport::draw_raised_mesh() {
    const auto* raised = raised_mesh();
    if (!raised) return false;
    constexpr float fade = 0.5f;
    const auto background = background_color();
    std::vector<render::Item> others(scene_.items.begin(), scene_.items.end());
    for (auto& item : others) {
        if (item.id == raised->id) item.visible = false;
        const bool covers = item.blend == render::Blend::normal;
        for (std::size_t i = 0; i < 3; ++i) {
            // Artwork that covers turns toward the background and still hides what lies behind it.
            const float toward = covers ? fade * background[i] : item.blend == render::Blend::multiply ? fade : 0;
            item.tint[i] = (1 - fade) * item.tint[i] + toward;
            item.secondary_tint[i] = (1 - fade) * item.secondary_tint[i] + toward;
        }
    }
    append_artwork(0, others);
    geometry_.append(std::span{raised, 1});
    return true;
}

void Viewport::show_weights() {
    colored_attachment_ = colored_bone_ = {};
    std::optional<ViewportScene::WeightColors> colors;
    const bool painting = mesh_tool_ == MeshTool::weights;
    // Test pose shows the clean artwork, unless the brush is in the hand.
    if ((painting || (tab_ == input::EditorTab::weights && editing_setup() && !scene_.posed())) &&
        !hide_weight_indicators_for_weld_capture_ && !bone_picked_)
        if (auto target = weight_target(); target && !target->geometry.bones.empty()) {
            const auto& bones = target->geometry.bones;
            const bool chosen = std::ranges::contains(bones, paint_bone_, &MeshBindBone::id);
            const auto bone = chosen ? paint_bone_ : bones.front().id;
            colored_attachment_ = target->attachment;
            if (shows_one_bone()) colored_bone_ = bone;
            colors = ViewportScene::WeightColors{target->attachment, target->character, {}, {}, {}, !colored_bone_};
            colors->amounts.reserve(target->geometry.vertices.size());
            for (const auto& vertex : target->geometry.vertices) {
                double total = 0, weight = 0;
                for (const auto& influence : vertex.influences) {
                    total += influence.weight;
                    if (influence.bone == bone) weight += influence.weight;
                }
                colors->amounts.push_back(static_cast<float>(total > 0 ? weight / total : 0));
            }
            for (const auto& bound : bones) colors->bones.push_back(bound.id);
            for (auto& vertex : target->geometry.vertices) colors->rows.push_back(std::move(vertex.influences));
        }
    scene_.show_weight_colors(std::move(colors));
}

void Viewport::draw_weight_points(double unit) {
    const auto item = std::ranges::find(scene_.items, colored_attachment_, &render::Item::id);
    const auto amounts = scene_.shown_weights();
    if (!colored_attachment_ || item == scene_.items.end() || !item->visible || !item->mesh ||
        item->mesh->vertices.size() != amounts.size()) return;
    // Points that stand close together would cover the drawing, so only those near the pointer stay.
    const auto& indices = item->mesh->indices;
    double length = 0;
    for (std::size_t i = 0; i < indices.size(); ++i) {
        const auto edge = mesh_world(*item, indices[i]) - mesh_world(*item, indices[i % 3 == 2 ? i - 2 : i + 1]);
        length += std::hypot(edge.x, edge.y);
    }
    const bool painting = mesh_tool_ == MeshTool::weights;
    const bool dense = !indices.empty() && length / static_cast<double>(indices.size()) < 22 * unit &&
        !(painting && weight_vertex_selection_);
    const auto radius = !painting ? 40 : paint_gesture_ ? paint_gesture_->brush.radius : weight_brush_.radius;
    const auto fringe = unit * 0.7 / devicePixelRatio();
    const auto& palette = scene_.shown_bone_colors();
    const auto rows = scene_.shown_weight_rows();
    const auto pointed = hovered_weight_point();
    // One part for each bone, clockwise from the top, the largest first.
    const auto pie = [&](Vector2 at, const std::vector<MeshInfluence>& row, double size) {
        std::vector<std::pair<double, render::Color>> parts;
        double total = 0;
        for (const auto& influence : row)
            if (const auto color = palette.find(influence.bone); influence.weight > 0 && color != palette.end()) {
                parts.emplace_back(influence.weight, color->second);
                total += influence.weight;
            }
        std::ranges::stable_sort(parts, std::greater{}, &std::pair<double, render::Color>::first);
        geometry_.disc(at, (size + 1) * unit, fringe, {0.004f, 0.006f, 0.01f, 1});
        geometry_.disc(at, size * unit, fringe, parts.empty() ? render::Color{0.3f, 0.3f, 0.3f, 1} : parts.front().second);
        double from = parts.empty() ? 0 : parts.front().first / total;
        for (const auto& [weight, color] : parts | std::views::drop(1)) {
            const auto turn = weight / total;
            // Pieces of an eighth stay convex and round.
            const auto pieces = std::max(1, static_cast<int>(std::ceil(turn * 16)));
            std::vector<Vector2> wedge{at};
            const auto rim = [&](double part) {
                const auto angle = part * 2 * std::numbers::pi;
                return at + Vector2{std::sin(angle) * (camera_.flipped_x ? -1 : 1), std::cos(angle)} * (size * unit);
            };
            for (int piece = 0; piece <= pieces; ++piece) {
                wedge.push_back(rim(from + turn * piece / pieces));
                // A part above one half is not convex in one piece.
                if (wedge.size() > 8 && piece < pieces) {
                    geometry_.polygon(wedge, 0, fringe, color);
                    wedge = {at, wedge.back()};
                }
            }
            geometry_.polygon(wedge, 0, fringe, color);
            from += turn;
        }
    };
    for (std::uint32_t i = 0; i < amounts.size(); ++i) {
        const auto at = mesh_world(*item, i);
        const auto place = camera_.screen(at);
        if (place.x < -10 || place.y < -10 || place.x > width() + 10 || place.y > height() + 10) continue;
        if (dense) {
            if (!outline_pointer_) return;
            const auto away = place - *outline_pointer_;
            if (std::hypot(away.x, away.y) > radius) continue;
        }
        if (i == pointed) continue;
        if (!palette.empty()) {
            pie(at, rows[i], 4);
            continue;
        }
        geometry_.disc(at, 4 * unit, fringe, {0.004f, 0.006f, 0.01f, 0.9f});
        geometry_.disc(at, 3 * unit, fringe, ViewportScene::weight_color(amounts[i]));
    }
    // The point under the pointer lies above its neighbors.
    if (!pointed) return;
    const auto at = mesh_world(*item, *pointed);
    geometry_.disc(at, 11.5 * unit, fringe, {0.004f, 0.006f, 0.01f, 0.9f});
    geometry_.disc(at, 10.5 * unit, fringe, {0.88f, 0.91f, 0.94f, 1});
    if (!palette.empty()) {
        pie(at, rows[*pointed], 7);
        return;
    }
    geometry_.disc(at, 8 * unit, fringe, {0.004f, 0.006f, 0.01f, 1});
    geometry_.disc(at, 7 * unit, fringe, ViewportScene::weight_color(amounts[*pointed]));
}

std::optional<std::uint32_t> Viewport::hovered_weight_point() const {
    if (!colored_attachment_ || mesh_tool_ != MeshTool::none || !overlays_ || !outline_pointer_ ||
        pressed_button_ != Qt::NoButton || pan_key_ || zoom_key_) return {};
    const auto item = std::ranges::find(scene_.items, colored_attachment_, &render::Item::id);
    if (item == scene_.items.end() || !item->visible || !item->mesh ||
        item->mesh->vertices.size() != scene_.shown_weight_rows().size()) return {};
    std::optional<std::uint32_t> nearest;
    double reach = 8;
    for (std::uint32_t i = 0; i < item->mesh->vertices.size(); ++i) {
        const auto away = camera_.screen(mesh_world(*item, i)) - *outline_pointer_;
        if (const auto distance = std::hypot(away.x, away.y); distance <= reach) {
            reach = distance;
            nearest = i;
        }
    }
    return nearest;
}

std::vector<Viewport::PointerRow> Viewport::weight_rows(std::uint32_t point) const {
    const auto rows = scene_.shown_weight_rows();
    if (point >= rows.size()) return {};
    auto row = rows[point];
    double total = 0;
    for (const auto& influence : row) total += influence.weight;
    if (!(total > 0)) return {{{}, QStringLiteral("No weights"), {}}};
    std::erase_if(row, [](const MeshInfluence& influence) { return !(influence.weight > 0); });
    std::ranges::stable_sort(row, std::greater{}, &MeshInfluence::weight);
    // The bone whose weights are shown comes first, also without a weight here.
    if (colored_bone_) {
        auto shown = std::ranges::find(row, colored_bone_, &MeshInfluence::bone);
        if (shown == row.end()) row.insert(row.begin(), {colored_bone_, 0});
        else std::rotate(row.begin(), shown, shown + 1);
    }
    // The parts that rounding cuts go to the largest rests, so that the numbers add up to 100.
    std::vector<int> percent;
    std::vector<std::pair<double, std::size_t>> rests;
    int left = 100;
    for (std::size_t i = 0; i < row.size(); ++i) {
        const auto exact = 100 * row[i].weight / total;
        percent.push_back(static_cast<int>(std::floor(exact + 1e-9)));
        rests.emplace_back(exact - percent.back(), i);
        left -= percent.back();
    }
    std::ranges::stable_sort(rests, std::greater{}, &std::pair<double, std::size_t>::first);
    for (std::size_t i = 0; left > 0 && i < rests.size(); ++i, --left) ++percent[rests[i].second];
    const auto& palette = scene_.shown_bone_colors();
    // Names are told apart among all bones of the mesh, so that a bone has the same one at every point.
    const auto bones = scene_.shown_weight_bones();
    const auto names = weight_bone_names(bones);
    const auto name_of = [&](ObjectId bone) {
        const auto found = std::ranges::find(bones, bone);
        return found == bones.end() ? weight_influence_name(bone) : names[found - bones.begin()];
    };
    std::vector<PointerRow> result;
    for (std::size_t i = 0; i < row.size(); ++i) {
        if (i == 8 && row.size() > 9) {
            result.push_back({{}, QStringLiteral("%1 more").arg(row.size() - i), {}});
            break;
        }
        const auto color = palette.find(row[i].bone);
        result.push_back({color == palette.end() ? std::nullopt : std::optional{color->second}, name_of(row[i].bone),
                          percent[i] > 0 || !(row[i].weight > 0) ? QStringLiteral("%1%").arg(percent[i]) : QStringLiteral("<1%")});
    }
    return result;
}

void Viewport::draw_mesh_edit() {
    const auto* active = mesh_tool_ == MeshTool::none ? nullptr : mesh_item();
    if (!active) {
        if (!draw_raised_mesh()) append_artwork(0, scene_.items);
        draw_weight_points(1 / camera_.zoom);
        return;
    }
    const auto delta = mesh_gesture_ && !mesh_gesture_->marquee &&
        mesh_gesture_->context.revision == document().revision() ? mesh_gesture_->delta : Vector2{};
    auto edited = *active;
    auto items = std::span(scene_.items);
    const auto index = static_cast<std::size_t>(active - items.data());
    if (!draw_raised_mesh()) {
        append_artwork(0, items.first(index));
        append_artwork(index, std::span(&edited, 1));
        append_artwork(index + 1, items.subspan(index + 1));
    }
    const auto unit = 1 / camera_.zoom;
    // Inner edges appear once in each direction, so one direction is enough. The outline shows the border.
    if (mesh_gesture_ && mesh_gesture_->transform != FfdTransform::translate) {
        const auto& gesture = *mesh_gesture_;
        const auto pivot = gesture.pivot;
        const auto pointer = gesture.pointer_start + gesture.delta;
        const auto axis = gesture.transform == FfdTransform::world_x ? Vector2{32 * unit, 0} :
            gesture.transform == FfdTransform::world_y ? Vector2{0, 32 * unit} : Vector2{};
        geometry_.circle(pivot, 7 * unit, 2 * unit, {1, 0.75f, 0.25f, 1});
        if (axis != Vector2{})
            geometry_.line(pivot - axis, pivot + axis, unit, {1, 0.75f, 0.25f, 1});
        else if (pointer != pivot)
            geometry_.line(pivot, pointer, unit, {1, 0.75f, 0.25f, 1});
    }
    if (mesh_gesture_ && mesh_gesture_->soft) {
        for (const auto& vertex : mesh_gesture_->vertices) {
            if (vertex.index >= active->mesh->vertices.size() ||
                mesh_selection_.contains({vertex.index, vertex.index, vertex.index})) continue;
            geometry_.circle(mesh_world(*active, vertex.index), (3 + 3 * vertex.influence) * unit, unit,
                             {0.25f, 0.8f, 1, static_cast<float>(0.35 + 0.65 * vertex.influence)});
        }
    }
    if (ffd_foldover_overlay_ && mesh_tool_ == MeshTool::vertex) {
        const auto record = viewport_mesh_record();
        const auto attachment = document().object(active->id);
        const auto* mesh = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
        if (mesh && attachment && mesh->vertices.size() == active->mesh->vertices.size()) {
            const auto bind = active->transform * mesh->mesh_to_bind * attachment->local;
            const bool reflected = scene_.mesh_uniform_reflection(active->id);
            const auto& indices = active->mesh->indices;
            for (std::size_t first = 0; first + 2 < indices.size(); first += 3) {
                std::array<Vector2, 3> reference, evaluated;
                for (std::size_t corner = 0; corner < 3; ++corner) {
                    const auto vertex_index = indices[first + corner];
                    reference[corner] = bind.local_to_world(mesh->vertices[vertex_index].position);
                    evaluated[corner] = mesh_world(*active, vertex_index);
                }
                if (reflected) std::swap(reference[1], reference[2]);
                const auto state = ffd_face_state(reference, evaluated);
                if (state == FfdFaceState::regular) continue;
                const auto color = state == FfdFaceState::collapsed ?
                    render::Color{1, 0.55f, 0.12f, 1} : render::Color{1, 0.12f, 0.45f, 1};
                for (std::size_t corner = 0; corner < 3; ++corner)
                    geometry_.line(evaluated[corner], evaluated[(corner + 1) % 3], 2 * unit, color);
                geometry_.circle((evaluated[0] + evaluated[1] + evaluated[2]) * (1.0 / 3),
                                 4 * unit, 2 * unit, color);
            }
        }
    }
    if (mesh_bind_overlay_) {
        const auto record = viewport_mesh_record();
        const auto attachment = document().object(active->id);
        if (record && attachment) {
            const auto& mesh = std::get<MeshDefinition>(record->rig);
            if (mesh.vertices.size() == active->mesh->vertices.size()) {
                const auto bind = active->transform * mesh.mesh_to_bind * attachment->local;
                for (const auto& edge : mesh_elements(*edited.mesh, true, false)) {
                    const auto a = bind.local_to_world(mesh.vertices[edge[0]].position);
                    const auto b = bind.local_to_world(mesh.vertices[edge[1]].position);
                    if (a == b) continue;
                    geometry_.line(a, b, unit, {0.76f, 0.51f, 1.0f, 0.92f});
                }
            }
        }
    }
    if (mesh_tool_ == MeshTool::warp) {
        const auto attachment = document().object(active->id);
        const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
        const auto record = binding ? document().object(binding->mesh) : std::nullopt;
        const auto* mesh = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
        if (mesh) {
            const auto affine = active->transform * mesh->mesh_to_bind * attachment->local;
            const auto warps = mesh_warps(record->id);
            const auto selectors = warp_selector_positions(warps.size(), affine);
            const auto lattice_color = [&](const ObjectRecord& warp) {
                const float alpha = warp.id == mesh_warp_ ? 1.0f : 0.55f;
                return warp.parent == record->id ? render::Color{0.4f, 0.84f, 0.98f, alpha}
                                                : render::Color{0.77f, 0.52f, 1, alpha};
            };
            // Draw the active lattice last so coincident controls remain legible.
            for (const bool active_pass : {false, true}) {
                for (std::size_t warp_index = 0; warp_index < warps.size(); ++warp_index) {
                    const auto& warp = warps[warp_index];
                    const bool editing = warp.id == mesh_warp_;
                    if (editing != active_pass) continue;
                    const auto color = lattice_color(warp);
                    const auto& grid = std::get<WarpDefinition>(warp.rig).grid;
                    const auto points = lattice_points(warp.id, false);
                    std::vector<Vector2> positions;
                    positions.reserve(points.size());
                    for (const auto& point : points) {
                        const bool selected = editing && warp_selection_.contains(point.selection_key());
                        double weight = selected ? 1.0 : 0.0;
                        if (editing && !selected && mesh_gesture_) {
                            const auto found = mesh_gesture_->warp_influences.find(point.selection_key());
                            if (found != mesh_gesture_->warp_influences.end()) weight = found->second;
                        }
                        positions.push_back(affine.local_to_world(point.base + point.definition.offset));
                        if (weight != 0 && delta != Vector2{})
                            positions.back() = positions.back() +
                                warp_displacement(positions.back(), delta, weight).value_or(Vector2{});
                    }
                    for (std::size_t i = 0; i < points.size(); ++i) {
                        const auto at = positions[i];
                        const auto line = [&](std::size_t other) {
                            if (at != positions[other])
                                geometry_.line(at, positions[other], (editing ? 2 : 1) * unit, color);
                        };
                        if (points[i].definition.column > 0) line(i - 1);
                        if (points[i].definition.row > 0) line(i - grid.columns);
                        if (editing && (points[i].id || !deformation_animation_ ||
                            !deformation_animation_->is_animating())) {
                            const bool selected = warp_selection_.contains(points[i].selection_key());
                            auto control_color = selected ? render::Color{1, 0.75f, 0.25f, 1} : color;
                            if (!selected && mesh_gesture_) {
                                const auto influenced = mesh_gesture_->warp_influences.find(points[i].selection_key());
                                if (influenced != mesh_gesture_->warp_influences.end())
                                    control_color = {1, 0.75f, 0.25f, static_cast<float>(0.25 + 0.75 * influenced->second)};
                            }
                            geometry_.circle(at, (selected ? 5 : 3) * unit, unit, control_color);
                        }
                    }
                }
            }
            for (std::size_t warp_index = 0; warp_index < selectors.size(); ++warp_index) {
                const auto& warp = warps[warp_index];
                const auto center = camera_.world(selectors[warp_index]);
                const auto color = lattice_color(warp);
                geometry_.circle(center, 8 * unit, (warp.id == mesh_warp_ ? 3 : 2) * unit, color);
                if (warp.parent != record->id) geometry_.circle(center, 4 * unit, unit, color);
            }
        }
    } else if (mesh_tool_ == MeshTool::weights) {
        draw_weight_points(unit);
        if (!hide_weight_indicators_for_weld_capture_)
            for (const auto& element : mesh_selection_)
                if (element[0] < edited.mesh->vertices.size())
                    geometry_.circle(mesh_world(edited, element[0]), 4 * unit, unit, {1, 0.75f, 0.25f, 1});
        if (weight_copy_ready()) {
            const auto& staged = *weight_copy_;
            for (std::uint32_t i = 0; i < staged.target.geometry.vertices.size() && i < edited.mesh->vertices.size(); ++i)
                if (staged.rows.contains(staged.target.geometry.vertices[i].id))
                    geometry_.circle(mesh_world(edited, i), 6 * unit, unit, {0.25f, 0.9f, 0.85f, 1});
        }
        if (weight_cleanup_ready()) {
            const auto& staged = *weight_cleanup_;
            for (std::uint32_t i = 0; i < staged.target.geometry.vertices.size() && i < edited.mesh->vertices.size(); ++i)
                if (staged.rows.contains(staged.target.geometry.vertices[i].id))
                    geometry_.circle(mesh_world(edited, i), 6 * unit, unit, {0.25f, 0.9f, 0.85f, 1});
        }
        if (boundary_weld_ready()) {
            constexpr render::Color survivor_color{0.25f, 0.9f, 0.85f, 1};
            constexpr render::Color retired_color{1, 0.62f, 0.24f, 1};
            std::optional<Vector2> previous;
            for (const auto& [survivor, retired] : boundary_weld_->markers) {
                if (survivor >= edited.mesh->vertices.size() || retired >= edited.mesh->vertices.size()) break;
                const auto at = mesh_world(edited, survivor), removed = mesh_world(edited, retired);
                if (previous && *previous != at) geometry_.line(*previous, at, 2 * unit, survivor_color);
                geometry_.circle(removed, 9 * unit, 2 * unit, retired_color);
                geometry_.circle(at, 5 * unit, 2 * unit, survivor_color);
                previous = at;
            }
        }
        if (outline_pointer_ && !weight_vertex_selection_ && !bone_picked_ && !picks_paint_bone() && !hovered_bone()) {
            const auto radius = paint_gesture_ ? paint_gesture_->brush.radius : weight_brush_.radius;
            geometry_.circle(camera_.world(*outline_pointer_), radius * unit, unit, {1, 0.75f, 0.25f, 1});
        }
    } else {
        constexpr render::Color selected_color{1, 0.39f, 0.035f, 1};
        constexpr render::Color geometry_color{0.4f, 0.84f, 0.98f, 0.85f};
        constexpr render::Color invalid_color{1, 0.32f, 0.28f, 1};
        const bool faces = mesh_tool_ == MeshTool::face;
        // A previewed shape shows its own points.
        const bool replaced = reshaping(active->id);
        auto elements = replaced ? std::set<MeshElement>{} : pickable_elements(edited);
        if (!replaced) elements.insert(mesh_selection_.begin(), mesh_selection_.end());
        const auto end = outline_pointer_ && pressed_button_ == Qt::NoButton ? edge_end_at(*outline_pointer_)
            : mesh_gesture_ && mesh_gesture_->edge_from && moved_ ? edge_end_at(last_) : std::nullopt;
        // The bind overlay draws its own lines in the same area.
        if (!faces && !mesh_bind_overlay_) draw_mesh_lines(edited, unit);
        const auto hovered = outline_pointer_ && !end && !mesh_gesture_ && pressed_button_ == Qt::NoButton
            ? mesh_element_at(edited, camera_, *outline_pointer_, elements, faces) : std::nullopt;
        for (const auto& element : elements) {
            const bool selected = mesh_selection_.contains(element);
            const bool highlighted = selected || hovered == element;
            if (std::ranges::max(element) >= edited.mesh->vertices.size()) continue;
            const auto color = selected && !mesh_edit_message_.isEmpty() ? invalid_color
                : selected ? selected_color : highlighted ? render::white : geometry_color;
            const auto a = mesh_world(edited, element[0]), b = mesh_world(edited, element[1]);
            if (faces) {
                const auto c = mesh_world(edited, element[2]);
                for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}})
                    geometry_.line(from, to, (highlighted ? 2 : 1) * unit, color);
            } else if (element[0] == element[1]) {
                geometry_.disc(a, (selected ? 6.25 : 4.5) * unit, unit * 0.7, {0.004f, 0.006f, 0.01f, 0.9f});
                geometry_.disc(a, (selected ? 4.75 : 3.25) * unit, unit * 0.7, selected ? color : render::white);
                if (hovered == element) geometry_.circle(a, 8.5 * unit, 1.5 * unit, render::white);
            } else if (highlighted) {
                geometry_.antialiased_line(a, b, (selected ? 4 : 2.5) * unit, unit * 0.7, color);
            }
        }
        // With Edges the points show where a drag can begin and end.
        if (mesh_tool_ == MeshTool::edge && !replaced) {
            if (mesh_gesture_ && mesh_gesture_->edge_from && moved_)
                geometry_.antialiased_line(mesh_world(edited, *mesh_gesture_->edge_from),
                    end ? mesh_world(edited, *end) : camera_.world(last_), 2 * unit, unit * 0.7,
                    end ? own_edge_color : render::Color{1, 1, 1, 0.75f});
            for (std::uint32_t row = 0; row < edited.mesh->vertices.size(); ++row) {
                const auto at = mesh_world(edited, row);
                geometry_.disc(at, 4.5 * unit, unit * 0.7, {0.004f, 0.006f, 0.01f, 0.9f});
                geometry_.disc(at, 3.25 * unit, unit * 0.7, render::white);
                if (end == row || (mesh_gesture_ && mesh_gesture_->edge_from == row))
                    geometry_.circle(at, 8.5 * unit, 1.5 * unit, render::white);
            }
        }
        // The next point, with the lines that it brings.
        if (outline_pointer_ && !mesh_gesture_ && !hovered && !replaced && pressed_button_ == Qt::NoButton)
            if (const auto point = new_mesh_point(*outline_pointer_)) {
                for (const auto corner : joined_points(*point))
                    geometry_.antialiased_line(point->at, mesh_world(edited, corner), unit, unit * 0.7, {1, 1, 1, 0.75f});
                geometry_.disc(point->at, 4.5 * unit, unit * 0.7, {1, 1, 1, 0.4f});
                geometry_.circle(point->at, 4.5 * unit, 1.3 * unit, render::white);
            }
    }
    if (mesh_gesture_ && mesh_gesture_->marquee && !mesh_gesture_->edge_from) {
        BoundingBox2D box;
        box.expand(camera_.world(mesh_gesture_->start));
        box.expand(camera_.world(last_));
        geometry_.rectangle(box, unit, {0.5f, 0.8f, 1, 1});
    }
}

bool Viewport::exercise_visible_mesh(ObjectId attachment) const {
    const auto item = std::ranges::find(scene_.items, attachment, &render::Item::id);
    return item != scene_.items.end() && item->visible && item->mesh_attachment &&
        item->mesh && item->mesh->valid();
}

bool Viewport::exercise_bind_overlay_frame(bool visible) const {
    constexpr render::Color bind_color{0.76f, 0.51f, 1.0f, 0.92f};
    std::vector<Vector2> centers;
    for (std::size_t i = 0; i < geometry_.vertices.size(); ++i) {
        const auto& a = geometry_.vertices[i];
        if (a.color != bind_color) continue;
        if (++i == geometry_.vertices.size()) return false;
        const auto& b = geometry_.vertices[i];
        if (b.color != bind_color) return false;
        centers.push_back({(static_cast<double>(a.x) + b.x) * 0.5,
                           (static_cast<double>(a.y) + b.y) * 0.5});
    }
    if (!visible) return centers.empty() && !mesh_attachment_ && mesh_selection_.empty() && !mesh_gesture_;
    const auto* item = mesh_item();
    const auto record = viewport_mesh_record();
    const auto attachment = item ? scene_.document()->object(item->id) : std::nullopt;
    if (!item || !record || !attachment || !mesh_bind_overlay_) return false;
    const auto& mesh = std::get<MeshDefinition>(record->rig);
    // Evaluate the three affine maps point by point, independently of the
    // composed matrix used by draw_mesh_edit.
    const auto apply = [](const Transform2D& t, Vector2 p) {
        return Vector2{t.linear.m00 * p.x + t.linear.m01 * p.y + t.translation.x,
                       t.linear.m10 * p.x + t.linear.m11 * p.y + t.translation.y};
    };
    const auto bind_point = [&](Vector2 p) {
        return apply(item->transform, apply(mesh.mesh_to_bind, apply(attachment->local, p)));
    };
    bool distinct = false;
    std::size_t offset = 0;
    constexpr double tolerance = 1e-4;
    for (const auto& edge : mesh_elements(*item->mesh, true, false)) {
        const auto a = bind_point(mesh.vertices[edge[0]].position);
        const auto b = bind_point(mesh.vertices[edge[1]].position);
        if (a == b) continue;
        if (offset + 1 >= centers.size() ||
            std::hypot(centers[offset].x - a.x, centers[offset].y - a.y) > tolerance ||
            std::hypot(centers[offset + 1].x - b.x, centers[offset + 1].y - b.y) > tolerance)
            return false;
        const auto evaluated = mesh_world(*item, edge[0]);
        distinct |= std::hypot(evaluated.x - a.x, evaluated.y - a.y) > tolerance;
        offset += 2;
    }
    return distinct && offset > 0 && offset == centers.size();
}

bool Viewport::exercise_outline_frame() {
    const auto* item = mesh_item();
    const bool valid = item && outline_matches_prepared_mesh(*item);
    if (!valid) qWarning() << "Presented outline mismatch" << bool(item);
    return valid;
}

bool Viewport::outline_matches_prepared_mesh(const render::Item& item) {
    if (!item.mesh_attachment || !item.mesh) return false;
    const auto paths = render::boundary_paths(render::mesh_boundary(item.mesh->indices));
    geometry_.rebuild({});
    draw_attachment_outlines(1 / camera_.zoom);
    const auto close = [](Vector2 a, Vector2 b) {
        return std::hypot(a.x - b.x, a.y - b.y) <= 1e-4;
    };
    if (paths.empty()) return false;
    std::size_t offset = 0;
    for (const auto& path : paths) {
        for (std::size_t i = 1; i < path.size(); ++i) {
            const auto a = mesh_world(item, path[i - 1]), b = mesh_world(item, path[i]);
            if (a == b) continue;
            if (offset + 7 >= geometry_.vertices.size()) return false;
            const auto center = [&](std::size_t first) {
                const auto left = geometry_.vertices[first], right = geometry_.vertices[first + 3];
                return Vector2{(static_cast<double>(left.x) + right.x) * 0.5,
                               (static_cast<double>(left.y) + right.y) * 0.5};
            };
            if (!close(a, center(offset)) || !close(b, center(offset + 4))) return false;
            offset += 8;
        }
    }
    return offset > 0 && offset == geometry_.vertices.size();
}

bool Viewport::exercise_ffd_stage_one(const QString& artifact, bool cold, bool playback_only) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto fail = [](int line) {
        qWarning() << "FFD Stage 1 viewport assertion failed at line" << line;
        return false;
    };
    if (!deformation_animation_ || !input_actions_) return fail(__LINE__);
    QTemporaryDir files;
    if (!files.isValid()) return fail(__LINE__);
    const auto texture = render::encode_png({2, 2, {255, 100, 0, 255, 40, 220, 80, 255,
                                                  20, 40, 180, 255, 220, 30, 90, 255}});
    QSaveFile png(files.filePath("ffd.png"));
    if (texture.empty() || !png.open(QIODevice::WriteOnly) ||
        png.write(reinterpret_cast<const char*>(texture.data()), static_cast<qint64>(texture.size())) !=
            static_cast<qint64>(texture.size()) || !png.commit()) return fail(__LINE__);
    std::vector<ObjectId> ids;
    const auto path = cold ? artifact : files.filePath("ffd.dynamo");
    const auto bytes = path.toUtf8();
    const auto fixture_path = [](const QString& file) {
        const auto utf8 = file.toUtf8();
        return std::filesystem::path(std::u8string(utf8.constBegin(), utf8.constEnd()));
    };
    if (cold) {
        if (project_path() != path) return fail(__LINE__);
        for (const std::string_view name : {"FFD Rig", "Bone", "Slot", "Mesh", "Attachment", "Skin",
                "First FFD", "Second FFD", "FFD Clip", "Unrelated Clip", "FFD Actor", "FFD Peer", "Third FFD"}) {
            ObjectId found{};
            for (const auto id : document().traversal()) {
                const auto record = document().object(id);
                if (!record || record->name != name) continue;
                if (found) return fail(__LINE__);
                found = id;
            }
            if (!found) return fail(__LINE__);
            ids.push_back(found);
        }
    } else {
        Project project;
        const auto asset = project.execute(RegisterAsset{"ffd.png", {}});
        if (!asset) return fail(__LINE__);
        const auto bone = rig_transaction_ref(1);
        MeshDefinition mesh;
        // The picture is larger than the mesh, so its points have room to move.
        mesh.vertices = {{{2, 1}, {0, 0}, {0.25, 0.25}, {{bone, 1}}},
                         {{2, 2}, {8, 0}, {0.75, 0.25}, {{bone, 1}}},
                         {{2, 3}, {0, 8}, {0.25, 0.75}, {{bone, 1}}}};
        mesh.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
        mesh.bones = {{bone, {}}};
        mesh.stack = {{1, DeformerKind::ffd, true, 1, {}},
                      {2, DeformerKind::affine, true, 1, {{-2, 0, 0, 3}, {10, 20}}},
                      {3, DeformerKind::skinning, true, 1, {}}};
        const auto created = project.execute(std::vector<ProjectCommand>{
            CreateObject{"FFD Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Slot", bone, {}, {}, SlotDefinition{0, "mesh"}},
            CreateObject{"Mesh", rig_transaction_ref(0), {}, {}, mesh},
            CreateObject{"Attachment", rig_transaction_ref(2), {}, asset->created_assets.front(),
                         MeshAttachmentDefinition{rig_transaction_ref(3)}},
            CreateObject{"Skin", rig_transaction_ref(0), {}, {},
                         SkinDefinition{true, {{rig_transaction_ref(2), "mesh", rig_transaction_ref(4)}}}},
            CreateObject{"First FFD", rig_transaction_ref(3), {}, {}, FfdVertexDefinition{{2, 1}, {1, 2}}},
            CreateObject{"Second FFD", rig_transaction_ref(3), {}, {}, FfdVertexDefinition{{2, 2}, {-1, 1}}},
            CreateObject{"FFD Clip", {}, {}, {}, AnimationDefinition{rig_transaction_ref(0), 48000, 24, {},
                {{bone, AnimationChannel::translation_x, {{1, 0, 0.0}, {2, 48000, 0.0}}}}}},
            CreateObject{"Unrelated Clip", {}, {}, {}, AnimationDefinition{rig_transaction_ref(0), 48000, 24, {},
                {{bone, AnimationChannel::translation_y, {{1, 0, 5.0}, {2, 48000, 8.0}}}}}},
            CreateObject{"FFD Actor", {}, {}, {}, CharacterDefinition{.skeleton = rig_transaction_ref(0)}},
            CreateObject{"FFD Peer", {}, {}, {}, CharacterDefinition{.skeleton = rig_transaction_ref(0)}},
            CreateObject{"Third FFD", rig_transaction_ref(3), {}, {}, FfdVertexDefinition{{2, 3}, {}}}});
        if (!created) return fail(__LINE__);
        ids = created->created_objects;
        if (!ProjectFormat::save(project, std::filesystem::path(std::u8string(bytes.constBegin(), bytes.constEnd()))) ||
            !open_project(path)) return fail(__LINE__);
    }
    const auto original_mesh = document().object(ids[3]);
    const auto original_binding = document().object(ids[6]);
    const auto other_binding = document().object(ids[7]);
    const auto unrelated = document().object(ids[9]);
    const auto actor = document().object(ids[10]);
    const auto peer = document().object(ids[11]);
    preview_character({});
    std::function<bool()> interrupt;
    const auto drag = [&](Vector2 delta, bool cancel) {
        // Tool availability queries the prepared native scene, which still belongs
        // to the previous document or character immediately after a context switch.
        scene_.prepare();
        select_object(ids[4]);
        if ((mesh_tool_ != MeshTool::vertex || mesh_attachment_ != ids[4]) &&
            !input_actions_->invoke(QStringLiteral("mesh.viewport_vertices"))) {
            const auto rendered = std::ranges::find(scene_.items, ids[4], &render::Item::id);
            qWarning() << "FFD vertex tool preflight: Animate" << deformation_animation_->is_animating()
                       << "linked" << bool(previewed_character()) << "selected attachment" << (selected_object() == ids[4])
                       << "render item" << (rendered != scene_.items.end())
                       << "visible mesh" << (rendered != scene_.items.end() && rendered->visible && rendered->mesh);
            return fail(__LINE__);
        }
        const auto* item = mesh_item();
        if (!item || item->id != ids[4] || item->mesh->vertices.size() != 3 ||
            !scene_.images.contains(item->texture)) return fail(__LINE__);
        camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
        const std::array before{mesh_world(*item, 0), mesh_world(*item, 1), mesh_world(*item, 2)};
        // 26 px/world keeps the existing 0.05-pixel solver budget under 0.002 world units.
        BoundingBox2D pointer_bounds;
        pointer_bounds.expand(before[0]);
        pointer_bounds.expand(before[1]);
        pointer_bounds.expand(before[0] + delta);
        camera_.center = (pointer_bounds.minimum + pointer_bounds.maximum) * 0.5;
        camera_.zoom = 26;
        const auto lower = camera_.screen(pointer_bounds.minimum);
        const auto upper = camera_.screen(pointer_bounds.maximum);
        if (lower.x < 12 || upper.x > camera_.viewport.x - 12 ||
            upper.y < 12 || lower.y > camera_.viewport.y - 12) {
            qWarning() << "FFD Stage 1 viewport cannot contain fixed-scale pointer fixture"
                       << width() << height();
            return fail(__LINE__);
        }
        framed_ = true;
        const auto first = camera_.screen(before[0]), second = camera_.screen(before[1]);
        const auto send = [&](QEvent::Type type, Vector2 point, Qt::MouseButton button, Qt::MouseButtons held) {
            const QPointF at(point.x, point.y);
            QMouseEvent event(type, at, at, button, held, {});
            return route_pointer(event);
        };
        const auto corner = Vector2{std::min(first.x, second.x) - 12, std::min(first.y, second.y) - 12};
        const auto end = Vector2{std::max(first.x, second.x) + 12, std::max(first.y, second.y) + 12};
        if (!send(QEvent::MouseButtonPress, corner, Qt::LeftButton, Qt::LeftButton) ||
            !mesh_gesture_ || !mesh_gesture_->marquee ||
            !send(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton) ||
            !send(QEvent::MouseButtonRelease, end, Qt::LeftButton, {}) ||
            mesh_selection_.size() != 2 || !mesh_selection_.contains({0, 0, 0}) ||
            !mesh_selection_.contains({1, 1, 1})) return fail(__LINE__);
        const auto revision = document().revision();
        if (delta == Vector2{}) {
            const auto snapshot = ProjectFormat::encode(document());
            const auto history = document().history_usage();
            const auto dirty = document().dirty();
            if (!send(QEvent::MouseButtonPress, first, Qt::LeftButton, Qt::LeftButton) ||
                !mesh_gesture_ || !send(QEvent::MouseButtonRelease, first, Qt::LeftButton, {})) return fail(__LINE__);
            const auto after = ProjectFormat::encode(document());
            return snapshot && after && *snapshot == *after && !mesh_gesture_ &&
                document().revision() == revision && document().dirty() == dirty &&
                document().history_usage().undo_entries == history.undo_entries &&
                document().history_usage().redo_entries == history.redo_entries;
        }
        const auto destination = camera_.screen(before[0] + delta);
        if (!send(QEvent::MouseButtonPress, first, Qt::LeftButton, Qt::LeftButton) || !mesh_gesture_ ||
            mesh_gesture_->animate != deformation_animation_->is_animating() || mesh_gesture_->vertices.size() != 2 ||
            mesh_gesture_->vertices[0].id != MeshVertexId{2, 1} ||
            mesh_gesture_->vertices[1].id != MeshVertexId{2, 2} ||
            !send(QEvent::MouseMove, destination, Qt::NoButton, Qt::LeftButton) ||
            document().revision() != revision) return fail(__LINE__);
        const auto matches = [&](bool moved) {
            scene_.prepare();
            const auto* prepared = mesh_item();
            if (!prepared || prepared->mesh->vertices.size() != before.size()) return fail(__LINE__);
            for (std::uint32_t vertex = 0; vertex < before.size(); ++vertex) {
                const auto expected = before[vertex] + (moved && vertex < 2 ? delta : Vector2{});
                const auto actual = mesh_world(*prepared, vertex);
                const auto error = actual - expected;
                if (std::hypot(error.x, error.y) > 0.002) {
                    qWarning() << "FFD Stage 1 position mismatch" << "vertex" << vertex << "moved" << moved
                               << "expected" << expected.x << expected.y << "actual" << actual.x << actual.y
                               << "error" << error.x << error.y;
                    return fail(__LINE__);
                }
            }
            return true;
        };
        if (!matches(true)) return fail(__LINE__);
        if (interrupt) {
            if (!interrupt()) return fail(__LINE__);
            const auto snapshot = ProjectFormat::encode(document());
            const auto context_revision = document().revision();
            const auto context_history = document().history_usage();
            const auto context_dirty = document().dirty();
            send(QEvent::MouseButtonRelease, destination, Qt::LeftButton, {});
            const auto after = ProjectFormat::encode(document());
            return snapshot && after && *after == *snapshot && !mesh_gesture_ &&
                document().revision() == context_revision && document().dirty() == context_dirty &&
                document().history_usage().undo_entries == context_history.undo_entries &&
                document().history_usage().redo_entries == context_history.redo_entries;
        }
        if (cancel) {
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
            QCoreApplication::sendEvent(this, &escape);
            if (mesh_gesture_) return fail(__LINE__);
        }
        if (cold) {
            for (const auto& vertex : mesh_gesture_->vertices)
                qInfo() << "FFD cold gesture vertex/binding" << vertex.id.scope << vertex.id.sequence
                        << vertex.ffd.scope << vertex.ffd.sequence;
            deformation_animation_->trace_ffd_cold_state("before release");
        }
        send(QEvent::MouseButtonRelease, destination, Qt::LeftButton, {});
        if (cold) deformation_animation_->trace_ffd_cold_state("after release");
        return (deformation_animation_->is_animating() || cancel
                ? document().object(ids[3]) == original_mesh
                : document().object(ids[3]) != original_mesh) && matches(!cancel);
    };
    const auto evaluate = [&](const std::array<Vector2, 2>& offsets, Vector2 third = {}) {
        scene_.prepare();
        const auto* item = mesh_item();
        if (!item || item->mesh->vertices.size() != 3) return fail(__LINE__);
        const std::array expected{Vector2{10 - 2 * offsets[0].x, 20 + 3 * offsets[0].y},
                                  Vector2{-6 - 2 * offsets[1].x, 20 + 3 * offsets[1].y},
                                  Vector2{10 - 2 * third.x, 44 + 3 * third.y}};
        for (std::uint32_t i = 0; i < expected.size(); ++i) {
            const auto actual = mesh_world(*item, i);
            if (cold)
                qInfo() << "FFD cold pose vertex" << i << "actual" << actual.x << actual.y
                        << "expected" << expected[i].x << expected[i].y;
            const auto error = actual - expected[i];
            if (std::hypot(error.x, error.y) > 0.002) {
                qWarning() << "FFD evaluated pose mismatch at vertex" << i
                           << "expected" << expected[i].x << expected[i].y << "actual" << actual.x << actual.y;
                deformation_animation_->trace_ffd_cold_state("evaluated pose mismatch");
                return fail(__LINE__);
            }
        }
        return true;
    };
    if (cold) {
        QFile saved(path);
        const auto snapshot = ProjectFormat::encode(document());
        if (!snapshot || !saved.open(QIODevice::ReadOnly) ||
            saved.readAll() != QByteArray::fromStdString(*snapshot) || document().dirty() ||
            document().history_usage().undo_entries != 0 || document().history_usage().redo_entries != 0)
            return fail(__LINE__);
        const auto filename = QFileInfo(path).fileName();
        if (filename == QStringLiteral("ffd-reset.dynamo")) {
            preview_character(ids[10]);
            scene_.prepare();
            select_object(ids[4]);
            if (!input_actions_->invoke("mesh.viewport_vertices") ||
                !deformation_animation_->exercise_ffd_reopened_clip(ids[8]) ||
                !evaluate({Vector2{1, 2}, Vector2{-1, 1}})) return fail(__LINE__);
            const auto source = document().object(ids[8]);
            const auto* clip = source ? std::get_if<AnimationDefinition>(&source->rig) : nullptr;
            if (!clip || clip->last_identity != 42) return fail(__LINE__);
            for (const auto& [binding, channel, value] : {
                     std::tuple{ids[6], AnimationChannel::ffd_x, 1.},
                     std::tuple{ids[6], AnimationChannel::ffd_y, 2.},
                     std::tuple{ids[7], AnimationChannel::ffd_x, -1.},
                     std::tuple{ids[7], AnimationChannel::ffd_y, 1.}}) {
                const auto track = std::ranges::find_if(clip->tracks, [&](const auto& row) {
                    return row.target == binding && row.channel == channel;
                });
                if (track == clip->tracks.end() || track->keys.empty() ||
                    track->keys.back().time != clip->duration ||
                    track->keys.back().value != std::variant<double, std::string>{value}) return fail(__LINE__);
                const auto& key = track->keys.back();
                if (binding == ids[6] && channel == AnimationChannel::ffd_x &&
                    (key.interpolation != Interpolation::bezier ||
                     key.handles != std::array{0.2, 0.1, 0.8, 0.9})) return fail(__LINE__);
                if (binding == ids[7] && channel == AnimationChannel::ffd_y &&
                    key != AnimationKey{42, 48000, 1.}) return fail(__LINE__);
            }
            qInfo() << "FFD reset cold reopen verified PID" << QCoreApplication::applicationPid();
            return true;
        }
        if (filename == QStringLiteral("ffd-transfer.dynamo")) {
            const auto source = document().object(ids[8]);
            const auto* clip = source ? std::get_if<AnimationDefinition>(&source->rig) : nullptr;
            if (!clip) return fail(__LINE__);
            const auto source_track = std::ranges::find_if(clip->tracks, [&](const AnimationTrack& row) {
                return row.target == ids[6] && row.channel == AnimationChannel::ffd_x;
            });
            if (source_track == clip->tracks.end() || source_track->keys.empty()) return fail(__LINE__);
            auto expected = *source_track;
            const auto origin = expected.keys.front().time;
            for (std::size_t index = 0; index < expected.keys.size(); ++index) {
                // The transfer fixture seeds the destination watermark at 40.
                expected.keys[index].id = 41 + index;
                expected.keys[index].time -= origin;
            }
            ObjectId matched;
            for (const auto id : document().traversal()) {
                const auto candidate = document().object(id);
                if (!candidate || candidate->name != "FFD Transfer Target") continue;
                const auto* target = std::get_if<AnimationDefinition>(&candidate->rig);
                if (matched || !target || target->rig != clip->rig ||
                    target->tracks != std::vector{expected}) return fail(__LINE__);
                matched = id;
            }
            preview_character(ids[10]);
            scene_.prepare();
            select_object(ids[4]);
            if (!matched || !input_actions_->invoke("mesh.viewport_vertices") ||
                !deformation_animation_->exercise_ffd_reopened_clip(ids[8]) ||
                !evaluate({Vector2{9, -2}, Vector2{7, -3}}) ||
                !deformation_animation_->exercise_ffd_reopened_clip(matched, expected.keys.back().time) ||
                !evaluate({Vector2{9, 2}, Vector2{-1, 1}})) return fail(__LINE__);
            qInfo() << "FFD transfer cold reopen verified PID" << QCoreApplication::applicationPid();
            return true;
        }
        const bool soft_rotate = filename == QStringLiteral("ffd-soft-rotate.dynamo");
        const bool soft_scale = filename == QStringLiteral("ffd-soft-scale.dynamo");
        const bool soft_artifact = soft_rotate || soft_scale || filename == QStringLiteral("ffd-soft.dynamo");
        const std::array end_offsets = soft_rotate ? std::array{Vector2{7, -1}, Vector2{1.25, -3.5}} :
            soft_scale ? std::array{Vector2{7, -1}, Vector2{8, -2.5}} :
            soft_artifact ? std::array{Vector2{5, -5.0 / 3}, Vector2{4, -7.0 / 3}} :
            std::array{Vector2{7, -1}, Vector2{5, -2}};
        const std::array midpoint = soft_rotate ? std::array{Vector2{6, -0.5}, Vector2{2.125, -2.25}} :
            soft_scale ? std::array{Vector2{6, -0.5}, Vector2{5.5, -1.75}} :
            soft_artifact ? std::array{Vector2{5, -5.0 / 6}, Vector2{3.5, -5.0 / 3}} :
            std::array{Vector2{6, -0.5}, Vector2{4, -1.5}};
        const Vector2 third_offset = soft_rotate ? Vector2{10.25, -6.5 / 3} : soft_scale ? Vector2{-3.5, 4.5} :
            soft_artifact ? Vector2{-1, -1.0 / 3} : Vector2{};
        preview_character(ids[10]);
        if (previewed_character() != ids[10]) return fail(__LINE__);
        scene_.prepare();
        select_object(ids[4]);
        if (!input_actions_->invoke(QStringLiteral("mesh.viewport_vertices")) ||
            !deformation_animation_->exercise_ffd_reopened_clip(ids[8], 24000) ||
            !evaluate({Vector2{5, 0}, Vector2{3, -1}}) ||
            !deformation_animation_->exercise_ffd_reopened_clip(ids[8], 36000) ||
            !evaluate(midpoint, third_offset * 0.5) ||
            !deformation_animation_->exercise_ffd_reopened_clip(ids[8]) ||
            !evaluate(end_offsets, third_offset))
            return fail(__LINE__);
        if (soft_artifact) {
            const auto hard_source = ProjectFormat::load(fixture_path(QFileInfo(path).absoluteDir().filePath("ffd.dynamo")));
            if (!hard_source || (*hard_source)->traversal() != document().traversal()) return fail(__LINE__);
            for (const auto id : document().traversal())
                if (id != ids[8] && (*hard_source)->object(id) != document().object(id)) return fail(__LINE__);
            const auto* item = mesh_item();
            if (!item) return fail(__LINE__);
            if (gpu_deformation_) {
                const std::array expected{soft_rotate || soft_scale ? Vector2{-4, 17} : Vector2{0, 15},
                    soft_rotate ? Vector2{-8.5, 9.5} : soft_scale ? Vector2{-22, 12.5} : Vector2{-14, 13},
                    soft_rotate ? Vector2{-10.5, 37.5} : soft_scale ? Vector2{17, 57.5} : Vector2{12, 43}};
                const auto gpu = renderer_ ? renderer_->verify_skin_positions(*item) : std::nullopt;
                if (!gpu || gpu->size() != expected.size()) return fail(__LINE__);
                for (std::size_t index = 0; index < expected.size(); ++index) {
                    const auto error = (*gpu)[index] - expected[index];
                    if (std::hypot(error.x, error.y) > 0.002) return fail(__LINE__);
                }
            }
            qInfo() << "FFD soft cold reopen verified PID" << QCoreApplication::applicationPid() << filename;
            return true;
        }
        const auto report_state = [&](const char* phase) {
            const auto history = document().history_usage();
            qInfo() << "FFD cold document" << phase << "revision" << document().revision()
                    << "undo/redo" << history.undo_entries << history.redo_entries
                    << "dirty" << document().dirty() << "mesh unchanged"
                    << (document().object(ids[3]) == original_mesh) << "unrelated clip unchanged"
                    << (document().object(ids[9]) == unrelated);
            deformation_animation_->trace_ffd_cold_state(phase);
        };
        report_state("before Auto Key toggle");
        if (!input_actions_->invoke(QStringLiteral("animation.auto_key"))) return fail(__LINE__);
        report_state("after Auto Key toggle");
        const auto prior = document().object(ids[8]);
        const auto revision = document().revision();
        const bool dragged = drag({-4, -3}, false);
        report_state("after drag");
        const auto keyed = document().object(ids[8]);
        if (keyed && std::holds_alternative<AnimationDefinition>(keyed->rig)) {
            for (const auto& track : std::get<AnimationDefinition>(keyed->rig).tracks) {
                for (const auto& key : track.keys) {
                    const auto* numeric = std::get_if<double>(&key.value);
                    qInfo() << "FFD cold committed key" << track.target.scope << track.target.sequence
                            << static_cast<int>(track.channel) << key.time << "numeric" << bool(numeric)
                            << "value" << (numeric ? *numeric : 0.0);
                }
            }
        }
        qInfo() << "FFD cold drag result" << dragged << "clip changed" << (keyed != prior)
                << "expected revision" << revision + 1 << "expected undo depth" << 1;
        if (!dragged) return fail(__LINE__);
        if (keyed == prior) return fail(__LINE__);
        if (document().revision() != revision + 1) return fail(__LINE__);
        if (document().history_usage().undo_entries != 1) return fail(__LINE__);
        if (!evaluate({Vector2{9, -2}, Vector2{7, -3}})) return fail(__LINE__);
        if (!input_actions_->invoke(QStringLiteral("history.undo"))) return fail(__LINE__);
        report_state("after undo");
        const bool clip_restored = document().object(ids[8]) == prior;
        const auto restored = ProjectFormat::encode(document());
        const auto history = document().history_usage();
        if (!clip_restored || !restored || document().dirty() || document().revision() != revision + 2 ||
            history.undo_entries != 0 || history.redo_entries != 1)
            return fail(__LINE__);
        // Undo restores saved content, but publishes a new monotonic document revision.
        // Leave all other persisted bytes, including rig and key identity metadata, exact.
        const auto revision_field = [](Revision value) {
            return "\n  \"revision\": " + std::to_string(value) + ",\n";
        };
        auto expected = *snapshot;
        const auto saved_revision = revision_field(revision);
        const auto revision_offset = expected.find(saved_revision);
        if (revision_offset == std::string::npos) return fail(__LINE__);
        expected.replace(revision_offset, saved_revision.size(), revision_field(revision + 2));
        const auto mismatch = std::ranges::mismatch(*restored, expected);
        qInfo() << "FFD cold restore clip exact" << clip_restored
                << "serialized sizes actual/expected" << restored->size() << expected.size()
                << "first differing byte or end" << (mismatch.in1 - restored->begin());
        if (*restored != expected) return fail(__LINE__);
        qInfo() << "FFD cold reopen verified PID" << QCoreApplication::applicationPid();
        return true;
    }
    if (deformation_animation_->is_animating() &&
        !input_actions_->invoke(QStringLiteral("animation.mode"))) return fail(__LINE__);
    if (!drag({}, false) || !drag({-4, -3}, false)) return fail(__LINE__);
    const auto rest_edit = document().object(ids[3]);
    if (!rest_edit || !original_mesh) return fail(__LINE__);
    auto expected_rest = std::get<MeshDefinition>(original_mesh->rig);
    expected_rest.vertices[0].position = {2, -1};
    expected_rest.vertices[1].position = {10, -1};
    auto actual_rest = std::get<MeshDefinition>(rest_edit->rig);
    for (std::size_t point = 0; point < actual_rest.vertices.size(); ++point) {
        const auto error = actual_rest.vertices[point].position - expected_rest.vertices[point].position;
        if (std::hypot(error.x, error.y) > 0.001) return fail(__LINE__);
        actual_rest.vertices[point].position = expected_rest.vertices[point].position;
        // The picture stays still, so the texture place follows the point: one unit is 1/16 of the picture.
        const auto uv = actual_rest.vertices[point].uv - (Vector2{0.25, 0.25} + expected_rest.vertices[point].position * 0.0625);
        if (std::hypot(uv.x, uv.y) > 0.0001) return fail(__LINE__);
        actual_rest.vertices[point].uv = expected_rest.vertices[point].uv;
    }
    if (actual_rest != expected_rest || document().object(ids[6]) != original_binding ||
        document().object(ids[7]) != other_binding || !document().undo() ||
        document().object(ids[3]) != original_mesh) return fail(__LINE__);
    preview_character(ids[10]);
    const auto interrupt_drag = [&](const std::function<bool()>& change) {
        interrupt = change;
        const bool rejected = drag({-4, -3}, false);
        interrupt = {};
        return rejected;
    };
    if (!deformation_animation_->exercise_ffd_keys(ids[8], {ids[6], ids[7]}, drag, interrupt_drag, evaluate) ||
        document().object(ids[6]) != original_binding || document().object(ids[7]) != other_binding ||
        document().object(ids[9]) != unrelated || document().object(ids[10]) != actor ||
        document().object(ids[11]) != peer) return fail(__LINE__);
    const auto serialized = ProjectFormat::encode(document());
    const auto final_revision = document().revision();
    const auto final_history = document().history_usage();
    const bool final_dirty = document().dirty();
    interrupt = [&] { select_object(ids[2]); return selected_object() == ids[2]; };
    if (!drag({-4, -3}, false)) return fail(__LINE__);
    interrupt = [&] { return input_actions_->invoke(QStringLiteral("tool.translate")); };
    if (!drag({-4, -3}, false)) return fail(__LINE__);
    interrupt = [&] { preview_character(ids[11]); return previewed_character() == ids[11]; };
    if (!drag({-4, -3}, false)) return fail(__LINE__);
    preview_character(ids[10]);
    interrupt = [&] { return input_actions_->invoke(QStringLiteral("animation.mode")); };
    if (!drag({-4, -3}, false) || deformation_animation_->is_animating() ||
        !input_actions_->invoke(QStringLiteral("animation.mode"))) return fail(__LINE__);
    const auto stable = ProjectFormat::encode(document());
    if (!serialized || !stable || *stable != *serialized || document().revision() != final_revision ||
        document().dirty() != final_dirty || document().history_usage().undo_entries != final_history.undo_entries ||
        document().history_usage().redo_entries != final_history.redo_entries) return fail(__LINE__);

    if (!serialized || !ProjectFormat::save(document(), std::filesystem::path(std::u8string(bytes.constBegin(), bytes.constEnd())))) return fail(__LINE__);
    interrupt = [&] {
        const auto binding = document().object(ids[6]);
        if (!binding) return fail(__LINE__);
        auto changed = std::get<FfdVertexDefinition>(binding->rig);
        changed.offset.x += 1;
        return document().execute(UpdateRig{ids[6], changed}).has_value();
    };
    if (!drag({-4, -3}, false)) return fail(__LINE__);
    if (!document().undo()) return fail(__LINE__);
    interrupt = [&] {
        const auto record = document().object(ids[3]);
        if (!record) return fail(__LINE__);
        const auto topology = std::get<MeshDefinition>(record->rig).topology_revision;
        const auto change = document().execute(SplitMeshEdge{ids[3], topology, {2, 2}, {2, 3}});
        const auto updated = document().object(ids[3]);
        return change && updated && std::get<MeshDefinition>(updated->rig).topology_revision != topology;
    };
    if (!drag({-4, -3}, false) || !document().undo()) return fail(__LINE__);
    const auto saved_session = project_session();
    interrupt = [&] { return open_project(path) && project_session() != saved_session; };
    if (!drag({-4, -3}, false)) return fail(__LINE__);
    const auto reopened = ProjectFormat::encode(document());
    if (!reopened || *reopened != *serialized || document().dirty() ||
        document().history_usage().undo_entries != 0 || document().history_usage().redo_entries != 0) return fail(__LINE__);
    preview_character(ids[10]);
    scene_.prepare();
    select_object(ids[4]);
    if (!input_actions_->invoke(QStringLiteral("mesh.viewport_vertices")) ||
        !deformation_animation_->exercise_ffd_reopened_clip(ids[8]) ||
        !evaluate({Vector2{7, -1}, Vector2{5, -2}})) return fail(__LINE__);
    const auto verified_reopen = ProjectFormat::encode(document());
    if (!verified_reopen || *verified_reopen != *serialized) return fail(__LINE__);
    interrupt = {};
    // Fixed oracle from this fixture's reflected affine at the reopened key:
    // (-4,17), (-16,14), and (10,44), with selected centroid (-10,15.5).
    const auto transform_action = [&](const char* action, Vector2 pointer,
                                      const std::array<Vector2, 2>& expected, bool reject_release, bool manual = false,
                                      bool lose_focus = false, const std::function<bool()>& change_context = {}) {
        scene_.prepare();
        const auto before = ProjectFormat::encode(document());
        const auto prior_clip = document().object(ids[8]);
        const auto revision = document().revision();
        const auto dirty = document().dirty();
        const auto history = document().history_usage();
        const auto send = [&](QEvent::Type type, Vector2 world, Qt::MouseButton button, Qt::MouseButtons buttons) {
            const auto at = camera_.screen(world);
            const QPointF point(at.x, at.y);
            QMouseEvent event(type, point, point, button, buttons, {});
            QCoreApplication::sendEvent(this, &event);
        };
        constexpr Vector2 first{-4, 17};
        constexpr Vector2 second{-16, 14};
        // Frame the gesture, since the full mesh framing makes the solver's
        // 0.05 logical-pixel budget larger than the fixture's world tolerance.
        camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
        camera_.zoom = 26;
        const auto margin = 12 / camera_.zoom;
        const Vector2 corner{second.x - margin, first.y + margin};
        const Vector2 end{first.x + margin, second.y - margin};
        BoundingBox2D pointer_bounds;
        pointer_bounds.expand(corner);
        pointer_bounds.expand(end);
        pointer_bounds.expand(pointer);
        camera_.center = (pointer_bounds.minimum + pointer_bounds.maximum) * 0.5;
        const auto lower = camera_.screen(pointer_bounds.minimum);
        const auto upper = camera_.screen(pointer_bounds.maximum);
        if (lower.x < 1 || upper.x > camera_.viewport.x - 1 ||
            upper.y < 1 || lower.y > camera_.viewport.y - 1) {
            qWarning() << "FFD Stage 2 viewport cannot contain fixed-scale pointer fixture"
                       << width() << height() << "pointer" << pointer.x << pointer.y;
            return fail(__LINE__);
        }
        framed_ = true;
        send(QEvent::MouseButtonPress, corner, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, end, Qt::LeftButton, {});
        if (!input_actions_->invoke(QString::fromUtf8(action))) return fail(__LINE__);
        send(QEvent::MouseButtonPress, first, Qt::LeftButton, Qt::LeftButton);
        if (!mesh_gesture_ || mesh_gesture_->vertices.size() != 2 ||
            mesh_gesture_->vertices[0].id != MeshVertexId{2, 1} ||
            mesh_gesture_->vertices[1].id != MeshVertexId{2, 2}) return fail(__LINE__);
        send(QEvent::MouseMove, pointer, Qt::NoButton, Qt::LeftButton);
        const auto check_positions = [&] {
            scene_.prepare();
            const auto* item = mesh_item();
            if (!item || item->mesh->vertices.size() != 3) {
                qWarning() << action << "FFD transformed mesh missing or wrong size";
                return false;
            }
            for (std::uint32_t index = 0; index < 3; ++index) {
                const auto target = index < 2 ? expected[index] : Vector2{10, 44};
                const auto delta = mesh_world(*item, index) - target;
                if (std::hypot(delta.x, delta.y) > 0.002) {
                    qWarning() << action << "FFD CPU vertex mismatch" << index << "expected" << target.x << target.y
                               << "actual" << target.x + delta.x << target.y + delta.y << "zoom" << camera_.zoom
                               << "staged rows" << (mesh_gesture_ ? mesh_gesture_->staged_positions.size() : 0)
                               << "edit message" << mesh_edit_message_;
                    return false;
                }
            }
            if (gpu_deformation_) {
                const auto gpu = renderer_ ? renderer_->verify_skin_positions(*item) : std::nullopt;
                if (!gpu || gpu->size() != 3) {
                    qWarning() << action << "FFD GPU readback missing or wrong size";
                    return false;
                }
                for (std::uint32_t index = 0; index < 3; ++index) {
                    const auto target = index < 2 ? expected[index] : Vector2{10, 44};
                    const auto delta = (*gpu)[index] - target;
                    if (std::hypot(delta.x, delta.y) > 0.002) {
                        qWarning() << action << "FFD GPU vertex mismatch" << index << "expected" << target.x << target.y
                                   << "actual" << (*gpu)[index].x << (*gpu)[index].y;
                        return false;
                    }
                }
                qInfo("FFD hard-selection GPU dispatch and evaluated position readback verified");
            }
            return true;
        };
        if (!check_positions()) return fail(__LINE__);
        if (document().revision() != revision) {
            qWarning() << action << "FFD preview revision changed" << revision << document().revision();
            return fail(__LINE__);
        }
        if (lose_focus) {
            QFocusEvent focus(QEvent::FocusOut);
            QCoreApplication::sendEvent(this, &focus);
            if (mesh_gesture_) return fail(__LINE__);
        }
        if (change_context) {
            if (!change_context()) return fail(__LINE__);
            const auto context_before = ProjectFormat::encode(document());
            const auto context_revision = document().revision();
            const auto context_history = document().history_usage();
            const auto context_dirty = document().dirty();
            send(QEvent::MouseButtonRelease, pointer, Qt::LeftButton, {});
            const auto after = ProjectFormat::encode(document());
            return context_before && after && *context_before == *after && !mesh_gesture_ &&
                document().revision() == context_revision && document().dirty() == context_dirty &&
                document().history_usage().undo_entries == context_history.undo_entries &&
                document().history_usage().redo_entries == context_history.redo_entries;
        }
        const auto release = reject_release && mesh_gesture_ ? mesh_gesture_->pivot : pointer;
        if (reject_release && mesh_gesture_) {
            const auto& gesture = *mesh_gesture_;
            const auto roundtrip = camera_.world(camera_.screen(release));
            qInfo() << "FFD invalid release diagnostic: pivot" << gesture.pivot.x << gesture.pivot.y
                    << "start" << gesture.pointer_start.x << gesture.pointer_start.y
                    << "release" << roundtrip.x << roundtrip.y
                    << "pixels per world unit" << camera_.zoom
                    << "staged rows" << gesture.staged_positions.size();
        }
        send(QEvent::MouseButtonRelease, release, Qt::LeftButton, {});
        if (reject_release || lose_focus) {
            const auto after = ProjectFormat::encode(document());
            const auto actual_history = document().history_usage();
            const bool same_bytes = before && after && *before == *after;
            if (!same_bytes || mesh_gesture_ || document().revision() != revision || document().dirty() != dirty ||
                actual_history.undo_entries != history.undo_entries ||
                actual_history.redo_entries != history.redo_entries) {
                qWarning() << "FFD rejected release mismatch" << "same bytes" << same_bytes
                           << "gesture active" << bool(mesh_gesture_) << "revision expected/actual" << revision
                           << document().revision() << "dirty expected/actual" << dirty << document().dirty()
                           << "undo expected/actual" << history.undo_entries << actual_history.undo_entries
                           << "redo expected/actual" << history.redo_entries << actual_history.redo_entries
                           << "edit message" << mesh_edit_message_;
                return fail(__LINE__);
            }
            return true;
        }
        const std::array offsets{Vector2{(10 - expected[0].x) / 2, (expected[0].y - 20) / 3},
                                 Vector2{(-6 - expected[1].x) / 2, (expected[1].y - 20) / 3}};
        const std::array prior_offsets{Vector2{7, -1}, Vector2{5, -2}};
        if (manual) {
            if (document().revision() != revision || document().object(ids[8]) != prior_clip) return fail(__LINE__);
            for (std::size_t k = 0; k < offsets.size(); ++k) {
                if (offsets[k].x != prior_offsets[k].x &&
                    !deformation_animation_->exercise_ffd_pending(ids[k + 6], AnimationChannel::ffd_x, offsets[k].x))
                    return fail(__LINE__);
                if (offsets[k].y != prior_offsets[k].y &&
                    !deformation_animation_->exercise_ffd_pending(ids[k + 6], AnimationChannel::ffd_y, offsets[k].y))
                    return fail(__LINE__);
            }
            if (!input_actions_->invoke(QStringLiteral("animation.key_edited"))) return fail(__LINE__);
        }
        const auto keyed = document().object(ids[8]);
        if (!prior_clip || !keyed) return fail(__LINE__);
        const auto& old_animation = std::get<AnimationDefinition>(prior_clip->rig);
        auto expected_animation = std::get<AnimationDefinition>(keyed->rig);
        for (std::size_t k = 0; k < offsets.size(); ++k) {
            for (const auto channel : {AnimationChannel::ffd_x, AnimationChannel::ffd_y}) {
                const auto is_track = [&](const auto& track) { return track.target == ids[k + 6] && track.channel == channel; };
                const auto old_track = std::ranges::find_if(old_animation.tracks, is_track);
                const auto track = std::ranges::find_if(expected_animation.tracks, is_track);
                if (old_track == old_animation.tracks.end() || track == expected_animation.tracks.end())
                    return fail(__LINE__);
                const auto key = std::ranges::find(track->keys, 48000, &AnimationKey::time);
                const auto old_key = std::ranges::find(old_track->keys, 48000, &AnimationKey::time);
                const auto value = channel == AnimationChannel::ffd_x ? offsets[k].x : offsets[k].y;
                if (key == track->keys.end() || old_key == old_track->keys.end() ||
                    std::abs(std::get<double>(key->value) - value) > 0.002) return fail(__LINE__);
                key->value = old_key->value;
            }
        }
        if (expected_animation != old_animation) return fail(__LINE__);
        const auto check_history_state = [&](bool applied, std::uint64_t step) {
            const auto actual_history = document().history_usage();
            const auto panel_clip = deformation_animation_->hierarchy_clip();
            if (mesh_gesture_ || scene_.has_mesh_preview() || document().revision() != revision + step ||
                document().dirty() != (applied || dirty) ||
                actual_history.undo_entries != history.undo_entries + (applied ? 1 : 0) ||
                actual_history.redo_entries != (applied ? 0 : 1) ||
                document().object(ids[8]) != (applied ? keyed : prior_clip) ||
                document().object(ids[3]) != original_mesh || document().object(ids[6]) != original_binding ||
                document().object(ids[7]) != other_binding || document().object(ids[9]) != unrelated ||
                document().object(ids[10]) != actor || document().object(ids[11]) != peer ||
                !panel_clip || panel_clip->clip().tracks !=
                    std::get<AnimationDefinition>((applied ? keyed : prior_clip)->rig).tracks) {
                qWarning() << action << "FFD history state mismatch at step" << step
                           << "revision" << document().revision() << "expected" << revision + step
                           << "dirty" << document().dirty() << "expected" << (applied || dirty)
                           << "undo/redo" << actual_history.undo_entries << actual_history.redo_entries;
                return fail(__LINE__);
            }
            return applied ? check_positions() : evaluate(prior_offsets);
        };
        const auto replay = [&](const char* history_action, bool applied, std::uint64_t step) {
            return input_actions_->invoke(history_action) &&
                deformation_animation_->exercise_wait_for_document_revision() && check_history_state(applied, step);
        };
        return deformation_animation_->exercise_wait_for_document_revision() && check_history_state(true, 1) &&
            replay("history.undo", false, 2) && replay("history.redo", true, 3) &&
            replay("history.undo", false, 4);
    };
    if (!input_actions_->invoke(QStringLiteral("animation.auto_key"))) return fail(__LINE__);
    const std::array pending_bone{AnimationPreviewValue{ids[1], AnimationChannel::translation_x, 0}};
    deformation_animation_->stage_inspector_values(pending_bone);
    const auto unrelated_pending = [&] {
        return deformation_animation_->exercise_ffd_pending(ids[1], AnimationChannel::translation_x, 0);
    };
    const auto check_step = [&](bool passed, const char* label) {
        if (!passed) qWarning() << "FFD Stage 2 failed step:" << label;
        return passed;
    };
    if (!check_step(unrelated_pending(), "initial unrelated pending edit")) return fail(__LINE__);
    if (!check_step(input_actions_->invoke("animation.auto_key"), "enable Auto Key")) return fail(__LINE__);
    enum class FfdRejection { single, identity, pivot, stack };
    const auto unchanged_transform = [&](const char* action, FfdRejection kind) {
        scene_.prepare();
        const auto* item = mesh_item();
        if (!item || item->mesh->vertices.size() != 3) return fail(__LINE__);
        const std::array pose{mesh_world(*item, 0), mesh_world(*item, 1), mesh_world(*item, 2)};
        const bool single = kind == FfdRejection::single || kind == FfdRejection::pivot;
        const auto before = ProjectFormat::encode(document());
        const auto pending = deformation_animation_->exercise_pending_snapshot();
        const auto revision = document().revision();
        const auto history = document().history_usage();
        const auto dirty = document().dirty();
        camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
        camera_.zoom = 26;
        camera_.center = (pose[0] + pose[1]) * 0.5;
        framed_ = true;
        const auto send = [&](QEvent::Type type, Vector2 world, Qt::MouseButton button, Qt::MouseButtons buttons) {
            const auto screen = camera_.screen(world);
            if (screen.x < 1 || screen.x >= width() || screen.y < 1 || screen.y >= height()) return false;
            const QPointF point(screen.x, screen.y);
            QMouseEvent event(type, point, point, button, buttons, {});
            QCoreApplication::sendEvent(this, &event);
            return true;
        };
        const auto margin = 12 / camera_.zoom;
        const auto second = single ? pose[0] : pose[1];
        const Vector2 corner{std::min(pose[0].x, second.x) - margin, std::max(pose[0].y, second.y) + margin};
        const Vector2 end{std::max(pose[0].x, second.x) + margin, std::min(pose[0].y, second.y) - margin};
        if (!send(QEvent::MouseButtonPress, corner, Qt::LeftButton, Qt::LeftButton) ||
            !send(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton) ||
            !send(QEvent::MouseButtonRelease, end, Qt::LeftButton, {}) ||
            !input_actions_->invoke(action)) return fail(__LINE__);
        const auto start = kind == FfdRejection::single ? pose[0] + Vector2{3 / camera_.zoom, 0} : pose[0];
        if (!send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton) || !mesh_gesture_ ||
            mesh_gesture_->vertices.size() != (single ? 1 : 2) ||
            mesh_gesture_->vertices[0].id != MeshVertexId{2, 1} ||
            (!single && mesh_gesture_->vertices[1].id != MeshVertexId{2, 2})) return fail(__LINE__);
        const auto pivot = mesh_gesture_->pivot;
        const auto arm = mesh_gesture_->pointer_start - pivot;
        auto destination = pivot + Vector2{-arm.y, arm.x};
        if (kind == FfdRejection::stack) {
            // Rotate by 30 degrees to keep the pointer inside the short Animate viewport.
            // Its nonzero Y displacement still cannot be reached by the rank-one stack.
            constexpr double cosine = 0.8660254037844386;
            destination = pivot + Vector2{cosine * arm.x - 0.5 * arm.y, 0.5 * arm.x + cosine * arm.y};
        } else if (kind == FfdRejection::pivot || kind == FfdRejection::single)
            destination = pose[0] + Vector2{0, 1};
        else if (kind == FfdRejection::identity && mesh_gesture_->transform == FfdTransform::rotate)
            destination = pivot + arm * 1.25;
        else if (kind == FfdRejection::identity)
            destination = pivot - arm;
        if (!send(QEvent::MouseMove, destination, Qt::NoButton, Qt::LeftButton) || !moved_ || !mesh_gesture_ ||
            !mesh_gesture_->staged_positions.empty() || scene_.has_mesh_preview()) return fail(__LINE__);
        QString expected_message;
        if (kind == FfdRejection::pivot)
            expected_message = QStringLiteral("FFD transform has an unstable pointer position");
        else if (kind == FfdRejection::stack)
            expected_message = QStringLiteral("Mesh drag stopped at the last stable deformation solution");
        if (mesh_edit_message_ != expected_message) {
            qWarning() << action << "FFD rejection diagnostic expected" << expected_message
                       << "actual" << mesh_edit_message_;
            return fail(__LINE__);
        }
        const bool solved_no_op = mesh_gesture_->solved_delta == mesh_gesture_->delta;
        if (solved_no_op != expected_message.isEmpty()) return fail(__LINE__);
        if (!send(QEvent::MouseButtonRelease, destination, Qt::LeftButton, {}) ||
            !send(QEvent::MouseButtonRelease, destination, Qt::LeftButton, {})) return fail(__LINE__);
        const auto after = ProjectFormat::encode(document());
        if (!before || !after || *before != *after || mesh_gesture_ || scene_.has_mesh_preview() ||
            deformation_animation_->exercise_pending_snapshot() != pending || document().revision() != revision ||
            document().dirty() != dirty || document().history_usage().undo_entries != history.undo_entries ||
            document().history_usage().redo_entries != history.redo_entries) return fail(__LINE__);
        scene_.prepare();
        const auto* restored = mesh_item();
        if (!restored || restored->mesh->vertices.size() != pose.size()) return fail(__LINE__);
        for (std::uint32_t i = 0; i < pose.size(); ++i) {
            const auto error = mesh_world(*restored, i) - pose[i];
            if (std::hypot(error.x, error.y) > 0.002) return fail(__LINE__);
        }
        return true;
    };
    for (const auto* action : {"ffd.rotate", "ffd.scale"}) {
        if (!check_step(unchanged_transform(action, FfdRejection::single), "single-vertex transform") ||
            !check_step(unchanged_transform(action, FfdRejection::identity), "identity transform") ||
            !check_step(unchanged_transform(action, FfdRejection::pivot), "pivot-start rejection")) return fail(__LINE__);
    }
    if (!check_step(transform_action("ffd.scale", {2, 18.5}, {Vector2{2, 18.5}, Vector2{-22, 12.5}}, true),
                    "uniform scale with invalid release")) return fail(__LINE__);
    if (!check_step(unrelated_pending(), "unrelated pending after invalid release")) return fail(__LINE__);
    if (!check_step(transform_action("ffd.scale", {2, 18.5}, {Vector2{2, 18.5}, Vector2{-22, 12.5}},
                                     false, false, true),
                    "uniform scale with FocusOut")) return fail(__LINE__);
    if (!check_step(unrelated_pending(), "unrelated pending after FocusOut")) return fail(__LINE__);
    if (!check_step(transform_action("ffd.rotate", {-11.5, 21.5}, {Vector2{-11.5, 21.5}, Vector2{-8.5, 9.5}}, false),
                    "rotation Auto Key and Undo")) return fail(__LINE__);
    if (!check_step(unrelated_pending(), "unrelated pending after rotation")) return fail(__LINE__);
    if (!check_step(transform_action("ffd.scale", {2, 18.5}, {Vector2{2, 18.5}, Vector2{-22, 12.5}}, false),
                    "uniform scale Auto Key and Undo")) return fail(__LINE__);
    if (!check_step(transform_action("ffd.scale_x", {2, 17}, {Vector2{2, 17}, Vector2{-22, 14}}, false),
                    "world X scale Auto Key and Undo")) return fail(__LINE__);
    if (!check_step(deformation_animation_->exercise_ffd_reopened_clip(ids[8], 24000), "seek to 24000"))
        return fail(__LINE__);
    if (!check_step(deformation_animation_->exercise_ffd_reopened_clip(ids[8]), "seek to 48000"))
        return fail(__LINE__);
    if (!check_step(input_actions_->invoke("animation.auto_key"), "disable Auto Key")) return fail(__LINE__);
    if (!check_step(transform_action("ffd.scale_y", {-4, 18.5}, {Vector2{-4, 18.5}, Vector2{-16, 12.5}}, false, true),
                    "world Y scale Key Edited and Undo")) return fail(__LINE__);
    if (!check_step(input_actions_->invoke("animation.auto_key"), "restore Auto Key")) return fail(__LINE__);
    if (!check_step(input_actions_->invoke("ffd.translate"), "restore FFD Translate")) return fail(__LINE__);
    const auto restore_transform_context = [&] {
        preview_character(ids[10]);
        scene_.prepare();
        select_object(ids[4]);
        // Selecting the character clears the old attachment even when the
        // vertex tool remains active. Rebind through the registered action.
        if ((mesh_tool_ != MeshTool::vertex || mesh_attachment_ != ids[4]) &&
            !input_actions_->invoke("mesh.viewport_vertices")) return fail(__LINE__);
        if (mesh_tool_ != MeshTool::vertex || mesh_attachment_ != ids[4]) return fail(__LINE__);
        return deformation_animation_->exercise_ffd_reopened_clip(ids[8]) &&
            evaluate({Vector2{7, -1}, Vector2{5, -2}});
    };
    const std::array<std::function<bool()>, 10> changes{
        [&] {
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
            QCoreApplication::sendEvent(this, &escape);
            return !mesh_gesture_;
        },
        [&] { select_object(ids[2]); return selected_object() == ids[2]; },
        [&] { preview_character(ids[11]); return previewed_character() == ids[11]; },
        [&] { return input_actions_->invoke("tool.translate"); },
        [&] { return input_actions_->invoke("animation.mode") && !deformation_animation_->is_animating(); },
        [&] { return input_actions_->invoke("animation.previous_frame"); },
        [&] { return deformation_animation_->exercise_ffd_reopened_clip(ids[9]); },
        [&] {
            const auto record = document().object(ids[3]);
            const auto* mesh = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
            return mesh && document().execute(SplitMeshEdge{ids[3], mesh->topology_revision, {2, 2}, {2, 3}}).has_value();
        },
        [&] {
            const auto session = project_session();
            return open_project(path) && project_session() != session;
        },
        [&] {
            QFocusEvent focus(QEvent::FocusOut);
            QCoreApplication::sendEvent(this, &focus);
            return !mesh_gesture_;
        }};
    for (std::size_t index = 0; index < changes.size(); ++index) {
        constexpr std::array labels{"Escape", "selection", "actor", "tool", "mode",
                                    "playhead", "clip", "topology", "session", "FocusOut"};
        if (!check_step(transform_action("ffd.scale", {2, 18.5}, {Vector2{2, 18.5}, Vector2{-22, 12.5}},
                                         false, false, false, changes[index]), labels[index]))
            return fail(__LINE__);
        if ((index == 7 && !input_actions_->invoke("history.undo")) || !restore_transform_context()) {
            qWarning() << "FFD Stage 2 failed context recovery after" << labels[index];
            return fail(__LINE__);
        }
    }
    const auto foldover_marks = [&] {
        auto prior = std::exchange(geometry_, {});
        draw_mesh_edit();
        std::array<std::size_t, 2> counts{};
        for (const auto& vertex : geometry_.vertices) {
            if (vertex.color == render::Color{1, 0.12f, 0.45f, 1}) ++counts[0];
            if (vertex.color == render::Color{1, 0.55f, 0.12f, 1}) ++counts[1];
        }
        geometry_ = std::move(prior);
        return counts;
    };
    const auto fold_capture = [&](QString name, Vector2 world, bool collapsed) {
        const auto destination = artifact.isEmpty() ? QDir(files.path()) : QFileInfo(artifact).absoluteDir();
        const auto file = destination.filePath(name);
        QEventLoop loop;
        auto delivered = std::make_shared<bool>(false);
        capture(file, [guard = QPointer(&loop), delivered](bool success) {
            *delivered = success;
            if (guard) guard->quit();
        });
        QTimer::singleShot(2000, &loop, &QEventLoop::quit);
        loop.exec();
        QFile png(file);
        if (!*delivered || !png.open(QIODevice::ReadOnly)) return false;
        const auto bytes = png.readAll();
        const auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                               static_cast<std::size_t>(bytes.size())});
        if (!image) return false;
        const auto at = camera_.screen(world) * devicePixelRatio();
        const auto x = static_cast<int>(at.x), y = static_cast<int>(at.y);
        const auto radius = static_cast<int>(std::ceil(7 * devicePixelRatio()));
        if (x < radius || y < radius || x + radius >= static_cast<int>(image->width) ||
            y + radius >= static_cast<int>(image->height)) return false;
        int matches = 0;
        for (auto row = y - radius; row <= y + radius; ++row)
            for (auto column = x - radius; column <= x + radius; ++column) {
                const auto pixel = 4 * (static_cast<std::size_t>(row) * image->width + static_cast<std::size_t>(column));
                const auto red = image->rgba[pixel], green = image->rgba[pixel + 1], blue = image->rgba[pixel + 2];
                if (red > 220 && red - green > 25 &&
                    (collapsed ? green - blue > 35 : blue - green > 35)) ++matches;
            }
        qInfo() << "FFD foldover framebuffer diagnostic pixels" << name << matches;
        return matches > 0;
    };
    const auto fold_positions = [&](const std::array<Vector2, 3>& expected) {
        const auto* item = mesh_item();
        if (!item || item->mesh->vertices.size() != expected.size()) return false;
        const auto gpu = gpu_deformation_ && renderer_ ? renderer_->verify_skin_positions(*item) : std::nullopt;
        if (gpu_deformation_ && (!gpu || gpu->size() != expected.size())) return false;
        for (std::uint32_t index = 0; index < expected.size(); ++index) {
            const auto error = mesh_world(*item, index) - expected[index];
            if (std::hypot(error.x, error.y) > 0.002) return false;
            if (gpu) {
                const auto residual = (*gpu)[index] - expected[index];
                if (std::hypot(residual.x, residual.y) > 0.002) return false;
            }
        }
        return true;
    };
    const auto fold_state = ProjectFormat::encode(document());
    const auto fold_pending = deformation_animation_->exercise_pending_snapshot();
    const auto fold_history = document().history_usage();
    const auto fold_dirty = document().dirty();
    if (ffd_foldover_overlay_ || !input_actions_->invoke("ffd.foldover_overlay") ||
        foldover_marks() != std::array<std::size_t, 2>{}) return fail(__LINE__);
    scene_.preview_ffd_points({{ids[6], {7, 14}}});
    const auto folded_marks = foldover_marks();
    constexpr std::array folded_expected{Vector2{-4, 62}, Vector2{-16, 14}, Vector2{10, 44}};
    camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
    camera_.center = {-3, 32};
    camera_.zoom = 4;
    framed_ = true;
    if (!fold_positions(folded_expected) ||
        !fold_capture(QStringLiteral("ffd-fold-inverted.png"), {-10.0 / 3, 40}, false)) return fail(__LINE__);
    scene_.preview_ffd_points({});
    const auto restored_fold_state = ProjectFormat::encode(document());
    if (!fold_state || !restored_fold_state || folded_marks[0] == 0 || folded_marks[1] != 0 ||
        foldover_marks() != std::array<std::size_t, 2>{} ||
        *restored_fold_state != *fold_state ||
        deformation_animation_->exercise_pending_snapshot() != fold_pending ||
        document().history_usage().undo_entries != fold_history.undo_entries ||
        document().history_usage().redo_entries != fold_history.redo_entries ||
        document().dirty() != fold_dirty) return fail(__LINE__);
    const auto fold_clip = document().object(ids[8]);
    if (!fold_clip) return fail(__LINE__);
    const auto reflection_key = document().animation_key_watermark(ids[8]) + 1;
    if (!document().execute(EditAnimationKeys{ids[8], {{ids[1], AnimationChannel::scale_x, reflection_key,
            AnimationKey{reflection_key, 48000, -1.}}}}) ||
        !deformation_animation_->exercise_wait_for_document_revision() ||
        !deformation_animation_->exercise_ffd_reopened_clip(ids[8], 48000)) return fail(__LINE__);
    scene_.prepare();
    if (!fold_positions({Vector2{4, 17}, Vector2{16, 14}, Vector2{-10, 44}}) ||
        foldover_marks() != std::array<std::size_t, 2>{}) return fail(__LINE__);
    scene_.preview_ffd_points({{ids[6], {7, 14}}});
    if (!fold_positions({Vector2{4, 62}, Vector2{16, 14}, Vector2{-10, 44}}) ||
        foldover_marks()[0] == 0) return fail(__LINE__);
    scene_.preview_ffd_points({});
    if (!input_actions_->invoke("history.undo") || document().object(ids[8]) != fold_clip ||
        !deformation_animation_->exercise_wait_for_document_revision()) return fail(__LINE__);
    auto authored_fold = std::get<AnimationDefinition>(fold_clip->rig);
    const auto fold_track = std::ranges::find_if(authored_fold.tracks, [&](const auto& track) {
        return track.target == ids[6] && track.channel == AnimationChannel::ffd_y;
    });
    if (fold_track == authored_fold.tracks.end()) return fail(__LINE__);
    const auto fold_key = std::ranges::find(fold_track->keys, 48000, &AnimationKey::time);
    if (fold_key == fold_track->keys.end()) return fail(__LINE__);
    fold_key->value = 14.;
    const auto fold_at = [&](AnimationTick tick, bool inverted) {
        if (!deformation_animation_->exercise_ffd_reopened_clip(ids[8], tick)) return false;
        scene_.prepare();
        const auto marks = foldover_marks();
        return (marks[0] != 0) == inverted && marks[1] == 0;
    };
    if (!document().execute(UpdateRig{ids[8], authored_fold}) ||
        !deformation_animation_->exercise_wait_for_document_revision() ||
        !fold_at(24000, false) || !fold_at(48000, true) ||
        !input_actions_->invoke("history.undo") || document().object(ids[8]) != fold_clip ||
        !fold_at(48000, false) ||
        !input_actions_->invoke("history.redo") || !fold_at(48000, true)) return fail(__LINE__);
    const auto playback_foldover = [&] {
        auto clip = authored_fold;
        const auto tick = animation_ticks_per_second;
        clip.duration = tick * 2;
        clip.loop.reset();
        clip.events.clear();
        clip.tracks = {
            {ids[6], AnimationChannel::ffd_x, {{1, 0, 7., Interpolation::stepped},
                                             {2, tick * 3 / 4, 13., Interpolation::stepped}}},
            {ids[6], AnimationChannel::ffd_y, {{3, 0, -1., Interpolation::stepped},
                                             {4, tick * 3 / 8, 14., Interpolation::stepped},
                                             {5, tick * 3 / 4, -2., Interpolation::stepped}}},
            {ids[7], AnimationChannel::ffd_x, {{6, 0, 5., Interpolation::stepped}}},
            {ids[7], AnimationChannel::ffd_y, {{7, 0, -2., Interpolation::stepped}}}};
        clip.last_identity = 7;
        const auto created = document().execute(CreateObject{"FFD diagnostic playback", {}, {}, {}, clip});
        if (!created || !deformation_animation_->exercise_wait_for_document_revision() ||
            !deformation_animation_->exercise_ffd_reopened_clip(created->created_objects.front(), 0))
            return false;
        const auto before = ProjectFormat::encode(document());
        const auto pending = deformation_animation_->exercise_pending_snapshot();
        const auto history = document().history_usage();
        const auto dirty = document().dirty();
        const auto revision = document().revision();
        constexpr std::array normal{Vector2{-4, 17}, Vector2{-16, 14}, Vector2{10, 44}};
        constexpr std::array collapsed{Vector2{-16, 14}, Vector2{-16, 14}, Vector2{10, 44}};
        const std::array expected{normal, folded_expected, collapsed};
        bool sampled = false;
        bool trace_capture_frame = false;
        std::size_t presented_frame = 0;
        std::size_t state = 0;
        QEventLoop loop;
        observe_outline_frames([&] {
            ++presented_frame;
            if (trace_capture_frame) {
                qInfo() << "FFD foldover playback capture presentation" << "state" << state
                        << "frame" << presented_frame << "tick" << scene_.authoring_tick();
                trace_capture_frame = false;
            }
            if (sampled || !fold_positions(expected[state])) return;
            const auto marks = foldover_marks();
            if ((marks[0] != 0) != (state == 1) || (marks[1] != 0) != (state == 2)) return;
            qInfo() << "FFD foldover playback observed" << "state" << state
                    << "frame" << presented_frame << "tick" << scene_.authoring_tick();
            sampled = true;
            loop.quit();
        });
        const bool started = input_actions_->invoke("animation.play_forward");
        bool verified = started;
        for (; verified && state < expected.size(); ++state) {
            sampled = false;
            QTimer budget;
            budget.setSingleShot(true);
            connect(&budget, &QTimer::timeout, &loop, &QEventLoop::quit);
            budget.start(1500);
            loop.exec();
            verified = sampled;
            if (verified && state == 1)
                verified = fold_capture(QStringLiteral("ffd-playback-inverted.png"), {-10.0 / 3, 40}, false);
            if (verified && state == 2) {
                qInfo() << "FFD foldover collapse capture requested" << "after frame" << presented_frame
                        << "tick" << scene_.authoring_tick();
                trace_capture_frame = true;
                // The literal collapsed triangle has two coincident vertices at (-16, 14)
                // and one at (10, 44). Its marker is at the centroid, not the edge midpoint.
                verified = fold_capture(QStringLiteral("ffd-playback-collapsed.png"), {-22.0 / 3, 24}, true);
                qInfo() << "FFD foldover collapse capture completed" << "after frame" << presented_frame
                        << "tick" << scene_.authoring_tick() << "verified" << verified;
            }
        }
        observe_outline_frames({});
        deformation_animation_->pause_deformation_playback();
        if (!verified) qWarning() << "FFD foldover playback stopped at diagnostic state" << state;
        const auto after = ProjectFormat::encode(document());
        return verified && before && after && *after == *before &&
            deformation_animation_->exercise_pending_snapshot() == pending &&
            document().revision() == revision && document().dirty() == dirty &&
            document().history_usage().undo_entries == history.undo_entries &&
            document().history_usage().redo_entries == history.redo_entries &&
            input_actions_->invoke("history.undo") && fold_at(48000, true);
    };
    if (playback_only && !check_step(playback_foldover(), "foldover during presented Animate playback"))
        return fail(__LINE__);
    select_object(ids[1]);
    if (foldover_marks() != std::array<std::size_t, 2>{}) return fail(__LINE__);
    // The tool stayed on for the mesh that is selected again.
    select_object(ids[4]);
    if (mesh_tool_ != MeshTool::vertex || mesh_attachment_ != ids[4] || !fold_at(48000, true) ||
        !input_actions_->invoke("history.undo") || document().object(ids[8]) != fold_clip ||
        !open_project(path) || ffd_foldover_overlay_ || !restore_transform_context() ||
        !input_actions_->invoke("ffd.foldover_overlay")) return fail(__LINE__);
    if (playback_only) {
        qInfo("Native FFD foldover playback presented normal, inverted and collapsed states");
        return true;
    }
    // At full strength this affine maps every FFD input to y=20. Rotation
    // around the two selected vertices' centroid requires different y values,
    // so the stack Jacobian has rank one and cannot reach either target.
    auto singular_mesh = std::get<MeshDefinition>(original_mesh->rig);
    singular_mesh.stack[1].affine.linear.m11 = 0;
    const auto await_singular_exposure = [&](bool exposed) {
        QEventLoop loop;
        QTimer poll;
        connect(&poll, &QTimer::timeout, &loop, [&] {
            if (isExposed() == exposed) loop.quit();
        });
        if (isExposed() != exposed) {
            poll.start(10);
            QTimer::singleShot(1000, &loop, &QEventLoop::quit);
            loop.exec();
        }
        return isExposed() == exposed;
    };
    const auto singular_revision = document().revision();
    if (!isExposed()) return fail(__LINE__);
    hide();
    const bool singular_hidden = await_singular_exposure(false);
    const auto updated_singular = singular_hidden && bool(document().execute(UpdateRig{ids[3], singular_mesh}));
    qInfo() << "FFD singular UpdateRig" << updated_singular
            << "before/after revision" << singular_revision << document().revision()
            << "active/exposed" << isActive() << isExposed();
    const bool singular_panel_current = updated_singular &&
        deformation_animation_->exercise_wait_for_document_revision();
    deformation_animation_->trace_ffd_cold_state("singular stack panel revision wait");
    const bool singular_still_hidden = !isExposed();
    const bool singular_revision_advanced = document().revision() == singular_revision + 1;
    show();
    const bool singular_restored = await_singular_exposure(true);
    if (!singular_hidden || !updated_singular || !singular_panel_current || !singular_still_hidden ||
        !singular_revision_advanced || !singular_restored) {
        qWarning() << "FFD singular checks hidden/update/panel/still hidden/revision/restored"
                   << singular_hidden << updated_singular << singular_panel_current << singular_still_hidden
                   << singular_revision_advanced << singular_restored;
        return fail(__LINE__);
    }
    qInfo("FFD hidden viewport singular mesh edit synchronized panel revision");
    scene_.prepare();
    const auto* singular_item = mesh_item();
    if (!singular_item || singular_item->mesh->vertices.size() != 3) return fail(__LINE__);
    const std::array singular_expected{Vector2{-4, 20}, Vector2{-16, 20}, Vector2{10, 20}};
    for (std::uint32_t i = 0; i < singular_expected.size(); ++i) {
        const auto error = mesh_world(*singular_item, i) - singular_expected[i];
        if (std::hypot(error.x, error.y) > 0.002) return fail(__LINE__);
    }
    const auto collapsed_marks = foldover_marks();
    if (!fold_positions(singular_expected) ||
        !fold_capture(QStringLiteral("ffd-fold-collapsed.png"), {-10.0 / 3, 20}, true)) return fail(__LINE__);
    if (collapsed_marks[0] != 0 || collapsed_marks[1] == 0 ||
        !input_actions_->invoke("ffd.foldover_overlay") ||
        foldover_marks() != std::array<std::size_t, 2>{}) return fail(__LINE__);
    qInfo("Native FFD foldover diagnostics distinguished reflection, inversion and collapse");
    if (!input_actions_->invoke("animation.auto_key")) return fail(__LINE__);
    deformation_animation_->stage_inspector_values(pending_bone);
    if (!unrelated_pending() || !input_actions_->invoke("animation.auto_key") ||
        !check_step(unchanged_transform("ffd.rotate", FfdRejection::stack), "rank-one stack rejection"))
        return fail(__LINE__);
    QFile preserved_source(path);
    if (!preserved_source.open(QIODevice::ReadOnly) ||
        preserved_source.readAll() != QByteArray::fromStdString(*serialized) || !open_project(path) ||
        !restore_transform_context()) return fail(__LINE__);
    qInfo("Native FFD hard-selection registered Undo/Redo, identity, pivot and unstable stack rejection verified");
    if (!input_actions_->invoke("ffd.translate")) return fail(__LINE__);
    qInfo("Native FFD hard-selection world targets and invalid release verified");
    // Rest-space distance between the two bound vertices is 8. With radius
    // 16 and linear falloff the other two vertices get half influence.
    enum class SoftRelease { regular, identity, invalid_scale, rank_one_neighbor, sheared_stack };
    struct SoftTransformCase {
        const char* action;
        const char* artifact_name;
        Vector2 pointer_arm;
        Vector2 neighbor;
        Vector2 third;
    };
    const auto soft_translate = [&](bool manual, const std::function<bool()>& interrupt = {},
                                    SoftRelease release = SoftRelease::regular, bool replace_context = false,
                                    bool preserve_pending_context = true, double zoom = 26,
                                    const SoftTransformCase* transform_case = nullptr) {
        if (((release == SoftRelease::regular || release == SoftRelease::identity ||
              release == SoftRelease::invalid_scale) && !restore_transform_context()) ||
            !input_actions_->invoke("ffd.translate")) return fail(__LINE__);
        const auto singular = release == SoftRelease::rank_one_neighbor;
        const auto sheared = release == SoftRelease::sheared_stack;
        const bool test_pending = !interrupt;
        if (test_pending) {
            if (!input_actions_->invoke("animation.auto_key")) return fail(__LINE__);
            deformation_animation_->stage_inspector_values(pending_bone);
            if (!unrelated_pending() || (!manual && !input_actions_->invoke("animation.auto_key"))) return fail(__LINE__);
        }
        const auto prior_pending = deformation_animation_->exercise_pending_snapshot();
        const auto previous_radius = std::exchange(ffd_soft_radius_, 16);
        const auto previous_exponent = std::exchange(ffd_soft_exponent_, 1);
        const auto clip_before = document().object(ids[8]);
        const auto history_before = document().history_usage();
        const auto rev = document().revision();
        const auto original_bytes = ProjectFormat::encode(document());
        const auto original_dirty = document().dirty();
        camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
        camera_.zoom = zoom;
        camera_.center = {-5, 16};
        framed_ = true;
        const auto send = [&](QEvent::Type event_type, Vector2 world, Qt::MouseButton button, Qt::MouseButtons buttons) {
            const auto local = camera_.screen(world);
            if (local.x < 1 || local.y < 1 || local.x >= width() || local.y >= height()) return fail(__LINE__);
            const QPointF point{local.x, local.y};
            QMouseEvent event(event_type, point, point, button, buttons, {});
            QCoreApplication::sendEvent(this, &event);
            return true;
        };
        const Vector2 start = sheared ? Vector2{-4.5, 17} : Vector2{-4, 17};
        Vector2 target = transform_case ? start + transform_case->pointer_arm * (1 / camera_.zoom) :
            sheared ? Vector2{-6.5, 17} : Vector2{0, 15};
        const auto margin = 12 / camera_.zoom;
        const auto first_corner = start + Vector2{-margin, margin};
        const auto last_corner = start + Vector2{margin, -margin};
        if (!send(QEvent::MouseButtonPress, first_corner, Qt::LeftButton, Qt::LeftButton) ||
            !send(QEvent::MouseMove, last_corner, Qt::NoButton, Qt::LeftButton) ||
            !send(QEvent::MouseButtonRelease, last_corner, Qt::LeftButton, Qt::NoButton) ||
            mesh_selection_.size() != 1) return fail(__LINE__);
        if (singular && !transform_case) {
            if (!send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton) ||
                !send(QEvent::MouseMove, target, Qt::NoButton, Qt::LeftButton) ||
                !mesh_gesture_ || mesh_gesture_->vertices.size() != 1 ||
                mesh_gesture_->staged_positions.size() != 1 || !scene_.has_mesh_preview()) return fail(__LINE__);
            const auto* hard = mesh_item();
            if (!hard || std::hypot(mesh_world(*hard, 0).x - target.x, mesh_world(*hard, 0).y - target.y) > 0.002)
                return fail(__LINE__);
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
            QCoreApplication::sendEvent(this, &escape);
            if (mesh_gesture_ || scene_.has_mesh_preview() ||
                !send(QEvent::MouseButtonRelease, target, Qt::LeftButton, Qt::NoButton)) return fail(__LINE__);
        }
        auto press = transform_case ? start + Vector2{3 / camera_.zoom, 0} : start;
        if (transform_case) {
            const auto* item = mesh_item();
            if (!item) return fail(__LINE__);
            const auto seed = mesh_world(*item, 0);
            const auto error = seed - start;
            if (std::hypot(error.x, error.y) > 0.002) {
                qWarning() << "Soft FFD seed mismatch" << "expected" << start.x << start.y
                           << "actual" << seed.x << seed.y;
                return fail(__LINE__);
            }
            // Anchor the short pointer arms to the evaluated seed. A residual
            // from an earlier solve is small in world units but large relative
            // to the arm and would change the angle actually sent to the editor.
            const bool vertical_scale = QStringView(u"ffd.scale_y") == QString::fromUtf8(transform_case->action);
            const auto arm = 3 / camera_.zoom;
            press = seed + (vertical_scale ? Vector2{0, arm} : Vector2{arm, 0});
            target = seed + transform_case->pointer_arm * (1 / camera_.zoom);
            qInfo() << "FFD soft transform pointer seed" << seed.x << seed.y
                    << "oracle" << start.x << start.y << "press" << press.x << press.y
                    << "target" << target.x << target.y;
        }
        if ((transform_case && !input_actions_->invoke(transform_case->action)) ||
            !input_actions_->invoke("ffd.soft.toggle") ||
            !send(QEvent::MouseButtonPress, press, Qt::LeftButton, Qt::LeftButton) ||
            (transform_case && !send(QEvent::MouseMove, start + Vector2{2, 1}, Qt::NoButton, Qt::LeftButton)) ||
            !send(QEvent::MouseMove, target, Qt::NoButton, Qt::LeftButton) ||
            !mesh_gesture_ || !mesh_gesture_->soft || mesh_gesture_->vertices.size() != 3 ||
            mesh_selection_.size() != 1 || mesh_gesture_->vertices[0].influence != 1 ||
            mesh_gesture_->vertices[1].influence != 0.5 || mesh_gesture_->vertices[2].influence != 0.5 || document().revision() != rev ||
            (transform_case && std::hypot(mesh_gesture_->pivot.x - start.x, mesh_gesture_->pivot.y - start.y) > 0.002))
            return fail(__LINE__);
        if (sheared) {
                const std::array expected{transform_case ? start : Vector2{-6.5, 17},
                    transform_case ? transform_case->neighbor : Vector2{-18, 14},
                    transform_case ? transform_case->third : Vector2{13, 44}};
                const auto* preview = mesh_item();
                if (!preview || mesh_gesture_->staged_positions.size() != 3 || !scene_.has_mesh_preview())
                    return fail(__LINE__);
                const auto mesh_record = document().object(ids[3]);
                if (!mesh_record) return fail(__LINE__);
                const auto& authored = std::get<MeshDefinition>(mesh_record->rig).vertices;
                for (std::uint32_t index = 0; index < expected.size(); ++index) {
                    const auto actual = mesh_world(*preview, index);
                    const auto error = actual - expected[index];
                    const auto id = authored[index].id;
                    qInfo() << "FFD sheared preview" << "vertex" << id.scope << id.sequence
                            << "expected" << expected[index].x << expected[index].y
                            << "actual" << actual.x << actual.y << "error" << std::hypot(error.x, error.y);
                    if (std::hypot(error.x, error.y) > 0.002) return fail(__LINE__);
                }
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
            QCoreApplication::sendEvent(this, &escape);
        }
        if (singular || sheared || release == SoftRelease::identity || release == SoftRelease::invalid_scale) {
            if (singular && (!mesh_gesture_->staged_positions.empty() || scene_.has_mesh_preview())) {
                return fail(__LINE__);
            }
            if ((release == SoftRelease::identity || release == SoftRelease::invalid_scale) &&
                (mesh_gesture_->staged_positions.size() != 3 || !scene_.has_mesh_preview()))
                return fail(__LINE__);
            const Vector2 destination = release == SoftRelease::identity ? (transform_case ? press : start) :
                release == SoftRelease::invalid_scale ? mesh_gesture_->pivot : target;
            const auto screen = camera_.screen(destination);
            qInfo() << "FFD rejection release expected world" << destination.x << destination.y
                    << "screen" << screen.x << screen.y << "viewport" << width() << height();
            if (!send(QEvent::MouseButtonRelease, destination, Qt::LeftButton, Qt::NoButton))
                return fail(__LINE__);
            const auto after = ProjectFormat::encode(document());
            const auto history = document().history_usage();
            qInfo() << "FFD after release" << mesh_edit_message_ << "gesture" << bool(mesh_gesture_)
                    << "preview" << scene_.has_mesh_preview() << "revision" << rev << document().revision()
                    << "dirty" << original_dirty << document().dirty()
                    << "undo" << history_before.undo_entries << history.undo_entries
                    << "redo" << history_before.redo_entries << history.redo_entries
                    << "bytes equal" << (original_bytes && after && *original_bytes == *after);
            if ((singular && mesh_edit_message_ != QStringLiteral("Mesh drag stopped at the last stable deformation solution")) ||
                (release == SoftRelease::invalid_scale &&
                 mesh_edit_message_ != QStringLiteral("FFD transform has an unstable pointer position")))
                return fail(__LINE__);
            ffd_soft_radius_ = previous_radius;
            ffd_soft_exponent_ = previous_exponent;
            return original_bytes && after && *original_bytes == *after && !mesh_gesture_ && !scene_.has_mesh_preview() &&
                document().revision() == rev && document().dirty() == original_dirty &&
                deformation_animation_->exercise_pending_snapshot() == prior_pending &&
                history.undo_entries == history_before.undo_entries && history.redo_entries == history_before.redo_entries &&
                input_actions_->invoke("ffd.soft.toggle");
        }
        const std::array positions{transform_case ? start : Vector2{0, 15},
            transform_case ? transform_case->neighbor : Vector2{-14, 13},
            transform_case ? transform_case->third : Vector2{12, 43}};
        const auto matches = [&] {
            scene_.prepare();
            const auto* item = mesh_item();
            if (!item || item->mesh->vertices.size() != positions.size()) return fail(__LINE__);
            const auto matches_vertex = [&](std::size_t index, Vector2 actual, const char* backend) {
                const auto expected = positions[index];
                const auto error = actual - expected;
                if (std::hypot(error.x, error.y) <= 0.002) return true;
                qWarning() << "Soft FFD world mismatch" << backend << "vertex index" << index
                           << "expected" << expected.x << expected.y << "actual" << actual.x << actual.y;
                return fail(__LINE__);
            };
            for (std::uint32_t index = 0; index < positions.size(); ++index)
                if (!matches_vertex(index, mesh_world(*item, index), "CPU")) return false;
            if (gpu_deformation_ && !interrupt) {
                const auto gpu = renderer_ ? renderer_->verify_skin_positions(*item) : std::nullopt;
                if (!gpu || gpu->size() != positions.size()) return fail(__LINE__);
                for (std::size_t index = 0; index < positions.size(); ++index)
                    if (!matches_vertex(index, (*gpu)[index], "GPU")) return false;
            }
            return true;
        };
        const auto influence_overlay = [&](bool expected) {
            auto frame = std::exchange(geometry_, {});
            draw_mesh_edit();
            constexpr render::Color marker{0.25f, 0.8f, 1, 0.675f};
            std::size_t count = 0;
            for (const auto& vertex : geometry_.vertices) {
                if (vertex.color != marker) continue;
                const auto distance = std::min(std::hypot(vertex.x - positions[1].x, vertex.y - positions[1].y),
                                               std::hypot(vertex.x - positions[2].x, vertex.y - positions[2].y));
                if (distance < 3.4 / camera_.zoom || distance > 5.6 / camera_.zoom) {
                    geometry_ = std::move(frame);
                    return fail(__LINE__);
                }
                ++count;
            }
            geometry_ = std::move(frame);
            return (count != 0) == expected;
        };
        const auto capture_influence = [&](const QString& file) {
            QEventLoop loop;
            auto delivered = std::make_shared<bool>(false);
            capture(file, [guard = QPointer(&loop), delivered](bool success) {
                *delivered = success;
                if (guard) guard->quit();
            });
            QTimer::singleShot(2000, &loop, &QEventLoop::quit);
            loop.exec();
            QFile png(file);
            if (!*delivered || !png.open(QIODevice::ReadOnly))
                return std::shared_ptr<const render::Image>{};
            const auto pixels = png.readAll();
            return render::decode_png({reinterpret_cast<const std::uint8_t*>(pixels.constData()),
                                       static_cast<std::size_t>(pixels.size())});
        };
        if (!matches() || !influence_overlay(true)) return fail(__LINE__);
        if (interrupt) {
            const auto pending_before_interrupt = deformation_animation_->exercise_pending_snapshot();
            if (!interrupt()) return fail(__LINE__);
            const auto pending_before_release = deformation_animation_->exercise_pending_snapshot();
            if (preserve_pending_context && !replace_context && pending_before_interrupt != pending_before_release)
                return fail(__LINE__);
            const auto bytes_before = ProjectFormat::encode(document());
            const auto dirty_before = document().dirty();
            const auto revision_before = document().revision();
            const auto history_before_release = document().history_usage();
            if (!replace_context && (!original_bytes || !bytes_before || *original_bytes != *bytes_before ||
                dirty_before != original_dirty || revision_before != rev ||
                history_before_release.undo_entries != history_before.undo_entries ||
                history_before_release.redo_entries != history_before.redo_entries)) return fail(__LINE__);
            if (!send(QEvent::MouseButtonRelease, target, Qt::LeftButton, Qt::NoButton)) return fail(__LINE__);
            const auto after = ProjectFormat::encode(document());
            const auto history = document().history_usage();
            ffd_soft_radius_ = previous_radius;
            ffd_soft_exponent_ = previous_exponent;
            return bytes_before && after && *bytes_before == *after && !mesh_gesture_ &&
                !scene_.has_mesh_preview() && influence_overlay(false) &&
                deformation_animation_->exercise_pending_snapshot() == pending_before_release &&
                document().revision() == revision_before &&
                document().dirty() == dirty_before && history.undo_entries == history_before_release.undo_entries &&
                history.redo_entries == history_before_release.redo_entries;
        }
        const auto overlay_path = artifact.isEmpty() ? QDir(files.path()) : QFileInfo(artifact).absoluteDir();
        const auto preview_frame = manual ? nullptr :
            capture_influence(overlay_path.filePath("ffd-soft-preview.png"));
        if (!manual && !preview_frame) return fail(__LINE__);
        if (!send(QEvent::MouseButtonRelease, target, Qt::LeftButton, Qt::NoButton) ||
            mesh_gesture_ || !unrelated_pending()) return fail(__LINE__);
        if (manual) {
            if (document().revision() != rev || document().object(ids[8]) != clip_before ||
                document().history_usage().undo_entries != history_before.undo_entries ||
                document().history_usage().redo_entries != history_before.redo_entries ||
                (!transform_case &&
                 (!deformation_animation_->exercise_ffd_pending(ids[6], AnimationChannel::ffd_x, 5) ||
                  !deformation_animation_->exercise_ffd_pending(ids[6], AnimationChannel::ffd_y, -5.0 / 3) ||
                  !deformation_animation_->exercise_ffd_pending(ids[7], AnimationChannel::ffd_x, 4) ||
                  !deformation_animation_->exercise_ffd_pending(ids[7], AnimationChannel::ffd_y, -7.0 / 3))) ||
                (transform_case &&
                 (!deformation_animation_->exercise_ffd_pending(ids[7], AnimationChannel::ffd_x,
                      (-6 - positions[1].x) / 2) ||
                  !deformation_animation_->exercise_ffd_pending(ids[7], AnimationChannel::ffd_y,
                      (positions[1].y - 20) / 3))) ||
                !input_actions_->invoke("animation.key_edited") || unrelated_pending()) return fail(__LINE__);
        }
        if (document().revision() != rev + 1 ||
            document().history_usage().undo_entries != history_before.undo_entries + 1 ||
            document().history_usage().redo_entries != 0 ||
            document().object(ids[3]) != original_mesh || document().object(ids[6]) != original_binding ||
            document().object(ids[7]) != other_binding || document().object(ids[9]) != unrelated ||
            document().object(ids[10]) != actor || document().object(ids[11]) != peer ||
            !deformation_animation_->exercise_wait_for_document_revision() || !matches()) return fail(__LINE__);
        if (!manual) {
            const auto committed_frame = capture_influence(overlay_path.filePath("ffd-soft-committed.png"));
            if (!committed_frame || committed_frame->width != preview_frame->width ||
                committed_frame->height != preview_frame->height) return fail(__LINE__);
            const auto center = camera_.screen(positions[1]);
            const auto scale = devicePixelRatio();
            const auto left = static_cast<int>(std::floor((center.x - 5.5) * scale));
            const auto right = static_cast<int>(std::ceil((center.x - 3.5) * scale));
            const auto top = static_cast<int>(std::floor((center.y - 2) * scale));
            const auto bottom = static_cast<int>(std::ceil((center.y + 2) * scale));
            if (left < 0 || top < 0 || right >= static_cast<int>(committed_frame->width) ||
                bottom >= static_cast<int>(committed_frame->height)) return fail(__LINE__);
            int cyan_gain = 0;
            for (int y = top; y <= bottom; ++y) {
                for (int x = left; x <= right; ++x) {
                    const auto pixel = 4 * (static_cast<std::size_t>(y) * committed_frame->width +
                                            static_cast<std::size_t>(x));
                    const auto cyan = [pixel](const render::Image& frame) {
                        return std::min(frame.rgba[pixel + 1], frame.rgba[pixel + 2]) - frame.rgba[pixel];
                    };
                    cyan_gain = std::max(cyan_gain, cyan(*preview_frame) - cyan(*committed_frame));
                }
            }
            qInfo() << "FFD soft evaluated influence framebuffer cyan gain" << cyan_gain;
            if (cyan_gain < 20 || !influence_overlay(false)) return fail(__LINE__);
        }
        const auto* soft_name = transform_case ? transform_case->artifact_name : "ffd-soft.dynamo";
        if (!manual && soft_name && !artifact.isEmpty() &&
            !ProjectFormat::save(document(), fixture_path(QFileInfo(artifact).absoluteDir().filePath(soft_name))))
            return fail(__LINE__);
        const auto committed_clip = document().object(ids[8]);
        if (transform_case) {
            if (!clip_before || !committed_clip) return fail(__LINE__);
            auto authored_clip = std::get<AnimationDefinition>(committed_clip->rig);
            const auto& previous_clip = std::get<AnimationDefinition>(clip_before->rig);
            for (const auto& [point, channel, expected] : std::array{
                     std::tuple{ids[7], AnimationChannel::ffd_x, (-6 - positions[1].x) / 2},
                     std::tuple{ids[7], AnimationChannel::ffd_y, (positions[1].y - 20) / 3},
                     std::tuple{ids[12], AnimationChannel::ffd_x, (10 - positions[2].x) / 2},
                     std::tuple{ids[12], AnimationChannel::ffd_y, (positions[2].y - 44) / 3}}) {
                const auto matching = [&](const auto& track) { return track.target == point && track.channel == channel; };
                const auto track = std::ranges::find_if(authored_clip.tracks, matching);
                const auto old_track = std::ranges::find_if(previous_clip.tracks, matching);
                if (track == authored_clip.tracks.end() || old_track == previous_clip.tracks.end()) return fail(__LINE__);
                const auto key = std::ranges::find(track->keys, 48000, &AnimationKey::time);
                const auto old_key = std::ranges::find(old_track->keys, 48000, &AnimationKey::time);
                if (key == track->keys.end() || old_key == old_track->keys.end() ||
                    std::abs(std::get<double>(key->value) - expected) > 0.002) return fail(__LINE__);
                key->value = old_key->value;
            }
            if (authored_clip != previous_clip) return fail(__LINE__);
        }
        const auto history_check = [&](const char* predicate, bool passed) {
            if (transform_case || !passed) {
                const auto history = document().history_usage();
                qInfo() << "FFD history checkpoint" << (transform_case ? transform_case->action : "ffd.translate")
                        << predicate << passed << "base revision" << rev << "document revision" << document().revision()
                        << "undo/redo" << history.undo_entries << history.redo_entries
                        << "application" << QGuiApplication::applicationState()
                        << "active/exposed" << isActive() << isExposed();
            }
            return passed;
        };
        const auto undo_and_check_panel = [&] {
            return history_check("Undo dispatch", input_actions_->invoke("history.undo")) &&
                history_check("Undo record", document().object(ids[8]) == clip_before) &&
                history_check("Undo panel revision", deformation_animation_->exercise_wait_for_document_revision());
        };
        const bool test_hidden_undo = transform_case && !manual &&
            QStringView(u"ffd.scale") == QString::fromUtf8(transform_case->action);
        if (test_hidden_undo) {
            const auto await_exposure = [&](bool exposed) {
                QEventLoop loop;
                QTimer poll;
                connect(&poll, &QTimer::timeout, &loop, [&] {
                    if (isExposed() == exposed) loop.quit();
                });
                if (isExposed() != exposed) {
                    poll.start(10);
                    QTimer::singleShot(1000, &loop, &QEventLoop::quit);
                    loop.exec();
                }
                return isExposed() == exposed;
            };
            if (!history_check("initial Scale exposure", isExposed())) return fail(__LINE__);
            const auto before_undo = document().revision();
            hide();
            const bool hidden_undo = history_check("Scale exposure withdrawn", await_exposure(false)) &&
                undo_and_check_panel() &&
                history_check("Scale remains unexposed", !isVisible() && !isExposed()) &&
                history_check("hidden Undo advanced revision", document().revision() == before_undo + 1) &&
                history_check("hidden Undo history depths",
                    document().history_usage().undo_entries == history_before.undo_entries &&
                    document().history_usage().redo_entries == 1);
            show();
            const bool restored = history_check("Scale exposure restored", await_exposure(true));
            if (!hidden_undo || !restored) return fail(__LINE__);
            qInfo("Native FFD Scale hidden viewport Undo panel revision verified");
        } else if (!undo_and_check_panel()) {
            return fail(__LINE__);
        }
        if (!history_check("Redo dispatch", input_actions_->invoke("history.redo")) ||
            !history_check("Redo record", document().object(ids[8]) == committed_clip) ||
            !history_check("Redo panel revision", deformation_animation_->exercise_wait_for_document_revision()) ||
            !history_check("Redo positions", matches()) ||
            !history_check("final Undo dispatch", input_actions_->invoke("history.undo")) ||
            !history_check("final Undo record", document().object(ids[8]) == clip_before) ||
            !history_check("final Undo panel revision", deformation_animation_->exercise_wait_for_document_revision()) ||
            !history_check("soft toggle dispatch", input_actions_->invoke("ffd.soft.toggle")) ||
            (manual && !history_check("Auto Key dispatch", input_actions_->invoke("animation.auto_key")))) return fail(__LINE__);
        ffd_soft_radius_ = previous_radius;
        ffd_soft_exponent_ = previous_exponent;
        return restore_transform_context();
    };
    for (std::size_t index = 0; index < changes.size(); ++index) {
        constexpr std::array labels{"soft Escape", "soft selection", "soft actor", "soft tool", "soft mode",
                                    "soft playhead", "soft clip", "soft topology", "soft session", "soft FocusOut"};
        const bool same_pending_context = index != 2 && index != 4 && index != 5 && index != 6;
        if (!check_step(soft_translate(false, changes[index], SoftRelease::regular, index == 7 || index == 8,
                                      same_pending_context), labels[index]) ||
            (index == 7 && !input_actions_->invoke("history.undo")) ||
            !restore_transform_context() || !input_actions_->invoke("ffd.translate") ||
            !input_actions_->invoke("ffd.soft.toggle")) return fail(__LINE__);
    }
    const auto settings_change = [&](const char* action, double Viewport::*field, double value) {
        bool accepted = false;
        QTimer dialog_delivery;
        dialog_delivery.setSingleShot(true);
        connect(&dialog_delivery, &QTimer::timeout, this, [&] {
            if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
                dialog->setDoubleValue(value);
                dialog->accept();
                accepted = true;
            }
        });
        dialog_delivery.start(0);
        return input_actions_->invoke(action) && accepted && this->*field == value && !mesh_gesture_;
    };
    if (!check_step(soft_translate(false, [&] { return input_actions_->invoke("ffd.soft.toggle"); }),
                    "soft toggle cancels captured gesture") ||
        !check_step(soft_translate(false, [&] { return settings_change("ffd.soft.radius", &Viewport::ffd_soft_radius_, 20); }),
                    "soft radius cancels captured gesture") ||
        !input_actions_->invoke("ffd.soft.toggle") ||
        !check_step(soft_translate(false, [&] { return settings_change("ffd.soft.exponent", &Viewport::ffd_soft_exponent_, 2); }),
                    "soft exponent cancels captured gesture") ||
        !input_actions_->invoke("ffd.soft.toggle")) return fail(__LINE__);
    Project consumer;
    const auto dependency = consumer.execute(RegisterAsset{"ffd.dynamo", {}});
    if (!dependency) return fail(__LINE__);
    // Pin the saved source revision, which excludes the preceding fixture history transactions.
    const auto pinned_source = ProjectFormat::load(fixture_path(path));
    if (!pinned_source) return fail(__LINE__);
    const CharacterDefinition saved_pin{.skeleton = ids[0],
        .external = ExternalRigPin{(*pinned_source)->id(), (*pinned_source)->revision()}};
    const auto linked = consumer.execute(CreateObject{"Pinned FFD Actor", {}, {},
        dependency->created_assets.front(), saved_pin});
    if (!linked) return fail(__LINE__);
    const auto consumer_path = files.filePath("consumer.dynamo");
    if (!ProjectFormat::save(consumer, fixture_path(consumer_path))) return fail(__LINE__);
    const auto open_pinned = [&] {
        if (!open_project(consumer_path)) return false;
        preview_character(linked->created_objects.front());
        scene_.prepare();
        return weight_source_record(ids[4]).has_value() &&
            std::ranges::any_of(scene_.items, [&](const auto& item) { return item.id == ids[4] && item.visible; });
    };
    if (!check_step(soft_translate(false, open_pinned, SoftRelease::regular, true),
                    "soft translate late release after switching to a pinned source") ||
        !open_project(path) || !restore_transform_context() ||
        !input_actions_->invoke("ffd.translate") || !input_actions_->invoke("ffd.soft.toggle"))
        return fail(__LINE__);
    const auto attachment_record = document().object(ids[4]);
    if (!attachment_record) return fail(__LINE__);
    const auto sibling_attachment = document().execute(CreateObject{"Soft sibling attachment",
        attachment_record->parent, attachment_record->local, attachment_record->asset, attachment_record->rig});
    if (!sibling_attachment || !deformation_animation_->exercise_wait_for_document_revision())
        return fail(__LINE__);
    const auto sibling_id = sibling_attachment->created_objects.front();
    if (!check_step(soft_translate(false, [&] {
            select_object(sibling_id);
            return selected_object() == sibling_id && mesh_attachment_ != ids[4] &&
                !mesh_gesture_ && !scene_.has_mesh_preview();
        }), "soft translate attachment selection interruption") ||
        !open_project(path) || !restore_transform_context() ||
        !input_actions_->invoke("ffd.translate") || !input_actions_->invoke("ffd.soft.toggle"))
        return fail(__LINE__);
    for (const double zoom : {13., 26.}) {
        if (!check_step(soft_translate(false, changes[0], SoftRelease::regular, false, true, zoom),
                        "soft translate unchanged world targets and overlay across zoom") ||
            !input_actions_->invoke("ffd.soft.toggle")) return fail(__LINE__);
    }
    if (!check_step(soft_translate(false, {}, SoftRelease::identity), "soft translate exact identity") ||
        !check_step(soft_translate(false), "soft translate weighted viewport Auto Key and Undo") ||
        !check_step(soft_translate(true), "soft translate manual pending channels and Key Edited") ||
        !open_project(path) || !restore_transform_context()) return fail(__LINE__);
    constexpr SoftTransformCase rotate{"ffd.rotate", "ffd-soft-rotate.dynamo", {0, 3}, {-8.5, 9.5}, {-10.5, 37.5}};
    constexpr SoftTransformCase reverse{"ffd.rotate", nullptr, {0, -3}, {-11.5, 21.5}, {16.5, 23.5}};
    constexpr SoftTransformCase scale{"ffd.scale", "ffd-soft-scale.dynamo", {6, 0}, {-22, 12.5}, {17, 57.5}};
    constexpr SoftTransformCase shrink{"ffd.scale", nullptr, {1.5, 0}, {-13, 14.75}, {6.5, 37.25}};
    // The seed uses identity skinning. The neighbor mixes identity and
    // reflection equally, eliminating only its world-space Y displacement.
    const auto reflection = document().execute(CreateObject{
        "Rank-one neighbor reflection", ids[0], {{1, 0, 0, -1}, {}}, {}, BoneDefinition{}});
    if (!reflection) return fail(__LINE__);
    const auto second_bone = reflection->created_objects.front();
    auto neighbor_mesh = std::get<MeshDefinition>(original_mesh->rig);
    neighbor_mesh.bones.push_back({second_bone, {}});
    neighbor_mesh.vertices[1].influences = {{ids[1], 0.5}, {second_bone, 0.5}};
    if (!document().execute(UpdateRig{ids[3], neighbor_mesh}) ||
        !deformation_animation_->exercise_wait_for_document_revision()) return fail(__LINE__);
    scene_.prepare();
    const auto* rank_one_mesh = mesh_item();
    if (!rank_one_mesh ||
        std::hypot(mesh_world(*rank_one_mesh, 0).x + 4, mesh_world(*rank_one_mesh, 0).y - 17) > 0.002 ||
        std::hypot(mesh_world(*rank_one_mesh, 1).x + 16, mesh_world(*rank_one_mesh, 1).y) > 0.002 ||
        !check_step(soft_translate(false, {}, SoftRelease::rank_one_neighbor), "soft translate atomic rank-one neighbor rejection") ||
        !check_step(soft_translate(false, {}, SoftRelease::rank_one_neighbor, false, true, 13, &rotate),
                    "soft rotate atomic rank-one neighbor rejection") ||
        !check_step(soft_translate(false, {}, SoftRelease::rank_one_neighbor, false, true, 13, &scale),
                    "soft scale atomic rank-one neighbor rejection") ||
        !open_project(path) || !restore_transform_context()) return fail(__LINE__);
    // Warp sampling uses authored rest positions. Its fixed contribution is
    // combined with FFD before the reflected, sheared affine.
    auto plateau_mesh = std::get<MeshDefinition>(original_mesh->rig);
    plateau_mesh.stack[1].affine.linear.m01 = 0.5;
    plateau_mesh.stack.insert(plateau_mesh.stack.begin() + 1, {4, DeformerKind::warp, true, 1, {}});
    const std::vector<ProjectCommand> plateau_commands{
        CreateObject{"Soft fixture Warp plateau", ids[3], {}, {}, WarpDefinition{{{14, -8}, {18, 8}, 2, 2}}},
        CreateObject{"Plateau lower right", rig_transaction_ref(0), {}, {}, WarpPointDefinition{1, 0, {-4, 0}}},
        CreateObject{"Plateau upper right", rig_transaction_ref(0), {}, {}, WarpPointDefinition{1, 1, {-4, 0}}},
        UpdateRig{ids[3], plateau_mesh}};
    if (!document().execute(plateau_commands) || !deformation_animation_->exercise_wait_for_document_revision())
        return fail(__LINE__);
    scene_.prepare();
    constexpr SoftTransformCase sheared_rotate{"ffd.rotate", nullptr, {0, 3}, {-9.25, 9.25}, {-8.75, 39.75}};
    if (!check_step(soft_translate(false, {}, SoftRelease::sheared_stack),
                    "soft translate sheared stack preview and Escape") ||
        !check_step(soft_translate(false, {}, SoftRelease::sheared_stack, false, true, 13, &sheared_rotate),
                    "soft rotate sheared stack preview and Escape") ||
        !open_project(path) || !restore_transform_context() ||
        !input_actions_->invoke("ffd.translate")) return fail(__LINE__);
    qInfo("Native FFD soft translate weighted viewport and Auto Key verified");
    // With the hard seed fixed at (-4,17), half of the neighbor's full
    // displacement lands at these independent world positions.
    for (const auto* transform_case : {&rotate, &reverse, &scale, &shrink}) {
        if (!check_step(soft_translate(!transform_case->artifact_name, {}, SoftRelease::regular,
                                       false, true, transform_case->artifact_name ? 13 : 26,
                                       transform_case), transform_case->action) ||
            !open_project(path) || !restore_transform_context()) return fail(__LINE__);
    }
    constexpr SoftTransformCase scale_x{"ffd.scale_x", nullptr, {6, 0}, {-22, 14}, {17, 44}};
    constexpr SoftTransformCase scale_y{"ffd.scale_y", nullptr, {0, 6}, {-16, 12.5}, {10, 57.5}};
    for (const auto* axis_case : {&scale_x, &scale_y}) {
        if (!check_step(soft_translate(false, {}, SoftRelease::regular, false, true, 26, axis_case),
                        axis_case->action) ||
            !open_project(path) || !restore_transform_context()) return fail(__LINE__);
    }
    qInfo("Native FFD soft world X/Y scale coordinates and history verified");
    const auto before_zero_radius = std::exchange(ffd_soft_radius_, 0);
    if (!input_actions_->invoke("ffd.soft.toggle") ||
        !check_step(transform_action("ffd.scale", {2, 18.5}, {Vector2{2, 18.5}, Vector2{-22, 12.5}}, false),
                    "zero-radius soft scale uses hard selection") ||
        !input_actions_->invoke("ffd.soft.toggle")) return fail(__LINE__);
    ffd_soft_radius_ = before_zero_radius;
    if (!open_project(path) || !restore_transform_context()) return fail(__LINE__);
    for (const auto* transform_case : {&rotate, &scale}) {
        if (!check_step(soft_translate(false, {}, SoftRelease::identity, false, true, 13, transform_case),
                        "soft rotate/scale identity after preview") ||
            !open_project(path) || !restore_transform_context()) return fail(__LINE__);
    }
    if (!check_step(soft_translate(false, {}, SoftRelease::invalid_scale, false, true, 13, &scale),
                    "soft scale invalid final lever after preview") ||
        !open_project(path) || !restore_transform_context()) return fail(__LINE__);
    for (std::size_t index = 0; index < changes.size(); ++index) {
        const bool same_pending_context = index != 2 && index != 4 && index != 5 && index != 6;
        const auto* transform_case = index % 2 ? &scale : &rotate;
        if (!check_step(soft_translate(false, changes[index], SoftRelease::regular, index == 7 || index == 8,
                                      same_pending_context, 13, transform_case), "soft rotate/scale interruption") ||
            !open_project(path) || !restore_transform_context() ||
            !input_actions_->invoke("ffd.soft.toggle")) return fail(__LINE__);
    }
    if (!check_step(soft_translate(false, [&] { return input_actions_->invoke("ffd.soft.toggle"); },
                                  SoftRelease::regular, false, true, 13, &rotate), "soft rotate toggle interruption") ||
        !check_step(soft_translate(false, [&] { return settings_change("ffd.soft.radius", &Viewport::ffd_soft_radius_, 20); },
                                  SoftRelease::regular, false, true, 13, &scale), "soft scale radius interruption") ||
        !input_actions_->invoke("ffd.soft.toggle") ||
        !check_step(soft_translate(false, [&] { return settings_change("ffd.soft.exponent", &Viewport::ffd_soft_exponent_, 2); },
                                  SoftRelease::regular, false, true, 13, &rotate), "soft rotate falloff interruption") ||
        !input_actions_->invoke("ffd.soft.toggle")) return fail(__LINE__);
    const auto scale_attachment = document().object(ids[4]);
    if (!scale_attachment) return fail(__LINE__);
    const auto scale_sibling = document().execute(CreateObject{"Soft scale sibling attachment",
        scale_attachment->parent, scale_attachment->local, scale_attachment->asset, scale_attachment->rig});
    if (!scale_sibling || !deformation_animation_->exercise_wait_for_document_revision()) return fail(__LINE__);
    const auto scale_sibling_id = scale_sibling->created_objects.front();
    if (!check_step(soft_translate(false, [&] {
            select_object(scale_sibling_id);
            return selected_object() == scale_sibling_id && mesh_attachment_ != ids[4] &&
                !mesh_gesture_ && !scene_.has_mesh_preview();
        }, SoftRelease::regular, false, true, 13, &scale), "soft scale attachment interruption") ||
        !open_project(path) || !restore_transform_context() ||
        !input_actions_->invoke("ffd.soft.toggle")) return fail(__LINE__);
    if (!check_step(soft_translate(false, open_pinned, SoftRelease::regular, true, false, 13, &scale),
                    "soft scale pinned session late release") ||
        !open_project(path) || !restore_transform_context() ||
        !input_actions_->invoke("ffd.translate") || !input_actions_->invoke("ffd.soft.toggle")) return fail(__LINE__);
    const auto multi_seed_rotate = [&] {
        scene_.prepare();
        camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
        camera_.center = {3, 30.5};
        camera_.zoom = 8;
        framed_ = true;
        const auto send = [&](QEvent::Type type, Vector2 world, Qt::MouseButton button, Qt::MouseButtons buttons,
                              Qt::KeyboardModifiers modifiers = {}) {
            const auto screen = camera_.screen(world);
            if (screen.x < 1 || screen.y < 1 || screen.x >= width() || screen.y >= height()) return false;
            const QPointF local{screen.x, screen.y};
            QMouseEvent event(type, local, local, button, buttons, modifiers);
            QCoreApplication::sendEvent(this, &event);
            return true;
        };
        const Vector2 first{-4, 17}, third_position{10, 44}, destination{16.5, 23.5};
        const auto press = [&](Vector2 point, Qt::KeyboardModifiers modifiers = {}) {
            return send(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton, modifiers);
        };
        const auto release = [&](Vector2 point) {
            return send(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton);
        };
        const auto before = ProjectFormat::encode(document());
        const auto pending = deformation_animation_->exercise_pending_snapshot();
        const auto revision = document().revision();
        const auto history = document().history_usage();
        const auto dirty = document().dirty();
        const auto radius = std::exchange(ffd_soft_radius_, 16);
        if (!press(first) || !release(first) || !press(third_position, input::primary_modifier()) ||
            !release(third_position) || mesh_selection_.size() != 2 || !input_actions_->invoke("ffd.rotate") ||
            !input_actions_->invoke("ffd.soft.toggle") || !press(first) ||
            !send(QEvent::MouseMove, destination, Qt::NoButton, Qt::LeftButton) || !mesh_gesture_ ||
            !mesh_gesture_->soft || mesh_gesture_->vertices.size() != 3 || !scene_.has_mesh_preview() ||
            std::hypot(mesh_gesture_->pivot.x - 3, mesh_gesture_->pivot.y - 30.5) > 0.002 ||
            mesh_gesture_->vertices[0].influence != 1 || mesh_gesture_->vertices[1].influence != 0.5 ||
            mesh_gesture_->vertices[2].influence != 1 || mesh_selection_.size() != 2)
            return false;
        constexpr std::array expected{Vector2{16.5, 23.5}, Vector2{1.75, 12.75}, Vector2{-10.5, 37.5}};
        const auto* evaluated = mesh_item();
        if (!evaluated) return false;
        for (std::uint32_t i = 0; i < expected.size(); ++i) {
            const auto error = mesh_world(*evaluated, i) - expected[i];
            if (std::hypot(error.x, error.y) > 0.002) return false;
        }
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
        QCoreApplication::sendEvent(this, &escape);
        if (!release(destination) || !input_actions_->invoke("ffd.soft.toggle")) return false;
        ffd_soft_radius_ = radius;
        const auto after = ProjectFormat::encode(document());
        return before && after && *before == *after && !mesh_gesture_ &&
            !scene_.has_mesh_preview() && deformation_animation_->exercise_pending_snapshot() == pending &&
            document().revision() == revision && document().dirty() == dirty &&
            document().history_usage().undo_entries == history.undo_entries &&
            document().history_usage().redo_entries == history.redo_entries;
    };
    if (!check_step(multi_seed_rotate(), "soft rotate fixed multi-seed centroid") ||
        !open_project(path) || !restore_transform_context() ||
        !input_actions_->invoke("ffd.translate")) return fail(__LINE__);
    qInfo("Native FFD soft rotate and uniform scale weighted targets and history verified");

    const auto exercise_reset = [&] {
        const auto original = document().object(ids[8]);
        if (!original) return fail(__LINE__);
        auto fixture = std::get<AnimationDefinition>(original->rig);
        const auto find_track = [&](auto& clip, ObjectId target, AnimationChannel channel) {
            return std::ranges::find_if(clip.tracks, [&](const auto& row) {
                return row.target == target && row.channel == channel;
            });
        };
        const auto existing = find_track(fixture, ids[6], AnimationChannel::ffd_x);
        const auto missing = find_track(fixture, ids[7], AnimationChannel::ffd_y);
        if (existing == fixture.tracks.end() || missing == fixture.tracks.end() ||
            existing->keys.empty() || missing->keys.empty() ||
            existing->keys.back().time != 48000 || missing->keys.back().time != 48000)
            return fail(__LINE__);
        existing->keys.back().interpolation = Interpolation::bezier;
        existing->keys.back().handles = {0.2, 0.1, 0.8, 0.9};
        missing->keys.back().time = 47000;
        fixture.last_identity = 40;
        if (!document().execute(UpdateRig{ids[8], fixture}) ||
            !deformation_animation_->exercise_wait_for_document_revision() ||
            !deformation_animation_->exercise_ffd_reopened_clip(ids[8])) return fail(__LINE__);
        const auto baseline_clip = document().object(ids[8]);
        if (!baseline_clip) return fail(__LINE__);
        const auto expected_clip = [&](std::uint64_t fresh_id) {
            auto expected = std::get<AnimationDefinition>(baseline_clip->rig);
            for (const auto& [binding, channel, value] : {
                     std::tuple{ids[6], AnimationChannel::ffd_x, 1.},
                     std::tuple{ids[6], AnimationChannel::ffd_y, 2.},
                     std::tuple{ids[7], AnimationChannel::ffd_x, -1.},
                     std::tuple{ids[7], AnimationChannel::ffd_y, 1.}}) {
                auto row = find_track(expected, binding, channel);
                if (row == expected.tracks.end() || row->keys.empty()) return std::optional<AnimationDefinition>{};
                if (row->keys.back().time == 48000) row->keys.back().value = value;
                else if (binding == ids[7] && channel == AnimationChannel::ffd_y)
                    row->keys.push_back(AnimationKey{fresh_id, 48000, value});
                else return std::optional<AnimationDefinition>{};
            }
            expected.last_identity = fresh_id;
            return std::optional{expected};
        };
        const auto matches_clip = [&](const std::optional<AnimationDefinition>& expected) {
            const auto actual = document().object(ids[8]);
            return expected && actual && std::get<AnimationDefinition>(actual->rig) == *expected;
        };
        const auto manual_expected = expected_clip(41);
        const auto baseline_revision = document().revision();
        const auto baseline_history = document().history_usage();
        const auto baseline_dirty = document().dirty();
        const auto baseline_bytes = ProjectFormat::encode(document());
        const auto unchanged = [&] {
            const auto history = document().history_usage();
            const auto current_bytes = ProjectFormat::encode(document());
            return baseline_bytes && current_bytes && *current_bytes == *baseline_bytes &&
                document().revision() == baseline_revision && document().dirty() == baseline_dirty &&
                history.undo_entries == baseline_history.undo_entries && history.redo_entries == baseline_history.redo_entries;
        };
        constexpr std::array setup{Vector2{1, 2}, Vector2{-1, 1}};
        if (!mesh_selection_.empty() || !unchanged()) return fail(__LINE__);
        if (!drag({-4, -3}, true) || !status().contains(QStringLiteral("FFD Actor")) ||
            !status().contains(QStringLiteral("FFD Peer")) || !input_actions_->invoke("animation.auto_key"))
            return fail(__LINE__);
        deformation_animation_->stage_inspector_values(pending_bone);
        const auto pending = deformation_animation_->exercise_pending_snapshot();
        // Reset brings back the whole mesh, so it needs no selected point.
        mesh_selection_.clear();
        if (!input_actions_->invoke("ffd.reset_to_setup") || !unchanged() ||
            !deformation_animation_->exercise_ffd_pending(ids[12], AnimationChannel::ffd_x, 0) ||
            !deformation_animation_->exercise_ffd_pending(ids[6], AnimationChannel::ffd_x, 1) ||
            !deformation_animation_->exercise_ffd_pending(ids[6], AnimationChannel::ffd_y, 2) ||
            !deformation_animation_->exercise_ffd_pending(ids[7], AnimationChannel::ffd_x, -1) ||
            !deformation_animation_->exercise_ffd_pending(ids[7], AnimationChannel::ffd_y, 1) ||
            !deformation_animation_->exercise_ffd_pending(ids[1], AnimationChannel::translation_x, 0) ||
            !evaluate(setup) || !input_actions_->invoke("animation.key_edited") ||
            document().revision() != baseline_revision + 1 ||
            document().history_usage().undo_entries != baseline_history.undo_entries + 1 ||
            !evaluate(setup)) return fail(__LINE__);
        const auto keyed = document().object(ids[8]);
        if (!matches_clip(manual_expected) || !input_actions_->invoke("history.undo") ||
            document().object(ids[8]) != baseline_clip || !input_actions_->invoke("history.redo") ||
            document().object(ids[8]) != keyed || !evaluate(setup) ||
            !input_actions_->invoke("history.undo") || document().object(ids[8]) != baseline_clip)
            return fail(__LINE__);
        deformation_animation_->stage_inspector_values(pending_bone);
        if (deformation_animation_->exercise_pending_snapshot() != pending ||
            !input_actions_->invoke("animation.auto_key")) return fail(__LINE__);
        const auto revision = document().revision();
        const auto auto_expected = expected_clip(42);
        const auto before_auto_history = document().history_usage();
        if (!input_actions_->invoke("ffd.reset_to_setup") || document().revision() != revision + 1 ||
            document().history_usage().undo_entries != before_auto_history.undo_entries + 1 ||
            document().history_usage().redo_entries != 0 ||
            deformation_animation_->exercise_pending_snapshot() != pending ||
            !matches_clip(auto_expected) || !evaluate(setup)) return fail(__LINE__);
        const auto auto_bytes = ProjectFormat::encode(document());
        const auto auto_dirty = document().dirty();
        const auto auto_history = document().history_usage();
        if (!input_actions_->invoke("ffd.reset_to_setup")) return fail(__LINE__);
        const auto noop_bytes = ProjectFormat::encode(document());
        if (!auto_bytes || !noop_bytes || *auto_bytes != *noop_bytes ||
            document().revision() != revision + 1 || document().dirty() != auto_dirty ||
            document().history_usage().undo_entries != auto_history.undo_entries ||
            document().history_usage().redo_entries != auto_history.redo_entries ||
            deformation_animation_->exercise_pending_snapshot() != pending) return fail(__LINE__);
        if (gpu_deformation_) {
            const auto* item = mesh_item();
            const auto gpu = item && renderer_ ? renderer_->verify_skin_positions(*item) : std::nullopt;
            constexpr std::array expected{Vector2{8, 26}, Vector2{-4, 23}, Vector2{10, 44}};
            if (!gpu || gpu->size() != expected.size()) return fail(__LINE__);
            for (std::size_t index = 0; index < expected.size(); ++index) {
                const auto error = (*gpu)[index] - expected[index];
                if (std::hypot(error.x, error.y) > 0.002) return fail(__LINE__);
            }
        }
        if (!artifact.isEmpty() && !ProjectFormat::save(document(), fixture_path(
                QFileInfo(artifact).absoluteDir().filePath("ffd-reset.dynamo")))) return fail(__LINE__);
        if (!input_actions_->invoke("animation.auto_key")) return fail(__LINE__);
        const std::array one_axis{AnimationPreviewValue{ids[6], AnimationChannel::ffd_x, 3}};
        deformation_animation_->stage_deformation(one_axis, true);
        if (!input_actions_->invoke("ffd.reset_to_setup") || document().revision() != revision + 1 ||
            !deformation_animation_->exercise_ffd_pending(ids[6], AnimationChannel::ffd_x, 1) ||
            deformation_animation_->exercise_pending_snapshot().second.size() != pending.second.size() + 6)
            return fail(__LINE__);
        // The two unkeyed changes are newer than the Auto Key edit, so Undo takes them back first.
        for (int step = 0; step < 2; ++step)
            if (!can_step_pose(false) || !input_actions_->invoke("history.undo") ||
                document().revision() != revision + 1) return fail(__LINE__);
        if (deformation_animation_->exercise_pending_snapshot() != pending || can_step_pose(false)) return fail(__LINE__);
        if (!input_actions_->invoke("history.undo") || document().object(ids[8]) != baseline_clip ||
            document().history_usage().undo_entries != before_auto_history.undo_entries ||
            document().history_usage().redo_entries != 1 ||
            !deformation_animation_->exercise_wait_for_document_revision() ||
            !input_actions_->invoke("history.redo") || !matches_clip(auto_expected) ||
            document().history_usage().undo_entries != before_auto_history.undo_entries + 1 ||
            document().history_usage().redo_entries != 0 ||
            !deformation_animation_->exercise_wait_for_document_revision() || !evaluate(setup))
            return fail(__LINE__);
        // Restore the Auto Key state expected by the following pose paste fixture.
        if (!input_actions_->invoke("animation.auto_key") ||
            !open_project(path) || !restore_transform_context() || !input_actions_->invoke("animation.mode") ||
            deformation_animation_->is_animating() || !drag({-1, -1}, true)) return fail(__LINE__);
        const auto first = document().object(ids[6]);
        const auto second = document().object(ids[7]);
        const auto clip = document().object(ids[8]);
        const auto setup_revision = document().revision();
        const auto setup_history = document().history_usage();
        if (!input_actions_->invoke("ffd.clear_offsets") || document().revision() != setup_revision + 1 ||
            document().history_usage().undo_entries != setup_history.undo_entries + 1 ||
            document().object(ids[8]) != clip || document().object(ids[3]) != original_mesh ||
            !evaluate({Vector2{}, Vector2{}})) return fail(__LINE__);
        const auto cleared_first = document().object(ids[6]);
        const auto cleared_second = document().object(ids[7]);
        if (!cleared_first || !cleared_second ||
            std::get<FfdVertexDefinition>(cleared_first->rig).offset != Vector2{} ||
            std::get<FfdVertexDefinition>(cleared_second->rig).offset != Vector2{}) return fail(__LINE__);
        const auto cleared_bytes = ProjectFormat::encode(document());
        const auto cleared_pending = deformation_animation_->exercise_pending_snapshot();
        const auto cleared_dirty = document().dirty();
        const auto cleared_history = document().history_usage();
        if (!input_actions_->invoke("ffd.clear_offsets")) return fail(__LINE__);
        const auto cleared_noop = ProjectFormat::encode(document());
        if (!cleared_bytes || !cleared_noop || *cleared_bytes != *cleared_noop ||
            document().revision() != setup_revision + 1 || document().dirty() != cleared_dirty ||
            deformation_animation_->exercise_pending_snapshot() != cleared_pending ||
            document().history_usage().undo_entries != cleared_history.undo_entries ||
            document().history_usage().redo_entries != cleared_history.redo_entries ||
            !input_actions_->invoke("history.undo") || document().object(ids[6]) != first ||
            document().object(ids[7]) != second || !input_actions_->invoke("history.redo") ||
            document().object(ids[6]) != cleared_first || document().object(ids[7]) != cleared_second)
            return fail(__LINE__);
        return open_project(path) && restore_transform_context() && input_actions_->invoke("ffd.translate");
    };
    if (!check_step(exercise_reset(), "selected FFD Setup Clear and Animate Reset"))
        return fail(__LINE__);
    qInfo("Native selected FFD Setup Clear and Animate Reset keying and history verified");

    const auto pre_recovery_clip = document().object(ids[8]);
    const auto pre_recovery_revision = document().revision();
    const auto pose_check = [&](const char* check, bool passed) {
        if (!passed)
            qWarning() << "Stage 4 pose after Reset failed" << check
                       << "revision before/current" << pre_recovery_revision << document().revision()
                       << "undo/redo" << document().history_usage().undo_entries
                       << document().history_usage().redo_entries
                       << "pending count" << deformation_animation_->exercise_pending_snapshot().second.size()
                       << "status" << status();
        return passed;
    };
    if (!pose_check("drag delivery and evaluation", drag({-4, -3}, false)) ||
        !pose_check("drag changed clip", document().object(ids[8]) != pre_recovery_clip) ||
        !pose_check("drag revision", document().revision() == pre_recovery_revision + 1) ||
        !pose_check("drag undo depth", document().history_usage().undo_entries == 1) ||
        !pose_check("drag evaluated pose", evaluate({Vector2{9, -2}, Vector2{7, -3}})) ||
        !pose_check("Copy Pose action", input_actions_->invoke("ffd.copy_pose")) ||
        !pose_check("clipboard exists", ffd_pose_clipboard_.has_value()) ||
        !pose_check("clipboard row count", ffd_pose_clipboard_->rows.size() == 2) ||
        !pose_check("master scope", status().contains(QStringLiteral("Master rig: FFD Rig"))) ||
        !pose_check("actor scope", status().contains(QStringLiteral("FFD Actor"))) ||
        !pose_check("peer scope", status().contains(QStringLiteral("FFD Peer"))) ||
        !pose_check("Undo action", input_actions_->invoke("history.undo")) ||
        !pose_check("Undo restored clip", document().object(ids[8]) == pre_recovery_clip) ||
        !pose_check("Undo panel revision", deformation_animation_->exercise_wait_for_document_revision()) ||
        !pose_check("Paste Pose action", input_actions_->invoke("ffd.paste_pose")) ||
        !pose_check("paste revision", document().revision() == pre_recovery_revision + 3) ||
        !pose_check("paste undo depth", document().history_usage().undo_entries == 1) ||
        !pose_check("paste evaluated pose", evaluate({Vector2{9, -2}, Vector2{7, -3}}))) return fail(__LINE__);
    const auto pose_revision = document().revision();
    if (!input_actions_->invoke("ffd.paste_pose") || document().revision() != pose_revision ||
        !input_actions_->invoke("history.undo") ||
        !deformation_animation_->exercise_wait_for_document_revision() ||
        !input_actions_->invoke("animation.auto_key")) return fail(__LINE__);
    const auto manual_revision = document().revision();
    if (!input_actions_->invoke("ffd.paste_pose")) return fail(__LINE__);
    if (document().revision() != manual_revision) return fail(__LINE__);
    if (!deformation_animation_->exercise_ffd_pending(ids[6], AnimationChannel::ffd_x, 9)) return fail(__LINE__);
    if (!deformation_animation_->exercise_ffd_pending(ids[6], AnimationChannel::ffd_y, -2)) return fail(__LINE__);
    if (!deformation_animation_->exercise_ffd_pending(ids[7], AnimationChannel::ffd_x, 7)) return fail(__LINE__);
    if (!deformation_animation_->exercise_ffd_pending(ids[7], AnimationChannel::ffd_y, -3)) return fail(__LINE__);
    if (!input_actions_->invoke("animation.key_edited")) return fail(__LINE__);
    if (document().revision() != manual_revision + 1) return fail(__LINE__);
    if (!evaluate({Vector2{9, -2}, Vector2{7, -3}})) return fail(__LINE__);
    if (!input_actions_->invoke("animation.auto_key")) return fail(__LINE__);
    if (!deformation_animation_->exercise_ffd_key_transfer(ids[8], ids[6])) return fail(__LINE__);
    if (!artifact.isEmpty() && !ProjectFormat::save(document(), fixture_path(
            QFileInfo(artifact).absoluteDir().filePath("ffd-transfer.dynamo")))) return fail(__LINE__);
    // Keep the clipboard and local destination clip in the same document
    // session so the active external character is the rejecting context.
    Project timeline_source;
    const auto timeline_rig = timeline_source.execute(CreateObject{"Timeline External Rig", {}, {}, {},
        SkeletonDefinition{}});
    const auto timeline_path = files.filePath("ffd-timeline-source.dynamo");
    if (!timeline_rig || !ProjectFormat::save(timeline_source, fixture_path(timeline_path))) return fail(__LINE__);
    const auto pin_bytes = ProjectFormat::encode(timeline_source);
    const auto timeline_pin = ProjectFormat::link_rig_dependency(document(), fixture_path(files.path()),
        fixture_path(timeline_path), {timeline_source.id(), timeline_source.revision()},
        timeline_rig->created_objects.front(), "Pinned Timeline Actor");
    if (!pin_bytes || !timeline_pin) return fail(__LINE__);
    const auto pinned_timeline_actor = timeline_pin->created_objects.front();
    preview_character(pinned_timeline_actor);
    QFile timeline_file(timeline_path);
    if (previewed_character() != pinned_timeline_actor ||
        !check_step(deformation_animation_->exercise_ffd_key_paste_rejected(ids[9], true),
            "pinned Timeline FFD paste") || !timeline_file.open(QIODevice::ReadOnly) ||
        timeline_file.readAll() != QByteArray::fromStdString(*pin_bytes)) return fail(__LINE__);
    preview_character(ids[10]);
    const auto rejects_pose = [&](bool action_enabled) {
        const auto before = ProjectFormat::encode(document());
        const auto pending = deformation_animation_->exercise_pending_snapshot();
        const auto revision = document().revision();
        const auto history = document().history_usage();
        const auto dirty = document().dirty();
        if (input_actions_->invoke("ffd.paste_pose") != action_enabled) return false;
        const auto after = ProjectFormat::encode(document());
        return before && after && *after == *before && revision == document().revision() &&
            dirty == document().dirty() && history.undo_entries == document().history_usage().undo_entries &&
            history.redo_entries == document().history_usage().redo_entries &&
            pending == deformation_animation_->exercise_pending_snapshot() &&
            (!action_enabled || mesh_edit_message_ == QStringLiteral(
                "Pasting FFD requires the original mesh and compatible editable bindings."));
    };
    if (!deformation_animation_->exercise_ffd_reopened_clip(ids[8])) return fail(__LINE__);
    scene_.prepare();
    const auto restored_item = std::ranges::find(scene_.items, ids[4], &render::Item::id);
    qInfo() << "FFD Stage 4 restored source mesh context"
        << "selected" << selected_object().scope << selected_object().sequence
        << "attachment" << mesh_attachment_.scope << mesh_attachment_.sequence
        << "expected attachment" << ids[4].scope << ids[4].sequence
        << "visible" << (restored_item != scene_.items.end() && restored_item->visible)
        << "vertices" << (restored_item != scene_.items.end() && restored_item->mesh
                          ? restored_item->mesh->vertices.size() : 0);
    // Returning from a character preview selects that character and clears the
    // vertex tool attachment. The tool stays on and follows the next selected mesh.
    select_object(ids[4]);
    if (mesh_tool_ != MeshTool::vertex ||
        mesh_attachment_ != ids[4] || !evaluate({Vector2{9, -2}, Vector2{7, -3}})) return fail(__LINE__);
    const auto mesh_before = document().object(ids[3]);
    const auto& geometry_before = std::get<MeshDefinition>(mesh_before->rig);
    if (!document().execute(AddMeshVertex{ids[3], geometry_before.topology_revision, {2, 2}, {0.25, 0.25}}) ||
        !deformation_animation_->exercise_wait_for_document_revision()) return fail(__LINE__);
    scene_.prepare();
    if (!check_step(rejects_pose(true), "stale FFD pose topology") ||
        !check_step(deformation_animation_->exercise_ffd_key_paste_rejected(ids[9], true), "stale FFD key topology") ||
        !input_actions_->invoke("history.undo") ||
        !deformation_animation_->exercise_wait_for_document_revision()) return fail(__LINE__);
    const auto attachment_before = document().object(ids[4]);
    auto other_attachment = std::get<MeshAttachmentDefinition>(attachment_before->rig);
    const auto created_mesh = document().execute(CreateObject{"Other FFD Mesh", ids[0], {}, {}, geometry_before});
    if (!created_mesh) return fail(__LINE__);
    other_attachment.mesh = created_mesh->created_objects.front();
    if (!document().execute(UpdateRig{ids[4], other_attachment}) ||
        !deformation_animation_->exercise_wait_for_document_revision()) return fail(__LINE__);
    scene_.prepare();
    if (!check_step(rejects_pose(true), "cross-mesh FFD pose") ||
        !open_project(path) || !restore_transform_context() ||
        !check_step(rejects_pose(true), "stale FFD pose session") ||
        !check_step(deformation_animation_->exercise_ffd_key_paste_rejected(ids[9], true), "stale FFD key session"))
        return fail(__LINE__);
    qInfo("Native FFD pose clipboard and cross-clip deform key transfer verified");
    if (!open_pinned()) return fail(__LINE__);
    select_object(ids[4]);
    const auto pinned_before = ProjectFormat::encode(document());
    const auto pinned_revision = document().revision();
    const auto pinned_history = document().history_usage();
    const auto pinned_pending = deformation_animation_->exercise_pending_snapshot();
    const auto pinned_dirty = document().dirty();
    if (input_actions_->invoke(QStringLiteral("mesh.viewport_vertices")) || mesh_gesture_ ||
        scene_.has_mesh_preview() || input_actions_->invoke("ffd.clear_offsets") ||
        input_actions_->invoke("ffd.reset_to_setup") || !check_step(rejects_pose(false), "pinned FFD pose")) return fail(__LINE__);
    const auto pinned_item = std::ranges::find(scene_.items, ids[4], &render::Item::id);
    if (pinned_item == scene_.items.end() || !pinned_item->visible || !pinned_item->mesh ||
        pinned_item->mesh->vertices.size() != 3 || !weight_source_record(ids[4])) return fail(__LINE__);
    const auto interior = (mesh_world(*pinned_item, 0) + mesh_world(*pinned_item, 1) +
                           mesh_world(*pinned_item, 2)) * (1.0 / 3.0);
    camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
    camera_.center = interior;
    const auto pinned_pointer = camera_.screen(interior);
    if (render::pick(scene_.items, camera_.world(pinned_pointer)) != ids[4] ||
        begin_mesh_gesture(pinned_pointer, false, false) || mesh_gesture_ || scene_.has_mesh_preview())
        return fail(__LINE__);
    const auto pinned_after = ProjectFormat::encode(document());
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly)) return fail(__LINE__);
    const auto saved_source = source.readAll();
    const bool verified = pinned_before && pinned_after && *pinned_before == *pinned_after &&
        saved_source == QByteArray::fromStdString(*serialized) && !pinned_dirty &&
        document().dirty() == pinned_dirty && deformation_animation_->exercise_pending_snapshot() == pinned_pending &&
        document().revision() == pinned_revision &&
        document().history_usage().undo_entries == pinned_history.undo_entries &&
        document().history_usage().redo_entries == pinned_history.redo_entries;
    if (!verified || artifact.isEmpty()) return verified;
    if (!QFile::copy(path, artifact) ||
        !QFile::copy(files.filePath("ffd.png"), QFileInfo(artifact).absoluteDir().filePath("ffd.png")))
        return fail(__LINE__);
    qInfo() << "FFD artifact saved PID" << QCoreApplication::applicationPid();
    return true;
#else
    static_cast<void>(artifact);
    static_cast<void>(cold);
    qWarning("FFD Stage 1 requires project format support");
    return false;
#endif
}

bool Viewport::exercise_viewport_auto_key(ObjectId clip, const QString& directory) {
    scene_.prepare();
    if (!input_actions_ || input_actions_->mode() != input::EditorMode::animate)
        return false;
    for (const auto& item : scene_.items) {
        const auto attachment = document().object(item.id);
        const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
        const auto mesh_record = binding ? document().object(binding->mesh) : std::nullopt;
        const auto* mesh = mesh_record ? std::get_if<MeshDefinition>(&mesh_record->rig) : nullptr;
        if (!mesh)
            continue;
        for (const auto child : document().children(mesh_record->id)) {
            const auto target = document().object(child);
            const auto* ffd = target ? std::get_if<FfdVertexDefinition>(&target->rig) : nullptr;
            if (!ffd)
                continue;
            const auto vertex = std::ranges::find(mesh->vertices, ffd->vertex, &MeshVertex::id);
            if (vertex == mesh->vertices.end())
                continue;
            const auto index = static_cast<std::uint32_t>(vertex - mesh->vertices.begin());
            const auto where = camera_.screen(mesh_world(item, index));
            const auto destination = where + Vector2{static_cast<double>(QApplication::startDragDistance() + 2), 4};
            const auto before = document().object(clip);
            const auto revision = document().revision();
            select_object(item.id);
            for (const auto* id : {"mesh.from_region", "mesh.edit_character_weights", "mesh.show_weights", "tool.weights",
                                   "mesh.viewport_weight_bone", "mesh.viewport_weight_add"})
                if (input_actions_->invoke(QString::fromLatin1(id)))
                    return false;
            if (!input_actions_->available(QStringLiteral("mesh.edit")) ||
                !input_actions_->available(QStringLiteral("mesh.show_tools")) ||
                !input_actions_->invoke(QStringLiteral("mesh.viewport_vertices")))
                return false;
            const auto send = [&](QEvent::Type type, Vector2 at, Qt::MouseButton button, Qt::MouseButtons held) {
                const QPointF position(at.x, at.y);
                QMouseEvent event(type, position, position, button, held, {});
                return route_pointer(event);
            };
            if (!send(QEvent::MouseButtonPress, where, Qt::LeftButton, Qt::LeftButton) ||
                !mesh_gesture_ || !mesh_gesture_->animate || !mesh_selection_.contains({index, index, index}) ||
                !send(QEvent::MouseMove, destination, Qt::NoButton, Qt::LeftButton) ||
                document().revision() != revision)
                return false;
            scene_.prepare();
            const auto* preview = mesh_item();
            if (!preview || !outline_matches_prepared_mesh(*preview) ||
                !send(QEvent::MouseButtonRelease, destination, Qt::LeftButton, {}))
                return false;
            const auto after = document().object(clip);
            if (!after || after == before || document().object(mesh_record->id) != mesh_record ||
                document().revision() != revision + 1)
                return false;
            if (!directory.isEmpty()) {
                QEventLoop loop;
                auto ok = std::make_shared<bool>(false);
                capture(QDir(directory).filePath("04-auto-key.png"), [guard = QPointer(&loop), ok](bool success) {
                    *ok = success;
                    if (guard) guard->quit();
                });
                QTimer::singleShot(3000, &loop, &QEventLoop::quit);
                loop.exec();
                if (!*ok) return false;
            }
            return document().undo() && document().object(clip) == before && document().redo() &&
                   document().object(clip) == after;
        }
    }
    return false;
}

namespace {
QByteArray attachment_reopen_record(ViewportScene& scene, ObjectId attachment_id) {
    scene.prepare();
    const auto attachment = scene.document()->object(attachment_id);
    const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
    if (!binding) return {};
    const auto source = scene.document()->object(binding->mesh);
    const auto* mesh = source ? std::get_if<MeshDefinition>(&source->rig) : nullptr;
    const auto item = std::ranges::find(scene.items, attachment_id, &render::Item::id);
    if (!mesh || item == scene.items.end() || !item->mesh ||
        mesh->vertices.size() != item->mesh->vertices.size()) return {};
    const auto texture = scene.images.find(item->texture);
    if (texture == scene.images.end()) return {};
    AssetId image_id = attachment->asset;
    auto transform = binding->uv_transform;
    const auto owner = scene.document()->object(scene.previewed_character());
    if (const auto* character = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr) {
        if (const auto override = character->regions.find(attachment_id); override != character->regions.end()) {
            if (override->second.image) image_id = override->second.image;
            if (override->second.uv_transform) transform = *override->second.uv_transform;
        }
    }
    QByteArray bytes;
    QDataStream output(&bytes, QIODevice::WriteOnly);
    const auto id = [](auto value) {
        return QStringLiteral("%1:%2").arg(value.scope).arg(value.sequence);
    };
    output << id(attachment_id) << id(attachment->parent) << id(binding->mesh) << id(attachment->asset)
           << id(owner ? owner->id : ObjectId{}) << id(image_id)
           << transform.linear.m00 << transform.linear.m01 << transform.linear.m10 << transform.linear.m11
           << transform.translation.x << transform.translation.y
           << texture->second->width << texture->second->height << quint64(mesh->vertices.size());
    for (std::size_t i = 0; i < mesh->vertices.size(); ++i) {
        const auto& vertex = mesh->vertices[i];
        const auto& prepared = item->mesh->vertices[i];
        output << id(vertex.id) << vertex.uv.x << vertex.uv.y << prepared.u << prepared.v
               << quint64(vertex.influences.size());
        for (const auto& influence : vertex.influences)
            output << id(influence.bone) << influence.weight;
    }
    return output.status() == QDataStream::Ok ? bytes : QByteArray{};
}
}

bool Viewport::verify_attachment_reopen(const QString& expectation) {
    QFile file(expectation);
    if (!file.open(QIODevice::ReadOnly)) return false;
    auto expected = file.readAll();
    QDataStream input(&expected, QIODevice::ReadOnly);
    QString attachment;
    input >> attachment;
    if (input.status() != QDataStream::Ok) return false;
    for (const auto object : document().traversal()) {
        if (QStringLiteral("%1:%2").arg(object.scope).arg(object.sequence) != attachment) continue;
        return attachment_reopen_record(scene_, object) == expected;
    }
    return false;
}

bool Viewport::exercise_viewport_topology(QWidget& window, const QString& directory) {
    if (!input_actions_ || input_actions_->mode() != input::EditorMode::setup) return false;
    const auto fail = [](int line) {
        qWarning() << "Native viewport topology assertion failed at line" << line;
        return false;
    };
    const auto frame = [&](const QString& name) {
        if (directory.isEmpty()) return true;
        QEventLoop loop;
        auto saved = std::make_shared<bool>(false);
        capture(QDir(directory).filePath(name + ".png"), [guard = QPointer(&loop), saved](bool ok) {
            *saved = ok;
            if (guard) guard->quit();
        });
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();
        return *saved;
    };
    const auto click = [&](Vector2 at, Qt::KeyboardModifiers modifiers = {}) {
        const QPointF point(at.x, at.y);
        QMouseEvent press(QEvent::MouseButtonPress, point, point, Qt::LeftButton, Qt::LeftButton, modifiers);
        QMouseEvent release(QEvent::MouseButtonRelease, point, point, Qt::LeftButton, Qt::NoButton, modifiers);
        return route_pointer(press) && route_pointer(release);
    };
    QObject dialog_callbacks;
    scene_.prepare();
    const auto owner = document().object(previewed_character());
    const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
    if (link && link->external) {
        const auto source = std::ranges::find_if(scene_.items, [](const auto& item) {
            return item.visible && bool(item.mesh);
        });
        if (source == scene_.items.end()) return fail(__LINE__);
        select_object(source->id);
        const auto revision = document().revision();
        const auto history = document().history_usage();
        for (const auto* action : {"mesh.from_region", "mesh.trace_image", "mesh.generate_hull", "mesh.viewport_vertices", "mesh.viewport_edges",
                                   "mesh.viewport_faces", "mesh.viewport_add_face",
                                   "mesh.viewport_delete", "mesh.viewport_split", "mesh.viewport_flip", "mesh.viewport_select_boundary_loop",
                                   "mesh.viewport_triangulate", "mesh.viewport_triangulate_outline", "mesh.viewport_uv", "mesh.attachment_uv", "mesh.drag_attachment_uv"})
            if (input_actions_->invoke(QString::fromLatin1(action))) return fail(__LINE__);
        const auto first = camera_.screen(mesh_world(*source, 0));
        const QPointF at(first.x, first.y);
        QMouseEvent hover(QEvent::MouseMove, at, at, Qt::NoButton, Qt::NoButton, {});
        if (!route_pointer(hover) || !hover.isAccepted() || outline_pointer_ != first ||
            mesh_tool_ != MeshTool::none || mesh_gesture_ || !mesh_selection_.empty()) return fail(__LINE__);
        return document().revision() == revision && document().object(owner->id) == owner &&
            document().history_usage().undo_entries == history.undo_entries &&
            document().history_usage().redo_entries == history.redo_entries && frame("pinned-read-only");
    }
    const auto trace_topology = [&](const char* event, const char* action) {
        if (!qEnvironmentVariableIsSet("DYNAMO_TRACE_CAPTURE")) return;
        auto* modal = QApplication::activeModalWidget();
        const auto history = document().history_usage();
        qInfo() << "Native topology" << event << action
                << "window-active" << window.isActiveWindow() << "viewport-exposed" << isExposed()
                << "focus" << (QApplication::focusWidget() ? QApplication::focusWidget()->objectName() : QString{})
                << "modal" << (modal ? modal->objectName() : QString{})
                << "session" << project_session() << "revision" << document().revision()
                << "undo" << history.undo_entries << "redo" << history.redo_entries;
    };
    const auto menu_action = [&](const char* id) {
        trace_topology("lookup", id);
        input_actions_->refresh_availability();
        const auto command = QString::fromLatin1(id);
        bool projected = false;
        for (auto* action : window.findChildren<QAction*>()) {
            if (action->data().toString() != command) continue;
            projected = true;
            if (action->isEnabled()) {
                action->trigger();
                trace_topology("returned", id);
                return true;
            }
        }
        // This fixture has no viewport tool strip. Its commands have no menu item and dispatch through the registry.
        if (!projected && input_actions_->invoke(command)) {
            trace_topology("returned", id);
            return true;
        }
        trace_topology("unavailable", id);
        return false;
    };
    const auto visible_region = std::ranges::find_if(scene_.items, [&](const render::Item& item) {
        const auto row = document().object(item.id);
        return item.visible && row && std::holds_alternative<RegionDefinition>(row->rig);
    });
    if (visible_region == scene_.items.end()) return fail(__LINE__);
    const auto region = document().object(visible_region->id);
    select_object(region->id);
    if (input_actions_->available("mesh.trace_image")) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
        QTemporaryFile alpha_replacement(QFileInfo(project_path()).dir().filePath("alpha-session-XXXXXX.dynamo"));
        if (!alpha_replacement.open()) return fail(__LINE__);
        alpha_replacement.close();
        const auto alpha_replacement_path = alpha_replacement.fileName();
        if (!save_project(alpha_replacement_path)) return fail(__LINE__);
        const auto alpha_expected = ProjectFormat::encode(document());
        const auto alpha_saved_revision = document().revision();
        if (!alpha_expected) return fail(__LINE__);
#endif
        QTemporaryFile artwork(QFileInfo(project_path()).dir().filePath("alpha-acceptance-XXXXXX.png"));
        if (!artwork.open()) return fail(__LINE__);
        // Original artwork with a ring, a nested island and a separate island.
        QImage mask(12, 12, QImage::Format_RGBA8888);
        mask.fill(Qt::transparent);
        for (int y = 0; y < 12; ++y)
            for (int x = 0; x < 12; ++x) {
                const bool ring = x < 7 && y < 7 && !(x >= 2 && x < 5 && y >= 2 && y < 5);
                const bool island = x >= 9 && x < 11 && y >= 9 && y < 11;
                const bool nested_island = x == 3 && y == 3;
                if (ring || island || nested_island)
                    mask.setPixelColor(x, y, QColor(50, 200, 170, ring ? 255 : 180));
            }
        const auto pixels = std::span(mask.constBits(), static_cast<std::size_t>(mask.sizeInBytes()));
        const auto png = render::encode_png({12, 12, {pixels.begin(), pixels.end()}});
        if (png.empty() || artwork.write(reinterpret_cast<const char*>(png.data()),
                static_cast<qint64>(png.size())) != static_cast<qint64>(png.size()) || !artwork.flush())
            return fail(__LINE__);
        const auto registered = document().execute(RegisterAsset{QFileInfo(artwork.fileName()).fileName().toStdString(), {}});
        if (!registered || registered->created_assets.size() != 1) return fail(__LINE__);
        auto image_region = std::get<RegionDefinition>(region->rig);
        image_region.uv = {0, 0, 1, 1};
        if (!document().execute(std::vector<ProjectCommand>{
                AssignAsset{region->id, registered->created_assets.front()},
                UpdateRig{region->id, image_region}})) return fail(__LINE__);
        scene_.prepare();
        const auto alpha_source = document().object(region->id);
        auto* trace_bar = window.findChild<QWidget*>("dynamo.image-trace");
        const auto trace_apply = trace_bar ? trace_bar->findChild<QPushButton*>("dynamo.image-trace.apply") : nullptr;
        const auto trace_cancel = trace_bar ? trace_bar->findChild<QPushButton*>("dynamo.image-trace.cancel") : nullptr;
        if (!trace_apply || !trace_cancel) return fail(__LINE__);
        // Opens the bar, sets it, runs an optional interruption and then clicks Apply or Cancel.
        const auto trace = [&](const char* action, bool accept, int alpha = 150, int detail = 12,
                               const std::function<void()>& before_click = {}) {
            if (!menu_action(action) || trace_bar->isHidden() || QApplication::activeModalWidget()) return false;
            trace_bar->findChild<QSpinBox*>("dynamo.image-trace.alpha")->setValue(alpha);
            trace_bar->findChild<QSpinBox*>("dynamo.image-trace.detail")->setValue(detail);
            if (!image_trace_ready() || !trace_apply->isEnabled() ||
                (trace_bar->findChild<QLabel*>("dynamo.image-trace.title")->text() == QStringLiteral("Hull")) !=
                    (action == std::string_view("mesh.generate_hull"))) return false;
            if (before_click) before_click();
            (accept ? trace_apply : trace_cancel)->click();
            return true;
        };
        const auto revision = document().revision();
        const auto usage = document().history_usage();
        const auto unchanged = [&] {
            return document().revision() == revision && document().object(region->id) == alpha_source &&
                document().history_usage().undo_entries == usage.undo_entries &&
                document().history_usage().redo_entries == usage.redo_entries;
        };
        if (!trace("mesh.trace_image", false) || !unchanged() || image_trace_ || trace_bar->isVisible()) return fail(__LINE__);
        // A slot stands for the image that it shows.
        if (const auto slot = document().object(region->parent); slot && std::holds_alternative<SlotDefinition>(slot->rig)) {
            select_object(slot->id);
            if (selected_image() != region->id || !input_actions_->available("mesh.from_region") ||
                !trace("mesh.trace_image", false, 150, 12, [&] {
                    if (image_trace_->image != region->id) trace_cancel->setObjectName("failed");
                }) || trace_cancel->objectName() == "failed" || !unchanged()) return fail(__LINE__);
            select_object(region->id);
        }
        auto* trace_detail = trace_bar->findChild<QSpinBox*>("dynamo.image-trace.detail");
        const auto press = [&](int key) {
            QKeyEvent event(QEvent::KeyPress, key, {});
            QCoreApplication::sendEvent(trace_detail, &event);
            // Escape closes the bar after its key event.
            for (int i = 0; i < 20 && trace_bar->isVisible(); ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            return trace_bar->isHidden() && !image_trace_;
        };
        if (!menu_action("mesh.trace_image") || !press(Qt::Key_Escape) || !unchanged()) return fail(__LINE__);
        // The mesh stays on the image that is drawn, and another detail replaces it.
        if (!trace("mesh.trace_image", false, 150, 12, [&] {
                const auto drawn = std::ranges::find(scene_.items, region->id, &render::Item::id);
                const auto box = render::bounds(*drawn);
                BoundingBox2D traced;
                BoundingBox2D sides;
                for (const auto& vertex : drawn->mesh->vertices) sides.expand({vertex.x, vertex.y});
                for (const auto point : image_trace_->points)
                    traced.expand(drawn->transform.local_to_world({std::lerp(sides.minimum.x, sides.maximum.x, point.x),
                                                                   std::lerp(sides.minimum.y, sides.maximum.y, point.y)}));
                if (traced.minimum.x < box.minimum.x - 1e-3 || traced.maximum.x > box.maximum.x + 1e-3 ||
                    traced.minimum.y < box.minimum.y - 1e-3 || traced.maximum.y > box.maximum.y + 1e-3 ||
                    !frame("00a-alpha-preview")) trace_cancel->setObjectName("failed");
                const auto points = image_trace_points();
                trace_bar->findChild<QSpinBox*>("dynamo.image-trace.detail")->setValue(4);
                if (image_trace_points() >= points || !image_trace_ready()) trace_cancel->setObjectName("failed");
            }) || trace_cancel->objectName() == "failed" || !unchanged()) return fail(__LINE__);
        // Apply never writes a result that is not shown for the current image, project and mode.
        if (!trace("mesh.trace_image", true, 150, 12, [&] { select_object({}); }) || !unchanged() ||
            trace_apply->isEnabled() || trace_bar->isHidden()) return fail(__LINE__);
        trace_cancel->click();
        select_object(region->id);
        if (!trace("mesh.trace_image", true, 150, 12, [&] {
                static_cast<void>(input_actions_->invoke("animation.mode"));
            }) || editing_setup() || !unchanged() || trace_bar->isVisible() || image_trace_ ||
            !input_actions_->invoke("animation.mode")) return fail(__LINE__);
        if (!menu_action("mesh.trace_image") || !press(Qt::Key_Return) || document().revision() != revision + 1 ||
            document().history_usage().undo_entries != usage.undo_entries + 1 || !document().undo() ||
            document().object(region->id) != alpha_source) return fail(__LINE__);
        struct AlphaCase {
            int threshold;
            int samples;
            std::size_t faces;
            const char* capture_name;
        };
        // One step per pixel gives the exact sides of the pixels. With fewer steps the mesh follows the outline.
        for (const auto& sample : std::array<AlphaCase, 2>{{
                {200, 12, 40, "00c-alpha-threshold"}, {150, 6, 0, "00d-alpha-density"}}}) {
            select_object(region->id);
            scene_.prepare();
            const auto before = document().revision();
            const auto history = document().history_usage();
            if (!trace("mesh.trace_image", true, sample.threshold, sample.samples) || document().revision() != before + 1 ||
                document().history_usage().undo_entries != history.undo_entries + 1 ||
                document().object(region->id) != alpha_source) return fail(__LINE__);
            const auto generated_id = selected_object();
            const auto generated = document().object(generated_id);
            const auto* mesh = generated ? std::get_if<MeshDefinition>(&generated->rig) : nullptr;
            if (!mesh || (sample.faces ? mesh->triangles.size() != sample.faces
                                       : mesh->triangles.empty() || mesh->triangles.size() >= 90)) return fail(__LINE__);
            scene_.prepare();
            if (!input_actions_->invoke("mesh.viewport_edges") || !mesh_item() || !frame(sample.capture_name) ||
                !document().undo() || document().object(generated_id) ||
                !document().redo() || document().object(generated_id) != generated ||
                !document().undo() || document().object(generated_id)) return fail(__LINE__);
        }
        for (const auto* action : {"mesh.trace_image", "mesh.generate_hull"}) {
            select_object(region->id);
            scene_.prepare();
            const auto before = document().revision();
            if (!trace(action, true) || trace_bar->isVisible() || document().revision() != before + 1 ||
                document().object(region->id) != alpha_source) return fail(__LINE__);
            const auto generated_id = selected_object();
            const auto generated = document().object(generated_id);
            const auto* mesh = generated ? std::get_if<MeshDefinition>(&generated->rig) : nullptr;
            if (!mesh) return fail(__LINE__);
            const bool tracing = action == std::string_view("mesh.trace_image");
            double uv_area = 0;
            for (const auto& face : mesh->triangles) {
                const auto uv = [&](MeshVertexId id) {
                    return std::ranges::find(mesh->vertices, id, &MeshVertex::id)->uv;
                };
                const auto a = uv(face.vertices[0]), b = uv(face.vertices[1]), c = uv(face.vertices[2]);
                const auto ab = b - a, ac = c - a;
                const auto signed_area = (ab.x * ac.y - ab.y * ac.x) / 2;
                if (signed_area >= 0) return fail(__LINE__);
                uv_area -= signed_area;
                if (tracing) {
                    const auto center = (a + b + c) * (1.0 / 3.0);
                    if (mask.pixelColor(static_cast<int>(center.x * 12), static_cast<int>(center.y * 12)).alpha() < 150)
                        return fail(__LINE__);
                }
            }
            if (tracing ? mesh->triangles.size() != 48 || std::abs(uv_area - 45.0 / 144) > 1e-12
                        : uv_area <= 45.0 / 144) return fail(__LINE__);
            scene_.prepare();
            if (!input_actions_->invoke("mesh.viewport_edges") || !mesh_item() ||
                !frame(tracing ? "00-alpha-trace" : "00-alpha-hull")) return fail(__LINE__);
            if (tracing) {
                // Select an interior segment through viewport picking before rebuilding the ring and island.
                const auto* rendered = mesh_item();
                if (!rendered || !rendered->mesh) return fail(__LINE__);
                // Fit the authored mesh before sampling pointer positions in the current viewport.
                camera_.frame(render::bounds(*rendered));
                std::map<std::array<std::uint32_t, 2>, unsigned> edge_uses;
                const auto& indices = rendered->mesh->indices;
                const auto boundaries = render::boundary_paths(render::mesh_boundary(indices));
                if (boundaries.size() != 4 || std::ranges::any_of(boundaries, [](const auto& boundary) {
                        return boundary.size() < 4 || boundary.front() != boundary.back();
                    })) return fail(__LINE__);
                for (std::size_t i = 0; i < indices.size(); i += 3)
                    for (std::size_t j = 0; j < 3; ++j) {
                        std::array edge{indices[i + j], indices[i + (j + 1) % 3]};
                        std::ranges::sort(edge);
                        ++edge_uses[edge];
                    }
                const auto selection_revision = document().revision();
                const auto selection_history = document().history_usage();
                const auto selection_dirty = document().dirty();
                // The mask contains four rectangular contours. Build expected edge sets
                // from their known UV extents, independently of the boundary walker.
                for (const auto& bounds : std::array{
                         std::array{0, 0, 7, 7}, std::array{2, 2, 5, 5},
                         std::array{3, 3, 4, 4}, std::array{9, 9, 11, 11}}) {
                    const auto side = [&](Vector2 point, int axis, int line, int low, int high) {
                        const double fixed = (axis == 0 ? point.x : point.y) * 12;
                        const double varying = (axis == 0 ? point.y : point.x) * 12;
                        return std::abs(fixed - line) < 1e-8 && varying >= low - 1e-8 && varying <= high + 1e-8;
                    };
                    std::set<MeshElement> expected;
                    for (const auto& [edge, uses] : edge_uses) {
                        if (uses != 1) continue;
                        const auto a = mesh->vertices[edge[0]].uv;
                        const auto b = mesh->vertices[edge[1]].uv;
                        const auto on_side = [&](int axis, int line, int low, int high) {
                            return side(a, axis, line, low, high) && side(b, axis, line, low, high);
                        };
                        if (on_side(0, bounds[0], bounds[1], bounds[3]) ||
                            on_side(0, bounds[2], bounds[1], bounds[3]) ||
                            on_side(1, bounds[1], bounds[0], bounds[2]) ||
                            on_side(1, bounds[3], bounds[0], bounds[2]))
                            expected.insert({edge[0], edge[1], edge[1]});
                    }
                    if (expected.size() != static_cast<std::size_t>(2 * (bounds[2] - bounds[0] + bounds[3] - bounds[1])))
                        return fail(__LINE__);
                    bool picked = false;
                    for (const auto& edge : expected) {
                        const auto midpoint = camera_.screen((mesh_world(*rendered, edge[0]) +
                                                              mesh_world(*rendered, edge[1])) * 0.5);
                        mesh_selection_.clear();
                        if (!click(midpoint, input::primary_modifier())) return fail(__LINE__);
                        if (mesh_selection_ == std::set{edge}) {
                            picked = true;
                            break;
                        }
                    }
                    if (!picked || !menu_action("mesh.viewport_select_boundary_loop") || mesh_selection_ != expected)
                        return fail(__LINE__);
                    // Alternative authoring actions see the actual multi-edge selection.
                    if (!input_actions_->available("mesh.viewport_delete") ||
                        input_actions_->available("mesh.viewport_split")) return fail(__LINE__);
                }
                for (const auto& [edge, uses] : edge_uses) {
                    if (uses != 2) continue;
                    const auto a = camera_.screen(mesh_world(*rendered, edge[0]));
                    const auto b = camera_.screen(mesh_world(*rendered, edge[1]));
                    const auto midpoint = (a + b) * 0.5;
                    if (midpoint.x < 0 || midpoint.y < 0 || midpoint.x >= width() || midpoint.y >= height()) continue;
                    mesh_selection_.clear();
                    if (!click(midpoint, input::primary_modifier())) return fail(__LINE__);
                    if (mesh_selection_.size() == 1) {
                        const auto picked = *mesh_selection_.begin();
                        const auto picked_edge = edge_uses.find(std::array{picked[0], picked[1]});
                        if (picked_edge != edge_uses.end() && picked_edge->second == 2) break;
                    }
                }
                if (mesh_selection_.size() != 1) return fail(__LINE__);
                const auto segment = *mesh_selection_.begin();
                if (edge_uses[std::array{segment[0], segment[1]}] != 2) return fail(__LINE__);
                if (!menu_action("mesh.viewport_select_boundary_loop") || mesh_selection_ != std::set{segment} ||
                    document().object(generated_id) != generated ||
                    document().revision() != selection_revision || document().dirty() != selection_dirty ||
                    document().history_usage().undo_entries != selection_history.undo_entries ||
                    document().history_usage().redo_entries != selection_history.redo_entries)
                    return fail(__LINE__);
                qInfo("Native mesh boundary loops verified outer, hole, islands and unchanged interior selection");
                const auto first = mesh->vertices[segment[0]].id;
                const auto second = mesh->vertices[segment[1]].id;
                std::vector<QStringList> authored_rings;
                for (const auto& boundary : boundaries) {
                    QStringList rows;
                    for (const auto index : std::span(boundary).first(boundary.size() - 1))
                        rows.push_back(QString::number(index + 1));
                    authored_rings.push_back(std::move(rows));
                }
                const auto ring_text = [](const auto& rings) {
                    QStringList text;
                    for (const auto& ring : rings) text.push_back(ring.join(','));
                    return text.join(';');
                };
                const auto authored_revision = document().revision();
                const auto authored_history = document().history_usage();
                bool authored_delivered = false;
                const auto enter_contours = [&](const QString& input) {
                    authored_delivered = false;
                    QTimer::singleShot(0, &dialog_callbacks, [&, input] {
                        auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                        if (!dialog || !dialog->labelText().contains("contour rings")) return;
                        authored_delivered = true;
                        dialog->setTextValue(input);
                        dialog->accept();
                    });
                };
                const auto rejects_contours = [&](const QString& input, const QString& diagnostic) {
                    mesh_edit_message_.clear();
                    enter_contours(input);
                    return menu_action("mesh.viewport_triangulate") && authored_delivered &&
                        mesh_edit_message_ == diagnostic && document().object(generated_id) == generated &&
                        document().revision() == authored_revision &&
                        document().history_usage().undo_entries == authored_history.undo_entries &&
                        document().history_usage().redo_entries == authored_history.redo_entries;
                };
                // Find three consecutive lattice points on one straight boundary segment.
                bool checked_contacts = false;
                for (std::size_t ring = 0; ring < boundaries.size() && !checked_contacts; ++ring) {
                    const auto& boundary = boundaries[ring];
                    for (std::size_t i = 1; i + 1 < boundary.size() - 1; ++i) {
                        const auto a = mesh->vertices[boundary[i - 1]].position;
                        const auto b = mesh->vertices[boundary[i]].position;
                        const auto c = mesh->vertices[boundary[i + 1]].position;
                        if (std::hypot((a.x + c.x) / 2 - b.x, (a.y + c.y) / 2 - b.y) > 1e-12)
                            continue;
                        const auto& rows = authored_rings[ring];
                        const auto unsplit = ring_text(authored_rings) + QStringLiteral(" | %1,%2")
                            .arg(rows.at(static_cast<qsizetype>(i - 1)), rows.at(static_cast<qsizetype>(i + 1)));
                        auto contact = authored_rings;
                        const auto point = contact[ring].takeAt(static_cast<qsizetype>(i));
                        contact[(ring + 1) % contact.size()].push_front(point);
                        if (!rejects_contours(unsplit, "A constrained edge crosses geometry or leaves the filled contours") ||
                            !rejects_contours(ring_text(contact), "Contours cross or contain an unsplit edge"))
                            return fail(__LINE__);
                        checked_contacts = true;
                        break;
                    }
                }
                if (!checked_contacts) return fail(__LINE__);
                const auto authored = ring_text(authored_rings) + QStringLiteral(" | %1,%2")
                    .arg(segment[0] + 1).arg(segment[1] + 1);
                enter_contours(authored);
                if (!menu_action("mesh.viewport_triangulate") || !authored_delivered ||
                    document().revision() != authored_revision + 1 ||
                    document().history_usage().undo_entries != authored_history.undo_entries + 1)
                    return fail(__LINE__);
                const auto authored_record = document().object(generated_id);
                const auto& authored_geometry = std::get<MeshDefinition>(authored_record->rig);
                if (authored_geometry.vertices != mesh->vertices || authored_geometry.triangles.size() != 48 ||
                    !document().undo() || document().object(generated_id) != generated ||
                    !document().redo() || document().object(generated_id) != authored_record ||
                    !document().undo() || document().object(generated_id) != generated) return fail(__LINE__);
                scene_.prepare();
                const auto* restored = mesh_item();
                if (!restored || !click((camera_.screen(mesh_world(*restored, segment[0])) +
                    camera_.screen(mesh_world(*restored, segment[1]))) * 0.5, input::primary_modifier()) ||
                    mesh_selection_.size() != 1 || *mesh_selection_.begin() != segment) return fail(__LINE__);
                QTimer::singleShot(0, &dialog_callbacks, [] {
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                        if (auto* yes = box->button(QMessageBox::Yes)) yes->click();
                });
                const auto revision_before_rebuild = document().revision();
                const auto rebuild_history = document().history_usage();
                if (!menu_action("mesh.viewport_triangulate_outline") ||
                    document().revision() != revision_before_rebuild + 1 ||
                    document().history_usage().undo_entries != rebuild_history.undo_entries + 1) {
                    qWarning() << "Native alpha contour rebuild failed" << mesh_edit_message_;
                    return fail(__LINE__);
                }
                const auto rebuilt = document().object(generated_id);
                const auto& geometry = std::get<MeshDefinition>(rebuilt->rig);
#ifdef FOUNDATION_VIEWPORT_FORMAT
                if (!directory.isEmpty()) {
                    const auto source = QFileInfo(project_path()).absolutePath().toUtf8();
                    const auto destination = QDir(directory).absoluteFilePath("Alpha Topology.dynamo").toUtf8();
                    const auto saved = ProjectFormat::save_as(document(),
                        std::filesystem::path(std::u8string(source.cbegin(), source.cend())),
                        std::filesystem::path(std::u8string(destination.cbegin(), destination.cend())));
                    if (!saved || (*saved)->object(generated_id) != rebuilt) return fail(__LINE__);
                    artwork.setAutoRemove(false);
                }
#endif
                const auto retained_segment = std::ranges::count_if(geometry.triangles, [&](const auto& face) {
                    return std::ranges::find(face.vertices, first) != face.vertices.end() &&
                           std::ranges::find(face.vertices, second) != face.vertices.end();
                });
                double rebuilt_area = 0;
                for (const auto& face : geometry.triangles) {
                    std::array<Vector2, 3> uv;
                    for (std::size_t i = 0; i < uv.size(); ++i) {
                        const auto vertex = std::ranges::find(geometry.vertices, face.vertices[i], &MeshVertex::id);
                        if (vertex == geometry.vertices.end()) return fail(__LINE__);
                        uv[i] = vertex->uv;
                    }
                    const auto ab = uv[1] - uv[0], ac = uv[2] - uv[0];
                    const auto signed_area = (ab.x * ac.y - ab.y * ac.x) / 2;
                    if (signed_area >= 0) return fail(__LINE__);
                    rebuilt_area -= signed_area;
                }
                if (std::abs(rebuilt_area - uv_area) > 1e-12 ||
                    retained_segment != 2 || geometry.vertices != mesh->vertices || geometry.triangles.size() != 48 ||
                    !frame("00b-alpha-contour-rebuild") ||
                    !document().undo() || document().object(generated_id) != generated ||
                    !document().redo() || document().object(generated_id) != rebuilt ||
                    !document().undo() || document().object(generated_id) != generated) return fail(__LINE__);
            }
            if (!document().undo() || document().object(generated_id) || !document().redo() ||
                document().object(generated_id) != generated || !document().undo()) return fail(__LINE__);
#ifdef FOUNDATION_VIEWPORT_FORMAT
            if (!document().redo()) return fail(__LINE__);
            const auto encoded = ProjectFormat::encode(document());
            if (!encoded) return fail(__LINE__);
            const auto decoded = ProjectFormat::decode(*encoded);
            if (!decoded || (*decoded)->object(generated_id) != generated) return fail(__LINE__);
            const auto repeated = ProjectFormat::encode(**decoded);
            if (!repeated || *repeated != *encoded || !document().undo()) return fail(__LINE__);
#endif
            qInfo() << "Native alpha generation committed with exact undo/redo" << action;
        }
        select_object(region->id);
        scene_.prepare();
        if (link) {
            const auto owner_before = document().object(owner->id);
            const auto owner_revision = document().revision();
            const auto owner_history = document().history_usage();
            bool owner_switched = false;
            const bool traced = trace("mesh.trace_image", true, 150, 12, [&] {
                preview_character({});
                owner_switched = !previewed_character();
                select_object(region->id);
            });
            trace_cancel->click();
            preview_character(owner->id);
            select_object(region->id);
            if (!traced || !owner_switched ||
                document().object(owner->id) != owner_before || document().object(region->id) != alpha_source ||
                document().revision() != owner_revision ||
                document().history_usage().undo_entries != owner_history.undo_entries ||
                document().history_usage().redo_entries != owner_history.redo_entries) return fail(__LINE__);
        }
        scene_.prepare();
        const auto alpha_revision = document().revision();
        const auto alpha_history = document().history_usage();
        bool alpha_renamed = false;
        // The click after another edit shows the new result first.
        if (!trace("mesh.trace_image", true, 150, 12, [&] {
                alpha_renamed = document().execute(RenameObject{region->id, "Alpha preview revision fixture"}).has_value();
            }) || !alpha_renamed || !image_trace_ready() ||
            document().revision() != alpha_revision + 1 ||
            document().history_usage().undo_entries != alpha_history.undo_entries + 1 ||
            document().history_usage().redo_entries != 0 || !document().undo() ||
            document().object(region->id) != alpha_source) return fail(__LINE__);
        trace_cancel->click();
        if (!document().undo() || !document().undo() || document().object(region->id) != region)
            return fail(__LINE__);
#ifdef FOUNDATION_VIEWPORT_FORMAT
        if (!document().redo() || !document().redo() || document().object(region->id) != alpha_source)
            return fail(__LINE__);
        scene_.prepare();
        mesh_edit_message_.clear();
        const auto alpha_session = project_session();
        bool alpha_reopened = false;
        if (!trace("mesh.trace_image", true, 150, 12, [&] { alpha_reopened = open_project(alpha_replacement_path); }) ||
            !alpha_reopened || project_session() == alpha_session || trace_bar->isVisible() || image_trace_ ||
            document().revision() != alpha_saved_revision || document().history_usage().undo_entries != 0 ||
            document().history_usage().redo_entries != 0 || mesh_gesture_ || !mesh_selection_.empty())
            return fail(__LINE__);
        const auto alpha_observed = ProjectFormat::encode(document());
        if (!alpha_observed || *alpha_observed != *alpha_expected) return fail(__LINE__);
        if (owner) preview_character(owner->id);
        qInfo("Native alpha confirmation rejected after project replacement");
#endif
        if (document().object(region->id) != region) return fail(__LINE__);
        select_object(region->id);
        scene_.prepare();
    }
    const auto before_conversion = document().revision();
    if (!frame("01-region")) return fail(__LINE__);
    // The buttons of the Mesh tab follow the selected artwork.
    const auto offers = [this, &window](bool image, bool mesh) {
        input_actions_->refresh_availability();
        for (const auto& [id, wanted] : {std::pair{"mesh.from_region", image}, std::pair{"mesh.trace_image", image}, std::pair{"mesh.draw_image", image}, std::pair{"mesh.redraw", mesh}, std::pair{"mesh.fill", mesh}, std::pair{"mesh.retrace", mesh}, std::pair{"mesh.reset_shape", mesh},
                                         std::pair{"mesh.viewport_vertices", mesh}, std::pair{"mesh.viewport_edges", mesh}}) {
            const auto* button = window.findChild<QToolButton*>(QStringLiteral("dynamo.tool.mesh.") + QLatin1String(id));
            if (!button || button->isHidden() == wanted) return false;
        }
        return true;
    };
    const bool in_mesh_tab = tab_ == input::EditorTab::mesh;
    if (in_mesh_tab && !offers(true, false)) return fail(__LINE__);
    if (!menu_action("mesh.from_region") || document().revision() != before_conversion + 1 ||
        document().object(region->id) != region) return fail(__LINE__);
    if (in_mesh_tab && (!offers(false, true) || mesh_tool_ != MeshTool::vertex || !input_actions_->invoke("mesh.viewport_vertices") ||
                        mesh_tool_ != MeshTool::none)) return fail(__LINE__);
    // Fill shows more points inside the mesh, and writes them in one step.
    {
        scene_.prepare();
        input_actions_->refresh_availability();
        const auto plain = document().object(selected_object());
        const auto start = document().revision();
        auto* bar = window.findChild<QWidget*>("dynamo.image-trace");
        const auto part = [&](const char* name) { return bar->findChild<QPushButton*>(QStringLiteral("dynamo.image-trace.") + QLatin1String(name)); };
        const auto open = [&] {
            return input_actions_->invoke("mesh.fill") && bar->isVisible() && image_trace_ready() && image_trace_->reshape &&
                bar->findChild<QLabel*>("dynamo.image-trace.title")->text() == "Fill" &&
                bar->findChild<QSpinBox*>("dynamo.image-trace.alpha")->isHidden() && part("apply")->isEnabled();
        };
        if (!plain || !bar) return fail(__LINE__);
        bar->findChild<QSpinBox*>("dynamo.image-trace.detail")->setValue(8);
        if (!open() || !frame("02-fill-preview")) return fail(__LINE__);
        const auto few = image_trace_->fresh;
        bar->findChild<QSpinBox*>("dynamo.image-trace.detail")->setValue(16);
        if (image_trace_->fresh <= few || document().revision() != start) return fail(__LINE__);
        part("cancel")->click();
        if (image_trace_ || bar->isVisible() || document().revision() != start) return fail(__LINE__);
        bar->findChild<QSpinBox*>("dynamo.image-trace.detail")->setValue(8);
        if (!open()) return fail(__LINE__);
        part("apply")->click();
        const auto filled = document().object(plain->id);
        if (bar->isVisible() || document().revision() != start + 1 || selected_object() != plain->id ||
            std::get<MeshDefinition>(filled->rig).vertices.size() !=
                std::get<MeshDefinition>(plain->rig).vertices.size() + few ||
            !document().undo() || document().object(plain->id) != plain) return fail(__LINE__);
        scene_.prepare();
    }
    // Trace again follows the picture at the same place, and Reset goes back to the four corners.
    {
        const auto plain = document().object(selected_object());
        const auto& corners = std::get<MeshDefinition>(plain->rig);
        const auto start = document().revision();
        auto* bar = window.findChild<QWidget*>("dynamo.image-trace");
        auto* apply = bar->findChild<QPushButton*>("dynamo.image-trace.apply");
        auto* message = bar->findChild<QLabel*>("dynamo.image-trace.message");
        const auto shape = [&] { return std::get<MeshDefinition>(document().object(plain->id)->rig); };
        if (!input_actions_->invoke("mesh.reset_shape") || !bar->isVisible() || apply->isEnabled() ||
            !message->text().contains("already") ||
            !bar->findChild<QSpinBox*>("dynamo.image-trace.detail")->isHidden()) return fail(__LINE__);
        bar->findChild<QPushButton*>("dynamo.image-trace.cancel")->click();
        if (!input_actions_->invoke("mesh.retrace") || !apply->isEnabled() || !frame("02-trace-again")) return fail(__LINE__);
        apply->click();
        const auto traced = shape();
        if (document().revision() != start + 1 || traced.vertices.size() < 5 || selected_object() != plain->id) return fail(__LINE__);
        for (const auto& vertex : traced.vertices) {
            const auto map = mesh_uv_map(corners.vertices, corners.triangles, vertex.position);
            const auto away = map ? map->local_to_world(vertex.position) - vertex.uv : Vector2{1, 1};
            if (std::hypot(away.x, away.y) > 1e-9) return fail(__LINE__);
        }
        // An own edge goes away with its points, and the bar says so before Apply.
        std::optional<std::array<MeshVertexId, 2>> inner;
        std::map<std::pair<MeshVertexId, MeshVertexId>, int> uses;
        for (const auto& face : traced.triangles)
            for (std::size_t i = 0; i < 3; ++i) {
                const auto a = face.vertices[i], b = face.vertices[(i + 1) % 3];
                if (++uses[std::minmax(a, b)] == 2) inner = std::array{a, b};
            }
        if (!inner || !document().execute(EditMeshEdges{plain->id, traced.topology_revision, {*inner}})) return fail(__LINE__);
        if (!input_actions_->invoke("mesh.reset_shape") || !apply->isEnabled() ||
            !message->text().contains("Removes 1 own edge")) return fail(__LINE__);
        apply->click();
        const auto back = shape();
        if (back.vertices.size() != 4 || !back.edges.empty() || document().revision() != start + 3) return fail(__LINE__);
        for (const auto& vertex : corners.vertices)
            if (std::ranges::none_of(back.vertices, [&](const MeshVertex& entry) {
                    const auto away = entry.position - vertex.position, shift = entry.uv - vertex.uv;
                    return std::hypot(away.x, away.y) < 1e-6 && std::hypot(shift.x, shift.y) < 1e-9;
                })) return fail(__LINE__);
        if (!document().undo() || !document().undo() || !document().undo() || document().object(plain->id) != plain)
            return fail(__LINE__);
        scene_.prepare();
        input_actions_->refresh_availability();
    }
    // Draw takes a new outline point by point and writes it in one step.
    {
        const auto kept_tab = std::exchange(tab_, input::EditorTab::mesh);
        const auto kept_tool = mesh_tool_;
        const auto kept_mesh = mesh_attachment_;
        const auto plain = document().object(selected_object());
        const auto start = document().revision();
        auto* bar = window.findChild<QWidget*>("dynamo.image-trace");
        auto* apply = bar->findChild<QPushButton*>("dynamo.image-trace.apply");
        auto* cancel = bar->findChild<QPushButton*>("dynamo.image-trace.cancel");
        auto* words = bar->findChild<QLabel*>("dynamo.image-trace.message");
        const auto screen = [&](Vector2 at) {
            const auto corner = *picture_corners();
            return camera_.screen(corner[0] + (corner[1] - corner[0]) * at.x + (corner[3] - corner[0]) * at.y);
        };
        const auto pointer = [&](QEvent::Type type, Vector2 at, bool down) {
            const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
            QMouseEvent event(type, QPointF{at.x, at.y}, QPointF{at.x, at.y}, button, down ? Qt::LeftButton : Qt::NoButton, {});
            QCoreApplication::sendEvent(this, &event);
        };
        const auto press_at = [&](Vector2 at) {
            pointer(QEvent::MouseButtonPress, screen(at), true);
            pointer(QEvent::MouseButtonRelease, screen(at), false);
        };
        const auto pull = [&](Vector2 from, Vector2 to, bool release) {
            pointer(QEvent::MouseButtonPress, screen(from), true);
            pointer(QEvent::MouseMove, screen(to), true);
            if (release) pointer(QEvent::MouseButtonRelease, screen(to), false);
        };
        const auto& drawn = [&]() -> const std::vector<Vector2>& { return outline_->now.points; };
        if (!plain || !input_actions_->invoke("mesh.redraw") || !drawing_outline() || !picture_corners() || !bar->isVisible() ||
            apply->isEnabled() || mesh_tool_ != MeshTool::none || outline_->old_points.size() != 4 || !scene_.has_mesh_preview())
            return fail(__LINE__);
        for (const auto at : {Vector2{0.2, 0.2}, Vector2{0.8, 0.8}, Vector2{0.8, 0.2}, Vector2{0.2, 0.8}}) press_at(at);
        if (drawn().size() != 4 || outline_->crossing.size() != 2 || apply->isEnabled() || !words->text().contains("cross") ||
            !frame("02-draw-crossing")) return fail(__LINE__);
        if (!history_label(false).endsWith("Drawing Step") || !input_actions_->invoke("history.undo") ||
            !input_actions_->invoke("history.undo") || drawn().size() != 2 || !input_actions_->invoke("history.redo") ||
            drawn().size() != 3 || !apply->isEnabled() || document().revision() != start) return fail(__LINE__);
        // The next click snaps to the corner that is there already, and the pointer outside stays at the border.
        const auto beside = screen({0, 0}) + Vector2{4, -3};
        pointer(QEvent::MouseButtonPress, beside, true);
        pointer(QEvent::MouseButtonRelease, beside, false);
        if (drawn().size() != 4 || std::hypot(drawn()[3].x, drawn()[3].y) > 1e-9) return fail(__LINE__);
        // A line takes a point, a drag moves it, and a cancelled drag leaves it.
        press_at({0.8, 0.5});
        if (drawn().size() != 5 || std::abs(drawn()[2].y - 0.5) > 0.02) return fail(__LINE__);
        pull(drawn()[2], {0.95, 0.5}, true);
        const auto moved = drawn();
        if (moved.size() != 5 || std::abs(moved[2].x - 0.95) > 0.02) return fail(__LINE__);
        pull(moved[2], {0.6, 0.55}, false);
        if (!dragging_outline() || drawn() == moved) return fail(__LINE__);
        cancel_input();
        if (dragging_outline() || drawn() != moved || !scene_.has_mesh_preview()) return fail(__LINE__);
        if (!delete_mesh_selection() || drawn().size() != 4 || !input_actions_->invoke("history.undo") || drawn() != moved)
            return fail(__LINE__);
        // The first point closes the shape. Then a click beside it adds nothing.
        press_at(moved.front());
        if (!outline_->now.closed || outline_->faces.size() != 3 || !frame("02-draw-closed")) return fail(__LINE__);
        press_at({0.3, 0.95});
        if (drawn() != moved) return fail(__LINE__);
        // Another object keeps the drawing, and another command does not replace it.
        select_object({});
        if (drawing_outline() || drawn_outline_points() != 5 || history_label(false).endsWith("Drawing Step")) return fail(__LINE__);
        resume_outline();
        if (!drawing_outline() || !input_actions_->invoke("mesh.fill") || drawn_outline_points() != 5 ||
            bar->findChild<QLabel*>("dynamo.image-trace.title")->text() != "Draw" || !apply->isEnabled()) return fail(__LINE__);
        if (document().revision() != start || !input_actions_->invoke("mesh.finish_outline")) return fail(__LINE__);
        const auto shaped = document().object(plain->id);
        const auto& result = std::get<MeshDefinition>(shaped->rig);
        const auto& before = std::get<MeshDefinition>(plain->rig);
        if (outline_ || bar->isVisible() || document().revision() != start + 1 || result.vertices.size() != 5 ||
            result.triangles.size() != 3 || selected_object() != plain->id || mesh_tool_ != MeshTool::vertex || scene_.has_mesh_preview())
            return fail(__LINE__);
        // The corner that was used again is the same point, and the picture did not move.
        if (std::ranges::count_if(result.vertices, [&](const MeshVertex& vertex) {
                return std::ranges::find(before.vertices, vertex.id, &MeshVertex::id) != before.vertices.end();
            }) != 1) return fail(__LINE__);
        for (const auto& vertex : result.vertices) {
            const auto away = mesh_uv_map(before.vertices, before.triangles, vertex.position)->local_to_world(vertex.position) - vertex.uv;
            if (std::hypot(away.x, away.y) > 1e-9) return fail(__LINE__);
        }
        if (!document().undo() || document().object(plain->id) != plain) return fail(__LINE__);
        scene_.prepare();
        if (!input_actions_->invoke("mesh.redraw")) return fail(__LINE__);
        press_at({0.3, 0.3});
        cancel->click();
        if (outline_ || bar->isVisible() || document().revision() != start + 2 || scene_.has_mesh_preview()) return fail(__LINE__);
        qInfo("Drawn mesh outline verified with its own steps, snapping, one project step and Cancel");
        activate_mesh_tool(kept_tool, kept_mesh, {});
        tab_ = kept_tab;
        scene_.prepare();
        input_actions_->refresh_availability();
    }
    // A drag from point to point draws an own edge that stays when a point moves. Delete removes it.
    {
        const auto plain = document().object(selected_object());
        const auto& corners = std::get<MeshDefinition>(plain->rig);
        const auto shared = [&](std::uint32_t row) {
            return std::ranges::count_if(corners.triangles, [&](const MeshTriangle& face) {
                return std::ranges::contains(face.vertices, corners.vertices[row].id);
            }) == 2;
        };
        const std::array free = shared(0) ? std::array{1U, 3U} : std::array{0U, 2U};
        if (corners.vertices.size() != 4 || !input_actions_->invoke("mesh.viewport_edges") ||
            mesh_tool_ != MeshTool::edge) return fail(__LINE__);
        scene_.prepare();
        const auto at = [&](std::uint32_t row) { return camera_.screen(mesh_world(*mesh_item(), row)); };
        const auto pointer = [&](QEvent::Type type, Vector2 place, Qt::MouseButton button, Qt::MouseButtons held) {
            QMouseEvent event(type, QPointF(place.x, place.y), QPointF(place.x, place.y), button, held, {});
            return route_pointer(event);
        };
        const auto pull = [&](Vector2 from, Vector2 to) {
            return pointer(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton) &&
                pointer(QEvent::MouseMove, (from + to) * 0.5, Qt::NoButton, Qt::LeftButton) &&
                pointer(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton) &&
                pointer(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        };
        const auto start = document().revision();
        // Beside a point, and along the outline, nothing changes.
        if (!pull(at(free[0]), (at(0) + at(1) + at(2) + at(3)) * 0.25 + Vector2{25, 0}) || !pull(at(0), at(1)) ||
            document().revision() != start) return fail(__LINE__);
        if (!pull(at(free[0]), at(free[1])) || document().revision() != start + 1) return fail(__LINE__);
        const auto drawn = std::get<MeshDefinition>(document().object(plain->id)->rig);
        if (drawn.edges.size() != 1 || drawn.triangles == corners.triangles || mesh_selection_.size() != 1 ||
            !frame("03-own-edge") || !input_actions_->invoke("mesh.viewport_delete") || document().revision() != start + 2 ||
            !std::get<MeshDefinition>(document().object(plain->id)->rig).edges.empty() || !mesh_selection_.empty() ||
            !document().undo() || !document().undo() || document().object(plain->id) != plain ||
            !input_actions_->invoke("mesh.viewport_edges") || mesh_tool_ != MeshTool::none) return fail(__LINE__);
        scene_.prepare();
    }
    const auto mesh_id = selected_object();
    const auto converted = document().object(mesh_id);
    if (!converted || !std::holds_alternative<MeshDefinition>(converted->rig)) return fail(__LINE__);
    const auto& quad = std::get<MeshDefinition>(converted->rig);
    scene_.prepare();
    // The new mesh shows its edges in the Mesh tab before a tool is chosen.
    {
        const auto kept = std::exchange(tab_, input::EditorTab::mesh);
        const auto* shown = shown_mesh();
        const auto drawn = frame("01b-new-mesh");
        tab_ = input::EditorTab::rig;
        const bool hidden_elsewhere = !shown_mesh();
        tab_ = kept;
        if (!shown || shown->mesh->indices.size() != 6 || !drawn || !hidden_elsewhere) return fail(__LINE__);
        // A point tool follows the selection to a mesh. Escape leaves the tool and keeps the mesh.
        tab_ = input::EditorTab::mesh;
        const auto chosen = selected_object();
        const bool started = input_actions_->invoke("mesh.viewport_vertices") && mesh_item();
        const auto attachment = mesh_attachment_;
        select_object({});
        const bool left = !mesh_item() && mesh_tool_ == MeshTool::vertex;
        select_object(chosen);
        const bool followed = mesh_item() && mesh_attachment_ == attachment && mesh_tool_ == MeshTool::vertex;
        const bool escaped = input_actions_->invoke("selection.clear") && mesh_tool_ == MeshTool::none &&
            selected_object() == chosen && !transforms_enabled();
        const bool cleared = input_actions_->invoke("selection.clear") && selected_.empty();
        select_object(chosen);
        // Escape also leaves a point tool that has no open mesh.
        const bool again = input_actions_->invoke("mesh.viewport_vertices");
        select_object({});
        const bool ended = again && !mesh_item() && input_actions_->invoke("selection.clear") && mesh_tool_ == MeshTool::none;
        // With a point tool on, a mesh that was just made opens with the next frame.
        select_object(chosen);
        const bool restarted = input_actions_->invoke("mesh.viewport_vertices");
        select_object({});
        const bool removed = document().undo().has_value();
        scene_.prepare();
        const bool made = removed && document().redo().has_value();
        select_object(chosen);
        const bool waits = made && !mesh_attachment_ && mesh_tool_ == MeshTool::vertex;
        schedule_draw();
        QElapsedTimer drawn_by;
        drawn_by.start();
        while (!mesh_attachment_ && drawn_by.elapsed() < 2000) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        const bool opened = mesh_item() && mesh_attachment_ == attachment;
        select_tool(mode_ == 'n' ? 'g' : mode_);
        tab_ = kept;
        if (!started || !left || !followed || !escaped || !cleared || !ended || !restarted || !waits || !opened) {
            qWarning() << "Mesh tab tool check" << started << left << followed << escaped << cleared << ended << restarted
                       << waits << opened;
            return fail(__LINE__);
        }
    }
    if (quad.vertices.size() != 4 || quad.triangles.size() != 2 || !document().undo() ||
        document().object(mesh_id) || !document().redo() || document().object(mesh_id) != converted)
        return fail(__LINE__);

    const auto slot_records = document().children(region->parent);
    const auto attachment_id = std::ranges::find_if(slot_records, [&](ObjectId id) {
        const auto record = document().object(id);
        const auto* attachment = record ? std::get_if<MeshAttachmentDefinition>(&record->rig) : nullptr;
        return attachment && attachment->mesh == mesh_id;
    });
    if (attachment_id == slot_records.end()) return fail(__LINE__);
    select_object(*attachment_id);
    scene_.prepare();
    const auto edited_id = link ? owner->id : *attachment_id;
    const auto unedited = document().object(edited_id);
    const auto original_attachment = document().object(*attachment_id);
    // The Inspector rows apply one coefficient at a time.
    const auto property = [&](const char* name) {
        return window.findChild<QDoubleSpinBox*>(QStringLiteral("dynamo.property.mesh_attachment.uv_") + QString::fromLatin1(name));
    };
    const std::array uv_edits{std::pair{"xx", 0.}, std::pair{"xy", 1.}, std::pair{"yx", -1.},
                              std::pair{"yy", 0.}, std::pair{"y", 1.}};
    const auto uv_revision = document().revision();
    if (!menu_action("mesh.attachment_uv")) return fail(__LINE__);
    for (const auto& [name, value] : uv_edits) {
        auto* field = property(name);
        if (!field || !field->isEnabled()) return fail(__LINE__);
        field->setValue(value);
        QMetaObject::invokeMethod(field, "editingFinished", Qt::DirectConnection);
    }
    const auto uv_steps = [&](bool undo) {
        for (std::size_t i = 0; i < uv_edits.size(); ++i)
            if (!(undo ? document().undo() : document().redo())) return false;
        return true;
    };
    if (document().revision() != uv_revision + uv_edits.size() ||
        document().object(mesh_id) != converted) return fail(__LINE__);
    const auto changed_uv = document().object(edited_id);
    const auto expected_uv = Transform2D{{0, 1, -1, 0}, {0, 1}};
    if (!changed_uv) return fail(__LINE__);
    if (link) {
        const auto& edited_link = std::get<CharacterDefinition>(changed_uv->rig);
        const auto changed = edited_link.regions.find(*attachment_id);
        if (changed == edited_link.regions.end() || changed->second.uv_transform != expected_uv ||
            document().object(*attachment_id) != original_attachment) return fail(__LINE__);
    } else if (std::get<MeshAttachmentDefinition>(changed_uv->rig).uv_transform != expected_uv) return fail(__LINE__);
    const auto prepared_uv_matches = [&](const Transform2D& transform) {
        scene_.prepare();
        const auto rendered = std::ranges::find(scene_.items, *attachment_id, &render::Item::id);
        return rendered != scene_.items.end() && rendered->mesh &&
            std::ranges::equal(rendered->mesh->vertices, quad.vertices,
                [&](const auto& prepared, const MeshVertex& source) {
                    const auto uv = transform.local_to_world(source.uv);
                    return prepared.u == static_cast<float>(uv.x) && prepared.v == static_cast<float>(uv.y);
                });
    };
    if (!prepared_uv_matches(expected_uv) || !frame("01a-attachment-uv") ||
        !uv_steps(true) || document().object(edited_id) != unedited ||
        !prepared_uv_matches({}) || !uv_steps(false) || document().object(edited_id) != changed_uv ||
        !prepared_uv_matches(expected_uv)) return fail(__LINE__);
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto uv_encoded = ProjectFormat::encode(document());
    if (!uv_encoded) return fail(__LINE__);
    const auto uv_decoded = ProjectFormat::decode(*uv_encoded);
    if (!uv_decoded || (*uv_decoded)->object(edited_id) != changed_uv) return fail(__LINE__);
    const auto uv_repeated = ProjectFormat::encode(**uv_decoded);
    if (!uv_repeated || *uv_repeated != *uv_encoded) return fail(__LINE__);
#endif
    if (!menu_action("mesh.attachment_uv")) return fail(__LINE__);
    // A character override resets as a whole.
    for (const auto& [name, value] : uv_edits) {
        auto* button = window.findChild<QToolButton*>(QStringLiteral("dynamo.property.mesh_attachment.uv_%1.reset").arg(QString::fromLatin1(name)));
        if (!button) return fail(__LINE__);
        if (!button->isHidden()) button->click();
    }
    if (document().object(edited_id) != unedited) return fail(__LINE__);
    scene_.prepare();
    enum class UvPreviewExit { cancel, selection, attachment, owner, mode, tool, session, shared, pinned, revision, commit };
    bool uv_preview_delivered = false;
    std::function<void()> use_uv_panel;
    bool uv_mode_round_trip = false;
    bool uv_owner_round_trip = false;
    bool uv_tool_changed = false;
    bool uv_document_reopened = false;
    bool uv_revision_delivered = false;
    ObjectId shared_attachment;
    bool shared_selection_delivered = false;
    bool hover_before_reopen = false;
    bool hover_cleared_on_reopen = false;
    const auto drag_uv = [&](UvPreviewExit exit, const QString& reopen_path = {}) {
        uv_preview_delivered = false;
        use_uv_panel = [&, exit, reopen_path] {
            auto* panel = window.findChild<QWidget*>("dynamo.uv");
            if (!panel || panel->isHidden() || QApplication::activeModalWidget()) return;
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            auto* canvas = static_cast<AttachmentUvCanvas*>(panel->findChild<QWidget*>("mesh.attachment_uv_canvas"));
            if (!canvas) return;
            if (panel->layout()) panel->layout()->activate();
            const QPointF start(canvas->width() / 2.0, canvas->height() / 2.0);
            const QPointF end = start + QPointF(canvas->plot().width() / 4.0, 0);
            QMouseEvent press(QEvent::MouseButtonPress, start, start, Qt::LeftButton, Qt::LeftButton, {});
            QMouseEvent move(QEvent::MouseMove, end, end, Qt::NoButton, Qt::LeftButton, {});
            QMouseEvent release(QEvent::MouseButtonRelease, end, end, Qt::LeftButton, Qt::NoButton, {});
            QApplication::sendEvent(canvas, &press);
            QApplication::sendEvent(canvas, &move);
            uv_preview_delivered = true;
            if (exit == UvPreviewExit::selection) {
                select_object({});
                select_object(*attachment_id);
            }
            if (exit == UvPreviewExit::attachment) {
                select_object(region->id);
                select_object(*attachment_id);
            }
            if (exit == UvPreviewExit::owner) {
                preview_character({});
                uv_owner_round_trip = !previewed_character();
                preview_character(owner->id);
                uv_owner_round_trip &= previewed_character() == owner->id;
                select_object(*attachment_id);
            }
            if (exit == UvPreviewExit::mode) {
                uv_mode_round_trip = input_actions_->invoke("animation.mode") &&
                    input_actions_->mode() == input::EditorMode::animate &&
                    input_actions_->invoke("animation.mode") &&
                    input_actions_->mode() == input::EditorMode::setup;
            }
            if (exit == UvPreviewExit::tool) {
                const auto prior = mesh_tool_;
                const auto action = prior == MeshTool::edge ? "mesh.viewport_vertices" : "mesh.viewport_edges";
                uv_tool_changed = input_actions_->invoke(action) && mesh_tool_ != prior;
                select_object(*attachment_id);
            }
            if (exit == UvPreviewExit::shared) {
                select_object(shared_attachment);
                shared_selection_delivered = selected_object() == shared_attachment;
                select_object(*attachment_id);
            }
            if (exit == UvPreviewExit::session || exit == UvPreviewExit::pinned) {
                const QPointF hover_at(40, 40);
                QMouseEvent hover(QEvent::MouseMove, hover_at, hover_at, Qt::NoButton, Qt::NoButton, {});
                hover_before_reopen = route_pointer(hover) && hover.isAccepted() &&
                    outline_pointer_ == Vector2{40, 40};
                uv_document_reopened = open_project(reopen_path);
                hover_cleared_on_reopen = !outline_pointer_;
            }
            if (exit == UvPreviewExit::revision) {
                const auto current = document().object(region->id);
                uv_revision_delivered = current && document().execute(
                    RenameObject{current->id, current->name + " UV preview revision"}).has_value();
            }
            QApplication::sendEvent(canvas, &release);
            panel->findChild<QPushButton*>(exit == UvPreviewExit::cancel ? "dynamo.uv.cancel" : "dynamo.uv.apply")->click();
            uv_preview_delivered = panel->isHidden();
        };
    };
    const auto uv_action = [&] {
        if (!menu_action("mesh.drag_attachment_uv")) return false;
        use_uv_panel();
        return true;
    };
    const auto drag_revision = document().revision();
    const auto drag_history = document().history_usage();
    for (const auto exit : {UvPreviewExit::cancel, UvPreviewExit::selection, UvPreviewExit::attachment,
                            UvPreviewExit::owner, UvPreviewExit::mode, UvPreviewExit::tool}) {
        if (exit == UvPreviewExit::owner && !link) continue;
        drag_uv(exit);
        if (!uv_action() || !uv_preview_delivered ||
            document().revision() != drag_revision || document().object(edited_id) != unedited ||
            document().object(mesh_id) != converted || document().object(*attachment_id) != original_attachment ||
            document().history_usage().undo_entries != drag_history.undo_entries ||
            document().history_usage().redo_entries != drag_history.redo_entries ||
            !prepared_uv_matches({})) return fail(__LINE__);
        if (exit != UvPreviewExit::cancel && !mesh_edit_message_.contains("authoring context changed"))
            return fail(__LINE__);
        if (exit == UvPreviewExit::mode && !uv_mode_round_trip) return fail(__LINE__);
        if (exit == UvPreviewExit::owner && !uv_owner_round_trip) return fail(__LINE__);
        if (exit == UvPreviewExit::tool && (!uv_tool_changed || mesh_gesture_ || !mesh_selection_.empty()))
            return fail(__LINE__);
    }
    const auto uv_source_region = document().object(region->id);
    drag_uv(UvPreviewExit::revision);
    if (!uv_action() || !uv_preview_delivered || !uv_revision_delivered ||
        mesh_edit_message_ != "Expected revision is stale" || mesh_gesture_ || !mesh_selection_.empty() ||
        document().revision() != drag_revision + 1 ||
        document().history_usage().undo_entries != drag_history.undo_entries + 1 ||
        document().history_usage().redo_entries != 0 || document().object(edited_id) != unedited ||
        document().object(mesh_id) != converted || document().object(*attachment_id) != original_attachment ||
        !prepared_uv_matches({}) || !document().undo() || document().object(region->id) != uv_source_region)
        return fail(__LINE__);
    const auto commit_revision = document().revision();
    drag_uv(UvPreviewExit::commit);
    if (!uv_action() || !uv_preview_delivered ||
        document().revision() != commit_revision + 1 ||
        document().history_usage().undo_entries != drag_history.undo_entries + 1 ||
        document().object(mesh_id) != converted) return fail(__LINE__);
    const auto dragged = document().object(edited_id);
    if (!dragged) return fail(__LINE__);
    auto dragged_transform = std::optional<Transform2D>{};
    if (link) {
        const auto& regions = std::get<CharacterDefinition>(dragged->rig).regions;
        if (const auto found = regions.find(*attachment_id); found != regions.end())
            dragged_transform = found->second.uv_transform;
    } else {
        dragged_transform = std::get<MeshAttachmentDefinition>(dragged->rig).uv_transform;
    }
    if (dragged_transform != Transform2D{{}, {0.25, 0}} || !prepared_uv_matches(*dragged_transform) ||
        !frame("01b-drag-attachment-uv") || !document().undo() ||
        document().object(edited_id) != unedited || !document().redo() ||
        document().object(edited_id) != dragged) return fail(__LINE__);
    qInfo("Native attachment UV verified isolated ownership, render mapping, history and reset");
    const auto tool = [&](const char* action, MeshTool expected) {
        select_object(mesh_id);
        scene_.prepare();
        return ((mesh_tool_ == expected && mesh_item()) || input_actions_->invoke(QString::fromLatin1(action))) &&
            mesh_tool_ == expected && mesh_item();
    };
    const auto vertex = [&](std::uint32_t index) { return camera_.screen(mesh_world(*mesh_item(), index)); };
    const auto check = [&](const char* action, const auto& valid, const QString& proof = {}) {
        const auto old = document().object(mesh_id);
        const auto revision = document().revision();
        const auto usage = document().history_usage();
        if (!menu_action(action) || document().revision() != revision + 1 ||
            document().history_usage().undo_entries != usage.undo_entries + 1) {
            qWarning() << action << "did not commit" << mesh_edit_message_ << mesh_selection_.size();
            return false;
        }
        const auto edited = document().object(mesh_id);
        if (!edited || !valid(std::get<MeshDefinition>(edited->rig))) {
            qWarning() << action << "produced unexpected geometry";
            return false;
        }
        if ((!proof.isEmpty() && !frame(proof)) || !document().undo() ||
            document().object(mesh_id) != old || !document().redo() || document().object(mesh_id) != edited)
            return false;
        qInfo() << "Native viewport topology committed with exact undo/redo" << action;
        return true;
    };
    const auto hover_revision = document().revision();
    const auto hover_history = document().history_usage();
    const auto hover_overlay = [&](Vector2 at) {
        const QPointF position(at.x, at.y);
        QMouseEvent move(QEvent::MouseMove, position, position, Qt::NoButton, Qt::NoButton, {});
        if (!route_pointer(move) || !move.isAccepted() || outline_pointer_ != at)
            return std::ptrdiff_t{-1};
        geometry_.rebuild({});
        draw_mesh_edit();
        return std::ranges::count(geometry_.vertices, render::white, &render::Vertex::color);
    };
    for (const auto& [action, kind] : std::array{
            std::pair{"mesh.viewport_vertices", MeshTool::vertex},
            std::pair{"mesh.viewport_edges", MeshTool::edge},
            std::pair{"mesh.viewport_faces", MeshTool::face}}) {
        if (!tool(action, kind) || outline_pointer_ || !mesh_selection_.empty()) return fail(__LINE__);
        // With Edges the points answer, and the automatic edges do not.
        const auto at = kind != MeshTool::face ? vertex(0)
            : (vertex(0) + vertex(1) + vertex(2)) * (1.0 / 3.0);
        const Vector2 outside{-10000, -10000};
        const auto baseline = hover_overlay(outside);
        if (baseline < 0 || hover_overlay(at) <= baseline || hover_overlay(outside) != baseline ||
            document().object(mesh_id) != converted || document().revision() != hover_revision ||
            document().history_usage().undo_entries != hover_history.undo_entries ||
            document().history_usage().redo_entries != hover_history.redo_entries)
            return fail(__LINE__);
        if (hover_overlay(at) <= baseline) return fail(__LINE__);
    }
    if (!tool("mesh.viewport_vertices", MeshTool::vertex)) return fail(__LINE__);
    const auto hover_attachment = document().object(*attachment_id);
    const auto clear_hover_context = [&] {
        return !mesh_gesture_ && mesh_selection_.empty() && document().object(mesh_id) == converted &&
            document().object(*attachment_id) == hover_attachment && document().object(edited_id) == dragged &&
            document().revision() == hover_revision &&
            document().history_usage().undo_entries == hover_history.undo_entries &&
            document().history_usage().redo_entries == hover_history.redo_entries;
    };
    if (hover_overlay(vertex(0)) < 0) return fail(__LINE__);
    select_object(region->id);
    if (mesh_item() || !clear_hover_context() || !tool("mesh.viewport_vertices", MeshTool::vertex))
        return fail(__LINE__);
    if (hover_overlay(vertex(0)) < 0 || !input_actions_->invoke("animation.mode") ||
        input_actions_->mode() != input::EditorMode::animate || outline_pointer_ || !clear_hover_context() ||
        !input_actions_->invoke("animation.mode") || input_actions_->mode() != input::EditorMode::setup ||
        !tool("mesh.viewport_vertices", MeshTool::vertex)) return fail(__LINE__);
    if (link) {
        if (hover_overlay(vertex(0)) < 0) return fail(__LINE__);
        preview_character({});
        if (previewed_character() || outline_pointer_ || mesh_item() || !clear_hover_context())
            return fail(__LINE__);
        preview_character(owner->id);
        if (previewed_character() != owner->id || !tool("mesh.viewport_vertices", MeshTool::vertex))
            return fail(__LINE__);
    }
    const auto drag_start = vertex(0);
    const QPointF from(drag_start.x, drag_start.y);
    const auto to = from + QPointF(QApplication::startDragDistance() + 4, 0);
    QMouseEvent press(QEvent::MouseButtonPress, from, from, Qt::LeftButton, Qt::LeftButton, {});
    QMouseEvent move(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton, {});
    QMouseEvent release(QEvent::MouseButtonRelease, to, to, Qt::LeftButton, Qt::NoButton, {});
    if (!route_pointer(press) || !route_pointer(move) || !mesh_gesture_ || mesh_gesture_->marquee ||
        mesh_gesture_->delta == Vector2{} || document().revision() != hover_revision)
        return fail(__LINE__);
    const auto source_region = document().object(region->id);
    if (!source_region || !document().execute(RenameObject{region->id, source_region->name + " revised"}) ||
        !route_pointer(release) || mesh_gesture_ || pressed_button_ != Qt::NoButton ||
        document().revision() != hover_revision + 1 || document().object(mesh_id) != converted ||
        document().history_usage().undo_entries != hover_history.undo_entries + 1 ||
        document().history_usage().redo_entries != 0 || !document().undo() ||
        document().object(region->id) != source_region || document().object(mesh_id) != converted)
        return fail(__LINE__);
    if (!tool("mesh.viewport_edges", MeshTool::edge) || !frame("02-converted")) return fail(__LINE__);
    if (!menu_action("mesh.viewport_bind_overlay") || !mesh_bind_overlay_ || !frame("02a-bind-overlay") ||
        !menu_action("mesh.viewport_bind_overlay") || mesh_bind_overlay_) return fail(__LINE__);
    if (!click((vertex(0) + vertex(2)) * 0.5, input::primary_modifier()) ||
        !check("mesh.viewport_flip", [&](const MeshDefinition& edited) {
            return edited.vertices == quad.vertices && edited.triangles.size() == 2 &&
                std::ranges::equal(edited.triangles, quad.triangles, {}, &MeshTriangle::id, &MeshTriangle::id) &&
                std::ranges::all_of(edited.triangles, [&](const auto& face) {
                    return std::ranges::find(face.vertices, quad.vertices[1].id) != face.vertices.end() &&
                        std::ranges::find(face.vertices, quad.vertices[3].id) != face.vertices.end();
                });
        }, "03-flip") || !document().undo()) return fail(__LINE__);
    if (!tool("mesh.viewport_edges", MeshTool::edge) || !click((vertex(0) + vertex(2)) * 0.5, input::primary_modifier()) ||
        !check("mesh.viewport_split", [&](const MeshDefinition& edited) {
            return edited.vertices.size() == 5 && edited.triangles.size() == 4 &&
                std::ranges::equal(quad.vertices, std::span(edited.vertices).first(4)) &&
                edited.vertices.back().uv == lerp(quad.vertices[0].uv, quad.vertices[2].uv, 0.5) &&
                edited.vertices.back().influences == quad.vertices[0].influences;
        }, "04-split") || !document().undo()) return fail(__LINE__);
    if (!tool("mesh.viewport_faces", MeshTool::face) || !click((vertex(0) + vertex(1) + vertex(2)) * (1.0 / 3.0)))
        return fail(__LINE__);
    const auto confirm_rebuild = [&] {
        QTimer::singleShot(0, &dialog_callbacks, [] {
            if (auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                if (auto* yes = dialog->button(QMessageBox::Yes)) yes->click();
        });
    };
    if (!check("mesh.viewport_delete", [&](const MeshDefinition& edited) {
            return edited.vertices == quad.vertices && edited.triangles.size() == 1 &&
                edited.triangles.front() == quad.triangles.back();
        }, "05-delete-face")) return fail(__LINE__);

    if (!tool("mesh.viewport_vertices", MeshTool::vertex) || !click(vertex(0)) || !click(vertex(1), input::primary_modifier()) ||
        !click(vertex(2), input::primary_modifier()) ||
        !check("mesh.viewport_add_face", [&](const MeshDefinition& edited) {
            return edited.vertices == quad.vertices && edited.triangles.size() == 2 &&
                edited.triangles.front() == quad.triangles.back() &&
                edited.triangles.back().id != quad.triangles.front().id;
        }, "06-create-face")) return fail(__LINE__);

    const auto boundary_dialog = [&](const QString& text, bool accept) {
        QTimer::singleShot(0, &dialog_callbacks, [text, accept] {
            if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
                dialog->setTextValue(text);
                if (accept) dialog->accept();
                else dialog->reject();
            }
        });
    };
    boundary_dialog("1, 2, 3, 4", false);
    const auto revision = document().revision();
    const auto usage = document().history_usage();
    if (!input_actions_->invoke("mesh.viewport_triangulate") || document().revision() != revision ||
        document().history_usage().undo_entries != usage.undo_entries) return fail(__LINE__);
    const auto boundary_source = document().object(mesh_id);
    for (const auto* invalid : {"1, 3, 2, 4", "1, 2, 3, 2", "1, 2",
                               "1, 2, 3, 4 | 1, 3; 2, 4",
                               "1, 2, 3, 4; 1, 2, 3", "1, 2, 3, 4 | 1, 1"}) {
        mesh_edit_message_.clear();
        boundary_dialog(invalid, true);
        if (!menu_action("mesh.viewport_triangulate") || document().revision() != revision ||
            document().object(mesh_id) != boundary_source ||
            document().history_usage().undo_entries != usage.undo_entries ||
            document().history_usage().redo_entries != usage.redo_entries ||
            mesh_edit_message_.isEmpty()) return fail(__LINE__);
    }
    QTimer::singleShot(0, &dialog_callbacks, [&] {
        select_object(region->id);
        if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
            dialog->setTextValue("1, 2, 3, 4");
            dialog->accept();
        }
    });
    if (!input_actions_->invoke("mesh.viewport_triangulate") || document().revision() != revision ||
        document().history_usage().undo_entries != usage.undo_entries ||
        !mesh_edit_message_.contains("authoring context changed")) return fail(__LINE__);
    if (!tool("mesh.viewport_vertices", MeshTool::vertex)) return fail(__LINE__);
    bool mode_round_trip = false;
    QTimer::singleShot(0, &dialog_callbacks, [&] {
        if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
            mode_round_trip = input_actions_->invoke("animation.mode") &&
                input_actions_->mode() == input::EditorMode::animate &&
                input_actions_->invoke("animation.mode");
            dialog->setTextValue("1, 2, 3, 4");
            dialog->accept();
        }
    });
    if (!input_actions_->invoke("mesh.viewport_triangulate") || !mode_round_trip ||
        document().revision() != revision || document().history_usage().undo_entries != usage.undo_entries ||
        !mesh_edit_message_.contains("authoring context changed") ||
        !tool("mesh.viewport_vertices", MeshTool::vertex)) return fail(__LINE__);
    if (!input_actions_->invoke("animation.mode") || input_actions_->mode() != input::EditorMode::animate)
        return fail(__LINE__);
    const bool animate_blocked = !input_actions_->invoke("mesh.viewport_triangulate");
    if (!input_actions_->invoke("animation.mode") || !tool("mesh.viewport_vertices", MeshTool::vertex))
        return fail(__LINE__);
    if (!animate_blocked || document().revision() != revision) return fail(__LINE__);
    boundary_dialog("1, 2, 3, 4", true);
    if (!check("mesh.viewport_triangulate", [&](const MeshDefinition& edited) {
            return edited.vertices == quad.vertices && edited.triangles.size() == 2;
        }, "07-triangulate")) return fail(__LINE__);
    // Create a different diagonal so the automatic rebuild exercises a real change.
    if (!tool("mesh.viewport_edges", MeshTool::edge)) return fail(__LINE__);
    const auto manual = document().object(mesh_id);
    const auto& manually_triangulated = std::get<MeshDefinition>(manual->rig);
    const auto& a = manually_triangulated.triangles.front().vertices;
    const auto& b = manually_triangulated.triangles.back().vertices;
    std::array<std::uint32_t, 2> diagonal{};
    std::size_t shared = 0;
    for (std::uint32_t i = 0; i < manually_triangulated.vertices.size(); ++i) {
        const auto id = manually_triangulated.vertices[i].id;
        if (std::ranges::find(a, id) != a.end() && std::ranges::find(b, id) != b.end()) {
            if (shared == diagonal.size()) return fail(__LINE__);
            diagonal[shared++] = i;
        }
    }
    if (shared != diagonal.size() || !click((vertex(diagonal[0]) + vertex(diagonal[1])) * 0.5, input::primary_modifier()) ||
        !check("mesh.viewport_flip", [&](const MeshDefinition& edited) {
            return edited.vertices == quad.vertices && edited.triangles != manually_triangulated.triangles;
        })) return fail(__LINE__);
    const auto staged_mesh = document().object(mesh_id);
    const auto staged_revision = document().revision();
    const auto staged_history = document().history_usage();
    bool revision_changed_in_dialog = false;
    QTimer::singleShot(0, &dialog_callbacks, [&] {
        auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!dialog || !dialog->text().contains("preserve selected edges")) return;
        auto result = document().execute(RenameObject{mesh_id, "Staged contour fixture"});
        revision_changed_in_dialog = result.has_value();
        if (!result) qWarning() << QString::fromStdString(result.error().detail);
        if (auto* yes = dialog->button(QMessageBox::Yes)) yes->click();
    });
    if (!menu_action("mesh.viewport_triangulate_outline") || !revision_changed_in_dialog ||
        document().revision() != staged_revision + 1 ||
        document().history_usage().undo_entries != staged_history.undo_entries + 1 ||
        document().history_usage().redo_entries != 0 ||
        document().object(mesh_id)->rig != staged_mesh->rig ||
        (!mesh_edit_message_.contains("authoring context changed") &&
         mesh_edit_message_ != "Expected revision is stale")) {
        qWarning() << "Staged outline rejection" << revision_changed_in_dialog << mesh_edit_message_
                   << document().revision() << staged_revision << document().history_usage().undo_entries
                   << staged_history.undo_entries << (document().object(mesh_id) == staged_mesh);
        return fail(__LINE__);
    }
    if (!document().undo() || document().object(region->id) != region ||
        document().object(mesh_id) != staged_mesh) return fail(__LINE__);
    confirm_rebuild();
    if (!check("mesh.viewport_triangulate_outline", [&](const MeshDefinition& edited) {
            return edited.vertices == quad.vertices && edited.triangles.size() == 2;
        }, "07a-auto-triangulate")) return fail(__LINE__);
    if (!tool("mesh.viewport_vertices", MeshTool::vertex)) return fail(__LINE__);
    const auto triangulated = document().object(mesh_id);
    const auto& topology = std::get<MeshDefinition>(triangulated->rig);
    const auto corner = std::ranges::find_if(topology.vertices, [&](const auto& item) {
        return std::ranges::count_if(topology.triangles, [&](const auto& face) {
            return std::ranges::find(face.vertices, item.id) != face.vertices.end();
        }) == 1;
    });
    if (corner == topology.vertices.end()) return fail(__LINE__);
    const auto removed = corner->id;
    if (!click(vertex(static_cast<std::uint32_t>(corner - topology.vertices.begin())))) return fail(__LINE__);
    if (!check("mesh.viewport_delete", [&](const MeshDefinition& edited) {
            return std::ranges::equal(edited.vertices, topology.vertices | std::views::filter(
                    [&](const auto& item) { return item.id != removed; })) &&
                std::ranges::none_of(edited.triangles, [&](const auto& face) {
                    return std::ranges::find(face.vertices, removed) != face.vertices.end();
                });
        }, "07b-delete-vertex") || !document().undo() || document().object(mesh_id) != triangulated)
        return fail(__LINE__);
    // These integral coordinates are exactly representable as doubles. The
    // independent integer determinant is one, even though the authoring
    // predicate treats the separation as too small to resolve safely.
    constexpr std::int64_t n = 1'000'000'000;
    constexpr std::int64_t determinant = n * (2 * n - 1) - (n - 1) * (2 * n + 1);
    static_assert(determinant == 1);
    if (!tool("mesh.viewport_edges", MeshTool::edge) ||
        !tool("mesh.viewport_vertices", MeshTool::vertex) || !mesh_selection_.empty())
        return fail(__LINE__);
    const auto before_oracle = document().object(mesh_id);
    const auto original_count = std::get<MeshDefinition>(before_oracle->rig).vertices.size();
    for (const auto position : std::array<Vector2, 3>{{{3 * n, 3 * n}, {4 * n, 4 * n - 1}, {5 * n + 1, 5 * n - 1}}}) {
        const auto current = document().object(mesh_id);
        const auto topology_revision = std::get<MeshDefinition>(current->rig).topology_revision;
        if (!document().execute(AddMeshVertex{mesh_id, topology_revision, position, {0.25, 0.75}}))
            return fail(__LINE__);
    }
    const auto oracle_mesh = document().object(mesh_id);
    const auto oracle_revision = document().revision();
    const auto oracle_history = document().history_usage();
    const auto boundary = QStringLiteral("%1,%2,%3 | %1,%2")
        .arg(original_count + 1).arg(original_count + 3).arg(original_count + 2);
    bool oracle_delivered = false;
    QTimer::singleShot(0, &dialog_callbacks, [&] {
        auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        if (!dialog || !dialog->labelText().contains("contour rings")) return;
        oracle_delivered = true;
        dialog->setTextValue(boundary);
        dialog->accept();
    });
    if (!menu_action("mesh.viewport_triangulate") || !oracle_delivered ||
        mesh_edit_message_ != "Contours cross or contain an unsplit edge" ||
        !mesh_selection_.empty() || !status().contains(mesh_edit_message_) ||
        document().object(mesh_id) != oracle_mesh || document().revision() != oracle_revision ||
        document().history_usage().undo_entries != oracle_history.undo_entries ||
        document().history_usage().redo_entries != oracle_history.redo_entries ||
        !document().undo() || !document().undo() || !document().undo() ||
        document().object(mesh_id) != before_oracle) return fail(__LINE__);
    qInfo("Native near-collinear contour rejected at authoring tolerance; exact determinant is 1");
    const auto final_mesh = document().object(mesh_id);
    auto saved_uv_owner = dragged;
    const QSize replacement_size(7, 5);
    QTemporaryFile resized_artwork(QFileInfo(project_path()).dir().filePath("uv-resized-XXXXXX.png"));
    const auto prepared_image_size = [&]() -> QSize {
        scene_.prepare();
        const auto item = std::ranges::find(scene_.items, *attachment_id, &render::Item::id);
        if (item == scene_.items.end() || item->texture == ViewportScene::missing_artwork_texture) return {};
        const auto image = scene_.images.find(item->texture);
        if (image == scene_.images.end() || !image->second) return {};
        return {static_cast<int>(image->second->width), static_cast<int>(image->second->height)};
    };
    const auto original_image_size = artwork_size(original_attachment->asset);
    if (!original_image_size.isValid() || original_image_size == replacement_size ||
        prepared_image_size() != original_image_size) return fail(__LINE__);
    {
        const auto png = render::encode_png({7, 5, std::vector<std::uint8_t>(7 * 5 * 4, 255)});
        if (png.empty() || !resized_artwork.open() ||
            resized_artwork.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
                static_cast<qint64>(png.size()) || !resized_artwork.flush()) return fail(__LINE__);
        const auto relative = QFileInfo(project_path()).dir().relativeFilePath(resized_artwork.fileName());
        resized_artwork.close();
        const auto created_asset = document().execute(RegisterAsset{relative.toStdString(), {}});
        if (!created_asset) return fail(__LINE__);
        const auto replacement_id = created_asset->created_assets.front();
        select_object(link ? owner->id : *attachment_id);
        // The attachment is the only image that this character changes, so its fields are open.
        const auto choose_image = [&](const char* command, const char* field, const QString& path) {
            select_object(link ? owner->id : *attachment_id);
            if (!menu_action(command)) return false;
            auto* images = window.findChild<QComboBox*>(field);
            const auto row = images && images->isVisible() ? images->findText(path) : -1;
            if (row < 0) return false;
            images->setCurrentIndex(row);
            return QMetaObject::invokeMethod(images, "activated", Qt::DirectConnection, Q_ARG(int, row));
        };
        const auto replace_image = [&](const QString& path) {
            return link ? choose_image("character.artwork", "dynamo.inspector.character.image", path)
                        : choose_image("rig.attachment_configure", "dynamo.property.attachment.image", path);
        };
        if (link) {
            const auto asset_dir = QFileInfo(project_path()).dir();
            QTemporaryFile missing(asset_dir.filePath("uv-missing-XXXXXX.png"));
            QTemporaryFile corrupt(asset_dir.filePath("uv-corrupt-XXXXXX.png"));
            QTemporaryFile incompatible(asset_dir.filePath("uv-incompatible-XXXXXX.bmp"));
            if (!missing.open() || !corrupt.open() || !incompatible.open()) return fail(__LINE__);
            const auto missing_name = QFileInfo(missing.fileName()).fileName();
            const auto broken_png = QByteArray::fromHex("89504e470d0a1a0a");
            QImage bitmap(2, 2, QImage::Format_RGB32);
            bitmap.fill(Qt::red);
            if (!missing.remove() || corrupt.write(broken_png) != broken_png.size() || !corrupt.flush() ||
                !bitmap.save(&incompatible, "BMP") || !incompatible.flush()) return fail(__LINE__);
            const std::array paths{missing_name, QFileInfo(corrupt.fileName()).fileName(),
                                   QFileInfo(incompatible.fileName()).fileName()};
            std::vector<ProjectCommand> registrations;
            for (const auto& path : paths) registrations.emplace_back(RegisterAsset{path.toStdString(), {}});
            if (!document().execute(registrations)) return fail(__LINE__);
            const auto invalid_revision = document().revision();
            const auto history = document().history_usage();
            const auto master = document().object(final_mesh->parent);
            for (const auto& path : paths) {
                const auto* problem = window.findChild<QLabel*>("dynamo.inspector.character.problem");
                if (!replace_image(path) || !problem || !problem->text().contains("not a supported PNG") ||
                    document().revision() != invalid_revision || document().history_usage().undo_entries != history.undo_entries ||
                    document().history_usage().redo_entries != history.redo_entries ||
                    document().object(edited_id) != dragged || document().object(*attachment_id) != original_attachment ||
                    document().object(mesh_id) != final_mesh || document().object(final_mesh->parent) != master ||
                    !prepared_uv_matches(*dragged_transform)) return fail(__LINE__);
            }
            if (!document().undo()) return fail(__LINE__);
        }
        const auto before_revision = document().revision();
        const auto before_history = document().history_usage();
        const auto replacement_path = QString::fromStdString(document().asset(replacement_id)->path);
        if (!replace_image(replacement_path) ||
            document().revision() != before_revision + 1 ||
            document().history_usage().undo_entries != before_history.undo_entries + 1 ||
            document().object(mesh_id) != final_mesh) return fail(__LINE__);
        saved_uv_owner = document().object(edited_id);
        if (!saved_uv_owner) return fail(__LINE__);
        if (link) {
            auto expected = std::get<CharacterDefinition>(dragged->rig);
            expected.regions.at(*attachment_id).image = replacement_id;
            if (saved_uv_owner->rig != RigDefinition{expected} || document().object(*attachment_id) != original_attachment)
                return fail(__LINE__);
        } else if (saved_uv_owner->asset != replacement_id || saved_uv_owner->rig != dragged->rig) {
            return fail(__LINE__);
        }
        if (!prepared_uv_matches(*dragged_transform) || prepared_image_size() != replacement_size ||
            !document().undo() || document().object(edited_id) != dragged ||
            prepared_image_size() != original_image_size || !document().redo() ||
            document().object(edited_id) != saved_uv_owner || document().object(mesh_id) != final_mesh ||
            !prepared_uv_matches(*dragged_transform) || prepared_image_size() != replacement_size ||
            !tool("mesh.viewport_vertices", MeshTool::vertex)) return fail(__LINE__);
        qInfo() << "Native mesh artwork resized with unchanged prepared UVs and exact Undo/Redo"
                << original_image_size << replacement_size;
    }
    const auto character = previewed_character();
    QTemporaryDir temporary;
    if (!temporary.isValid()) return fail(__LINE__);
    const auto path = directory.isEmpty() ? temporary.filePath("Topology.dynamo")
                                         : QDir(directory).filePath("Topology.dynamo");
    const auto bytes = [&] {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    if (!directory.isEmpty()) {
        const auto expectation = attachment_reopen_record(scene_, *attachment_id);
        QFile expected(QDir(directory).filePath("Attachment UV.expected"));
        if (expectation.isEmpty() || !expected.open(QIODevice::WriteOnly) ||
            expected.write(expectation) != expectation.size() || !expected.flush()) return fail(__LINE__);
    }
    if (!save_project(path)) return fail(__LINE__);
    if (!directory.isEmpty()) resized_artwork.setAutoRemove(false);
    const auto serialized = bytes();
    if (serialized.isEmpty()) return fail(__LINE__);
    const auto saved_revision = document().revision();
    const auto session = project_session();
    bool replaced = false;
    QTimer::singleShot(0, &dialog_callbacks, [&] {
        replaced = open_project(path);
        if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
            dialog->setTextValue("1, 2, 3, 4");
            dialog->accept();
        }
    });
    if (!input_actions_->invoke("mesh.viewport_triangulate") || !replaced || project_session() == session ||
        document().revision() != saved_revision || document().object(mesh_id) != final_mesh ||
        document().object(edited_id) != saved_uv_owner ||
        document().history_usage().undo_entries != 0 || document().history_usage().redo_entries != 0 ||
        mesh_gesture_ || !mesh_selection_.empty() || !save_project(path) || bytes() != serialized)
        return fail(__LINE__);
    if (character) preview_character(character);
    if (link && document().object(*attachment_id) != original_attachment) return fail(__LINE__);
    if (!prepared_uv_matches(*dragged_transform)) return fail(__LINE__);
    const auto attachment_before_share = document().object(*attachment_id);
    if (!attachment_before_share) return fail(__LINE__);
    const auto share = document().execute(CreateObject{"Shared mesh callback fixture", attachment_before_share->parent,
        attachment_before_share->local, attachment_before_share->asset, attachment_before_share->rig});
    if (!share || share->created_objects.size() != 1) return fail(__LINE__);
    shared_attachment = share->created_objects.front();
    const auto shared_record = document().object(shared_attachment);
    const auto shared_revision = document().revision();
    const auto shared_history = document().history_usage();
    select_object(*attachment_id);
    drag_uv(UvPreviewExit::shared);
    if (!uv_action() || !uv_preview_delivered || !shared_selection_delivered ||
        !mesh_edit_message_.contains("authoring context changed") || mesh_gesture_ || !mesh_selection_.empty() ||
        document().revision() != shared_revision || document().history_usage().undo_entries != shared_history.undo_entries ||
        document().history_usage().redo_entries != shared_history.redo_entries ||
        document().object(edited_id) != saved_uv_owner || document().object(shared_attachment) != shared_record ||
        document().object(*attachment_id) != attachment_before_share || document().object(mesh_id) != final_mesh)
        return fail(__LINE__);
    const auto uv_session = project_session();
    select_object(*attachment_id);
    drag_uv(UvPreviewExit::session, path);
    if (!uv_action() || !uv_preview_delivered || !uv_document_reopened ||
        project_session() == uv_session || !hover_before_reopen || !hover_cleared_on_reopen ||
        !mesh_edit_message_.contains("authoring context changed") ||
        document().revision() != saved_revision || document().object(edited_id) != saved_uv_owner ||
        document().object(mesh_id) != final_mesh || document().history_usage().undo_entries != 0 ||
        document().history_usage().redo_entries != 0 || mesh_gesture_ || !mesh_selection_.empty())
        return fail(__LINE__);
    if (character) preview_character(character);
    if (!prepared_uv_matches(*dragged_transform)) return fail(__LINE__);
    if (!tool("mesh.viewport_vertices", MeshTool::vertex) || !frame("08-reopened")) return fail(__LINE__);
    qInfo("Native viewport topology verified stale selection, Animate denial, document replacement and deterministic reopen");
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto outline_expected = ProjectFormat::encode(document());
    const auto outline_revision = document().revision();
    if (!outline_expected) return fail(__LINE__);
    const auto confirm_stale_outline = [&](const auto& interrupt, const std::string& expected,
                                           std::uint64_t expected_revision) {
        mesh_edit_message_.clear();
        bool delivered = false;
        bool interrupted = false;
        QTimer::singleShot(0, &dialog_callbacks, [&] {
            auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!dialog || !dialog->text().contains("preserve selected edges")) return;
            interrupted = interrupt();
            if (auto* yes = dialog->button(QMessageBox::Yes); yes && yes->isEnabled()) {
                delivered = true;
                yes->click();
            }
        });
        if (!menu_action("mesh.viewport_triangulate_outline") || !delivered || !interrupted ||
            !mesh_edit_message_.contains("authoring context changed") ||
            document().revision() != expected_revision || document().history_usage().undo_entries != 0 ||
            document().history_usage().redo_entries != 0 || mesh_gesture_ || !mesh_selection_.empty())
            return false;
        const auto observed = ProjectFormat::encode(document());
        return observed && *observed == expected;
    };
    if (character) {
        if (!confirm_stale_outline([&] {
                preview_character({});
                const auto left = !previewed_character();
                preview_character(character);
                select_object(mesh_id);
                return left && previewed_character() == character;
            }, *outline_expected, outline_revision)) return fail(__LINE__);
        qInfo("Native outline confirmation rejected after owner round trip");
    }
    if (!tool("mesh.viewport_vertices", MeshTool::vertex)) return fail(__LINE__);
    const auto outline_session = project_session();
    if (!confirm_stale_outline([&] {
            return open_project(path) && project_session() != outline_session;
        }, *outline_expected, outline_revision)) return fail(__LINE__);
    if (character) preview_character(character);
    qInfo("Native outline confirmation rejected after project replacement");

    const auto pinned_path = qEnvironmentVariable("DYNAMO_TOPOLOGY_PINNED_REOPEN");
    if (link && !pinned_path.isEmpty()) {
        const auto path_bytes = pinned_path.toUtf8();
        const auto pinned = ProjectFormat::load(
            std::filesystem::path(std::u8string(path_bytes.cbegin(), path_bytes.cend())));
        if (!pinned) return fail(__LINE__);
        const auto expected = ProjectFormat::encode(**pinned);
        const auto outline_pinned_session = project_session();
        if (!expected || !tool("mesh.viewport_vertices", MeshTool::vertex) ||
            !confirm_stale_outline([&] {
                return open_project(pinned_path) && project_session() != outline_pinned_session;
            }, *expected, (*pinned)->revision()) || !open_project(path)) return fail(__LINE__);
        preview_character(character);
        qInfo("Native outline confirmation rejected after pinned document replacement");
        const auto prior_session = project_session();
        select_object(*attachment_id);
        scene_.prepare();
        drag_uv(UvPreviewExit::pinned, pinned_path);
        if (!uv_action() || !uv_preview_delivered || !uv_document_reopened ||
            !hover_before_reopen || !hover_cleared_on_reopen || project_session() == prior_session ||
            !mesh_edit_message_.contains("authoring context changed") || mesh_gesture_ ||
            !mesh_selection_.empty() || document().history_usage().undo_entries != 0 ||
            document().history_usage().redo_entries != 0 || !expected) return fail(__LINE__);
        const auto observed = ProjectFormat::encode(document());
        if (!observed || *observed != *expected || document().revision() != (*pinned)->revision())
            return fail(__LINE__);
        qInfo("Native delayed UV callback rejected after pinned document reopen");
        if (!exercise_weight_copy_dock(window, false, true)) return fail(__LINE__);
    }
#endif
    return true;
}

bool Viewport::exercise_beacon_reference(const QString& artifact, bool cold) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto fail = [](int line) {
        qWarning() << "Beacon reference topology assertion failed" << line;
        return false;
    };
    if (!input_actions_ || !deformation_animation_ || artifact.isEmpty()) return fail(__LINE__);
    if (cold) {
        QFile file(artifact);
        const auto encoded = ProjectFormat::encode(document());
        if (!file.open(QIODevice::ReadOnly) || !encoded ||
            file.readAll() != QByteArray::fromStdString(*encoded) || document().dirty() ||
            document().history_usage().undo_entries != 0 || document().history_usage().redo_entries != 0)
            return fail(__LINE__);
        QFile oracle(artifact + ".oracle");
        if (!oracle.open(QIODevice::ReadOnly)) return fail(__LINE__);
        QDataStream samples(&oracle);
        quint64 attachment_scope{}, attachment_sequence{}, clip_scope{}, clip_sequence{};
        quint32 vertex_index{};
        samples >> attachment_scope >> attachment_sequence >> clip_scope >> clip_sequence >> vertex_index;
        const ObjectId attachment_id{attachment_scope, attachment_sequence};
        const ObjectId clip_id{clip_scope, clip_sequence};
        select_object(attachment_id);
        for (const auto tick : {2000, 1000}) {
            double x{}, y{};
            samples >> x >> y;
            if (samples.status() != QDataStream::Ok || !std::isfinite(x) || !std::isfinite(y) ||
                !deformation_animation_->exercise_ffd_reopened_clip(clip_id, tick) ||
                !input_actions_->invoke("mesh.viewport_vertices"))
                return fail(__LINE__);
            scene_.prepare();
            const auto* item = mesh_item();
            if (!item || item->id != attachment_id || !item->mesh || item->mesh->vertices.size() <= vertex_index)
                return fail(__LINE__);
            const auto point = mesh_world(*item, vertex_index);
            if (std::hypot(point.x - x, point.y - y) > 0.025) return fail(__LINE__);
            if (gpu_deformation_) {
                const auto positions = renderer_ ? renderer_->verify_skin_positions(*item) : std::nullopt;
                if (!positions || positions->size() <= vertex_index ||
                    std::hypot((*positions)[vertex_index].x - x, (*positions)[vertex_index].y - y) > 0.025)
                    return fail(__LINE__);
                qInfo() << "Beacon reference cold GPU readback" << tick;
            }
            qInfo() << "Beacon reference cold pose" << tick << "expected" << x << y << "actual" << point.x << point.y;
        }
        qInfo() << "Beacon reference cold reopen verified PID" << QCoreApplication::applicationPid();
        return true;
    }
    if (input_actions_->mode() != input::EditorMode::setup) return fail(__LINE__);
    const auto owner = document().object(previewed_character());
    const auto* character = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
    if (!character || character->external || owner->name != "Beacon") return fail(__LINE__);
    const auto master = document().object(character->skeleton);
    std::vector<ObjectRecord> peers;
    for (const auto object : document().children()) {
        const auto record = document().object(object);
        const auto* peer = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
        if (peer && !peer->external && record->id != owner->id && peer->skeleton == character->skeleton)
            peers.push_back(*record);
    }
    if (!master || peers.empty()) return fail(__LINE__);
    scene_.prepare();
    const auto visible = std::ranges::find_if(scene_.items, [&](const render::Item& item) {
        const auto record = document().object(item.id);
        const auto* binding = record ? std::get_if<MeshAttachmentDefinition>(&record->rig) : nullptr;
        return item.visible && item.mesh && binding && record->name == "Weighted Torso";
    });
    if (visible == scene_.items.end()) return fail(__LINE__);
    const auto attachment = document().object(visible->id);
    const auto mesh_id = std::get<MeshAttachmentDefinition>(attachment->rig).mesh;
    // The demo seeds sparse weights on linked peers. Prepare a topology-editable
    // fixture before recording the ownership baseline.
    std::vector<ProjectCommand> fixture_setup;
    for (const auto& peer : peers) {
        auto link = std::get<CharacterDefinition>(peer.rig);
        if (link.mesh_weights.erase(mesh_id))
            fixture_setup.emplace_back(UpdateRig{peer.id, std::move(link)});
    }
    if (!fixture_setup.empty() && !document().execute(fixture_setup))
        return fail(__LINE__);
    for (auto& peer : peers) {
        const auto record = document().object(peer.id);
        if (!record) return fail(__LINE__);
        peer = *record;
    }
    scene_.prepare();
    const auto current_item = std::ranges::find(scene_.items, attachment->id, &render::Item::id);
    if (current_item == scene_.items.end() || !current_item->visible || !current_item->mesh) return fail(__LINE__);
    const auto before = document().object(mesh_id);
    const auto* geometry = before ? std::get_if<MeshDefinition>(&before->rig) : nullptr;
    if (!geometry || before->parent != master->id || geometry->triangles.empty()) return fail(__LINE__);
    const auto edge = geometry->triangles.front().vertices;
    const auto a = std::ranges::find(geometry->vertices, edge[0], &MeshVertex::id);
    const auto b = std::ranges::find(geometry->vertices, edge[1], &MeshVertex::id);
    if (a == geometry->vertices.end() || b == geometry->vertices.end() || a->influences != b->influences)
        return fail(__LINE__);
    const auto first = mesh_world(*current_item, static_cast<std::uint32_t>(a - geometry->vertices.begin()));
    const auto second = mesh_world(*current_item, static_cast<std::uint32_t>(b - geometry->vertices.begin()));
    const auto midpoint = (first + second) * 0.5;
    camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
    camera_.center = midpoint;
    framed_ = true;
    select_object(attachment->id);
    if (!input_actions_->invoke("mesh.viewport_edges") || mesh_attachment_ != attachment->id)
        return fail(__LINE__);
    const auto point = camera_.screen(midpoint);
    const QPointF screen(point.x, point.y);
    QMouseEvent press(QEvent::MouseButtonPress, screen, screen, Qt::LeftButton, Qt::LeftButton, input::primary_modifier());
    QMouseEvent release(QEvent::MouseButtonRelease, screen, screen, Qt::LeftButton, Qt::NoButton, input::primary_modifier());
    const auto revision = document().revision();
    const auto history = document().history_usage();
    if (!route_pointer(press) || !route_pointer(release) || !input_actions_->invoke("mesh.viewport_split"))
        return fail(__LINE__);
    const auto after = document().object(mesh_id);
    const auto* edited = after ? std::get_if<MeshDefinition>(&after->rig) : nullptr;
    if (!edited || edited->topology_revision != std::max(revision, geometry->topology_revision) + 1) {
        qWarning() << "Beacon topology revision mismatch" << "before" << geometry->topology_revision
                   << "actual" << (edited ? edited->topology_revision : 0) << "base revision" << revision
                   << "command diagnostic" << mesh_edit_message_;
        return fail(__LINE__);
    }
    if (edited->vertices.size() != geometry->vertices.size() + 1) {
        qWarning() << "Beacon topology failed:" << "edited->vertices.size() != geometry->vertices.size() + 1";
        return fail(__LINE__);
    }
    if (!std::ranges::equal(geometry->vertices, std::span(edited->vertices).first(geometry->vertices.size()))) {
        qWarning() << "Beacon topology failed:" << "!std::ranges::equal(geometry->vertices, std::span(edited->vertices).first(geometry->vertices.size()))";
        return fail(__LINE__);
    }
    if (edited->vertices.back().uv != (a->uv + b->uv) * 0.5) {
        qWarning() << "Beacon topology failed:" << "edited->vertices.back().uv != (a->uv + b->uv) * 0.5";
        return fail(__LINE__);
    }
    auto expected_midpoint_weights = a->influences;
    std::ranges::sort(expected_midpoint_weights, {}, &MeshInfluence::bone);
    double endpoint_mass = 0;
    for (const auto& influence : a->influences) endpoint_mass += influence.weight;
    for (auto& influence : expected_midpoint_weights)
        influence.weight /= endpoint_mass;
    if (edited->vertices.back().influences != expected_midpoint_weights) {
        qWarning() << "Beacon topology failed:" << "edited->vertices.back().influences != a->influences";
        return fail(__LINE__);
    }
    if (document().revision() != revision + 1) {
        qWarning() << "Beacon topology failed:" << "document().revision() != revision + 1";
        return fail(__LINE__);
    }
    if (document().history_usage().undo_entries != history.undo_entries + 1) {
        qWarning() << "Beacon topology failed:" << "document().history_usage().undo_entries != history.undo_entries + 1";
        return fail(__LINE__);
    }
    if (!input_actions_->invoke("history.undo")) {
        qWarning() << "Beacon topology failed:" << "!input_actions_->invoke(\"history.undo\")";
        return fail(__LINE__);
    }
    if (document().object(mesh_id) != before) {
        qWarning() << "Beacon topology failed:" << "document().object(mesh_id) != before";
        return fail(__LINE__);
    }
    if (!input_actions_->invoke("history.redo")) {
        qWarning() << "Beacon topology failed:" << "!input_actions_->invoke(\"history.redo\")";
        return fail(__LINE__);
    }
    if (document().object(mesh_id) != after) {
        qWarning() << "Beacon topology failed:" << "document().object(mesh_id) != after";
        return fail(__LINE__);
    }
    if (document().object(attachment->id) != attachment) {
        qWarning() << "Beacon topology failed:" << "document().object(attachment->id) != attachment";
        return fail(__LINE__);
    }
    if (document().object(owner->id) != owner) {
        qWarning() << "Beacon topology failed:" << "document().object(owner->id) != owner";
        return fail(__LINE__);
    }
    if (document().object(master->id) != master) {
        qWarning() << "Beacon topology failed:" << "document().object(master->id) != master";
        return fail(__LINE__);
    }
    if (!std::ranges::all_of(peers, [&](const auto& peer) { return document().object(peer.id) == peer; })) {
        qWarning() << "Beacon topology failed:" << "!std::ranges::all_of(peers, [&](const auto& peer) { return document().object(peer.id) == peer; })";
        return fail(__LINE__);
    }
    qInfo("Beacon reference rig ownership and topology UV history verified");
    preview_character({});
    scene_.skin(character->skin, master->id);
    select_object(attachment->id);
    if (!input_actions_->invoke("tool.weights")) return fail(__LINE__);
    scene_.prepare();
    const auto weights_before = weight_target();
    const auto* weight_item = mesh_item();
    if (!weights_before || !weight_item || weights_before->geometry.bones.size() != 3 ||
        weights_before->mesh != mesh_id || weights_before->character)
        return fail(__LINE__);
    const auto& weight_geometry = weights_before->geometry;
    const auto locked = weight_geometry.bones.back().id;
    const auto active = weight_geometry.bones.front().id;
    const auto mass = [](const MeshVertex& v, ObjectId bone) {
        const auto influence = std::ranges::find(v.influences, bone, &MeshInfluence::bone);
        return influence == v.influences.end() ? 0.0 : influence->weight;
    };
    std::size_t index = 0;
    for (; index < weight_geometry.vertices.size(); ++index) {
        const auto& vertex = weight_geometry.vertices[index];
        if (mass(vertex, locked) == 0.125 && mass(vertex, active) < 0.6) break;
    }
    if (index == weight_geometry.vertices.size()) return fail(__LINE__);
    const auto& painted = weight_geometry.vertices[index];
    const auto paint_world = mesh_world(*weight_item, static_cast<std::uint32_t>(index));
    const auto paint_at = camera_.screen(paint_world);
    double radius = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < weight_geometry.vertices.size(); ++i) {
        if (i == index) continue;
        const auto d = camera_.screen(mesh_world(*weight_item, static_cast<std::uint32_t>(i))) - paint_at;
        radius = std::min(radius, std::hypot(d.x, d.y) * 0.25);
    }
    if (!std::isfinite(radius) || radius < 1) return fail(__LINE__);
    configure_weight_brush({radius, 0.25, 1, WeightPaintMode::add, {locked}}, active);
    select_weight_vertices(false);
    const auto stroke_revision = document().revision();
    const auto stroke_history = document().history_usage();
    const QPointF stroke_point(paint_at.x, paint_at.y);
    QMouseEvent weight_press(QEvent::MouseButtonPress, stroke_point, stroke_point, Qt::LeftButton, Qt::LeftButton, {});
    QMouseEvent weight_release(QEvent::MouseButtonRelease, stroke_point, stroke_point, Qt::LeftButton, Qt::NoButton, {});
    if (!route_pointer(weight_press) || !paint_gesture_ || !route_pointer(weight_release))
        return fail(__LINE__);
    const auto weights_after = weight_target();
    const auto mesh_after_stroke = document().object(mesh_id);
    if (!weights_after || document().revision() != stroke_revision + 1 ||
        document().history_usage().undo_entries != stroke_history.undo_entries + 1 ||
        weights_after->geometry.vertices.size() != weight_geometry.vertices.size() ||
        !mesh_after_stroke || mesh_after_stroke == after || document().object(owner->id) != owner ||
        !std::ranges::all_of(peers, [&](const auto& peer) { return document().object(peer.id) == peer; }))
        return fail(__LINE__);
    for (std::size_t i = 0; i < weight_geometry.vertices.size(); ++i) {
        const auto& row = weights_after->geometry.vertices[i];
        if (i != index) {
            if (row != weight_geometry.vertices[i]) return fail(__LINE__);
            continue;
        }
        double sum = 0;
        for (const auto& influence : row.influences) sum += influence.weight;
        if (row.id != painted.id || row.uv != painted.uv || row.position != painted.position ||
            mass(row, locked) != 0.125 || std::abs(sum - 1) > 1e-12 ||
            std::abs(mass(row, active) - (mass(painted, active) + 0.25)) > 1e-12)
            return fail(__LINE__);
    }
    qInfo("Beacon reference locked weight stroke verified");

    preview_character(owner->id);
    ObjectId clip;
    for (const auto id : document().children()) {
        const auto record = document().object(id);
        const auto* animation = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr;
        if (animation && animation->rig == master->id && record->name == "Torso Bend") {
            clip = id;
            break;
        }
    }
    if (!clip || !deformation_animation_->exercise_ffd_reopened_clip(clip, 2000))
        return fail(__LINE__);
    const auto playback_revision = document().revision();
    bool presented = false;
    QEventLoop playback_loop;
    observe_outline_frames([&] {
        if (scene_.authoring_tick() <= 2000) return;
        presented = true;
        qInfo() << "Beacon reference non-bind playback presented tick" << scene_.authoring_tick();
        playback_loop.quit();
    });
    const bool started = input_actions_->invoke("animation.play_forward");
    if (started) {
        QTimer::singleShot(2000, &playback_loop, &QEventLoop::quit);
        playback_loop.exec();
    }
    observe_outline_frames({});
    deformation_animation_->pause_deformation_playback();
    if (!started || !presented || document().revision() != playback_revision ||
        !deformation_animation_->exercise_ffd_reopened_clip(clip, 2000))
        return fail(__LINE__);
    select_object(attachment->id);
    if (!input_actions_->invoke("mesh.viewport_vertices") || !input_actions_->invoke("ffd.translate"))
        return fail(__LINE__);
    scene_.prepare();
    const auto* animated = mesh_item();
    if (!animated || animated->id != attachment->id) return fail(__LINE__);
    const auto binding_ids = document().children(mesh_id);
    const auto binding = std::ranges::find_if(binding_ids, [&](ObjectId id) {
        const auto object = document().object(id);
        return object && std::holds_alternative<FfdVertexDefinition>(object->rig);
    });
    if (binding == binding_ids.end()) return fail(__LINE__);
    const auto binding_record = document().object(*binding);
    const auto unrelated = std::ranges::find_if(binding_ids, [&](ObjectId id) {
        const auto object = document().object(id);
        return id != *binding && object && std::holds_alternative<FfdVertexDefinition>(object->rig);
    });
    if (unrelated == binding_ids.end()) return fail(__LINE__);
    const auto ffd_vertex = std::get<FfdVertexDefinition>(binding_record->rig).vertex;
    const auto found = std::ranges::find(weight_geometry.vertices, ffd_vertex, &MeshVertex::id);
    if (found == weight_geometry.vertices.end()) return fail(__LINE__);
    const auto ffd_index = static_cast<std::uint32_t>(found - weight_geometry.vertices.begin());
    const auto sample = [&](AnimationTick tick) -> std::optional<std::pair<Vector2, Matrix2>> {
        if (!deformation_animation_->exercise_ffd_reopened_clip(clip, tick)) return {};
        scene_.prepare();
        const auto* item = mesh_item();
        if (!item || item->id != attachment->id || !item->skin.mesh ||
            item->mesh->vertices.size() <= ffd_index || item->skin.mesh->mesh_to_bone().size() != item->skin.bones.size())
            return {};
        // For the fixture's FFD → Warp → Skin stack, Warp samples rest
        // geometry. Only the weighted skin and placement affect FFD deltas.
        const auto rows = item->skin.mesh->influences(ffd_index);
        if (rows.empty()) return {};
        Matrix2 jacobian{0, 0, 0, 0};
        for (const auto& influence : rows) {
            const auto map = item->transform.linear * item->skin.bones[influence.bone].linear *
                item->skin.mesh->mesh_to_bone()[influence.bone].linear * item->skin.attachment_local.linear;
            jacobian.m00 += map.m00 * influence.weight;
            jacobian.m01 += map.m01 * influence.weight;
            jacobian.m10 += map.m10 * influence.weight;
            jacobian.m11 += map.m11 * influence.weight;
        }
        return std::pair{mesh_world(*item, ffd_index), jacobian};
    };
    const auto original_clip = document().object(clip);
    const auto* source_animation = original_clip ? std::get_if<AnimationDefinition>(&original_clip->rig) : nullptr;
    if (!source_animation) return fail(__LINE__);
    const auto x_track = std::ranges::find_if(source_animation->tracks, [&](const AnimationTrack& track) {
        return track.target == *binding && track.channel == AnimationChannel::ffd_x;
    });
    const auto curve_failure = [&](const char* check) {
        qWarning() << "Beacon reference FFD source curve" << check;
        for (const auto& track : source_animation->tracks) {
            if (track.target != *binding) continue;
            for (const auto& key : track.keys) {
                const auto* value = std::get_if<double>(&key.value);
                qWarning() << "Beacon reference binding/key" << binding->sequence
                           << static_cast<int>(track.channel) << key.id << key.time
                           << (value ? *value : std::numeric_limits<double>::quiet_NaN())
                           << static_cast<int>(key.interpolation);
            }
        }
        return fail(__LINE__);
    };
    if (x_track == source_animation->tracks.end()) return curve_failure("X track missing");
    if (x_track->keys.size() < 2) return curve_failure("X track has fewer than two keys");
    if (x_track->keys[0].time != 0) return curve_failure("first tick expected 0");
    if (x_track->keys[0].value != std::variant<double, std::string>{0.0})
        return curve_failure("first value expected 0");
    if (x_track->keys[0].interpolation != Interpolation::linear)
        return curve_failure("first interpolation expected linear");
    if (x_track->keys[1].time != 24000) return curve_failure("second tick expected 24000");
    if (x_track->keys[1].value != std::variant<double, std::string>{12.0})
        return curve_failure("second value expected 12");
    if (std::ranges::any_of(source_animation->tracks, [&](const AnimationTrack& track) {
            return track.target == *binding && track.channel == AnimationChannel::ffd_y;
        })) return curve_failure("unexpected Y track");
    const auto midpoint_source = sample(1000);
    const auto authored_source = sample(2000);
    if (!midpoint_source || !authored_source) return fail(__LINE__);
    const auto base = authored_source->first;
    const auto inverse = authored_source->second.inverse();
    if (!inverse) return fail(__LINE__);
    const auto unrelated_binding = document().object(*unrelated);
    const auto unrelated_setup = std::get<FfdVertexDefinition>(unrelated_binding->rig).offset.x;
    const auto unrelated_value = deformation_animation_->deformation_value(*unrelated, AnimationChannel::ffd_x, unrelated_setup);
    const std::array staged{AnimationPreviewValue{*unrelated, AnimationChannel::ffd_x, unrelated_value}};
    const auto staging_revision = document().revision();
    deformation_animation_->stage_deformation(staged);
    if (document().revision() != staging_revision ||
        !deformation_animation_->exercise_ffd_pending(*unrelated, AnimationChannel::ffd_x, unrelated_value) ||
        !input_actions_->invoke("animation.auto_key"))
        return fail(__LINE__);
    camera_.center = base;
    camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
    framed_ = true;
    ffd_soft_radius_ = 0.001;
    if (!input_actions_->invoke("ffd.soft.toggle")) return fail(__LINE__);
    const auto start = camera_.screen(base);
    const Vector2 pixels{static_cast<double>(QApplication::startDragDistance() + 4), 5};
    const QPointF begin(start.x, start.y), end(start.x + pixels.x, start.y + pixels.y);
    QMouseEvent ffd_press(QEvent::MouseButtonPress, begin, begin, Qt::LeftButton, Qt::LeftButton, {});
    QMouseEvent ffd_move(QEvent::MouseMove, end, end, Qt::NoButton, Qt::LeftButton, {});
    QMouseEvent ffd_release(QEvent::MouseButtonRelease, end, end, Qt::LeftButton, Qt::NoButton, {});
    const auto ffd_revision = document().revision();
    const auto ffd_history = document().history_usage();
    const auto prior_clip = document().object(clip);
    const auto pending = deformation_animation_->exercise_pending_snapshot();
    const Vector2 expected{base.x + pixels.x / camera_.zoom, base.y - pixels.y / camera_.zoom};
    const auto matches = [&] {
        const auto* active = mesh_item();
        if (!active || active->id != attachment->id) return false;
        const auto world = mesh_world(*active, ffd_index);
        if (std::hypot(world.x - expected.x, world.y - expected.y) > 0.025) return false;
        if (!gpu_deformation_) return true;
        const auto result = renderer_ ? renderer_->verify_skin_positions(*active) : std::nullopt;
        if (!result || result->size() <= ffd_index) return false;
        const auto pixel = (*result)[ffd_index];
        return std::hypot(pixel.x - expected.x, pixel.y - expected.y) <= 0.025;
    };
    if (!route_pointer(ffd_press) || !route_pointer(ffd_move) || !mesh_gesture_ ||
        !mesh_gesture_->soft || mesh_gesture_->vertices.size() != 1 || !matches() ||
        !mesh_gesture_->staged_positions.contains(ffd_vertex) || document().revision() != ffd_revision)
        return fail(__LINE__);
    const auto solved = mesh_gesture_->staged_positions.at(ffd_vertex);
    const auto expected_offset = Vector2{1, 0} + *inverse * (expected - base);
    if (std::hypot(solved.x - expected_offset.x, solved.y - expected_offset.y) > 0.025)
        return fail(__LINE__);
    if (!route_pointer(ffd_release)) {
        qWarning() << "Beacon FFD release pointer routing failed";
        return fail(__LINE__);
    }
    if (document().revision() != ffd_revision + 1) {
        qWarning() << "Beacon FFD release revision expected" << ffd_revision + 1
                   << "actual" << document().revision() << "editor message" << mesh_edit_message_;
        return fail(__LINE__);
    }
    if (!deformation_animation_->exercise_wait_for_document_revision()) {
        qWarning() << "Beacon FFD release panel did not observe revision" << document().revision();
        return fail(__LINE__);
    }
    scene_.prepare();
    if (!matches()) {
        const auto* release_item = mesh_item();
        qWarning() << "Beacon FFD release pose expected" << expected.x << expected.y
                   << "active attachment" << (release_item ? release_item->id.sequence : 0);
        if (release_item) {
            const auto actual = mesh_world(*release_item, ffd_index);
            qWarning() << "Beacon FFD release CPU pose actual" << actual.x << actual.y;
        }
        return fail(__LINE__);
    }
    if (document().history_usage().undo_entries != ffd_history.undo_entries + 1) {
        qWarning() << "Beacon FFD release undo expected" << ffd_history.undo_entries + 1
                   << "actual" << document().history_usage().undo_entries;
        return fail(__LINE__);
    }
    // The key holds the whole mesh, so it takes the unkeyed value of the other point with it.
    if (const auto actual = deformation_animation_->exercise_pending_snapshot();
        pending.second.size() != 1 || actual.first != pending.first || !actual.second.empty()) {
        qWarning() << "Beacon FFD release pending expected" << pending.first << 0
                   << "actual" << actual.first << actual.second.size();
        return fail(__LINE__);
    }
    if (document().object(mesh_id) != mesh_after_stroke) {
        qWarning() << "Beacon FFD release unexpectedly changed the mesh" << mesh_id.sequence;
        return fail(__LINE__);
    }
    if (document().object(*binding) != binding_record) {
        qWarning() << "Beacon FFD release unexpectedly changed the FFD binding" << binding->sequence;
        return fail(__LINE__);
    }
    const auto committed_clip = document().object(clip);
    if (!committed_clip || !prior_clip || committed_clip == prior_clip) return fail(__LINE__);
    {
        const auto& prior = std::get<AnimationDefinition>(prior_clip->rig);
        const auto& committed = std::get<AnimationDefinition>(committed_clip->rig);
        std::map<ObjectId, Vector2> points;
        for (const auto child : document().children(mesh_id)) {
            const auto record = document().object(child);
            if (const auto* row = std::get_if<FfdVertexDefinition>(&record->rig)) points.emplace(child, row->offset);
        }
        const auto of_shape = [&](const AnimationTrack& track) { return points.contains(track.target); };
        const auto track_of = [](const AnimationDefinition& animation, ObjectId target, AnimationChannel channel) -> const AnimationTrack* {
            const auto track = std::ranges::find_if(animation.tracks, [&](const auto& row) {
                return row.target == target && row.channel == channel;
            });
            return track == animation.tracks.end() ? nullptr : &*track;
        };
        // Other tracks and the settings of the clip stay as they were.
        auto others = committed, expected_others = prior;
        std::erase_if(others.tracks, of_shape);
        std::erase_if(expected_others.tracks, of_shape);
        others.last_identity = expected_others.last_identity;
        if (others != expected_others || points.size() != weight_geometry.vertices.size()) return fail(__LINE__);
        std::set<AnimationTick> times;
        for (const auto& track : prior.tracks)
            if (of_shape(track))
                for (const auto& key : track.keys) times.insert(key.time);
        // Every point has a key here. A channel without keys gets its setup value at the other keys of the shape.
        for (const auto& [child, offset] : points)
            for (const auto channel : {AnimationChannel::ffd_x, AnimationChannel::ffd_y}) {
                const bool x = channel == AnimationChannel::ffd_x;
                const double setup = x ? offset.x : offset.y;
                const auto* source = track_of(prior, child, channel);
                const auto* keyed = track_of(committed, child, channel);
                std::map<AnimationTick, double> values;
                if (source)
                    for (const auto& key : source->keys) values.emplace(key.time, std::get<double>(key.value));
                else
                    for (const auto time : times) values.emplace(time, setup);
                values[2000] = child == *binding ? (x ? solved.x : solved.y)
                    : source ? sample_animation_number(*source, 2000).value_or(setup) : setup;
                if (!keyed || !std::ranges::equal(keyed->keys, values, [](const auto& key, const auto& entry) {
                        return key.time == entry.first && std::abs(std::get<double>(key.value) - entry.second) < 1e-9;
                    })) return fail(__LINE__);
            }
    }
    if (!input_actions_->invoke("history.undo") || document().object(clip) != prior_clip ||
        !input_actions_->invoke("history.redo") || document().object(clip) != committed_clip ||
        !deformation_animation_->exercise_wait_for_document_revision() || !matches())
        return fail(__LINE__);
    qInfo("Beacon reference non-bind FFD Auto Key and history verified");
    // The source keys are linear from (0,0) at tick zero to (12,0)
    // at tick 24000. Replacing the 2000 endpoint changes the prior
    // midpoint by half the authored X delta, mapped by skinning at tick 1000.
    // Y has no source track. The key of the shape gives it the Setup offset
    // at tick zero, so it is halfway at tick 1000 as well.
    if (!deformation_animation_->exercise_ffd_reopened_clip(clip, 1000)) return fail(__LINE__);
    scene_.prepare();
    const auto* interpolated_item = mesh_item();
    if (!interpolated_item || interpolated_item->id != attachment->id) return fail(__LINE__);
    const auto binding_setup = std::get<FfdVertexDefinition>(binding_record->rig).offset;
    const auto interpolated = midpoint_source->first +
        midpoint_source->second * Vector2{(expected_offset.x - 1) * 0.5, (expected_offset.y - binding_setup.y) * 0.5};
    const auto actual_midpoint = mesh_world(*interpolated_item, ffd_index);
    qInfo() << "Beacon midpoint tick" << 1000 << "vertex" << ffd_vertex.scope << ffd_vertex.sequence
            << "expected" << interpolated.x << interpolated.y << "actual" << actual_midpoint.x << actual_midpoint.y
            << "pre-edit" << midpoint_source->first.x << midpoint_source->first.y
            << "keyed offset" << expected_offset.x << expected_offset.y;
    if (std::hypot(actual_midpoint.x - interpolated.x, actual_midpoint.y - interpolated.y) > 0.025)
        return fail(__LINE__);
    QFile oracle(artifact + ".oracle");
    if (!oracle.open(QIODevice::WriteOnly)) return fail(__LINE__);
    QDataStream samples(&oracle);
    samples << quint64(attachment->id.scope) << quint64(attachment->id.sequence)
            << quint64(clip.scope) << quint64(clip.sequence) << quint32(ffd_index)
            << expected.x << expected.y << interpolated.x << interpolated.y;
    if (samples.status() != QDataStream::Ok || !oracle.flush()) return fail(__LINE__);
    oracle.close();
    const auto path = artifact.toUtf8();
    if (!ProjectFormat::save(document(), std::filesystem::path(
            std::u8string(path.constBegin(), path.constEnd()))))
        return fail(__LINE__);
    qInfo() << "Beacon reference workflow saved PID" << QCoreApplication::applicationPid();
    return true;
#else
    static_cast<void>(artifact);
    static_cast<void>(cold);
    return false;
#endif
}

bool Viewport::exercise_stack_viewport_controls(QWidget& window) {
    const auto fail = [](int line) {
        qWarning() << "Native Deformer Stack controls fixture failed at line" << line;
        return false;
    };
    if (!input_actions_ || input_actions_->mode() != input::EditorMode::setup) return fail(__LINE__);
    scene_.prepare();
    for (const auto& item : scene_.items) {
        const auto attachment = document().object(item.id);
        const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
        if (!item.visible || !item.mesh || !binding) continue;
        const auto mesh = document().object(binding->mesh);
        const auto* definition = mesh ? std::get_if<MeshDefinition>(&mesh->rig) : nullptr;
        if (!definition || definition->stack.size() < 3) continue;
        const auto warps = mesh_warps(mesh->id);
        if (warps.size() != 2 || warps[1].parent != warps.front().id) continue;
        const auto revision = document().revision();
        const auto history = document().history_usage();
        const auto invoke = [&](const char* id) { return input_actions_->invoke(id); };
        const auto select_stage = [&](DeformerKind kind) {
            const auto operation = std::ranges::find(definition->stack, kind, &DeformerOperation::kind);
            if (operation == definition->stack.end()) return false;
            const auto index = static_cast<int>(operation - definition->stack.begin());
            auto* list = inspector_list("deform.stages");
            if (!list || !invoke("mesh.edit_stack") || !list->isVisible() || index >= list->count()) return false;
            list->setCurrentRow(index);
            return selected_stack_stage() == StackSelection{mesh->id, operation->id};
        };
        select_object(mesh->id);
        if (!select_stage(DeformerKind::ffd) || !invoke("mesh.stack_viewport_controls") ||
            mesh_tool_ == MeshTool::vertex || !status().contains("Switch to Animate")) return fail(__LINE__);
        const auto objects = document().traversal();
        const auto clip = std::ranges::find_if(objects, [&](ObjectId id) {
            const auto candidate = document().object(id);
            const auto* animation = candidate ? std::get_if<AnimationDefinition>(&candidate->rig) : nullptr;
            return animation && animation->rig == mesh->parent;
        });
        if (!deformation_animation_ || clip == objects.end() ||
            !deformation_animation_->exercise_ffd_reopened_clip(*clip, 0) ||
            !invoke("mesh.stack_viewport_controls") || mesh_tool_ != MeshTool::vertex ||
            mesh_attachment_ != attachment->id || !invoke("mesh.stack_viewport_controls") ||
            mesh_tool_ != MeshTool::vertex || !mesh_item()) return fail(__LINE__);
        const auto bindings = document().children(mesh->id);
        const auto ffd = std::ranges::find_if(bindings, [&](ObjectId id) {
            return deformation_animation_->can_edit_inspector_channel(id, AnimationChannel::ffd_x);
        });
        if (ffd == bindings.end()) return fail(__LINE__);
        const auto channel = document().object(*ffd);
        const auto vertex = std::ranges::find(definition->vertices,
            std::get<FfdVertexDefinition>(channel->rig).vertex, &MeshVertex::id);
        if (vertex == definition->vertices.end()) return fail(__LINE__);
        const auto vertex_index = static_cast<std::uint32_t>(vertex - definition->vertices.begin());
        const auto screen = camera_.screen(mesh_world(*mesh_item(), vertex_index));
        const QPointF ffd_at(screen.x, screen.y);
        QMouseEvent ffd_press(QEvent::MouseButtonPress, ffd_at, ffd_at, Qt::LeftButton, Qt::LeftButton, {});
        if (!route_pointer(ffd_press) || !mesh_gesture_ ||
            std::ranges::find(mesh_gesture_->vertices, *ffd, &MeshGesture::DragVertex::ffd) == mesh_gesture_->vertices.end())
            return fail(__LINE__);
        QMouseEvent ffd_release(QEvent::MouseButtonRelease, ffd_at, ffd_at, Qt::LeftButton, Qt::NoButton, {});
        if (!route_pointer(ffd_release) || mesh_gesture_ || !invoke("animation.mode")) return fail(__LINE__);
        if (!select_stage(DeformerKind::warp) || !invoke("mesh.stack_viewport_controls") ||
            mesh_tool_ != MeshTool::warp || mesh_warp_ != warps.front().id ||
            mesh_attachment_ != attachment->id || !mesh_item()) return fail(__LINE__);
        const auto points = lattice_points(mesh_warp_);
        const auto point = std::ranges::find_if(points, [](const auto& value) { return bool(value.id); });
        if (point == points.end()) return fail(__LINE__);
        const auto affine = mesh_item()->transform * definition->mesh_to_bind * attachment->local;
        const auto at = camera_.screen(affine.local_to_world(point->base + point->definition.offset));
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            const QPointF position(at.x, at.y);
            QMouseEvent event(type, position, position, Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, {});
            if (!route_pointer(event)) return fail(__LINE__);
        }
        // Clicking a control takes the ordinary single-object selection path.
        if (!warp_selection_.contains(point->selection_key()) || selected_object() != point->id ||
            selected_stack_stage()) return fail(__LINE__);
        select_object(mesh->id);
        if (!select_stage(DeformerKind::skinning) || !invoke("mesh.stack_viewport_controls") ||
            !status().contains("no editable viewport control points") || document().object(mesh->id) != mesh ||
            document().revision() != revision || document().history_usage().undo_entries != history.undo_entries ||
            document().history_usage().redo_entries != history.redo_entries) return fail(__LINE__);
        select_object({});
        if (selected_stack_stage() || invoke("mesh.stack_viewport_controls")) return fail(__LINE__);
        qInfo("Native Deformer Stack selected stages open the corresponding viewport controls");
        // Independent oracle: the first explicit affine stage applies only
        // the translation, the second also scales, and skinning comes last.
        auto fixture = *definition;
        constexpr Vector2 shift{12, -8};
        fixture.stack = {
            {1, DeformerKind::affine, true, 1, {{}, shift}},
            {2, DeformerKind::affine, true, 1, {{1.2, 0, 0, 0.8}, {}}},
            {3, DeformerKind::skinning, true, 1, {}}};
        if (!document().execute(UpdateRig{mesh->id, fixture})) return fail(__LINE__);
        scene_.prepare();
        select_stack_stage({mesh->id, 1});
        const auto preview_revision = document().revision();
        const auto preview_history = document().history_usage();
        const auto preview_dirty = document().dirty();
        const auto* target = stack_viewport_target(mesh->id);
        if (!target || target->id != attachment->id || !scene_.images.contains(target->texture))
            return fail(__LINE__);
        const auto placement = target->transform * fixture.mesh_to_bind * attachment->local;
        std::vector<Vector2> expected;
        for (const auto& rest : fixture.vertices)
            expected.push_back(placement.local_to_world(rest.position + shift));

        QTemporaryDir frames;
        if (!frames.isValid()) return fail(__LINE__);
        const QScopedValueRollback overlays(overlays_, false);
        const QScopedValueRollback wire(wire_, false);
        const auto capture_frame = [&](const char* name) -> std::shared_ptr<const render::Image> {
            const auto path = frames.filePath(QString::fromLatin1(name));
            QEventLoop loop;
            auto done = std::make_shared<bool>(false);
            capture(path, [guard = QPointer(&loop), done](bool ok) {
                *done = ok;
                if (guard) guard->quit();
            });
            QTimer::singleShot(2000, &loop, &QEventLoop::quit);
            loop.exec();
            QFile file(path);
            if (!*done || !file.open(QIODevice::ReadOnly)) return {};
            const auto bytes = file.readAll();
            return render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                      static_cast<std::size_t>(bytes.size())});
        };
        // Opening the Inspector lays the window out once more. Both frames need the same size.
        for (int i = 0; i < 20; ++i) QCoreApplication::processEvents();
        const auto selected_before_frame = selected_stack_stage();
        const auto before = capture_frame("stack-plain.png");
        if (!before) return fail(__LINE__);
        if (!invoke("mesh.stack_preview") || !stack_preview_current()) {
            qWarning() << "Deformer Stack preview unavailable:" << status()
                       << "stage before capture" << selected_before_frame.has_value()
                       << "stage after capture" << selected_stack_stage().has_value()
                       << "registered" << input_actions_->actions().contains("mesh.stack_preview")
                       << "snapshot" << stack_preview_.has_value();
            return fail(__LINE__);
        }
        if (stack_preview_->stage.posed_space || !status().contains("Bind-space result")) return fail(__LINE__);
        const auto near = [](Vector2 a, Vector2 b) { return std::hypot(a.x - b.x, a.y - b.y) <= 1e-7; };
        if (!std::ranges::equal(expected, stack_preview_->stage.positions, near)) return fail(__LINE__);
        const auto with_stage = capture_frame("stack-intermediate.png");
        if (!with_stage || with_stage->width != before->width || with_stage->height != before->height ||
            !stack_preview_current()) {
            qWarning() << "Deformer Stack frames" << before->width << before->height
                       << (with_stage ? with_stage->width : 0) << (with_stage ? with_stage->height : 0)
                       << stack_preview_current();
            return fail(__LINE__);
        }
        auto projection = camera_;
        const auto dpr = devicePixelRatio();
        projection.viewport = {with_stage->width / dpr, with_stage->height / dpr};
        const auto srgb = [](double value) { return 255 * (1.055 * std::pow(value, 1 / 2.4) - 0.055); };
        const std::array color{srgb(0.98), srgb(0.32), srgb(0.70)};
        std::size_t changed = 0;
        for (const auto& triangle : fixture.triangles) {
            for (std::size_t edge = 0; edge < 3; ++edge) {
                const auto index = [&](MeshVertexId id) {
                    return static_cast<std::size_t>(
                        std::ranges::find(fixture.vertices, id, &MeshVertex::id) - fixture.vertices.begin());
                };
                const auto center = (expected[index(triangle.vertices[edge])] +
                                     expected[index(triangle.vertices[(edge + 1) % 3])]) * 0.5;
                const auto pixel = projection.screen(center) * dpr;
                const auto x = static_cast<int>(pixel.x), y = static_cast<int>(pixel.y);
                bool matched = false;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (x + dx < 0 || y + dy < 0 ||
                            static_cast<std::uint32_t>(x + dx) >= with_stage->width ||
                            static_cast<std::uint32_t>(y + dy) >= with_stage->height) continue;
                        const auto offset = (static_cast<std::size_t>(y + dy) * with_stage->width +
                                             static_cast<std::size_t>(x + dx)) * 4;
                        double error = 0, difference = 0;
                        for (std::size_t c = 0; c < color.size(); ++c) {
                            error = std::max(error, std::abs(with_stage->rgba[offset + c] - color[c]));
                            difference = std::max(difference, std::abs(static_cast<double>(with_stage->rgba[offset + c]) -
                                                                     before->rgba[offset + c]));
                        }
                        matched |= error <= 6 && difference >= 24;
                    }
                if (matched) ++changed;
            }
        }
        qInfo() << "Deformer Stack framebuffer edge probes" << changed;
        if (changed < 2 || !invoke("mesh.stack_preview") || stack_preview_current()) return fail(__LINE__);
        select_stack_stage({mesh->id, 2});
        if (!invoke("mesh.stack_preview") || !stack_preview_current() ||
            stack_preview_->stage.operation != 2 || std::ranges::equal(expected, stack_preview_->stage.positions, near))
            return fail(__LINE__);
        select_stack_stage({mesh->id, 3});
        if (stack_preview_current() || !invoke("mesh.stack_preview") || !stack_preview_current() ||
            !stack_preview_->stage.posed_space || !status().contains("Posed result")) return fail(__LINE__);
        target = stack_viewport_target(mesh->id);
        if (!target || target->mesh->vertices.size() != stack_preview_->stage.positions.size()) return fail(__LINE__);
        for (std::uint32_t i = 0; i < target->mesh->vertices.size(); ++i) {
            const auto difference = stack_preview_->stage.positions[i] - mesh_world(*target, i);
            if (std::hypot(difference.x, difference.y) > 1e-4) return fail(__LINE__);
        }
        if (!deformation_animation_->exercise_ffd_reopened_clip(*clip, 2000) ||
            stack_preview_current() || !invoke("mesh.stack_preview") || !stack_preview_current() ||
            !invoke("animation.next_frame") || stack_preview_current() ||
            document().revision() != preview_revision || document().dirty() != preview_dirty ||
            document().history_usage().undo_entries != preview_history.undo_entries ||
            document().history_usage().redo_entries != preview_history.redo_entries) return fail(__LINE__);
        if (!invoke("mesh.stack_preview") || !stack_preview_current()) return fail(__LINE__);
        select_object({});
        if (stack_preview_current() || invoke("mesh.stack_preview")) return fail(__LINE__);
        qInfo("Native Deformer Stack intermediate framebuffer, posed result and context cleanup verified");
        if (!invoke("animation.mode") || !document().execute(UpdateRig{mesh->id, *definition}))
            return fail(__LINE__);
        scene_.prepare();
        select_object(attachment->id);
        if (!invoke("mesh.show_stack")) return fail(__LINE__);
        auto* dock = window.findChild<QDockWidget*>("dynamo.deformer-stack");
        auto* rows = dock ? dock->findChild<QListWidget*>("stack.stages") : nullptr;
        auto* enabled = dock ? dock->findChild<QCheckBox*>("stack.enabled") : nullptr;
        auto* strength = dock ? dock->findChild<QDoubleSpinBox*>("stack.strength") : nullptr;
        auto* apply = dock ? dock->findChild<QPushButton*>("stack.apply") : nullptr;
        auto* preview = dock ? dock->findChild<QPushButton*>("stack.preview") : nullptr;
        auto* controls = dock ? dock->findChild<QPushButton*>("stack.controls") : nullptr;
        if (!dock || !dock->isVisible() || !rows || !enabled || !strength || !apply || !preview || !controls ||
            rows->count() != static_cast<int>(definition->stack.size())) return fail(__LINE__);
        const auto ffd_stage = std::ranges::find(definition->stack, DeformerKind::ffd, &DeformerOperation::kind);
        if (ffd_stage == definition->stack.end()) return fail(__LINE__);
        rows->setCurrentRow(static_cast<int>(ffd_stage - definition->stack.begin()));
        auto* binding_menu = dock->findChild<QComboBox*>("stack.ffd.binding");
        auto* offset_x = dock->findChild<QDoubleSpinBox*>("stack.ffd.x");
        auto* offset_y = dock->findChild<QDoubleSpinBox*>("stack.ffd.y");
        auto* apply_offset = dock->findChild<QPushButton*>("stack.ffd.apply");
        if (!binding_menu || !offset_x || !offset_y || !apply_offset || !binding_menu->isVisible() ||
            binding_menu->count() < 1 || controls->isEnabled() || apply_offset->isEnabled())
            return fail(__LINE__);
        const auto setup_binding_id = std::ranges::find_if(bindings, [&](ObjectId id) {
            const auto record = document().object(id);
            const auto* binding = record ? std::get_if<FfdVertexDefinition>(&record->rig) : nullptr;
            return binding && QStringLiteral("%1 · Vertex %2:%3")
                .arg(QString::fromStdString(record->name)).arg(binding->vertex.scope).arg(binding->vertex.sequence)
                == binding_menu->currentText();
        });
        if (setup_binding_id == bindings.end()) return fail(__LINE__);
        const auto setup_binding = document().object(*setup_binding_id);
        auto expected_binding = *setup_binding;
        auto& setup_offset = std::get<FfdVertexDefinition>(expected_binding.rig).offset;
        if (offset_x->value() != setup_offset.x || offset_y->value() != setup_offset.y) return fail(__LINE__);
        setup_offset.x += 7.25;
        setup_offset.y -= 3.5;
        const auto setup_mesh = document().object(mesh->id);
        const auto setup_revision = document().revision();
        const auto setup_history = document().history_usage();
        const auto positions = [&]() -> std::optional<std::vector<Vector2>> {
            scene_.prepare();
            const auto* current = stack_viewport_target(mesh->id);
            if (!current || current->id != attachment->id) return {};
            if (gpu_deformation_)
                return renderer_ ? renderer_->verify_skin_positions(*current) : std::nullopt;
            std::vector<Vector2> result;
            for (std::uint32_t index = 0; index < current->mesh->vertices.size(); ++index)
                result.push_back(mesh_world(*current, index));
            return result;
        };
        const auto before_offset = positions();
        offset_x->setValue(setup_offset.x);
        offset_y->setValue(setup_offset.y);
        if (!before_offset || !apply_offset->isEnabled() || document().revision() != setup_revision) return fail(__LINE__);
        apply_offset->click();
        const auto after_offset = positions();
        const auto matches_positions = [](const auto& actual, const auto& expected, double tolerance) {
            return actual && expected && std::ranges::equal(*actual, *expected, [tolerance](Vector2 a, Vector2 b) {
                return std::hypot(a.x - b.x, a.y - b.y) <= tolerance;
            });
        };
        if (!after_offset || after_offset->size() != before_offset->size() ||
            matches_positions(after_offset, before_offset, 0.1) ||
            document().object(*setup_binding_id) != expected_binding || document().object(mesh->id) != setup_mesh ||
            document().revision() != setup_revision + 1 ||
            document().history_usage().undo_entries != setup_history.undo_entries + 1 ||
            !invoke("history.undo") || document().object(*setup_binding_id) != setup_binding ||
            document().object(mesh->id) != setup_mesh || !matches_positions(positions(), before_offset, 0.002) ||
            !invoke("history.redo") || document().object(*setup_binding_id) != expected_binding ||
            document().object(mesh->id) != setup_mesh || !matches_positions(positions(), after_offset, 0.002) ||
            !invoke("history.undo") || document().object(*setup_binding_id) != setup_binding) return fail(__LINE__);
        dock->hide();
        dock->show();
        qInfo("Native Deformer Stack Setup FFD offsets preserve rest geometry and history");
        const auto warp_stage = std::ranges::find(definition->stack, DeformerKind::warp, &DeformerOperation::kind);
        if (warp_stage == definition->stack.end()) return fail(__LINE__);
        const auto warp_row = static_cast<int>(warp_stage - definition->stack.begin());
        const auto original = document().object(mesh->id);
        const auto panel_revision = document().revision();
        const auto panel_history = document().history_usage();
        rows->setCurrentRow(warp_row);
        if (selected_stack_stage() != StackSelection{mesh->id, warp_stage->id} ||
            !controls->isEnabled() || !preview->isEnabled() || apply->isEnabled()) return fail(__LINE__);
        preview->click();
        if (!stack_preview_current() || stack_preview_->stage.operation != warp_stage->id) return fail(__LINE__);
        preview->click();
        if (stack_preview_current()) return fail(__LINE__);
        controls->click();
        if (mesh_tool_ != MeshTool::warp || mesh_warp_ != warps.front().id || document().revision() != panel_revision)
            return fail(__LINE__);
        select_object(warps[1].id);
        dock->hide();
        dock->show();
        rows->setCurrentRow(warp_row);
        if (selected_object() != warps[1].id ||
            selected_stack_stage() != StackSelection{mesh->id, warp_stage->id} ||
            !controls->isEnabled()) return fail(__LINE__);
        controls->click();
        if (mesh_tool_ != MeshTool::warp || mesh_warp_ != warps[1].id ||
            mesh_attachment_ != attachment->id || !mesh_item() ||
            !status().contains(QString::fromStdString(warps[1].name)) ||
            document().object(mesh->id) != original || document().revision() != panel_revision ||
            document().history_usage().undo_entries != panel_history.undo_entries ||
            document().history_usage().redo_entries != panel_history.redo_entries) return fail(__LINE__);
        qInfo("Native Deformer Stack selected child Warp controls verified");
        enabled->setChecked(false);
        strength->setValue(0.375);
        if (!apply->isEnabled() || document().object(mesh->id) != original) return fail(__LINE__);
        apply->click();
        auto expected_mesh = *original;
        auto& expected_stage = std::get<MeshDefinition>(expected_mesh.rig).stack[static_cast<std::size_t>(warp_row)];
        expected_stage.enabled = false;
        expected_stage.strength = 0.375;
        if (document().object(mesh->id) != expected_mesh || document().revision() != panel_revision + 1 ||
            document().history_usage().undo_entries != panel_history.undo_entries + 1 ||
            !invoke("history.undo") || document().object(mesh->id) != original ||
            !invoke("history.redo") || document().object(mesh->id) != expected_mesh) return fail(__LINE__);
        // The polling refresh is intentionally asynchronous. A click that
        // arrives before the refresh still revalidates the displayed context.
        select_object({});
        apply->click();
        preview->click();
        if (document().object(mesh->id) != expected_mesh || stack_preview_current() || rows->count() != 0)
            return fail(__LINE__);
        qInfo("Native integrated Deformer Stack dock selection, viewport links and atomic properties verified");

        auto* arrange = dock->findChild<QPushButton*>("stack.arrange");
        if (!arrange) return fail(__LINE__);
        select_object(mesh->id);
        // The dock opens the Inspector, which edits the order.
        const auto order_button = [&](int row, const char* command) -> QAbstractButton* {
            // Reopen the dock to refresh the displayed model after history changes.
            dock->hide();
            dock->show();
            if (!arrange->isEnabled()) return nullptr;
            arrange->click();
            auto* list = inspector_list("deform.stages");
            if (QApplication::activeModalWidget() || !list || !list->isVisible() || row < 0 || row >= list->count())
                return nullptr;
            list->setCurrentRow(row);
            return inspector_widget<QAbstractButton>(QStringLiteral("dynamo.inspector.deform.stages.") + command);
        };
        const auto edit_order = [&](int row, const char* command) {
            auto* button = order_button(row, command);
            if (!button || !button->isEnabled()) return false;
            button->click();
            return true;
        };
        const auto blocked = [&](int row, const char* command) {
            const auto* button = order_button(row, command);
            return button && !button->isEnabled();
        };
        auto expected_order = expected_mesh;
        auto& authored_order = std::get<MeshDefinition>(expected_order.rig).stack;
        const auto first_new_index = static_cast<int>(authored_order.size() - 1);
        const auto next_id = std::ranges::max(authored_order, {}, &DeformerOperation::id).id + 1;
        const auto check_order_edit = [&](int row, const char* command, const ObjectRecord& previous) {
            const auto edit_revision = document().revision();
            const auto edit_history = document().history_usage();
            return edit_order(row, command) && document().object(mesh->id) == expected_order &&
                document().revision() == edit_revision + 1 &&
                document().history_usage().undo_entries == edit_history.undo_entries + 1 &&
                !document().history_usage().redo_entries &&
                invoke("history.undo") && document().object(mesh->id) == previous &&
                invoke("history.redo") && document().object(mesh->id) == expected_order;
        };
        authored_order.insert(std::prev(authored_order.end()), {next_id, DeformerKind::affine, true, 1, {}});
        if (!check_order_edit(first_new_index, "add", expected_mesh)) return fail(__LINE__);

        // Both directions across the terminal boundary must be blocked.
        const auto order_revision = document().revision();
        const auto order_history = document().history_usage();
        const auto order_dirty = document().dirty();
        if (!blocked(first_new_index, "down") || !blocked(first_new_index + 1, "up") ||
            !blocked(first_new_index + 1, "remove") ||
            inspector_widget<QCheckBox>("dynamo.inspector.deform.enabled")->isEnabled() ||
            inspector_widget<QDoubleSpinBox>("dynamo.inspector.deform.strength")->isEnabled() ||
            !blocked(warp_row, "remove") ||
            document().object(mesh->id) != expected_order || document().revision() != order_revision ||
            document().dirty() != order_dirty ||
            document().history_usage().undo_entries != order_history.undo_entries ||
            document().history_usage().redo_entries != order_history.redo_entries) return fail(__LINE__);
        auto invalid = std::get<MeshDefinition>(expected_order.rig);
        std::swap(invalid.stack[invalid.stack.size() - 2], invalid.stack.back());
        const auto rejected = document().execute(UpdateRig{mesh->id, std::move(invalid)},
            {document().id(), order_revision});
        if (rejected || rejected.error().detail != "Skinning must be an enabled terminal operation at full strength" ||
            document().object(mesh->id) != expected_order || document().revision() != order_revision ||
            document().dirty() != order_dirty ||
            document().history_usage().undo_entries != order_history.undo_entries ||
            document().history_usage().redo_entries != order_history.redo_entries) return fail(__LINE__);

        const auto added = expected_order;
        std::swap(authored_order[static_cast<std::size_t>(first_new_index)],
                  authored_order[static_cast<std::size_t>(first_new_index - 1)]);
        if (!check_order_edit(first_new_index, "up", added)) return fail(__LINE__);
        const auto reordered = expected_order;
        authored_order.erase(authored_order.begin() + first_new_index - 1);
        if (!check_order_edit(first_new_index - 1, "remove", reordered) ||
            document().object(mesh->id) != expected_mesh) return fail(__LINE__);
        qInfo("Native Deformer Stack affine add/remove, reorder and terminal rejection verified");

        // Use rigid rows so the expected world positions depend only on the
        // two authored affine stages and the known bind placement.
        for (auto& rest : fixture.vertices) rest.influences.clear();
        if (!document().execute(UpdateRig{mesh->id, fixture})) return fail(__LINE__);
        scene_.prepare();
        const auto* order_item = stack_viewport_target(mesh->id);
        if (!order_item || order_item->id != attachment->id) return fail(__LINE__);
        const auto order_placement = order_item->transform * fixture.mesh_to_bind * attachment->local;
        std::vector<Vector2> translate_then_scale, scale_then_translate;
        for (const auto& rest : fixture.vertices) {
            const auto p = rest.position;
            translate_then_scale.push_back(order_placement.local_to_world({1.2 * (p.x + 12), 0.8 * (p.y - 8)}));
            scale_then_translate.push_back(order_placement.local_to_world({1.2 * p.x + 12, 0.8 * p.y - 8}));
        }
        const auto separation = translate_then_scale.front() - scale_then_translate.front();
        if (std::hypot(separation.x, separation.y) <= 0.1) return fail(__LINE__);

        // Read back this exact attachment in GPU mode. The scene vertex
        // buffer alone is the CPU reference even when Metal is presenting.
        const auto check_positions = [&](const char* checkpoint, const std::vector<Vector2>& oracle) {
            scene_.prepare();
            const auto* current = stack_viewport_target(mesh->id);
            if (!current || current->id != attachment->id || current->mesh->vertices.size() != oracle.size()) return false;
            const auto gpu = gpu_deformation_ && renderer_ ? renderer_->verify_skin_positions(*current) : std::nullopt;
            if (gpu_deformation_ && (!gpu || gpu->size() != oracle.size())) return false;
            constexpr double tolerance = 0.002; // Project units, including float GPU and render coordinates.
            double largest = 0;
            for (std::uint32_t index = 0; index < oracle.size(); ++index) {
                const auto verify = [&](Vector2 actual, const char* path) {
                    const auto delta = actual - oracle[index];
                    const auto error = std::hypot(delta.x, delta.y);
                    if (!std::isfinite(error) || error > tolerance) {
                        qWarning() << "Stack reorder vertex mismatch" << checkpoint << path << index
                                   << "expected" << oracle[index].x << oracle[index].y
                                   << "actual" << actual.x << actual.y;
                        return false;
                    }
                    largest = std::max(largest, error);
                    return true;
                };
                if (!verify(mesh_world(*current, index), "CPU") ||
                    (gpu && !verify((*gpu)[index], "Metal readback"))) return false;
            }
            qInfo() << "Deformer Stack reorder geometry" << checkpoint
                    << (gpu ? "CPU and Metal readback" : "forced CPU") << "maximum error" << largest;
            return true;
        };
        const auto original_stack = document().object(mesh->id);
        const auto geometry_revision = document().revision();
        const auto geometry_history = document().history_usage();
        if (!original_stack || !check_positions("before", translate_then_scale)) return fail(__LINE__);
        auto expected_swap = *original_stack;
        auto& swapped = std::get<MeshDefinition>(expected_swap.rig).stack;
        std::swap(swapped[0], swapped[1]);
        if (!edit_order(1, "up") || document().object(mesh->id) != expected_swap ||
            document().revision() != geometry_revision + 1 ||
            document().history_usage().undo_entries != geometry_history.undo_entries + 1 ||
            !check_positions("after", scale_then_translate) ||
            !invoke("history.undo") || document().object(mesh->id) != original_stack ||
            !check_positions("undo", translate_then_scale) ||
            !invoke("history.redo") || document().object(mesh->id) != expected_swap ||
            !check_positions("redo", scale_then_translate)) return fail(__LINE__);
        qInfo("Native Deformer Stack noncommuting panel reorder geometry and history verified");

        const auto parameter_revision = document().revision();
        const auto parameter_history = document().history_usage();
        // Each value is its own undo step.
        const std::array parameters{std::pair{"basis-x.x", 1.1}, std::pair{"basis-x.y", -0.125}, std::pair{"basis-y.x", 0.25},
                                    std::pair{"basis-y.y", 0.9}, std::pair{"move.x", 5.0}, std::pair{"move.y", -3.0}};
        if (!order_button(0, "up")) return fail(__LINE__);
        for (const auto& [name, value] : parameters) {
            auto* field = inspector_widget<QDoubleSpinBox>(QStringLiteral("dynamo.inspector.deform.") + name);
            if (!field || !field->isVisible()) return fail(__LINE__);
            field->setValue(value);
            QMetaObject::invokeMethod(field, "editingFinished", Qt::DirectConnection);
        }
        const auto replay = [&](const char* command) {
            return std::ranges::all_of(parameters, [&](const auto&) { return invoke(command); });
        };
        auto expected_parameter_edit = expected_swap;
        std::get<MeshDefinition>(expected_parameter_edit.rig).stack.front().affine =
            {{1.1, 0.25, -0.125, 0.9}, {5, -3}};
        std::vector<Vector2> edited_affine;
        for (const auto& rest : fixture.vertices) {
            const auto p = rest.position;
            edited_affine.push_back(order_placement.local_to_world({
                1.1 * p.x + 0.25 * p.y + 17, -0.125 * p.x + 0.9 * p.y - 11}));
        }
        if (document().object(mesh->id) != expected_parameter_edit ||
            document().revision() != parameter_revision + parameters.size() ||
            document().history_usage().undo_entries != parameter_history.undo_entries + parameters.size() ||
            !check_positions("affine edit", edited_affine) ||
            !replay("history.undo") || document().object(mesh->id) != expected_swap ||
            !check_positions("affine undo", scale_then_translate) ||
            !replay("history.redo") || document().object(mesh->id) != expected_parameter_edit ||
            !check_positions("affine redo", edited_affine)) return fail(__LINE__);
        qInfo("Native Deformer Stack Affine parameters and evaluated history verified");

        auto implicit = fixture;
        implicit.stack.clear();
        if (!document().execute(UpdateRig{mesh->id, implicit})) return fail(__LINE__);
        dock->hide();
        dock->show();
        const auto implicit_record = document().object(mesh->id);
        const auto implicit_revision = document().revision();
        const auto implicit_history = document().history_usage();
        const std::array implicit_rows{"1. FFD · Enabled · 1 · Implicit", "2. Warp · Enabled · 1 · Implicit",
                                       "3. Skinning · Enabled · 1 · Implicit"};
        constexpr std::array implicit_kinds{DeformerKind::ffd, DeformerKind::warp, DeformerKind::skinning};
        if (rows->count() != static_cast<int>(implicit_rows.size())) return fail(__LINE__);
        for (int row = 0; row < rows->count(); ++row) {
            rows->setCurrentRow(row);
            const auto index = static_cast<std::size_t>(row);
            if (rows->item(row)->text() != QString::fromUtf8(implicit_rows[index]) ||
                controls->isEnabled() != (implicit_kinds[index] == DeformerKind::warp) ||
                !preview->isEnabled() || apply->isEnabled() || stack_preview_current()) return fail(__LINE__);
            preview->click();
            if (!stack_preview_current() || stack_preview_->stage.kind != implicit_kinds[index] ||
                stack_preview_->stage.operation != 0 || stack_preview_->attachment != attachment->id ||
                stack_preview_->stage.posed_space != (implicit_kinds[index] == DeformerKind::skinning) ||
                stack_preview_->stage.positions.size() != implicit.vertices.size()) return fail(__LINE__);
        }
        rows->setCurrentRow(1);
        controls->click();
        if (mesh_tool_ != MeshTool::warp || mesh_attachment_ != attachment->id || !mesh_item()) return fail(__LINE__);
        if (!arrange->isEnabled() || document().object(mesh->id) != implicit_record ||
            document().revision() != implicit_revision ||
            document().history_usage().undo_entries != implicit_history.undo_entries ||
            document().history_usage().redo_entries != implicit_history.redo_entries) return fail(__LINE__);
        rows->setCurrentRow(0);
        const auto implicit_binding = document().object(*setup_binding_id);
        if (!implicit_binding || !offset_x->isVisible() || !offset_x->isEnabled() || apply_offset->isEnabled())
            return fail(__LINE__);
        auto expected_implicit_binding = *implicit_binding;
        auto& implicit_offset = std::get<FfdVertexDefinition>(expected_implicit_binding.rig).offset;
        implicit_offset.x += 5;
        offset_x->setValue(implicit_offset.x);
        if (!apply_offset->isEnabled()) return fail(__LINE__);
        apply_offset->click();
        if (document().object(*setup_binding_id) != expected_implicit_binding ||
            document().object(mesh->id) != implicit_record || document().revision() != implicit_revision + 1 ||
            document().history_usage().undo_entries != implicit_history.undo_entries + 1 ||
            !invoke("history.undo") || document().object(*setup_binding_id) != implicit_binding ||
            document().object(mesh->id) != implicit_record) return fail(__LINE__);
        qInfo("Native Deformer Stack implicit stage previews and controls verified without materialization");

        const auto slot = document().object(attachment->parent);
        if (!slot || !std::holds_alternative<SlotDefinition>(slot->rig)) return fail(__LINE__);
        const auto sibling_slot = document().execute(CreateObject{"Stack Sibling Slot", slot->parent, {},
            {}, SlotDefinition{100, "stack-sibling"}});
        if (!sibling_slot || sibling_slot->created_objects.size() != 1) return fail(__LINE__);
        auto sibling_transform = attachment->local;
        sibling_transform.translation.x += 48;
        const auto sibling = document().execute(CreateObject{"Stack Sibling Attachment",
            sibling_slot->created_objects.front(), sibling_transform, attachment->asset, MeshAttachmentDefinition{mesh->id}});
        if (!sibling || sibling->created_objects.size() != 1 ||
            !document().execute(UpdateRig{mesh->id, *definition})) return fail(__LINE__);
        const auto sibling_id = sibling->created_objects.front();
        bool bound_sibling = false;
        for (auto id : document().children(mesh->parent)) {
            const auto record = document().object(id);
            const auto* skin = record ? std::get_if<SkinDefinition>(&record->rig) : nullptr;
            if (!skin || !skin->fallback) continue;
            auto updated = *skin;
            updated.entries.push_back({sibling_slot->created_objects.front(), "stack-sibling", sibling_id});
            if (!document().execute(UpdateRig{id, std::move(updated)})) return fail(__LINE__);
            bound_sibling = true;
            break;
        }
        if (!bound_sibling) return fail(__LINE__);
        scene_.prepare();
        const auto visible_target = [&](ObjectId id) {
            const auto found = std::ranges::find(scene_.items, id, &render::Item::id);
            return found != scene_.items.end() && found->visible && found->mesh;
        };
        if (!visible_target(attachment->id) || !visible_target(sibling_id)) return fail(__LINE__);
        const auto shared_revision = document().revision();
        const auto shared_history = document().history_usage();
        const auto shared_mesh = document().object(mesh->id);
        for (auto target_id : {attachment->id, sibling_id, attachment->id}) {
            select_object(target_id);
            if (stack_preview_current()) return fail(__LINE__);
            dock->hide();
            dock->show();
            rows->setCurrentRow(warp_row);
            if (selected_object() != target_id || selected_stack_stage() != StackSelection{mesh->id, warp_stage->id}
                || !preview->isEnabled() || !controls->isEnabled()) return fail(__LINE__);
            preview->click();
            if (!stack_preview_current() || stack_preview_->attachment != target_id ||
                stack_preview_->stage.positions.size() != definition->vertices.size()) return fail(__LINE__);
            controls->click();
            if (selected_object() != target_id || mesh_tool_ != MeshTool::warp ||
                mesh_attachment_ != target_id || !mesh_item()) return fail(__LINE__);
        }
        select_object(mesh->id);
        if (stack_preview_current()) return fail(__LINE__);
        if (document().revision() != shared_revision || document().object(mesh->id) != shared_mesh ||
            document().history_usage().undo_entries != shared_history.undo_entries ||
            document().history_usage().redo_entries != shared_history.redo_entries) return fail(__LINE__);
        qInfo("Native Deformer Stack shared visible attachment targeting verified");

        // Four equal bilinear corner offsets produce a constant displacement
        // everywhere. With rigid vertices and no other stages, the oracle is
        // rest + stage strength × displacement, or rest when bypassed.
        auto strength_fixture = fixture;
        strength_fixture.stack = {{1, DeformerKind::warp, true, 1, {}},
                                  {2, DeformerKind::skinning, true, 1, {}}};
        std::vector<ProjectCommand> warp_setup{UpdateRig{mesh->id, strength_fixture}};
        for (const auto& existing : warps) {
            auto disabled = std::get<WarpDefinition>(existing.rig);
            disabled.enabled = false;
            warp_setup.emplace_back(UpdateRig{existing.id, std::move(disabled)});
        }
        const auto warp_setup_ref = rig_transaction_ref(warp_setup.size());
        constexpr Vector2 displacement{16, -12};
        warp_setup.emplace_back(CreateObject{"Constant Warp", mesh->id, {}, {},
            WarpDefinition{{{-512, -512}, {512, 512}, 2, 2}}});
        for (std::uint32_t row = 0; row < 2; ++row)
            for (std::uint32_t column = 0; column < 2; ++column)
                warp_setup.emplace_back(CreateObject{"Constant Warp Corner", warp_setup_ref, {}, {},
                    WarpPointDefinition{column, row, displacement}});
        if (!document().execute(warp_setup)) return fail(__LINE__);
        select_object(attachment->id);
        dock->hide();
        dock->show();
        rows->setCurrentRow(0);
        if (selected_object() != attachment->id || selected_stack_stage() != StackSelection{mesh->id, 1} ||
            !enabled->isChecked() || strength->value() != 1 || apply->isEnabled()) return fail(__LINE__);

        std::vector<Vector2> full_warp, quarter_warp, bypassed_warp;
        for (const auto& rest : strength_fixture.vertices) {
            full_warp.push_back(order_placement.local_to_world(rest.position + Vector2{16, -12}));
            quarter_warp.push_back(order_placement.local_to_world(rest.position + Vector2{4, -3}));
            bypassed_warp.push_back(order_placement.local_to_world(rest.position));
        }
        const auto distinct = [](Vector2 a, Vector2 b) { return std::hypot(a.x - b.x, a.y - b.y) > 0.1; };
        if (full_warp.empty() || !distinct(full_warp.front(), quarter_warp.front()) ||
            !distinct(quarter_warp.front(), bypassed_warp.front()) ||
            !check_positions("warp full", full_warp)) return fail(__LINE__);
        const auto check_warp_edit = [&](const char* step, bool next_enabled, double next_strength,
                                        const auto& before, const auto& after) {
            const auto original = document().object(mesh->id);
            if (!original || !check_positions(step, before)) return false;
            auto expected = *original;
            auto& operation = std::get<MeshDefinition>(expected.rig).stack.front();
            operation.enabled = next_enabled;
            operation.strength = next_strength;
            const auto revision = document().revision();
            const auto history = document().history_usage();
            enabled->setChecked(next_enabled);
            strength->setValue(next_strength);
            if (!apply->isEnabled() || document().object(mesh->id) != original) return false;
            apply->click();
            return document().object(mesh->id) == expected && document().revision() == revision + 1 &&
                document().history_usage().undo_entries == history.undo_entries + 1 &&
                check_positions(step, after) &&
                invoke("history.undo") && document().object(mesh->id) == original && check_positions("warp undo", before) &&
                invoke("history.redo") && document().object(mesh->id) == expected && check_positions("warp redo", after);
        };
        if (!check_warp_edit("warp strength only", true, 0.25, full_warp, quarter_warp)) return fail(__LINE__);
        dock->hide();
        dock->show();
        if (!check_warp_edit("warp bypass only", false, 0.25, quarter_warp, bypassed_warp)) return fail(__LINE__);
        dock->hide();
        dock->show();
        if (!check_warp_edit("warp re-enable", true, 0.25, bypassed_warp, quarter_warp)) return fail(__LINE__);
        qInfo("Native Deformer Stack Warp strength and bypass geometry independently verified");
        return true;
    }
    return fail(__LINE__);
}

bool Viewport::exercise_nested_warp_viewport() {
    const auto fail = [](int line) {
        qWarning() << "Native nested Warp fixture failed at line" << line;
        return false;
    };
    scene_.prepare();
    if (!input_actions_ || input_actions_->mode() != input::EditorMode::setup) return fail(__LINE__);
    for (const auto& item : scene_.items) {
        const auto attachment = document().object(item.id);
        const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
        if (!item.visible || !item.mesh || !binding) continue;
        const auto warps = mesh_warps(binding->mesh);
        if (warps.size() != 2 || warps[0].parent != binding->mesh || warps[1].parent != warps[0].id) continue;
        const auto mesh = document().object(binding->mesh);
        const auto send = [this](QEvent::Type type, Vector2 where, Qt::MouseButton changed, Qt::MouseButtons held,
                                 Qt::KeyboardModifiers modifiers = {}) {
            const QPointF position(where.x, where.y);
            QMouseEvent event(type, position, position, changed, held, modifiers);
            return route_pointer(event);
        };
        const auto pick = [&](std::size_t index) {
            const auto* active = mesh_item();
            if (!active) return false;
            const auto affine = active->transform * std::get<MeshDefinition>(mesh->rig).mesh_to_bind * attachment->local;
            const auto centers = warp_selector_positions(warps.size(), affine);
            if (centers.size() != warps.size()) return false;
            const auto at = centers[index];
            outline_pointer_ = at;
            if (hovered_warp_selector() != warps[index].id ||
                !status().contains(QString::fromStdString(warps[index].name))) return false;
            return send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton) &&
                send(QEvent::MouseButtonRelease, at, Qt::LeftButton, {}) &&
                mesh_warp_ == warps[index].id && selected_object() == warps[index].id && !mesh_gesture_;
        };
        // The tool also opens from the mesh that owns the warp, and closes again.
        select_object(attachment->id);
        if (!input_actions_->invoke("mesh.viewport_warp") || mesh_tool_ != MeshTool::warp || mesh_warp_ != warps[0].id ||
            !input_actions_->available("mesh.viewport_warp") || !input_actions_->invoke("mesh.viewport_warp") ||
            mesh_tool_ != MeshTool::none) return fail(__LINE__);
        select_object(warps[0].id);
        if (!mesh || !input_actions_->invoke("mesh.viewport_warp") || !mesh_item()) return fail(__LINE__);
        {
            const QScopedValueRollback overlays(overlays_, false);
            const QScopedValueRollback wire(wire_, false);
            // Offset the child grid for this capture only, so its lines and the
            // parent's lines can each be sampled without overlap.
            auto shifted = std::get<WarpDefinition>(warps[1].rig);
            const auto grid_size = shifted.grid.maximum - shifted.grid.minimum;
            const Vector2 shift{grid_size.x / 8, grid_size.y / 8};
            shifted.grid.minimum = shifted.grid.minimum + shift;
            shifted.grid.maximum = shifted.grid.maximum + shift;
            if (!document().execute(UpdateRig{warps[1].id, shifted})) return fail(__LINE__);
            scene_.prepare();
            const auto* textured = mesh_item();
            if (!textured || !scene_.images.contains(textured->texture) || !textured->texture) return fail(__LINE__);
            const auto warp_affine = textured->transform * std::get<MeshDefinition>(mesh->rig).mesh_to_bind * attachment->local;
            const auto view = camera_;
            const auto dimensions = size();
            const auto scale = devicePixelRatio();
            QTemporaryDir captures;
            if (!captures.isValid()) return fail(__LINE__);
            const auto frame = [&](const char* name) -> std::shared_ptr<const render::Image> {
                const auto path = captures.filePath(QString::fromLatin1(name));
                QEventLoop loop;
                const auto done = std::make_shared<bool>(false);
                capture(path, [guard = QPointer(&loop), done](bool success) {
                    *done = success;
                    if (guard) guard->quit();
                });
                QTimer::singleShot(2000, &loop, &QEventLoop::quit);
                loop.exec();
                QFile file(path);
                if (!*done || size() != dimensions || devicePixelRatio() != scale || !file.open(QIODevice::ReadOnly))
                    return {};
                const auto bytes = file.readAll();
                return render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                           static_cast<std::size_t>(bytes.size())});
            };
            std::array<std::vector<Vector2>, 2> probes;
            for (std::size_t index = 0; index < probes.size(); ++index) {
                const auto points = lattice_points(warps[index].id, false);
                const auto columns = std::get<WarpDefinition>(warps[index].rig).grid.columns;
                for (std::size_t cell = 0; cell < points.size(); ++cell) {
                    if (cell % columns == 0) continue;
                    const auto from = points[cell - 1].base + points[cell - 1].definition.offset;
                    const auto to = points[cell].base + points[cell].definition.offset;
                    for (const double t : {0.25, 0.4, 0.6, 0.75}) {
                        const auto world = warp_affine.local_to_world(from + (to - from) * t);
                        const auto* picked = render::pick_item(scene_.items, world);
                        if (picked && picked->id == attachment->id) probes[index].push_back(view.screen(world) * scale);
                    }
                }
            }
            if (!input_actions_->invoke("mesh.viewport_warp") || mesh_tool_ == MeshTool::warp) return fail(__LINE__);
            const auto texture_frame = frame("warp-texture.png");
            auto hidden_binding = *binding;
            hidden_binding.visible = false;
            if (!document().execute(UpdateRig{attachment->id, hidden_binding})) return fail(__LINE__);
            scene_.prepare();
            const auto hidden_frame = frame("warp-texture-hidden.png");
            if (!input_actions_->invoke("history.undo") || document().object(attachment->id) != attachment)
                return fail(__LINE__);
            scene_.prepare();
            if (!input_actions_->invoke("mesh.viewport_warp") || !pick(0)) return fail(__LINE__);
            const auto parent_active = frame("warp-parent-active.png");
            if (!pick(1)) return fail(__LINE__);
            const auto child_active = frame("warp-child-active.png");
            if (!texture_frame || !hidden_frame || !parent_active || !child_active ||
                texture_frame->width != hidden_frame->width || texture_frame->height != hidden_frame->height ||
                texture_frame->width != parent_active->width || texture_frame->width != child_active->width ||
                texture_frame->height != parent_active->height || texture_frame->height != child_active->height)
                return fail(__LINE__);
            const auto linear = [](double channel) {
                const auto value = channel / 255;
                return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
            };
            const auto srgb = [](double value) {
                return 255 * (value <= 0.0031308 ? 12.92 * value : 1.055 * std::pow(value, 1 / 2.4) - 0.055);
            };
            for (std::size_t index = 0; index < probes.size(); ++index) {
                const auto& active = index == 0 ? *parent_active : *child_active;
                const auto& inactive = index == 0 ? *child_active : *parent_active;
                const auto color = index == 0 ? std::array{0.4, 0.84, 0.98} : std::array{0.77, 0.52, 1.0};
                const auto error = [](double actual, double expected) { return std::abs(actual - expected); };
                std::size_t verified = 0;
                double best_error = 256;
                std::array<int, 9> best_pixels{};
                for (const auto probe : probes[index]) {
                    const int x = static_cast<int>(probe.x), y = static_cast<int>(probe.y);
                    bool matched = false;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            if (x + dx < 0 || y + dy < 0 ||
                                static_cast<std::uint32_t>(x + dx) >= texture_frame->width ||
                                static_cast<std::uint32_t>(y + dy) >= texture_frame->height) continue;
                            const auto at = (static_cast<std::size_t>(y + dy) * texture_frame->width +
                                             static_cast<std::size_t>(x + dx)) * 4;
                            double opaque_error = 0, blended_error = 0, contrast = 0, texture_contrast = 0;
                            for (std::size_t c = 0; c < color.size(); ++c) {
                                const auto opaque = srgb(color[c]);
                                const auto blended = srgb(std::lerp(linear(texture_frame->rgba[at + c]), color[c], 0.55));
                                opaque_error = std::max(opaque_error, error(active.rgba[at + c], opaque));
                                blended_error = std::max(blended_error, error(inactive.rgba[at + c], blended));
                                contrast = std::max(contrast, error(opaque, texture_frame->rgba[at + c]));
                                texture_contrast = std::max(texture_contrast,
                                    error(texture_frame->rgba[at + c], hidden_frame->rgba[at + c]));
                            }
                            if (contrast >= 32 && opaque_error + blended_error < best_error) {
                                best_error = opaque_error + blended_error;
                                for (std::size_t c = 0; c < 3; ++c) {
                                    best_pixels[c] = texture_frame->rgba[at + c];
                                    best_pixels[c + 3] = active.rgba[at + c];
                                    best_pixels[c + 6] = inactive.rgba[at + c];
                                }
                            }
                            matched |= opaque_error <= 6 && blended_error <= 6 && contrast >= 32 && texture_contrast >= 24;
                        }
                    if (matched) ++verified;
                }
                qInfo() << "Nested Warp framebuffer" << (index == 0 ? "parent" : "child")
                        << "active/inactive matched probes" << verified << "of" << probes[index].size();
                if (verified < 2) {
                    qWarning() << "Closest Warp pixels, base/active/inactive" << best_error
                               << best_pixels[0] << best_pixels[1] << best_pixels[2]
                               << best_pixels[3] << best_pixels[4] << best_pixels[5]
                               << best_pixels[6] << best_pixels[7] << best_pixels[8];
                    return fail(__LINE__);
                }
            }
            if (!input_actions_->invoke("history.undo") || document().object(warps[1].id) != warps[1])
                return fail(__LINE__);
            qInfo("Native nested Warp framebuffer indicators over textured mesh verified");

        }
        for (const std::size_t index : {1U, 0U}) {
            const auto revision = document().revision();
            const auto history = document().history_usage();
            if (!pick(index) || document().revision() != revision ||
                document().history_usage().undo_entries != history.undo_entries) return fail(__LINE__);
            const auto points = lattice_points(warps[index].id);
            const auto point = std::ranges::find_if(points, [](const auto& value) { return bool(value.id); });
            const auto other_points = lattice_points(warps[1 - index].id);
            const auto other = std::ranges::find_if(other_points, [](const auto& value) { return bool(value.id); });
            const auto* active = mesh_item();
            if (point == points.end() || other == other_points.end() || !active) return fail(__LINE__);
            const auto affine = active->transform * std::get<MeshDefinition>(mesh->rig).mesh_to_bind * attachment->local;
            const auto inverse = affine.linear.inverse();
            if (!inverse) return fail(__LINE__);
            geometry_.rebuild({});
            draw_mesh_edit();
            const auto colors = [&](const render::Color color) {
                return std::ranges::any_of(geometry_.vertices, [color](const render::Vertex& vertex) {
                    return vertex.color == color;
                });
            };
            if (!colors({0.4f, 0.84f, 0.98f, index == 0 ? 1.0f : 0.55f}) ||
                !colors({0.77f, 0.52f, 1, index == 1 ? 1.0f : 0.55f})) return fail(__LINE__);
            const auto from = camera_.screen(affine.local_to_world(point->base + point->definition.offset));
            const auto to = from + Vector2{static_cast<double>(QApplication::startDragDistance() + 2), 1};
            const auto expected = point->definition.offset + *inverse * (camera_.world(to) - camera_.world(from));
            const auto original = document().object(point->id);
            const auto other_original = document().object(other->id);
            if (!send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton) ||
                !send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton) ||
                document().object(point->id) != original || document().revision() != revision ||
                !send(QEvent::MouseButtonRelease, to, Qt::LeftButton, {})) return fail(__LINE__);
            const auto changed = document().object(point->id);
            const auto* value = changed ? std::get_if<WarpPointDefinition>(&changed->rig) : nullptr;
            if (!value || std::hypot(value->offset.x - expected.x, value->offset.y - expected.y) > 1e-8 ||
                document().object(other->id) != other_original || document().object(warps[0].id) != warps[0] ||
                document().object(warps[1].id) != warps[1] || document().revision() != revision + 1 ||
                document().history_usage().undo_entries != history.undo_entries + 1) return fail(__LINE__);
            if (!input_actions_->invoke("history.undo") || document().object(point->id) != original ||
                !input_actions_->invoke("history.redo") || document().object(point->id) != changed)
                return fail(__LINE__);
            scene_.prepare();
        }
        qInfo("Native nested Warp parent and child viewport selection, control editing and history verified");
        const auto root = mesh->parent;
        const std::vector<ProjectCommand> animation_fixture{
            CreateObject{"Parent keyed control", warps[0].id, {}, {}, WarpPointDefinition{0, 0, {}}},
            CreateObject{"Child keyed control", warps[1].id, {}, {}, WarpPointDefinition{0, 0, {}}},
            CreateObject{"Nested Warp keys", {}, {}, {}, AnimationDefinition{root, 96000, 24, {}, {
                {rig_transaction_ref(0), AnimationChannel::warp_point_x, {{1, 0, 0.0}}},
                {rig_transaction_ref(1), AnimationChannel::warp_point_y, {{2, 0, 0.0}}},
            }}},
            CreateObject{"Alternate Warp clip", {}, {}, {}, AnimationDefinition{root, 96000, 24, {}, {}}},
            CreateObject{"Child soft neighbor", warps[1].id, {}, {}, WarpPointDefinition{1, 0, {}}}};
        const auto created = document().execute(animation_fixture);
        if (!created || !deformation_animation_) return fail(__LINE__);
        const auto& controls = created->created_objects;
        const auto clip = controls[2];
        const auto invoke = [&](const char* action) { return input_actions_->invoke(action); };
        const auto seek = [&](ObjectId animation, AnimationTick tick) {
            if (!deformation_animation_->exercise_ffd_reopened_clip(animation, tick)) return false;
            scene_.prepare();
            return mesh_item() != nullptr;
        };
        Vector2 last_local_delta;
        const auto drag = [&](std::size_t index, const std::function<bool()>& interrupt = {}) {
            const auto points = lattice_points(warps[index].id);
            const auto point = std::ranges::find(points, controls[index], &LatticePoint::id);
            const auto* active = mesh_item();
            if (!active || point == points.end()) return false;
            const auto affine = active->transform * std::get<MeshDefinition>(mesh->rig).mesh_to_bind * attachment->local;
            const auto from = camera_.screen(affine.local_to_world(point->base + point->definition.offset));
            const auto movement = static_cast<double>(QApplication::startDragDistance() + 4);
            const auto axis = affine.linear * (index == 0 ? Vector2{1, 0} : Vector2{0, 1});
            const auto length = std::hypot(axis.x, axis.y);
            if (length == 0) return false;
            const auto to = camera_.screen(camera_.world(from) + axis * (movement / (length * camera_.zoom)));
            const auto inverse = affine.linear.inverse();
            if (!inverse) return false;
            last_local_delta = *inverse * (camera_.world(to) - camera_.world(from));
            if (!send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton) ||
                !send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton) ||
                !mesh_gesture_ || !scene_.has_mesh_preview()) return false;
            if (interrupt && (!interrupt() || mesh_gesture_ || scene_.has_mesh_preview())) return false;
            send(QEvent::MouseButtonRelease, to, Qt::LeftButton, {});
            return !mesh_gesture_ && !scene_.has_mesh_preview();
        };
        if (!seek(clip, 24000) || !pick(0)) return fail(__LINE__);
        const auto alternate = document().object(controls[3]);
        const auto parent = document().object(controls[0]);
        const auto child = document().object(controls[1]);
        const auto initial = document().object(clip);
        const auto revision = document().revision();
        const auto history = document().history_usage();
        if (!drag(0, [&] { return invoke("animation.next_frame"); }) ||
            !seek(clip, 24000) ||
            !drag(0, [&] { return seek(controls[3], 24000); }) ||
            !seek(clip, 24000) || document().object(clip) != initial ||
            document().revision() != revision || document().history_usage().undo_entries != history.undo_entries ||
            !deformation_animation_->exercise_pending_snapshot().second.empty()) return fail(__LINE__);

        const auto parent_x = [&] {
            return deformation_animation_->deformation_value(controls[0], AnimationChannel::warp_point_x, 0);
        };
        const auto child_y = [&] {
            return deformation_animation_->deformation_value(controls[1], AnimationChannel::warp_point_y, 0);
        };
        if (!drag(0)) return fail(__LINE__);
        if (document().object(clip) != initial || document().revision() != revision) return fail(__LINE__);
        if (std::abs(parent_x()) <= 1e-6 ||
            !deformation_animation_->exercise_ffd_pending(controls[0], AnimationChannel::warp_point_x, parent_x())) {
            qWarning() << "Expected staged parent Warp X, got" << parent_x()
                       << "with pending channels" << deformation_animation_->exercise_pending_snapshot().second.size();
            return fail(__LINE__);
        }
        const bool keyed_parent = invoke("animation.key_edited");
        if (!keyed_parent || document().revision() != revision + 1 ||
            document().history_usage().undo_entries != history.undo_entries + 1) {
            qWarning() << "Key Edited expected revision and undo depth" << revision + 1 << history.undo_entries + 1
                       << "actual" << document().revision() << document().history_usage().undo_entries
                       << "action invoked" << keyed_parent;
            return fail(__LINE__);
        }
        const auto parent_key = parent_x();
        if (!pick(1) || !invoke("animation.auto_key") || !drag(1) ||
            document().revision() != revision + 2 ||
            document().history_usage().undo_entries != history.undo_entries + 2) return fail(__LINE__);
        const auto child_key = child_y();
        const auto keyed = document().object(clip);
        if (!keyed || std::abs(child_key) <= 1e-6 || parent_x() != parent_key ||
            !invoke("history.undo") || child_y() != 0 || parent_x() != parent_key ||
            !invoke("history.redo") || document().object(clip) != keyed || parent_x() != parent_key ||
            child_y() != child_key || document().object(controls[0]) != parent ||
            document().object(controls[1]) != child || document().object(controls[3]) != alternate ||
            document().object(warps[0].id) != warps[0] || document().object(warps[1].id) != warps[1])
            return fail(__LINE__);

        if (!seek(clip, 0)) return fail(__LINE__);
        const auto baseline = mesh_item()->mesh->vertices;
        const auto playback_revision = document().revision();
        QEventLoop frames;
        bool presented = false;
        observe_outline_frames([&] {
            const auto tick = scene_.authoring_tick();
            if (tick <= 0 || tick >= 24000) return;
            const auto ratio = static_cast<double>(tick) / 24000;
            const auto* active = mesh_item();
            presented = active && isExposed() && std::abs(parent_x() - parent_key * ratio) <= 1e-8 &&
                std::abs(child_y() - child_key * ratio) <= 1e-8 &&
                !std::ranges::equal(baseline, active->mesh->vertices, [](const auto& a, const auto& b) {
                    return std::hypot(a.x - b.x, a.y - b.y) < 1e-6;
                });
            if (presented) frames.quit();
        });
        const bool started = invoke("animation.play_forward");
        QTimer::singleShot(1500, &frames, &QEventLoop::quit);
        if (started) frames.exec();
        observe_outline_frames({});
        deformation_animation_->pause_deformation_playback();
        if (!started || !presented || document().revision() != playback_revision ||
            document().object(clip) != keyed) return fail(__LINE__);
        qInfo("Native nested Warp manual and Auto Key, stale drag rejection, history and presented playback verified");
        constexpr double setup_y = 2.5;
        auto authored_child = std::get<WarpPointDefinition>(child->rig);
        authored_child.offset.y = setup_y;
        if (child_key == setup_y || !document().execute(UpdateRig{controls[1], authored_child}) ||
            !seek(clip, 24000)) return fail(__LINE__);
        select_object(controls[1]);
        const auto setup_record = document().object(controls[1]);
        const auto reset_revision = document().revision();
        const auto reset_history = document().history_usage();
        if (!invoke("warp.reset_to_setup") || child_y() != setup_y || parent_x() != parent_key ||
            document().revision() != reset_revision + 1 ||
            document().history_usage().undo_entries != reset_history.undo_entries + 1 ||
            document().object(controls[1]) != setup_record) return fail(__LINE__);
        const auto reset_clip = document().object(clip);
        if (!invoke("history.undo") || document().object(clip) != keyed || child_y() != child_key ||
            !invoke("history.redo") || document().object(clip) != reset_clip || child_y() != setup_y ||
            !invoke("history.undo") || document().object(clip) != keyed) return fail(__LINE__);
        const auto manual_revision = document().revision();
        const auto manual_history = document().history_usage();
        if (!invoke("animation.auto_key") || !invoke("warp.reset_to_setup") || child_y() != setup_y ||
            document().object(clip) != keyed || document().revision() != manual_revision ||
            document().history_usage().undo_entries != manual_history.undo_entries ||
            document().history_usage().redo_entries != manual_history.redo_entries ||
            !invoke("animation.key_edited") || child_y() != setup_y ||
            document().revision() != manual_revision + 1 ||
            document().history_usage().undo_entries != manual_history.undo_entries + 1 ||
            !invoke("history.undo") || document().object(clip) != keyed ||
            document().object(controls[1]) != setup_record || !invoke("animation.mode")) return fail(__LINE__);
        const auto clear_revision = document().revision();
        if (!invoke("warp.clear_offsets") ||
            std::get<WarpPointDefinition>(document().object(controls[1])->rig).offset != Vector2{} ||
            document().revision() != clear_revision + 1 ||
            !invoke("warp.clear_offsets") || document().revision() != clear_revision + 1 ||
            !invoke("history.undo") || document().object(controls[1]) != setup_record)
            return fail(__LINE__);
        qInfo("Native nested Warp Setup clear and Animate Reset keying verified");
        if (!seek(clip, 24000) || !pick(1)) return fail(__LINE__);
        const auto soft_neighbor = document().object(controls[4]);
        const auto* grid = std::get_if<WarpDefinition>(&warps[1].rig);
        warp_soft_radius_ = 2 * (grid->grid.maximum.x - grid->grid.minimum.x) / (grid->grid.columns - 1);
        if (!invoke("warp.soft.toggle") || !invoke("animation.auto_key")) return fail(__LINE__);
        const auto before_soft = document().object(clip);
        const auto soft_revision = document().revision();
        const auto soft_history = document().history_usage();
        const auto neighbor_y = [&] {
            return deformation_animation_->deformation_value(controls[4], AnimationChannel::warp_point_y, 0);
        };
        if (!drag(1, [&] { return invoke("animation.next_frame"); }) ||
            document().object(clip) != before_soft || document().revision() != soft_revision ||
            !seek(clip, 24000)) return fail(__LINE__);
        const auto before_child_y = child_y();
        if (!drag(1) || std::abs(last_local_delta.y) <= 1e-6 ||
            std::abs(child_y() - (before_child_y + last_local_delta.y)) > 1e-8 ||
            std::abs(neighbor_y() - last_local_delta.y * 0.5) > 1e-8 ||
            parent_x() != parent_key || document().object(controls[4]) != soft_neighbor ||
            document().revision() != soft_revision + 1 ||
            document().history_usage().undo_entries != soft_history.undo_entries + 1) return fail(__LINE__);
        const auto after_soft = document().object(clip);
        if (!invoke("history.undo") || document().object(clip) != before_soft || neighbor_y() != 0 ||
            !invoke("history.redo") || document().object(clip) != after_soft ||
            std::abs(neighbor_y() - last_local_delta.y * 0.5) > 1e-8) return fail(__LINE__);
        if (!invoke("animation.mode") || !pick(1)) return fail(__LINE__);
        const auto& bounds = grid->grid;
        const double x_step = (bounds.maximum.x - bounds.minimum.x) / (bounds.columns - 1);
        const double y_step = (bounds.maximum.y - bounds.minimum.y) / (bounds.rows - 1);
        const auto neighbor_col = x_step <= y_step ? 1U : 2U;
        const auto neighbor_row = x_step <= y_step ? 1U : 0U;
        warp_soft_radius_ = 2 * std::min(x_step, y_step);
        const auto cell_at = [&](std::uint32_t col, std::uint32_t row) {
            const auto points = lattice_points(warps[1].id);
            return *std::ranges::find_if(points, [&](const auto& p) {
                return p.definition.column == col && p.definition.row == row;
            });
        };
        const auto seed = cell_at(2, 1);
        const auto untouched = document().object(controls[1]);
        const auto parent_setup = document().object(controls[0]);
        if (seed.id || cell_at(neighbor_col, neighbor_row).id || !mesh_item()) return fail(__LINE__);
        const auto affine = mesh_item()->transform * std::get<MeshDefinition>(mesh->rig).mesh_to_bind * attachment->local;
        const auto inverse = affine.linear.inverse();
        if (!inverse) return fail(__LINE__);
        const auto from = camera_.screen(affine.local_to_world(seed.base));
        const auto to = from + Vector2{static_cast<double>(QApplication::startDragDistance() + 4), 1};
        const auto expected = *inverse * (camera_.world(to) - camera_.world(from));
        const auto setup_revision = document().revision();
        const auto setup_history = document().history_usage();
        if (!send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton) ||
            !send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton) || !scene_.has_mesh_preview() ||
            document().revision() != setup_revision || cell_at(neighbor_col, neighbor_row).id ||
            !send(QEvent::MouseButtonRelease, to, Qt::LeftButton, {})) return fail(__LINE__);
        const auto cleared_seed = cell_at(2, 1);
        const auto moved_neighbor = cell_at(neighbor_col, neighbor_row);
        const auto near = [](Vector2 a, Vector2 b) { return std::hypot(a.x - b.x, a.y - b.y) <= 1e-8; };
        if (!cleared_seed.id || !moved_neighbor.id || !near(cleared_seed.definition.offset, expected) ||
            !near(moved_neighbor.definition.offset, expected * 0.5) ||
            warp_selection_ != std::set{cleared_seed.selection_key()} ||
            document().revision() != setup_revision + 1 ||
            document().history_usage().undo_entries != setup_history.undo_entries + 1 ||
            document().object(controls[1]) != untouched || document().object(controls[0]) != parent_setup ||
            !invoke("history.undo") || cell_at(2, 1).id || cell_at(neighbor_col, neighbor_row).id ||
            !invoke("history.redo") || cell_at(2, 1).id != cleared_seed.id ||
            cell_at(neighbor_col, neighbor_row).id != moved_neighbor.id ||
            !near(cell_at(neighbor_col, neighbor_row).definition.offset, expected * 0.5)) return fail(__LINE__);
        qInfo("Native nested Warp soft selection weighted neighbor, cancellation and history verified");
        // The Inspector test covers single fields. Here one command sets all of them.
        const auto configure_warp = [&](bool editing, bool resize = true) {
            const auto record = document().object(selected_object());
            const auto* current = record ? std::get_if<WarpDefinition>(&record->rig) : nullptr;
            if (!current) return false;
            auto edited = *current;
            if (resize) {
                edited.grid.columns = editing ? 5 : 4;
                edited.grid.rows = editing ? 6 : 5;
            }
            edited.grid.interpolation = editing ? WarpInterpolation::bilinear : WarpInterpolation::cubic_bspline;
            edited.strength = editing ? 0.75 : 0.375;
            edited.enabled = editing;
            const bool done = document().execute(UpdateRig{record->id, std::move(edited)}).has_value();
            redraw();
            return done;
        };
        select_object(attachment->id);
        const auto authored_attachment = document().object(attachment->id);
        const auto authored_mesh = document().object(mesh->id);
        const auto create_revision = document().revision();
        const auto create_history = document().history_usage();
        // A new warp covers its mesh.
        BoundingBox2D covered;
        for (const auto& vertex : std::get<MeshDefinition>(mesh->rig).vertices) covered.expand(vertex.position);
        if (!invoke("mesh.create_warp")) return fail(__LINE__);
        const auto new_warp_record = document().object(selected_object());
        if (!new_warp_record || new_warp_record->rig != RigDefinition{WarpDefinition{{covered.minimum, covered.maximum, 3, 3}}} ||
            !configure_warp(false)) return fail(__LINE__);
        const auto new_root = selected_object();
        const auto root_record = document().object(new_root);
        const auto* new_warp = root_record ? std::get_if<WarpDefinition>(&root_record->rig) : nullptr;
        if (!new_warp || root_record->parent != mesh->id || new_warp->grid.columns != 4 ||
            new_warp->grid.rows != 5 || new_warp->grid.interpolation != WarpInterpolation::cubic_bspline ||
            new_warp->strength != 0.375 || new_warp->enabled ||
            document().revision() != create_revision + 2 ||
            document().history_usage().undo_entries != create_history.undo_entries + 2 ||
            !invoke("mesh.create_warp")) return fail(__LINE__);
        const auto nested = selected_object();
        const auto nested_record = document().object(nested);
        const auto* nested_warp = nested_record ? std::get_if<WarpDefinition>(&nested_record->rig) : nullptr;
        if (!nested_warp || nested_record->parent != new_root || nested_warp->grid != new_warp->grid ||
            document().object(mesh->id) != authored_mesh || document().object(attachment->id) != authored_attachment ||
            document().revision() != create_revision + 3 ||
            document().history_usage().undo_entries != create_history.undo_entries + 3 ||
            !invoke("history.undo") || document().object(nested) || document().object(new_root) != root_record ||
            !invoke("history.undo") || document().object(new_root) != new_warp_record ||
            !invoke("history.undo") || document().object(new_root) ||
            !invoke("history.redo") || document().object(new_root) != new_warp_record ||
            !invoke("history.redo") || document().object(new_root) != root_record ||
            !invoke("history.redo") || document().object(nested) != nested_record) return fail(__LINE__);
        qInfo("Native nested Warp attachment creation, lattice properties and history verified");

        // Resolution edits are supported on an empty lattice. Existing
        // child records prevent resizing without a topology migration.
        const auto resize_revision = document().revision();
        const auto resize_history = document().history_usage();
        select_object(nested);
        if (!configure_warp(true)) return fail(__LINE__);
        const auto resized = document().object(nested);
        auto expected_nested = *nested_record;
        auto nested_grid = *nested_warp;
        nested_grid.grid.columns = 5;
        nested_grid.grid.rows = 6;
        nested_grid.grid.interpolation = WarpInterpolation::bilinear;
        nested_grid.strength = 0.75;
        expected_nested.rig = nested_grid;
        if (resized != expected_nested || document().revision() != resize_revision + 1 ||
            document().history_usage().undo_entries != resize_history.undo_entries + 1 ||
            !invoke("history.undo") || document().object(nested) != nested_record ||
            !invoke("history.redo") || document().object(nested) != resized) return fail(__LINE__);


        const auto slot = document().object(attachment->parent);
        if (!slot) return fail(__LINE__);
        std::optional<ObjectRecord> fallback;
        for (const auto id : document().children(mesh->parent)) {
            const auto candidate = document().object(id);
            const auto* skin = candidate ? std::get_if<SkinDefinition>(&candidate->rig) : nullptr;
            if (skin && skin->fallback) { fallback = candidate; break; }
        }
        if (!fallback) return fail(__LINE__);
        auto skin = std::get<SkinDefinition>(fallback->rig);
        skin.entries.push_back({rig_transaction_ref(1), "warp-test", rig_transaction_ref(2)});
        auto extra_binding = *binding;
        extra_binding.mesh = rig_transaction_ref(0);
        auto extra_local = attachment->local;
        extra_local.translation.x += new_warp->grid.maximum.x - new_warp->grid.minimum.x;
        const std::vector<ProjectCommand> additional_fixture{
            CreateObject{"Warp test target", mesh->parent, {}, {}, std::get<MeshDefinition>(mesh->rig)},
            CreateObject{"Warp test slot", slot->parent, {}, {}, SlotDefinition{0, "warp-test"}},
            CreateObject{"Warp test attachment", rig_transaction_ref(1), extra_local, attachment->asset, extra_binding},
            UpdateRig{fallback->id, skin},
            CreateObject{"First Warp test point", new_root, {}, {}, WarpPointDefinition{1, 1, {8, 4}}},
            CreateObject{"Second Warp test point", new_root, {}, {}, WarpPointDefinition{2, 1, {-5, 3}}},
            CreateObject{"Untouched Warp test point", new_root, {}, {}, WarpPointDefinition{0, 3, {1, -1}}}};
        const auto additional = document().execute(additional_fixture);
        if (!additional) {
            qWarning() << QString::fromStdString(additional.error().detail);
            return fail(__LINE__);
        }
        const auto& ids = additional->created_objects;
        const auto points_for = [&](ObjectId attachment_id) {
            scene_.prepare();
            std::vector<Vector2> positions;
            const auto found = std::ranges::find(scene_.items, attachment_id, &render::Item::id);
            if (found != scene_.items.end() && found->visible && found->mesh && scene_.images.contains(found->texture))
                for (std::uint32_t index = 0; index < found->mesh->vertices.size(); ++index)
                    positions.push_back(mesh_world(*found, index));
            return positions;
        };
        const auto matches = [](const auto& expected_points, const auto& actual_points) {
            return !expected_points.empty() && std::ranges::equal(expected_points, actual_points, [](Vector2 a, Vector2 b) {
                return std::hypot(a.x - b.x, a.y - b.y) <= 1e-5;
            });
        };
        const auto primary_baseline = points_for(attachment->id);
        const auto target_baseline = points_for(ids[2]);
        if (primary_baseline.empty() || target_baseline.empty()) return fail(__LINE__);
        select_object(new_root);
        const auto restore_revision = document().revision();
        const auto restore_history = document().history_usage();
        if (!configure_warp(true, false)) return fail(__LINE__);
        const auto configured = document().object(new_root);
        auto expected_config = *new_warp;
        expected_config.grid.interpolation = WarpInterpolation::bilinear;
        expected_config.strength = 0.75;
        expected_config.enabled = true;
        auto expected_root = *root_record;
        expected_root.rig = expected_config;
        const auto primary_enabled = points_for(attachment->id);
        if (configured != expected_root || matches(primary_baseline, primary_enabled) ||
            !matches(target_baseline, points_for(ids[2])) ||
            document().revision() != restore_revision + 1 ||
            document().history_usage().undo_entries != restore_history.undo_entries + 1 ||
            !invoke("history.undo") || document().object(new_root) != root_record ||
            !matches(primary_baseline, points_for(attachment->id)) ||
            !invoke("history.redo") || document().object(new_root) != configured ||
            !matches(primary_enabled, points_for(attachment->id))) return fail(__LINE__);
        qInfo("Native nested Warp post-creation settings and evaluated history verified");

        const auto toggle_stage = [&](bool enabled) {
            auto* checkbox = inspector_widget<QCheckBox>("dynamo.property.warp.enabled");
            if (!invoke("mesh.edit_deformation") || !checkbox || !checkbox->isVisible() || checkbox->isChecked() == enabled)
                return false;
            checkbox->click();
            return true;
        };
        auto disabled_root = *configured;
        std::get<WarpDefinition>(disabled_root.rig).enabled = false;
        const auto toggle_revision = document().revision();
        const auto toggle_history = document().history_usage();
        const auto fixed_child = document().object(nested);
        const auto fixed_point = document().object(ids[3]);
        if (!toggle_stage(false) || document().object(new_root) != disabled_root ||
            !matches(primary_baseline, points_for(attachment->id)) ||
            !matches(target_baseline, points_for(ids[2])) ||
            document().revision() != toggle_revision + 1 ||
            document().history_usage().undo_entries != toggle_history.undo_entries + 1 ||
            !toggle_stage(true) || document().object(new_root) != configured ||
            !matches(primary_enabled, points_for(attachment->id)) ||
            !matches(target_baseline, points_for(ids[2])) ||
            document().object(nested) != fixed_child || document().object(ids[3]) != fixed_point ||
            document().revision() != toggle_revision + 2 ||
            document().history_usage().undo_entries != toggle_history.undo_entries + 2 ||
            !invoke("history.undo") || document().object(new_root) != disabled_root ||
            !matches(primary_baseline, points_for(attachment->id)) ||
            !invoke("history.redo") || document().object(new_root) != configured ||
            !matches(primary_enabled, points_for(attachment->id))) return fail(__LINE__);
        qInfo("Native nested Warp isolated enabled-state deformation and history verified");

        const auto set_target = [&](bool assign) {
            auto* list = inspector_list("warp.targets");
            if (!invoke("mesh.warp_targets") || !list) return false;
            auto* remove = inspector_widget<QToolButton>("dynamo.inspector.warp.targets.remove");
            auto* add = inspector_widget<QPushButton>("dynamo.inspector.warp.targets.add");
            if (!remove || !add) return false;
            if (!assign) {
                const bool shown = list->count() == 1 && remove->isEnabled();
                remove->click();
                return shown;
            }
            QMetaObject::invokeMethod(add->menu(), "aboutToShow", Qt::DirectConnection);
            for (auto* choice : add->menu()->actions())
                if (choice->text().startsWith("Warp test target [")) {
                    choice->trigger();
                    return true;
                }
            return false;
        };
        const auto extra_mesh = document().object(ids[0]);
        const auto extra_attachment = document().object(ids[2]);
        const auto target_revision = document().revision();
        const auto target_history = document().history_usage();
        if (!set_target(true)) return fail(__LINE__);
        expected_config.additional_meshes = {ids[0]};
        expected_root.rig = expected_config;
        const auto assigned = document().object(new_root);
        const auto target_enabled = points_for(ids[2]);
        if (assigned != expected_root || target_enabled.empty() || matches(target_baseline, target_enabled) ||
            !matches(primary_enabled, points_for(attachment->id)) ||
            document().revision() != target_revision + 1 ||
            document().history_usage().undo_entries != target_history.undo_entries + 1 ||
            !set_target(false) || document().object(new_root) != configured ||
            !matches(target_baseline, points_for(ids[2])) || !matches(primary_enabled, points_for(attachment->id)) ||
            document().revision() != target_revision + 2 ||
            document().history_usage().undo_entries != target_history.undo_entries + 2 ||
            !invoke("history.undo") || document().object(new_root) != assigned ||
            !matches(target_enabled, points_for(ids[2])) ||
            !invoke("history.redo") || document().object(new_root) != configured ||
            !matches(target_baseline, points_for(ids[2])) || document().object(ids[0]) != extra_mesh ||
            document().object(ids[2]) != extra_attachment || document().object(mesh->id) != authored_mesh)
            return fail(__LINE__);
        qInfo("Native nested Warp additional mesh assignment, removal and isolation verified");

        select_object(new_root);
        if ((mesh_tool_ != MeshTool::warp || mesh_warp_ != new_root) && !invoke("mesh.viewport_warp"))
            return fail(__LINE__);
        if (!mesh_item() || mesh_item()->id != attachment->id ||
            !invoke("warp.soft.toggle") || warp_soft_selection_) return fail(__LINE__);
        const auto group_points = lattice_points(new_root);
        const auto first = std::ranges::find(group_points, ids[3], &LatticePoint::id);
        const auto second = std::ranges::find(group_points, ids[4], &LatticePoint::id);
        if (first == group_points.end() || second == group_points.end()) return fail(__LINE__);
        const auto group_affine = mesh_item()->transform * std::get<MeshDefinition>(mesh->rig).mesh_to_bind * attachment->local;
        const auto group_inverse = group_affine.linear.inverse();
        if (!group_inverse) return fail(__LINE__);
        const auto first_at = camera_.screen(group_affine.local_to_world(first->base + first->definition.offset));
        const auto second_at = camera_.screen(group_affine.local_to_world(second->base + second->definition.offset));
        const auto click = [&](Vector2 position, Qt::KeyboardModifiers modifiers = {}) {
            return send(QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton, modifiers) &&
                send(QEvent::MouseButtonRelease, position, Qt::LeftButton, {}, modifiers);
        };
        const auto group_revision = document().revision();
        const auto group_history = document().history_usage();
        const auto first_before = document().object(ids[3]);
        const auto second_before = document().object(ids[4]);
        const auto untouched_control = document().object(ids[5]);
        if (!click(first_at) || !click(second_at, input::primary_modifier()) ||
            warp_selection_ != std::set{first->selection_key(), second->selection_key()} ||
            document().revision() != group_revision) return fail(__LINE__);
        const auto group_end = first_at + Vector2{static_cast<double>(QApplication::startDragDistance() + 4), 1};
        const auto local_delta = *group_inverse * (camera_.world(group_end) - camera_.world(first_at));
        if (!send(QEvent::MouseButtonPress, first_at, Qt::LeftButton, Qt::LeftButton) ||
            !send(QEvent::MouseMove, group_end, Qt::NoButton, Qt::LeftButton) ||
            !scene_.has_mesh_preview() || document().revision() != group_revision ||
            !send(QEvent::MouseButtonRelease, group_end, Qt::LeftButton, {})) return fail(__LINE__);
        const auto first_after = document().object(ids[3]);
        const auto second_after = document().object(ids[4]);
        if (!first_after || !second_after ||
            !near(std::get<WarpPointDefinition>(first_after->rig).offset, first->definition.offset + local_delta) ||
            !near(std::get<WarpPointDefinition>(second_after->rig).offset, second->definition.offset + local_delta) ||
            document().object(ids[5]) != untouched_control || document().object(new_root) != configured ||
            document().revision() != group_revision + 1 ||
            document().history_usage().undo_entries != group_history.undo_entries + 1 ||
            !invoke("history.undo") || document().object(ids[3]) != first_before ||
            document().object(ids[4]) != second_before ||
            !invoke("history.redo") || document().object(ids[3]) != first_after ||
            document().object(ids[4]) != second_after || document().object(ids[5]) != untouched_control)
            return fail(__LINE__);
        qInfo("Native nested Warp multi-control viewport edit and atomic history verified");

        // Rotate and scale turn the selected points around their common center.
        for (const auto* transform : {"warp.rotate", "warp.scale"}) {
            const auto lattice = lattice_points(new_root);
            const auto a = std::ranges::find(lattice, ids[3], &LatticePoint::id);
            const auto b = std::ranges::find(lattice, ids[4], &LatticePoint::id);
            if (a == lattice.end() || b == lattice.end() || !invoke(transform)) return fail(__LINE__);
            for (const auto* widget : QApplication::allWidgets())
                if (const auto* button = qobject_cast<const QToolButton*>(widget))
                    for (const auto* kind : {"warp.translate", "warp.rotate", "warp.scale"})
                        if (button->property("actionId").toString() == QLatin1String(kind) &&
                            button->isChecked() != (QLatin1String(kind) == QLatin1String(transform))) return fail(__LINE__);
            const auto world_of = [&](const LatticePoint& point) {
                return group_affine.local_to_world(point.base + point.definition.offset);
            };
            const auto a_world = world_of(*a), b_world = world_of(*b);
            const auto pivot = (a_world + b_world) * 0.5;
            const auto start = a_world - pivot;
            const bool turning = QStringView(u"warp.rotate") == QString::fromUtf8(transform);
            const auto target = pivot + (turning ? Vector2{-start.y, start.x} : start * 1.5);
            const auto grab = camera_.screen(a_world), drop = camera_.screen(target);
            const auto before = document().revision();
            const auto depth = document().history_usage().undo_entries;
            const std::array stored{document().object(ids[3]), document().object(ids[4]), document().object(ids[5])};
            // One point has no center to turn around.
            if (!click(grab) || warp_selection_.size() != 2 || !click(camera_.screen(b_world))) return fail(__LINE__);
            warp_selection_ = {a->selection_key()};
            if (!send(QEvent::MouseButtonPress, grab, Qt::LeftButton, Qt::LeftButton) || mesh_gesture_ ||
                !status().contains("Select at least two warp points") ||
                !send(QEvent::MouseMove, drop, Qt::NoButton, Qt::LeftButton) ||
                !send(QEvent::MouseButtonRelease, drop, Qt::LeftButton, {}) || document().revision() != before)
                return fail(__LINE__);
            warp_selection_ = {a->selection_key(), b->selection_key()};
            if (!send(QEvent::MouseButtonPress, grab, Qt::LeftButton, Qt::LeftButton) ||
                !send(QEvent::MouseMove, drop, Qt::NoButton, Qt::LeftButton) || !scene_.has_mesh_preview() ||
                document().revision() != before || !send(QEvent::MouseButtonRelease, drop, Qt::LeftButton, {}))
                return fail(__LINE__);
            const auto turned = [&](const LatticePoint& point, Vector2 world) {
                const auto arm = world - pivot;
                return point.definition.offset +
                    *group_inverse * (pivot + (turning ? Vector2{-arm.y, arm.x} : arm * 1.5) - world);
            };
            const auto offset_of = [&](ObjectId id) {
                return std::get<WarpPointDefinition>(document().object(id)->rig).offset;
            };
            if (!near(offset_of(ids[3]), turned(*a, a_world)) || !near(offset_of(ids[4]), turned(*b, b_world)) ||
                document().object(ids[5]) != stored[2] || document().history_usage().undo_entries != depth + 1 ||
                !invoke("history.undo") || document().object(ids[3]) != stored[0] ||
                document().object(ids[4]) != stored[1]) return fail(__LINE__);
            // With Soft Selection one point turns its neighbours and stores nothing for itself.
            const auto radius = std::exchange(warp_soft_radius_, 1000);
            if (!invoke("warp.soft.toggle")) return fail(__LINE__);
            warp_selection_ = {a->selection_key()};
            const bool soft = send(QEvent::MouseButtonPress, grab, Qt::LeftButton, Qt::LeftButton) && mesh_gesture_ &&
                !mesh_gesture_->warp_influences.empty() &&
                send(QEvent::MouseMove, grab + Vector2{20, 20}, Qt::NoButton, Qt::LeftButton) &&
                send(QEvent::MouseButtonRelease, grab + Vector2{20, 20}, Qt::LeftButton, {});
            warp_soft_radius_ = radius;
            if (!soft || document().object(ids[3]) != stored[0] || document().object(ids[4]) == stored[1] ||
                document().history_usage().undo_entries != depth + 1 || !invoke("history.undo") ||
                document().object(ids[4]) != stored[1] || !invoke("warp.soft.toggle")) return fail(__LINE__);
            warp_selection_ = {a->selection_key(), b->selection_key()};
        }
        // Leaving the tool returns to plain movement.
        select_object(new_root);
        if (!invoke("mesh.viewport_warp") || warp_transform_ != FfdTransform::translate) return fail(__LINE__);
        qInfo("Native Warp point rotation and scale verified");
        return true;
    }
    return fail(__LINE__);
}

bool Viewport::exercise_weight_colors(ObjectId attachment, ObjectId bone) {
    const auto fail = [](int line) { qWarning() << "Weight colors failed" << line; return false; };
    const QScopedValueRollback camera(camera_, camera_);
    const QScopedValueRollback pointer(outline_pointer_, std::optional<Vector2>{});
    struct Look {
        std::vector<render::Vertex> vertices;
        std::vector<float> amounts;
    };
    const auto look = [&] {
        scene_.prepare();
        show_weights();
        Look result;
        const auto item = std::ranges::find(scene_.items, attachment, &render::Item::id);
        if (item != scene_.items.end() && item->mesh) result.vertices = item->mesh->vertices;
        const auto amounts = scene_.shown_weights();
        result.amounts.assign(amounts.begin(), amounts.end());
        return result;
    };
    const auto clean = [](const Look& seen) {
        return seen.amounts.empty() && !seen.vertices.empty() && std::ranges::all_of(seen.vertices, [](const auto& vertex) {
            return vertex.color == render::white && vertex.secondary_tint == std::array<float, 3>{};
        });
    };
    // The color follows the weight of each vertex, and a vertex keeps a part of its drawing.
    const auto colored = [](const Look& seen) {
        return !seen.vertices.empty() && seen.amounts.size() == seen.vertices.size() &&
            std::ranges::equal(seen.vertices, seen.amounts, [](const auto& vertex, float amount) {
                const auto full = ViewportScene::weight_color(amount);
                return vertex.color != render::white && vertex.color[3] == 1 &&
                    (vertex.color[0] > vertex.color[2]) == (full[0] > full[2]) &&
                    vertex.secondary_tint[0] < vertex.color[0] && vertex.secondary_tint[2] < vertex.color[2];
            });
    };
    const auto same = [](const Look& a, const Look& b) {
        return a.amounts == b.amounts && std::ranges::equal(a.vertices, b.vertices, [](const auto& x, const auto& y) {
            return x.color == y.color && x.secondary_tint == y.secondary_tint;
        });
    };
    const auto weights = [&] {
        std::vector<float> result;
        for (const auto& vertex : weight_target()->geometry.vertices) {
            const auto found = std::ranges::find(vertex.influences, bone, &MeshInfluence::bone);
            result.push_back(found == vertex.influences.end() ? 0 : static_cast<float>(found->weight));
        }
        return result;
    };
    // The selected mesh shows every bone in its own color, before Paint is pressed.
    select_object(attachment);
    const auto every = look();
    const auto& palette = scene_.shown_bone_colors();
    if (tab_ != input::EditorTab::weights || mesh_tool_ != MeshTool::none || shows_one_bone() || colored_bone_ ||
        !raised_mesh() || raised_mesh()->id != attachment || palette.size() != weight_target()->geometry.bones.size() ||
        !palette.contains(bone)) return fail(__LINE__);
    const auto kept_palette = palette;
    const auto painted_mesh = *weight_target();
    for (std::size_t i = 0; i < every.vertices.size(); ++i) {
        const auto& row = painted_mesh.geometry.vertices[i].influences;
        float red = 0;
        for (const auto& influence : row) red += static_cast<float>(influence.weight) * kept_palette.at(influence.bone)[0];
        if (std::abs(every.vertices[i].secondary_tint[0] - ViewportScene::weight_strength * red) > 1e-4f) return fail(__LINE__);
    }
    // A point under the pointer lists its bones, the largest first, and the numbers add up to 100.
    const auto places = [&] {
        std::size_t listed = 0;
        const auto item = std::ranges::find(scene_.items, attachment, &render::Item::id);
        for (std::uint32_t i = 0; i < every.vertices.size(); ++i) {
            outline_pointer_ = camera_.screen(mesh_world(*item, i));
            const auto found = hovered_weight_point();
            if (!found) return false;
            const auto rows = weight_rows(*found);
            int sum = 0, last = 100;
            for (const auto& row : rows) {
                const auto number = row.value.chopped(1).toInt();
                if (!row.color || row.name.isEmpty() || number > last) return false;
                sum += last = number;
            }
            if (sum != 100) return false;
            listed = std::max(listed, rows.size());
        }
        outline_pointer_ = Vector2{-10000, -10000};
        const bool none = !hovered_weight_point();
        outline_pointer_.reset();
        return none && listed == 2;
    };
    if (!places()) return fail(__LINE__);
    // A press on the mesh takes it although other artwork lies in front of it in the drawing order.
    for (const auto& vertex : every.vertices) {
        const Vector2 at{double(vertex.x), double(vertex.y)};
        const auto images = images_at(at);
        if (std::ranges::contains(images, attachment, &render::Item::id) && image_at(at)->id != attachment) return fail(__LINE__);
    }
    // A chosen bone shows its own weights, and the mesh shows all of them again with the same colors.
    select_object(bone);
    const auto alone = look();
    for (std::uint32_t i = 0; i < every.vertices.size(); ++i)
        if (const auto rows = weight_rows(i); rows.empty() || rows.front().name != weight_influence_name(bone) || rows.front().color ||
            std::abs(rows.front().value.chopped(1).toDouble() - 100 * alone.amounts[i]) > 1) return fail(__LINE__);
    if (!shows_one_bone() || colored_bone_ != bone || !scene_.shown_bone_colors().empty() || same(alone, every)) return fail(__LINE__);
    select_object(attachment);
    if (!same(look(), every) || scene_.shown_bone_colors() != kept_palette) return fail(__LINE__);
    select_object(bone);
    const auto rest = look();
    if (tab_ != input::EditorTab::weights || mesh_tool_ != MeshTool::none || !colored(rest) || colored_bone_ != bone ||
        rest.amounts != weights() || std::ranges::minmax(rest.amounts).min == std::ranges::minmax(rest.amounts).max)
        return fail(__LINE__);
    // A kind of brush starts painting and stays on when it is chosen again. Only Paint ends it, and the kind is kept.
    const auto previous_mode = weight_brush_.mode;
    const auto kinds_revision = document().revision();
    const auto marked = [](const char* kind) {
        const auto widgets = QApplication::allWidgets();
        return std::ranges::any_of(widgets, [&](const QWidget* widget) {
            const auto* button = qobject_cast<const QToolButton*>(widget);
            return button && button->property("actionId").toString() == QLatin1String(kind) && button->isChecked();
        });
    };
    for (int press = 0; press < 2; ++press)
        if (!input_actions_->invoke("mesh.viewport_weight_subtract") || !weight_tool_active() ||
            weight_brush_.mode != WeightPaintMode::subtract) return fail(__LINE__);
    // The mark in the tool strip follows a key or the search at once.
    if (!marked("mesh.viewport_weight_subtract") || !input_actions_->invoke("mesh.viewport_weight_smooth") ||
        !marked("mesh.viewport_weight_smooth") || marked("mesh.viewport_weight_subtract") || !weight_tool_active() ||
        weight_brush_.mode != WeightPaintMode::smooth || !input_actions_->invoke("tool.weights") || weight_tool_active() ||
        weight_brush_.mode != WeightPaintMode::smooth || document().revision() != kinds_revision) return fail(__LINE__);
    // Painting goes on after the selection is cleared. The kinds still change and Paint still ends it.
    const auto selection = selected_;
    if (!input_actions_->invoke("tool.weights")) return fail(__LINE__);
    select_object({});
    if (!weight_tool_active() || !input_actions_->invoke("mesh.viewport_weight_replace") || !weight_tool_active() ||
        weight_brush_.mode != WeightPaintMode::replace || !input_actions_->invoke("tool.weights") || weight_tool_active() ||
        input_actions_->invoke("mesh.viewport_weight_add") || input_actions_->invoke("tool.weights")) return fail(__LINE__);
    // Other tabs do not show the kinds, so a key or the search starts nothing there.
    select_object(attachment);
    if (!input_actions_->invoke("workspace.mesh_editing")) return fail(__LINE__);
    const bool elsewhere = input_actions_->invoke("mesh.viewport_weight_add") || weight_tool_active();
    if (!input_actions_->invoke("workspace.weight_painting") || elsewhere ||
        !input_actions_->available("mesh.viewport_weight_add")) return fail(__LINE__);
    select_objects(selection);
    if (document().revision() != kinds_revision) return fail(__LINE__);
    weight_brush_.mode = previous_mode;
    // The Bone field names the bone of these weights, so the character does not repeat it.
    bone_name_lines_.clear();
    append_bone_names(1 / camera_.zoom);
    if (!bone_names_ && !bone_name_lines_.isEmpty()) return fail(__LINE__);
    if (!input_actions_->invoke("tool.weights") || !same(look(), rest)) return fail(__LINE__);
    // With the command key, a click on a bone of the mesh chooses it and paints nothing.
    const auto click_bone = [&](Vector2 where) {
        const QPointF place(where.x, where.y);
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, place, place, Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
                              input::primary_modifier());
            QApplication::sendEvent(this, &event);
            if (paint_gesture_) return false;
        }
        return document().revision() == kinds_revision && weight_tool_active() && selected_ == selection;
    };
    for (const auto& bound : weight_target()->geometry.bones) {
        const auto shown = std::ranges::find(scene_.bones, bound.id, &ViewportScene::BoneOverlay::id);
        if (shown == scene_.bones.end()) return fail(__LINE__);
        const auto middle = camera_.screen((shown->origin + shown->tip) * 0.5);
        command_key_ = true;
        outline_pointer_ = middle;
        const auto pointed = hovered_bone();
        if (!pointed || !click_bone(middle) || paint_bone_ != pointed) return fail(__LINE__);
    }
    paint_bone_ = bone;
    if (!click_bone({-5000, -5000}) || paint_bone_ != bone || !status().startsWith("Click a bone")) return fail(__LINE__);
    clear_notice();
    hold_command_key(false);
    outline_pointer_.reset();
    // A plain click chooses a bone of the mesh where the brush reaches nothing. A drag from there still paints.
    {
        const auto kept_camera = camera_;
        const auto kept_brush = weight_brush_;
        weight_brush_.radius = 1;
        std::optional<Vector2> beside;
        ObjectId other{};
        const auto bones = weight_target()->geometry.bones;
        for (int step = 0; step < 6 && !beside; ++step, camera_.zoom *= 0.5)
            for (const auto& bound : bones) {
                const auto shown = std::ranges::find(scene_.bones, bound.id, &ViewportScene::BoneOverlay::id);
                if (shown == scene_.bones.end() || beside) continue;
                for (int spot = 0; spot < 32 * 5 && !beside; ++spot) {
                    const auto along = shown->origin + (shown->tip - shown->origin) * (spot / 32 / 4.0);
                    const auto angle = spot % 32 * std::numbers::pi / 16;
                    const auto place = camera_.screen(along) + Vector2{std::cos(angle), std::sin(angle)} * 6;
                    if (bone_beside_brush(place) == bound.id) beside = place, other = bound.id;
                }
                if (beside) break;
            }
        if (!beside) return fail(__LINE__);
        camera_.zoom *= 2;
        const auto first = std::ranges::find_if(bones, [&](const auto& bound) { return bound.id != other; });
        if (first == bones.end()) return fail(__LINE__);
        const auto mouse = [&](QEvent::Type type, Vector2 where, bool down) {
            const QPointF place(where.x, where.y);
            QMouseEvent event(type, place, place, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              down ? Qt::LeftButton : Qt::NoButton, {});
            QApplication::sendEvent(this, &event);
        };
        const auto untouched = [&] {
            return document().revision() == kinds_revision && weight_tool_active() && selected_ == selection && !paint_gesture_;
        };
        paint_bone_ = first->id;
        outline_pointer_ = beside;
        if (hovered_bone() != other) return fail(__LINE__);
        const Vector2 away{beside->x + 3 * QApplication::startDragDistance(), beside->y};
        mouse(QEvent::MouseButtonPress, *beside, true);
        if (!paint_gesture_ || paint_bone_ != first->id) return fail(__LINE__);
        mouse(QEvent::MouseMove, away, true);
        mouse(QEvent::MouseMove, *beside, true);
        const bool stroked = !paint_gesture_->changes.empty();
        mouse(QEvent::MouseButtonRelease, *beside, false);
        if (paint_bone_ != first->id || (stroked && !document().undo())) return fail(__LINE__);
        if (!stroked && !untouched()) return fail(__LINE__);
        const auto now = document().revision();
        mouse(QEvent::MouseButtonPress, *beside, true);
        mouse(QEvent::MouseButtonRelease, *beside, false);
        if (paint_bone_ != other || document().revision() != now || !weight_tool_active() || selected_ != selection || paint_gesture_)
            return fail(__LINE__);
        // A hidden bone takes no click, and a brush that reaches the mesh paints.
        show_bones_ = false;
        if (bone_beside_brush(*beside)) return fail(__LINE__);
        show_bones_ = true;
        weight_brush_.radius = 4000;
        if (bone_beside_brush(*beside)) return fail(__LINE__);
        camera_ = kept_camera;
        weight_brush_ = kept_brush;
        paint_bone_ = bone;
        outline_pointer_.reset();
    }
    if (!same(look(), rest)) return fail(__LINE__);
    // A stroke changes the picture while it is painted, and letting go does not change it again.
    const auto* item = mesh_item();
    const auto low = static_cast<std::uint32_t>(std::ranges::min_element(rest.amounts) - rest.amounts.begin());
    const auto at = camera_.screen(mesh_world(*item, low));
    const auto send = [&](QEvent::Type type, QPointF where, bool down) {
        QMouseEvent event(type, where, where, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          down ? Qt::LeftButton : Qt::NoButton, {});
        QApplication::sendEvent(this, &event);
    };
    const auto revision = document().revision();
    send(QEvent::MouseButtonPress, {at.x, at.y}, true);
    const auto painted = look();
    if (!paint_gesture_ || !colored(painted) || painted.amounts[low] <= rest.amounts[low] || document().revision() != revision)
        return fail(__LINE__);
    send(QEvent::MouseButtonRelease, {at.x, at.y}, false);
    const auto kept = look();
    if (paint_gesture_ || document().revision() != revision + 1 || !colored(kept) || kept.amounts != weights()) return fail(__LINE__);
    for (std::size_t i = 0; i < kept.amounts.size(); ++i)
        if (std::abs(kept.amounts[i] - painted.amounts[i]) > 1e-5f) return fail(__LINE__);
    if (!input_actions_->invoke("history.undo") || !same(look(), rest)) return fail(__LINE__);
    // Points that stand close together stay under the brush only.
    const auto points = [&] {
        static_cast<void>(look());
        geometry_.rebuild({});
        draw_weight_points(1 / camera_.zoom);
        return geometry_.vertices.size();
    };
    outline_pointer_.reset();
    const auto all = points();
    const auto zoom = camera_.zoom;
    camera_.zoom = 0.01;
    if (all == 0 || points() != 0) return fail(__LINE__);
    outline_pointer_ = camera_.screen(mesh_world(*mesh_item(), low));
    if (points() == 0) return fail(__LINE__);
    outline_pointer_ = Vector2{outline_pointer_->x + 10000, outline_pointer_->y};
    if (points() != 0) return fail(__LINE__);
    outline_pointer_.reset();
    camera_.zoom = zoom;
    // Test pose judges the artwork, so only Paint colors it there.
    set_pose_mode(true);
    if (!weight_tool_active() && !input_actions_->invoke("tool.weights")) return fail(__LINE__);
    if (!colored(look()) || !input_actions_->invoke("tool.weights") || weight_tool_active() || !clean(look()) || colored_bone_)
        return fail(__LINE__);
    set_pose_mode(false);
    if (!same(look(), rest)) return fail(__LINE__);
    // Other tabs never color a mesh.
    if (!input_actions_->invoke("workspace.mesh_editing") || !clean(look()) ||
        !input_actions_->invoke("workspace.weight_painting") || !same(look(), rest)) return fail(__LINE__);
    qInfo("Weight colors verified the tab, a stroke, Undo, dense points, Test pose and other tabs");
    return true;
}

bool Viewport::exercise_animated_points(ObjectId mesh, ObjectId attachment) {
    const auto send = [this](QEvent::Type type, QPointF at, bool down) {
        QMouseEvent event(type, at, at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          down ? Qt::LeftButton : Qt::NoButton, {});
        QApplication::sendEvent(this, &event);
    };
    // Moves one point with the pointer, like the first drag on a mesh that was never animated.
    return deformation_animation_->exercise_mesh_shape(mesh, [&](std::uint32_t row, QPointF by) {
        scene_.prepare();
        select_object(attachment);
        if (!vertex_tool_active() && !input_actions_->invoke("mesh.viewport_vertices")) return false;
        const auto* item = mesh_item();
        if (!item) return false;
        const auto before = mesh_world(*item, row);
        const auto from = camera_.screen(before);
        const QPointF start(from.x, from.y);
        mesh_selection_.clear();
        send(QEvent::MouseButtonPress, start, true);
        send(QEvent::MouseMove, start + by, true);
        if (!mesh_gesture_ || !mesh_gesture_->ffd || !scene_.has_mesh_preview()) return false;
        const auto shown = camera_.screen(mesh_world(*mesh_item(), row));
        send(QEvent::MouseButtonRelease, start + by, false);
        scene_.prepare();
        const auto kept = camera_.screen(mesh_world(*mesh_item(), row));
        const auto close = [&](Vector2 at) { return std::hypot(at.x - from.x - by.x(), at.y - from.y - by.y()) < 0.5; };
        return close(shown) && close(kept);
    });
}

bool Viewport::exercise_setup_vertex_tools(ObjectId mesh_id) {
    const auto fail = [this](int line) {
        qWarning() << "Setup vertex tools failed" << line << mesh_edit_message_;
        return false;
    };
    const auto mesh = [&] { return std::get<MeshDefinition>(document().object(mesh_id)->rig); };
    const auto offsets = [&] {
        std::map<MeshVertexId, Vector2> result;
        for (const auto id : document().children(mesh_id)) {
            const auto child = document().object(id);
            if (const auto* point = child ? std::get_if<FfdVertexDefinition>(&child->rig) : nullptr)
                result.emplace(point->vertex, point->offset);
        }
        return result;
    };
    const auto original = document().object(mesh_id);
    const auto unbound = offsets();
    const auto vertices = mesh().vertices;
    if (vertices.size() < 3) return fail(__LINE__);
    std::vector<ProjectCommand> bindings;
    for (const auto& vertex : vertices)
        if (!unbound.contains(vertex.id))
            bindings.emplace_back(CreateObject{"FFD Vertex", mesh_id, {}, {}, FfdVertexDefinition{vertex.id, {}}});
    if (bindings.empty() || !document().execute(bindings)) return fail(__LINE__);
    if (!vertex_tool_active() && !input_actions_->invoke("mesh.viewport_vertices")) return fail(__LINE__);
    const auto send = [](QObject& target, QEvent::Type type, QPointF at, bool down) {
        QMouseEvent event(type, at, at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          down ? Qt::LeftButton : Qt::NoButton, {});
        QApplication::sendEvent(&target, &event);
    };
    const auto select = [&](std::initializer_list<std::uint32_t> rows) {
        mesh_selection_.clear();
        for (const auto row : rows) mesh_selection_.insert({row, row, row});
        mesh_selection_topology_ = mesh().topology_revision;
        availability_dirty_ = true;
        input_actions_->refresh_availability();
    };
    const auto drag = [&](std::uint32_t row, QPointF by) {
        scene_.prepare();
        const auto* item = mesh_item();
        if (!item) return false;
        const auto from = camera_.screen(mesh_world(*item, row));
        const QPointF start(from.x, from.y);
        send(*this, QEvent::MouseButtonPress, start, true);
        send(*this, QEvent::MouseMove, start + by, true);
        send(*this, QEvent::MouseButtonRelease, start + by, false);
        scene_.prepare();
        return true;
    };
    // `change` is one undo step that keeps the rest geometry. It is undone afterwards.
    const auto one_step = [&](auto change, auto check) {
        const auto before = offsets();
        const auto shape = document().object(mesh_id);
        const auto depth = document().history_usage().undo_entries;
        if (!change() || document().history_usage().undo_entries != depth + 1 || document().object(mesh_id) != shape ||
            !check(before, offsets())) return false;
        return document().undo().has_value() && offsets() == before;
    };
    using Offsets = std::map<MeshVertexId, Vector2>;
    const auto near = [](double a, double b) { return std::abs(a - b) < 0.2; };
    const auto a = vertices[0].id, b = vertices[1].id, c = vertices[2].id;
    // A plain drag still moves the mesh.
    select({0});
    for (const auto* action : {"ffd.translate", "ffd.rotate", "ffd.soft.toggle", "ffd.copy_pose", "ffd.paste_pose"})
        if (input_actions_->available(action)) return fail(__LINE__);
    const auto kept = offsets();
    if (!drag(0, {12, 6}) || offsets() != kept || mesh().vertices[0].position == vertices[0].position ||
        !document().undo()) return fail(__LINE__);
    if (!input_actions_->invoke("ffd.edit_offsets") || !ffd_tool_active()) return fail(__LINE__);
    select({0, 1});
    if (!one_step([&] { return drag(0, {20, 10}); }, [&](const Offsets& before, const Offsets& after) {
            const auto first = after.at(a) - before.at(a), second = after.at(b) - before.at(b);
            return std::hypot(first.x, first.y) > 1 && near(first.x, second.x) && near(first.y, second.y) &&
                after.at(c) == before.at(c);
        })) return fail(__LINE__);
    select({0, 1});
    for (const auto* action : {"ffd.rotate", "ffd.scale"}) {
        if (!input_actions_->invoke(action)) return fail(__LINE__);
        if (!one_step([&] { return drag(0, {15, 25}); }, [&](const Offsets& before, const Offsets& after) {
                return after.at(a) != before.at(a) && after.at(b) != before.at(b) && after.at(c) == before.at(c);
            })) return fail(__LINE__);
        select({0, 1});
    }
    if (!input_actions_->invoke("ffd.translate") || !input_actions_->invoke("ffd.soft.toggle")) return fail(__LINE__);
    const auto radius = std::exchange(ffd_soft_radius_, 1000);
    select({0});
    const bool soft = one_step([&] { return drag(0, {20, 0}); }, [&](const Offsets& before, const Offsets& after) {
        const auto full = after.at(a) - before.at(a), part = after.at(b) - before.at(b);
        return std::hypot(part.x, part.y) > 0.1 && std::hypot(part.x, part.y) < std::hypot(full.x, full.y);
    });
    ffd_soft_radius_ = radius;
    if (!soft || !input_actions_->invoke("ffd.soft.toggle")) return fail(__LINE__);
    // A copied pose returns in one step.
    select({0, 1});
    const auto pose = offsets();
    if (!input_actions_->invoke("ffd.copy_pose") || !drag(0, {18, 9}) || offsets() == pose) return fail(__LINE__);
    if (!one_step([&] { return input_actions_->invoke("ffd.paste_pose"); },
                  [&](const Offsets&, const Offsets& after) { return after == pose; })) return fail(__LINE__);
    if (!document().undo() || offsets() != pose || !input_actions_->invoke("ffd.edit_offsets") || ffd_tool_active())
        return fail(__LINE__);
    // Texture coordinates of several vertices move together. Cancel keeps them.
    for (const bool accept : {false, true}) {
        select({0, 1});
        bool delivered = false;
        const auto edit_uv = [&] {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            const auto widgets = QApplication::allWidgets();
            const auto found = std::ranges::find(widgets, QStringLiteral("dynamo.uv"), &QWidget::objectName);
            auto* panel = found == widgets.end() ? nullptr : *found;
            if (!panel || panel->isHidden() || QApplication::activeModalWidget()) return;
            if (panel->layout()) panel->layout()->activate();
            auto* canvas = static_cast<VertexUvCanvas*>(panel->findChild<QWidget*>("mesh.vertex_uv_canvas"));
            if (canvas && canvas->selected() == std::set<std::uint32_t>{0, 1}) {
                const auto start = canvas->location(0);
                send(*canvas, QEvent::MouseButtonPress, start, true);
                send(*canvas, QEvent::MouseMove, start + QPointF(12, 24), true);
                send(*canvas, QEvent::MouseButtonRelease, start + QPointF(12, 24), false);
                QKeyEvent nudge(QEvent::KeyPress, Qt::Key_Left, {});
                QApplication::sendEvent(canvas, &nudge);
                delivered = canvas->changes().size() == 2;
            }
            if (accept) {
                panel->findChild<QPushButton*>("dynamo.uv.apply")->click();
            } else {
                QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
                if (canvas) QApplication::sendEvent(canvas, &escape);
                for (int i = 0; i < 20 && !panel->isHidden(); ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            }
            delivered &= panel->isHidden();
        };
        const auto before = mesh();
        const auto depth = document().history_usage().undo_entries;
        if (!input_actions_->invoke("mesh.drag_vertex_uv")) return fail(__LINE__);
        edit_uv();
        if (!delivered) return fail(__LINE__);
        const auto after = mesh();
        if (!accept) {
            if (after != before || document().history_usage().undo_entries != depth) return fail(__LINE__);
            continue;
        }
        const auto first = after.vertices[0].uv - before.vertices[0].uv;
        const auto second = after.vertices[1].uv - before.vertices[1].uv;
        if (document().history_usage().undo_entries != depth + 1 || std::abs(first.x - second.x) > 1e-9 ||
            std::abs(first.y - second.y) > 1e-9 || first.x <= 0 || first.y <= first.x ||
            after.vertices[2] != before.vertices[2] || after.vertices[0].position != before.vertices[0].position ||
            !document().undo() || mesh() != before) return fail(__LINE__);
    }
    if (!document().undo() || offsets() != unbound || document().object(mesh_id) != original) return fail(__LINE__);
    // Points: each click makes one point at the pointer, and Undo takes the points back one by one.
    const auto plain = mesh();
    const auto area = [&] {
        const auto shape = mesh();
        double sum = 0;
        for (const auto& face : shape.triangles) {
            const auto at = [&](std::size_t i) {
                return std::ranges::find(shape.vertices, face.vertices[i], &MeshVertex::id)->position;
            };
            const auto one = at(1) - at(0), two = at(2) - at(0);
            sum += std::abs(one.x * two.y - one.y * two.x);
        }
        return sum;
    };
    const auto whole = area();
    if (ffd_setup_ && !input_actions_->invoke("ffd.edit_offsets")) return fail(__LINE__);
    if (!adding_points() || !vertex_tool_active()) return fail(__LINE__);
    scene_.prepare();
    if (!mesh_item()) return fail(__LINE__);
    std::array<Vector2, 3> corners{};
    for (std::uint32_t i = 0; i < 3; ++i) corners[i] = camera_.screen(mesh_world(*mesh_item(), i));
    const auto within = [&](double first, double second) {
        return corners[0] * first + corners[1] * second + corners[2] * (1 - first - second);
    };
    const auto click = [&](Vector2 at) {
        send(*this, QEvent::MouseButtonPress, {at.x, at.y}, true);
        send(*this, QEvent::MouseButtonRelease, {at.x, at.y}, false);
        scene_.prepare();
    };
    const auto undo_depth = document().history_usage().undo_entries;
    // The last click lies on an outer edge.
    const std::array places{within(0.34, 0.33), within(0.7, 0.15), within(0.15, 0.7), within(0.15, 0.15), within(0.5, 0.5)};
    for (std::size_t i = 0; i < places.size(); ++i) {
        const auto count = static_cast<std::uint32_t>(plain.vertices.size() + i);
        click(places[i]);
        if (mesh().vertices.size() != count + 1 || document().history_usage().undo_entries != undo_depth + i + 1 ||
            mesh_selection_ != std::set<MeshElement>{{count, count, count}} || !adding_points() ||
            std::abs(area() - whole) > 1e-6 * whole) return fail(__LINE__);
        const auto away = camera_.screen(mesh_world(*mesh_item(), count)) - places[i];
        if (std::hypot(away.x, away.y) > 6.1) {
            qWarning() << "Added point away from the pointer" << i << away.x << away.y;
            return fail(__LINE__);
        }
    }
    const auto five = mesh();
    // A click on a point selects it, a drag moves it, and a click outside does nothing.
    click(places[0]);
    if (mesh() != five || mesh_selection_.size() != 1) return fail(__LINE__);
    click({std::min({corners[0].x, corners[1].x, corners[2].x}) - 30, corners[0].y});
    if (mesh() != five || !adding_points()) return fail(__LINE__);
    if (!drag(static_cast<std::uint32_t>(plain.vertices.size()), {12, 8}) || mesh().vertices.size() != five.vertices.size() ||
        mesh() == five || !adding_points() || !document().undo() || mesh() != five) return fail(__LINE__);
    // A drag from an empty place selects with a box and adds nothing. Shift adds a point to the selection.
    const auto box_from = within(0.45, 0.1), box_to = box_from + Vector2{40, 30};
    send(*this, QEvent::MouseButtonPress, {box_from.x, box_from.y}, true);
    send(*this, QEvent::MouseMove, {box_to.x, box_to.y}, true);
    send(*this, QEvent::MouseButtonRelease, {box_to.x, box_to.y}, false);
    if (mesh() != five) return fail(__LINE__);
    click(places[0]);
    const auto shift_click = [&](Vector2 at) {
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, QPointF{at.x, at.y}, QPointF{at.x, at.y}, Qt::LeftButton,
                type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::ShiftModifier);
            QCoreApplication::sendEvent(this, &event);
        }
    };
    shift_click(places[1]);
    if (mesh() != five || mesh_selection_.size() != 2) return fail(__LINE__);
    shift_click(places[1]);
    if (mesh() != five || mesh_selection_.size() != 1) return fail(__LINE__);
    // A double click removes a point that was there before, and keeps one that its first click made.
    const auto double_click = [&](Vector2 at) {
        click(at);
        QMouseEvent second(QEvent::MouseButtonDblClick, QPointF{at.x, at.y}, QPointF{at.x, at.y}, Qt::LeftButton,
            Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(this, &second);
        send(*this, QEvent::MouseButtonRelease, {at.x, at.y}, false);
        scene_.prepare();
    };
    double_click(places[3]);
    if (mesh().vertices.size() != five.vertices.size() - 1 || std::abs(area() - whole) > 1e-6 * whole ||
        !viewport_mesh_record() || !document().undo() || mesh() != five) return fail(__LINE__);
    double_click(box_from);
    if (mesh().vertices.size() != five.vertices.size() + 1 || !document().undo() || mesh() != five) return fail(__LINE__);
    scene_.prepare();
    for (std::size_t i = 0; i < places.size(); ++i)
        if (!document().undo()) return fail(__LINE__);
    if (document().object(mesh_id) != original) return fail(__LINE__);
    mesh_selection_.clear();
    qInfo("Five clicks added five mesh points and five Undo removed them");
    qInfo("Setup FFD groups, soft selection, pose copy and vertex UV dragging verified");
    return true;
}

bool Viewport::exercise_mesh_viewport(const QString& directory, ObjectId interrupt_character, bool replace_document) {
    if (!input_actions_ || input_actions_->mode() != input::EditorMode::setup)
        return false;
    scene_.prepare();
    const auto previous = selected_;
    const auto selection_revision = document().revision();
    select_object({});
    for (const auto* id : {"mesh.edit", "mesh.viewport_vertices", "mesh.viewport_edges", "mesh.viewport_faces",
                           "mesh.viewport_warp", "tool.weights", "mesh.viewport_weight_bone", "mesh.viewport_weight_add",
                           "mesh.from_region", "mesh.show_tools", "mesh.show_weights", "mesh.inspect_geometry"})
        if (input_actions_->invoke(QString::fromLatin1(id))) return false;
    if (document().revision() != selection_revision) return false;
    select_objects(previous);
    const auto attachment = std::ranges::find_if(scene_.items, [this](const render::Item& item) {
        const auto record = document().object(item.id);
        return record && std::holds_alternative<MeshAttachmentDefinition>(record->rig);
    });
    if (attachment == scene_.items.end())
        return false;
    const auto id = attachment->id;
    const auto mesh = std::get<MeshAttachmentDefinition>(document().object(id)->rig).mesh;
    const auto mesh_record = document().object(mesh);
    if (mesh_record && !std::get<MeshDefinition>(mesh_record->rig).stack.empty()) {
        const auto operation = std::get<MeshDefinition>(mesh_record->rig).stack.back().id;
        select_object(mesh);
        auto* list = inspector_list("deform.stages");
        if (!list || !input_actions_->invoke("mesh.edit_stack")) return false;
        list->setCurrentRow(list->count() - 1);
        if (selected_stack_stage() != StackSelection{mesh, operation}) return false;
    }
    const auto send = [&](QEvent::Type type, Vector2 where, Qt::MouseButton button, Qt::MouseButtons held) {
        const QPointF position(where.x, where.y);
        QMouseEvent event(type, position, position, button, held, {});
        return route_pointer(event);
    };
    const auto frame = [&](const QString& name) {
        if (directory.isEmpty()) return true;
        QEventLoop loop;
        auto ok = std::make_shared<bool>(false);
        capture(QDir(directory).filePath(name + ".png"), [guard = QPointer(&loop), ok](bool success) {
            *ok = success;
            if (guard) guard->quit();
        });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
        return *ok;
    };
    const auto drag = [&](const QString& name, Vector2 from, ObjectId object) {
        const auto old = document().object(object);
        const auto revision = document().revision();
        const auto to = from + Vector2{static_cast<double>(QApplication::startDragDistance() + 1), 1};
        std::array<qint64, 100> route_samples{}, preview_samples{};
        QElapsedTimer timer;
        for (std::size_t i = 0; i < route_samples.size(); ++i) {
            timer.start();
            if (!send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton) ||
                !send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton) || !mesh_gesture_)
                return false;
            route_samples[i] = timer.nsecsElapsed();
            geometry_.rebuild({});
            draw_mesh_edit();
            preview_samples[i] = timer.nsecsElapsed();
            cancel_input();
        }
        std::ranges::sort(route_samples);
        std::ranges::sort(preview_samples);
        const auto report = [&](const char* stage, const auto& samples) {
            qInfo().noquote() << name << stage
                << QStringLiteral("median/P95/P99 (ms) %1/%2/%3")
                    .arg(static_cast<double>(samples[49]) / 1e6, 0, 'f', 3)
                    .arg(static_cast<double>(samples[94]) / 1e6, 0, 'f', 3)
                    .arg(static_cast<double>(samples[98]) / 1e6, 0, 'f', 3);
        };
        report("input handler", route_samples);
        report("prepared preview", preview_samples);
        const auto expected_scope = write_scope(mesh);
        const auto history = document().history_usage();
        if (expected_scope.isEmpty()) return false;
        if (!send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton) ||
            !mesh_gesture_ || mesh_gesture_->marquee || !status().contains(expected_scope) || !frame(name + "-1-selected"))
            return false;
        if (!send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton) || !moved_ ||
            document().revision() != revision || !status().contains(expected_scope) || !frame(name + "-2-preview"))
            return false;
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(this, &escape);
        const auto cancelled_history = document().history_usage();
        if (document().revision() != revision || cancelled_history.undo_entries != history.undo_entries ||
            cancelled_history.redo_entries != history.redo_entries ||
            document().object(object) != old || (name == "01-vertex" && !frame(name + "-2b-cancel")))
            return false;
        if (!send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton) ||
            !send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton) || !status().contains(expected_scope))
            return false;
        qInfo() << "Native mesh geometry scope and Escape verified" << name << expected_scope;
        if (interrupt_character) {
            const auto character = previewed_character();
            const auto active = document().object(character);
            const auto peer = document().object(interrupt_character);
            const auto selection = selected_;
            const auto tool = mesh_tool_;
            const auto warp = mesh_warp_;
            preview_character(interrupt_character);
            send(QEvent::MouseButtonRelease, to, Qt::LeftButton, {});
            const auto after = document().history_usage();
            if (mesh_gesture_ || document().revision() != revision || document().object(object) != old ||
                document().object(character) != active || document().object(interrupt_character) != peer ||
                after.undo_entries != history.undo_entries || after.redo_entries != history.redo_entries)
                return false;
            preview_character(character);
            select_objects(selection);
            scene_.prepare();
            mesh_tool_ = tool;
            mesh_attachment_ = id;
            mesh_warp_ = warp;
            if (!send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton) ||
                !send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton) ||
                !mesh_gesture_ || !status().contains(expected_scope)) return false;
            qInfo() << "Native mesh owner switch cancelled the active gesture" << name;
        }
        if (replace_document) {
            const auto selection = selected_;
            const auto tool = mesh_tool_;
            const auto warp = mesh_warp_;
            if (!mesh_gesture_ || !exercise_document_replacement(to)) return false;
            select_objects(selection);
            scene_.prepare();
            mesh_tool_ = tool;
            mesh_attachment_ = id;
            mesh_warp_ = warp;
            if (!send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton) ||
                !send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton) || !mesh_gesture_ ||
                mesh_gesture_->marquee || !status().contains(expected_scope)) return false;
            QCoreApplication::sendEvent(this, &escape);
            send(QEvent::MouseButtonRelease, to, Qt::LeftButton, {});
            const auto after = document().history_usage();
            const bool unchanged = !mesh_gesture_ && document().revision() == revision &&
                document().object(object) == old && after.undo_entries == 0 && after.redo_entries == 0;
            if (unchanged) qInfo() << "Native mesh document replacement and fresh gesture verified" << name;
            return unchanged;
        }
        const auto* preview_item = mesh_item();
        if (!preview_item || !outline_matches_prepared_mesh(*preview_item))
            return false;
        const auto preview_vertices = preview_item->mesh->vertices;
        if (!send(QEvent::MouseButtonRelease, to, Qt::LeftButton, {}) ||
            document().revision() != revision + 1 || document().object(object) == old)
            return false;
        scene_.prepare();
        const auto* committed_item = mesh_item();
        if (!committed_item || !outline_matches_prepared_mesh(*committed_item) ||
            !std::ranges::equal(preview_vertices, committed_item->mesh->vertices,
            [](const render::Vertex& first, const render::Vertex& second) {
                return std::hypot(first.x - second.x, first.y - second.y) <= 1e-4;
            }))
            return false;
        const auto changed = document().object(object);
        if (!frame(name + "-3-commit") || !document().undo() ||
            document().object(object) != old || !frame(name + "-4-undo") ||
            !document().redo() || document().object(object) != changed || !frame(name + "-5-redo"))
            return false;
        return document().undo().has_value();
    };
    select_object(id);
    if (!input_actions_->invoke(QStringLiteral("mesh.viewport_vertices")))
        return false;
    const auto* item = mesh_item();
    if (!item || item->mesh->indices.empty() ||
        !drag("01-vertex", camera_.screen(mesh_world(*item, item->mesh->indices.front())), mesh))
        return false;
    if (!interrupt_character && !replace_document) {
        scene_.prepare();
        const auto* active = mesh_item();
        if (!active || active->mesh->indices.empty()) return false;
        const auto vertex = active->mesh->indices.front();
        const auto where = camera_.screen(mesh_world(*active, vertex));
        if (!send(QEvent::MouseButtonPress, where, Qt::LeftButton, Qt::LeftButton) ||
            !send(QEvent::MouseButtonRelease, where, Qt::LeftButton, {}) ||
            !input_actions_->available("mesh.viewport_uv"))
            return false;
        const auto original = document().object(mesh);
        const auto revision = document().revision();
        const auto history = document().history_usage();
        QTimer::singleShot(0, this, [] {
            if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) dialog->reject();
        });
        if (!input_actions_->invoke("mesh.viewport_uv") || document().revision() != revision ||
            document().history_usage().undo_entries != history.undo_entries)
            return false;
        QTimer::singleShot(0, this, [] {
            if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
                dialog->setTextValue("0.125, 0.375");
                dialog->accept();
            }
        });
        if (!input_actions_->invoke("mesh.viewport_uv") || document().revision() != revision + 1)
            return false;
        const auto updated = document().object(mesh);
        const auto& before = std::get<MeshDefinition>(original->rig);
        const auto& after = std::get<MeshDefinition>(updated->rig);
        if (after.topology_revision != before.topology_revision ||
            after.vertices[vertex].id != before.vertices[vertex].id ||
            after.vertices[vertex].position != before.vertices[vertex].position ||
            after.vertices[vertex].uv != Vector2{0.125, 0.375} ||
            !frame("01-uv-commit") || !document().undo() || document().object(mesh) != original ||
            !document().redo() || document().object(mesh) != updated || !document().undo())
            return false;
        qInfo("Native viewport UV dialog verified cancellation, stable vertex identity and atomic undo/redo");
        const auto insert_revision = document().revision();
        if (!adding_points()) return false;
        scene_.prepare();
        active = mesh_item();
        if (!active) return false;
        // The widest face leaves room around its center.
        Vector2 middle;
        double widest = 0;
        for (std::size_t i = 0; i + 2 < active->mesh->indices.size(); i += 3) {
            const auto one = camera_.screen(mesh_world(*active, active->mesh->indices[i]));
            const auto two = camera_.screen(mesh_world(*active, active->mesh->indices[i + 1]));
            const auto three = camera_.screen(mesh_world(*active, active->mesh->indices[i + 2]));
            const auto ab = two - one, ac = three - one;
            const auto size = std::abs(ab.x * ac.y - ab.y * ac.x);
            if (size > widest) {
                widest = size;
                middle = (one + two + three) * (1.0 / 3.0);
            }
        }
        if (!send(QEvent::MouseButtonPress, middle, Qt::LeftButton, Qt::LeftButton) ||
            !send(QEvent::MouseButtonRelease, middle, Qt::LeftButton, {}))
            return false;
        if (document().revision() == insert_revision) {
            if (document().object(mesh) != original ||
                !mesh_edit_message_.contains("weight override topology revision"))
                return false;
            qInfo("Native viewport insertion blocked an incompatible linked weight topology edit");
        } else {
            const auto inserted = document().object(mesh);
            const auto& geometry = std::get<MeshDefinition>(inserted->rig);
            if (document().revision() != insert_revision + 1 ||
                geometry.vertices.size() != before.vertices.size() + 1 ||
                geometry.triangles.size() <= before.triangles.size() ||
                !std::ranges::equal(before.vertices, std::span(geometry.vertices).first(before.vertices.size())) ||
                mesh_selection_.size() != 1 || !adding_points() ||
                !document().undo() || document().object(mesh) != original ||
                !document().redo() || document().object(mesh) != inserted || !document().undo())
                return false;
            qInfo("Native viewport click added a mesh point and verified persistent IDs and atomic undo/redo");
        }
    }
    scene_.prepare();
    if (!input_actions_->invoke(QStringLiteral("mesh.viewport_edges")))
        return false;
    // A plain drag moves an own edge, so one that the triangles have already becomes one.
    {
        const auto geometry = std::get<MeshDefinition>(document().object(mesh)->rig);
        std::optional<std::array<MeshVertexId, 2>> inner;
        std::map<std::pair<MeshVertexId, MeshVertexId>, int> uses;
        for (const auto& face : geometry.triangles)
            for (std::size_t i = 0; i < 3 && !inner; ++i) {
                const auto a = face.vertices[i], b = face.vertices[(i + 1) % 3];
                if (++uses[std::minmax(a, b)] == 2) inner = std::array{a, b};
            }
        if (!inner || !document().execute(EditMeshEdges{mesh, geometry.topology_revision, {*inner}})) return false;
        // The replacement opens the file again, so the edge has to be in it.
        if (replace_document && !save_project(project_path())) return false;
    }
    scene_.prepare();
    item = mesh_item();
    const auto own = item ? own_mesh_edges(*item) : std::set<std::array<std::uint32_t, 2>>{};
    if (own.size() != 1 ||
        !drag("02-edge", camera_.screen((mesh_world(*item, (*own.begin())[0]) +
                                       mesh_world(*item, (*own.begin())[1])) * 0.5), mesh) ||
        // A replaced document has no edge to take back.
        (!replace_document && !document().undo()))
        return false;
    scene_.prepare();
    if (!input_actions_->invoke(QStringLiteral("mesh.viewport_faces"))) return false;
    item = mesh_item();
    if (!item || item->mesh->indices.size() < 3 ||
        !drag("02b-face", camera_.screen((mesh_world(*item, item->mesh->indices[0]) +
                                         mesh_world(*item, item->mesh->indices[1]) +
                                         mesh_world(*item, item->mesh->indices[2])) * (1.0 / 3.0)), mesh))
        return false;
    scene_.prepare();
    for (const auto warp : document().children(mesh)) {
        const auto record = document().object(warp);
        if (!record || !std::holds_alternative<WarpDefinition>(record->rig))
            continue;
        select_object(warp);
        if (!input_actions_->invoke(QStringLiteral("mesh.viewport_warp")))
            return false;
        const auto points = lattice_points(mesh_warp_);
        item = mesh_item();
        const auto point = std::ranges::find_if(points, [](const auto& candidate) { return bool(candidate.id); });
        if (!item || point == points.end())
            continue;
        const auto affine = item->transform * std::get<MeshDefinition>(document().object(mesh)->rig).mesh_to_bind *
            document().object(id)->local;
        if (!drag("03-warp", camera_.screen(affine.local_to_world(point->base + point->definition.offset)),
                  point->id))
            return false;
        if (replace_document) return true;
        scene_.prepare();
        const auto empty = std::ranges::find_if(points, [](const auto& candidate) { return !candidate.id; });
        if (empty != points.end()) {
            const auto before = document().children(warp).size();
            const auto revision = document().revision();
            const auto at = camera_.screen(affine.local_to_world(empty->base));
            const auto to = at + Vector2{static_cast<double>(QApplication::startDragDistance() + 1), 1};
            if (!send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton) ||
                !send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton) ||
                document().children(warp).size() != before ||
                !send(QEvent::MouseButtonRelease, to, Qt::LeftButton, {}) ||
                document().revision() != revision + 1 || document().children(warp).size() != before + 1 ||
                !document().undo() || document().children(warp).size() != before)
                return false;
        }
        scene_.prepare();
        const auto original = document().object(mesh);
        const auto& binds = std::get<MeshDefinition>(original->rig).bones;
        if (binds.size() < 2)
            return false;
        select_object(binds.front().id);
        if (!input_actions_->invoke(QStringLiteral("mesh.viewport_weight_bone")))
            return false;
        select_object(id);
        if (!input_actions_->invoke(QStringLiteral("tool.weights")))
            return false;
        item = mesh_item();
        if (!item || item->mesh->indices.size() < 3)
            return false;
        // Keep the deterministic stroke probe on a mesh vertex across viewport layouts.
        const auto at = camera_.screen(mesh_world(*item, item->mesh->indices[0]));
        const auto revision = document().revision();
        const auto before_stroke = document().history_usage();
        const auto linked_owner = previewed_character();
        const auto painted_owner = linked_owner ? linked_owner : mesh;
        const auto previous_owner = document().object(painted_owner);
        const auto master = document().object(original->parent);
        const auto expected_scope = linked_owner
            ? QStringLiteral("Linked character: %1").arg(QString::fromStdString(previous_owner->name))
            : QStringLiteral("Master rig: %1").arg(QString::fromStdString(master->name)) +
                  linked_character_note(document().rig_dependents(master->id).size());
        if (!send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton) ||
            !paint_gesture_ || !status().contains(expected_scope) ||
            !send(QEvent::MouseMove, at + Vector2{2, 1}, Qt::NoButton, Qt::LeftButton) ||
            !status().contains(expected_scope) || document().revision() != revision ||
            scene_.previewed_weight_vertices() == 0)
            return false;
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(this, &escape);
        if (paint_gesture_ || document().revision() != revision || document().object(painted_owner) != previous_owner ||
            document().history_usage().undo_entries != before_stroke.undo_entries ||
            document().history_usage().redo_entries != before_stroke.redo_entries)
            return false;
        std::array<qint64, 100> preview_samples{};
        for (auto& sample : preview_samples) {
            QElapsedTimer timer;
            timer.start();
            const bool pressed = send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
            sample = timer.nsecsElapsed();
            if (!pressed || scene_.previewed_weight_vertices() == 0 || document().revision() != revision) return false;
            QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QCoreApplication::sendEvent(this, &cancel);
            send(QEvent::MouseButtonRelease, at, Qt::LeftButton, {});
            if (paint_gesture_ || scene_.previewed_weight_vertices() != 0) return false;
        }
        std::ranges::sort(preview_samples);
        qInfo("Weight input to viewport geometry (100 strokes): median %.3f ms, P95 %.3f ms, P99 %.3f ms",
              static_cast<double>(preview_samples[49]) / 1e6, static_cast<double>(preview_samples[94]) / 1e6,
              static_cast<double>(preview_samples[98]) / 1e6);
        qInfo() << "Native weight stroke scope and Escape verified" << expected_scope;
        const auto cancelled_without_write = [&] {
            return !paint_gesture_ && scene_.previewed_weight_vertices() == 0 &&
                document().revision() == revision && document().object(painted_owner) == previous_owner &&
                document().object(mesh) == original &&
                document().history_usage().undo_entries == before_stroke.undo_entries &&
                document().history_usage().redo_entries == before_stroke.redo_entries;
        };
        if (!send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton) || !paint_gesture_)
            return false;
        QFocusEvent focus_out(QEvent::FocusOut, Qt::OtherFocusReason);
        QCoreApplication::sendEvent(this, &focus_out);
        send(QEvent::MouseButtonRelease, at, Qt::LeftButton, {});
        if (!cancelled_without_write()) { qWarning("Weight stroke focus-out left state"); return false; }
        qInfo("Native weight stroke Qt focus-out cancellation verified");
        if (!send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton) || !paint_gesture_ ||
            !input_actions_->invoke("tool.translate") || mesh_tool_ != MeshTool::none) {
            qWarning("Weight stroke could not switch to Translate");
            return false;
        }
        send(QEvent::MouseButtonRelease, at, Qt::LeftButton, {});
        if (!cancelled_without_write()) {
            qWarning("Weight stroke tool switch left state");
            return false;
        }
        qInfo("Native weight stroke tool switch and Qt focus-out cancellation verified");
        select_object(id);
        scene_.prepare();
        if (!input_actions_->invoke("tool.weights") || !weight_tool_active())
            return false;
        if (scene_.previewed_weight_vertices() != 0 || document().object(mesh) != original ||
            !send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton) ||
            !send(QEvent::MouseButtonRelease, at, Qt::LeftButton, {}) ||
            document().revision() != revision + 1 ||
            document().history_usage().undo_entries != before_stroke.undo_entries + 1 ||
            document().object(painted_owner) == previous_owner ||
            (painted_owner != mesh && document().object(mesh) != original))
            return false;
        const auto changed_owner = document().object(painted_owner);
        if (!document().undo() || document().object(painted_owner) != previous_owner ||
            !document().redo() || document().object(painted_owner) != changed_owner ||
            !document().undo() || document().object(painted_owner) != previous_owner)
            return false;
        if (!input_actions_->invoke("mesh.show_weights")) return false;
        QDockWidget* dock = nullptr;
        for (auto* host : QApplication::topLevelWidgets()) {
            dock = host->findChild<QDockWidget*>("dynamo.viewport-weights");
            if (dock) break;
        }
        auto* selection = dock ? dock->findChild<QCheckBox*>("weights.select_vertices") : nullptr;
        auto* numeric = dock ? dock->findChild<QDoubleSpinBox*>("weights.numeric") : nullptr;
        auto* assign = dock ? dock->findChild<QPushButton*>("weights.assign") : nullptr;
        if (!dock || !dock->isVisible() || !selection || !numeric || !assign) return false;
        scene_.prepare();
        item = mesh_item();
        const auto effective = weight_target();
        if (!item || !effective) return false;
        auto* bones = dock->findChild<QComboBox*>("weights.influence");
        auto* brush_mode = dock->findChild<QComboBox*>("weights.mode");
        auto* radius = dock->findChild<QDoubleSpinBox*>("weights.radius");
        auto* strength = dock->findChild<QDoubleSpinBox*>("weights.strength");
        auto* falloff = dock->findChild<QDoubleSpinBox*>("weights.falloff");
        auto* lock = dock->findChild<QCheckBox*>("weights.lock");
        auto* automatic = dock->findChild<QPushButton*>("weights.automatic");
        auto* inherit = dock->findChild<QPushButton*>("weights.inherit");
        if (!bones || !brush_mode || !radius || !strength || !falloff || !lock || !automatic || !inherit ||
            bones->count() < 2 || bones->currentIndex() < 0)
            return false;
        const int initial_bone = bones->currentIndex();
        const int other_bone = (initial_bone + 1) % bones->count();
        const auto initial_brush = weight_brush_;
        const auto before_bone_change = document().revision();
        const auto before_bone_history = document().history_usage();
        const auto weight_center = camera_.screen(mesh_world(*item, item->mesh->indices[0]));
        if (!send(QEvent::MouseButtonPress, weight_center, Qt::LeftButton, Qt::LeftButton) || !paint_gesture_)
            return false;
        bones->setCurrentIndex(other_bone);
        send(QEvent::MouseButtonRelease, weight_center, Qt::LeftButton, {});
        if (paint_gesture_ || scene_.previewed_weight_vertices() != 0 ||
            document().revision() != before_bone_change ||
            document().history_usage().undo_entries != before_bone_history.undo_entries ||
            document().history_usage().redo_entries != before_bone_history.redo_entries ||
            document().object(painted_owner) != previous_owner || document().object(mesh) != original)
            return false;
        qInfo("Native Weights dock active bone change cancelled stroke");
        const auto alternate = effective->geometry.bones[static_cast<std::size_t>(other_bone)].id;
        if (paint_bone_ != alternate) return false;
        lock->click();
        if (std::ranges::find(weight_brush_.locked, alternate) == weight_brush_.locked.end()) return false;
        lock->click();
        if (weight_brush_.locked != initial_brush.locked) return false;
        radius->setValue(51);
        strength->setValue(0.625);
        falloff->setValue(2);
        if (weight_brush_.radius != 51 || weight_brush_.strength != 0.625 || weight_brush_.falloff != 2)
            return false;
        for (const auto mode : {WeightPaintMode::subtract, WeightPaintMode::replace, WeightPaintMode::smooth,
                                WeightPaintMode::add}) {
            brush_mode->setCurrentIndex(static_cast<int>(mode));
            if (weight_brush_.mode != mode) return false;
        }
        radius->setValue(initial_brush.radius);
        strength->setValue(initial_brush.strength);
        falloff->setValue(initial_brush.falloff);
        brush_mode->setCurrentIndex(static_cast<int>(initial_brush.mode));
        bones->setCurrentIndex(initial_bone);
        if (paint_bone_ != effective->geometry.bones[static_cast<std::size_t>(initial_bone)].id)
            return false;
        if (!send(QEvent::MouseButtonPress, weight_center, Qt::LeftButton, Qt::LeftButton) || !paint_gesture_ ||
            !send(QEvent::MouseButtonRelease, weight_center, Qt::LeftButton, {}) ||
            document().revision() != before_bone_change + 1 ||
            document().history_usage().undo_entries != before_bone_history.undo_entries + 1 ||
            document().object(painted_owner) == previous_owner || !document().undo() ||
            document().object(painted_owner) != previous_owner)
            return false;
        qInfo("Native Weights dock bone brush parameters modes and lock controls verified");
        scene_.prepare();
        item = mesh_item();
        if (!item) return false;
        const auto candidate = std::ranges::find_if(effective->geometry.vertices, [&](const MeshVertex& vertex) {
            return std::ranges::any_of(vertex.influences, [&](const MeshInfluence& weight) {
                return weight.bone != paint_bone_ && weight.weight > 0.05;
            });
        });
        if (candidate == effective->geometry.vertices.end()) return false;
        const auto index = static_cast<std::uint32_t>(candidate - effective->geometry.vertices.begin());
        const auto weight_point = camera_.screen(mesh_world(*item, index));
        selection->click();
        if (!send(QEvent::MouseButtonPress, weight_point, Qt::LeftButton, Qt::LeftButton) ||
            !send(QEvent::MouseButtonRelease, weight_point, Qt::LeftButton, {}) ||
            !mesh_selection_.contains({index, index, index})) return false;
        auto* inspection = dock->findChild<QLabel*>("weights.inspected");
        if (!inspection) return false;
        const auto before_inspection = std::ranges::find(candidate->influences, paint_bone_, &MeshInfluence::bone);
        const auto expected_inspection = QString::number(
            before_inspection == candidate->influences.end() ? 0.0 : before_inspection->weight, 'g', 12);
        const auto await_dock = [&](const auto& ready) {
            QElapsedTimer elapsed;
            elapsed.start();
            while (!ready() && elapsed.elapsed() < 500)
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            return ready();
        };
        if (!await_dock([&] { return inspection->text() == expected_inspection; })) return false;
        qInfo("Native Weights dock selected influence inspection verified");
        const auto before_assignment = document().revision();
        const auto assignment_history = document().history_usage();
        const auto old_weight = std::ranges::find(candidate->influences, paint_bone_, &MeshInfluence::bone);
        const double expected = old_weight != candidate->influences.end() && std::abs(old_weight->weight - 0.375) < 0.01
            ? 0.625 : 0.375;
        numeric->setValue(expected);
        assign->click();
        const auto assigned = weight_target();
        if (!assigned || document().revision() != before_assignment + 1 ||
            document().history_usage().undo_entries != assignment_history.undo_entries + 1) return false;
        const auto& influences = assigned->geometry.vertices[index].influences;
        const auto actual = std::ranges::find(influences, paint_bone_, &MeshInfluence::bone);
        const auto assigned_owner = document().object(painted_owner);
        if (actual == influences.end() || std::abs(actual->weight - expected) > 1e-12 ||
            !document().undo() || document().object(painted_owner) != previous_owner ||
            !document().redo() || document().object(painted_owner) != assigned_owner) return false;
        if (linked_owner) {
            const auto before_auto = document().revision();
            automatic->click();
            const auto automatic_owner = document().object(painted_owner);
            if (document().revision() != before_auto + 1 || automatic_owner == assigned_owner ||
                document().object(mesh) != original || !document().undo() ||
                document().object(painted_owner) != assigned_owner)
                return false;
            const auto before_reset = document().revision();
            inherit->click();
            if (document().revision() != before_reset + 1 ||
                document().object(painted_owner) != previous_owner || document().object(mesh) != original ||
                !document().undo() || document().object(painted_owner) != assigned_owner ||
                !document().redo() || document().object(painted_owner) != previous_owner)
                return false;
            qInfo("Native Weights dock automatic weights and inheritance reset verified");
        } else if (!document().undo() || document().object(painted_owner) != previous_owner) {
            return false;
        }
        // Seed a nonuniform row so all four brush modes have a real edit to make.
        assign->click();
        const auto seed_owner = document().object(painted_owner);
        if (seed_owner != assigned_owner) return false;
        selection->click();
        scene_.prepare();
        item = mesh_item();
        if (!item) return false;
        const auto revision_point = camera_.screen(mesh_world(*item, index));
        const auto prior_metadata = document().metadata();
        auto changed_metadata = prior_metadata;
        changed_metadata.name += " (revision fixture)";
        if (!send(QEvent::MouseButtonPress, revision_point, Qt::LeftButton, Qt::LeftButton) ||
            !paint_gesture_ || !document().execute(UpdateMetadata{changed_metadata}))
            return false;
        const auto changed_revision = document().revision();
        const auto changed_history = document().history_usage();
        send(QEvent::MouseButtonRelease, revision_point, Qt::LeftButton, {});
        if (paint_gesture_ || scene_.previewed_weight_vertices() != 0 ||
            !mesh_edit_message_.contains("authoring context changed") ||
            document().revision() != changed_revision ||
            document().history_usage().undo_entries != changed_history.undo_entries ||
            document().history_usage().redo_entries != changed_history.redo_entries ||
            document().metadata() != changed_metadata || document().object(painted_owner) != seed_owner ||
            (linked_owner && document().object(mesh) != original) ||
            !document().undo() || document().metadata() != prior_metadata)
            return false;
        qInfo("Native Weights dock stale revision rejected without a late write");
        for (const auto mode : {WeightPaintMode::add, WeightPaintMode::subtract,
                                WeightPaintMode::replace, WeightPaintMode::smooth}) {
            brush_mode->setCurrentIndex(static_cast<int>(mode));
            scene_.prepare();
            item = mesh_item();
            if (!item) return false;
            const auto where = camera_.screen(mesh_world(*item, index));
            const auto start_revision = document().revision();
            const auto start_history = document().history_usage();
            if (!send(QEvent::MouseButtonPress, where, Qt::LeftButton, Qt::LeftButton) ||
                !paint_gesture_ || paint_gesture_->brush.mode != mode || paint_gesture_->changes.empty() ||
                scene_.previewed_weight_vertices() == 0 || document().revision() != start_revision)
                return false;
            const auto rows = paint_gesture_->changes;
            if (!send(QEvent::MouseButtonRelease, where, Qt::LeftButton, {}) ||
                document().revision() != start_revision + 1 ||
                document().history_usage().undo_entries != start_history.undo_entries + 1)
                return false;
            const auto committed = weight_target();
            if (!committed) return false;
            for (const auto& [vertex, weights] : rows) {
                const auto observed = std::ranges::find(committed->geometry.vertices, vertex, &MeshVertex::id);
                if (observed == committed->geometry.vertices.end() || observed->influences != weights) return false;
            }
            if (!document().undo() || document().object(painted_owner) != seed_owner ||
                (linked_owner && document().object(mesh) != original))
                return false;
        }
        if (!document().undo() || document().object(painted_owner) != previous_owner) return false;
        brush_mode->setCurrentIndex(static_cast<int>(initial_brush.mode));
        qInfo("Native Weights dock four stroke modes preview commit and history verified");
        if (!input_actions_->invoke("animation.mode") || input_actions_->mode() != input::EditorMode::animate ||
            input_actions_->invoke("mesh.show_weights") || !await_dock([&] { return !bones->isEnabled(); }) ||
            !input_actions_->invoke("animation.mode") || input_actions_->mode() != input::EditorMode::setup)
            return false;
        select_object(id);
        scene_.prepare();
        if (!input_actions_->invoke("mesh.show_weights") || !await_dock([&] { return bones->isEnabled(); }) ||
            !weight_tool_active() || bones->currentIndex() != initial_bone)
            return false;
        qInfo("Native Weights dock Setup Animate refresh verified");
        const auto interrupt_stroke = [&](const auto& interrupt) {
            scene_.prepare();
            const auto* target = mesh_item();
            if (!target || target->mesh->indices.size() < 3) return false;
            const auto& triangles = target->mesh->indices;
            const auto where = camera_.screen((mesh_world(*target, triangles[0]) + mesh_world(*target, triangles[1]) +
                mesh_world(*target, triangles[2])) * (1.0 / 3.0));
            const auto revision = document().revision();
            const auto history = document().history_usage();
            const auto records = document().traversal();
            std::vector<std::optional<ObjectRecord>> before;
            for (const auto record : records) before.push_back(document().object(record));
            if (!send(QEvent::MouseButtonPress, where, Qt::LeftButton, Qt::LeftButton) || !paint_gesture_ || !interrupt())
                return false;
            send(QEvent::MouseButtonRelease, where, Qt::LeftButton, {});
            if (paint_gesture_ || scene_.previewed_weight_vertices() != 0 || document().revision() != revision ||
                document().history_usage().undo_entries != history.undo_entries ||
                document().history_usage().redo_entries != history.redo_entries ||
                document().traversal() != records)
                return false;
            for (std::size_t i = 0; i < records.size(); ++i)
                if (document().object(records[i]) != before[i]) return false;
            return true;
        };
        const auto restore_weights = [&] {
            scene_.prepare();
            select_object(id);
            return (weight_tool_active() && mesh_attachment_ == id) ||
                (input_actions_->invoke("tool.weights") && weight_tool_active() && mesh_attachment_ == id);
        };
        const auto other_attachment = std::ranges::find_if(scene_.items, [&](const render::Item& entry) {
            const auto record = document().object(entry.id);
            return entry.visible && entry.id != id && record &&
                (std::holds_alternative<MeshAttachmentDefinition>(record->rig) ||
                 std::holds_alternative<RegionDefinition>(record->rig));
        });
        if (other_attachment == scene_.items.end()) return false;
        const auto alternate_attachment = other_attachment->id;
        if (!interrupt_stroke([&] {
                select_object(alternate_attachment);
                return selected_object() == alternate_attachment;
            }) || !restore_weights())
            return false;
        qInfo("Native Weights dock attachment selection rejected late release");
        if (linked_owner) {
            const auto ids = document().traversal();
            const auto peer = std::ranges::find_if(ids, [&](ObjectId peer_id) {
                const auto record = document().object(peer_id);
                const auto* character = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
                return peer_id != linked_owner && character && character->skeleton == original->parent;
            });
            if (peer == ids.end() || !interrupt_stroke([&] {
                    preview_character(*peer);
                    return previewed_character() == *peer;
                }))
                return false;
            preview_character(linked_owner);
            if (!restore_weights()) return false;
            qInfo("Native Weights dock character switch rejected late release");
        }
        auto* dock_host = qobject_cast<QMainWindow*>(dock->parentWidget());
        auto* container = dock_host ? dock_host->findChild<QWidget*>("dynamo.viewport") : nullptr;
        if (!container || !isExposed() || !interrupt_stroke([&] {
                container->hide();
                const bool lost_exposure = await_dock([&] { return !isExposed(); });
                container->show();
                return lost_exposure && await_dock([&] { return isExposed(); });
            }))
            return false;
        qInfo("Native Weights dock controlled exposure loss rejected late release");
#ifdef FOUNDATION_VIEWPORT_FORMAT
        // The integration run owns unsaved edits and its caller keeps the current document.
        if (!interrupt_character) {
            const auto path = project_path();
            QFile saved(path);
            if (!saved.open(QIODevice::ReadOnly)) return false;
            const auto bytes = saved.readAll();
            saved.close();
            const auto baseline = ProjectFormat::decode(std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())));
            if (!baseline) return false;
            const auto expected_reopen = ProjectFormat::encode(**baseline);
            const auto session = project_session();
            scene_.prepare();
            item = mesh_item();
            if (!expected_reopen || !item || item->mesh->indices.empty()) return false;
            const auto old_point = camera_.screen(mesh_world(*item, item->mesh->indices.front()));
            if (!send(QEvent::MouseButtonPress, old_point, Qt::LeftButton, Qt::LeftButton) || !paint_gesture_ ||
                !open_project(path) || project_session() == session)
                return false;
            send(QEvent::MouseButtonRelease, old_point, Qt::LeftButton, {});
            const auto reopened = ProjectFormat::encode(document());
            if (paint_gesture_ || scene_.previewed_weight_vertices() != 0 || !reopened ||
                *reopened != *expected_reopen || document().history_usage().undo_entries != 0 ||
                document().history_usage().redo_entries != 0)
                return false;
            preview_character(linked_owner);
            if (!restore_weights()) return false;
            const auto reopened_revision = document().revision();
            const auto* reopened_item = mesh_item();
            if (!reopened_item || reopened_item->mesh->indices.size() < 3) return false;
            const auto& indices = reopened_item->mesh->indices;
            const auto reopened_point = camera_.screen((mesh_world(*reopened_item, indices[0]) +
                mesh_world(*reopened_item, indices[1]) + mesh_world(*reopened_item, indices[2])) * (1.0 / 3.0));
            if (!send(QEvent::MouseButtonPress, reopened_point, Qt::LeftButton, Qt::LeftButton) ||
                !paint_gesture_ || !send(QEvent::MouseButtonRelease, reopened_point, Qt::LeftButton, {}) ||
                document().revision() != reopened_revision + 1 || document().history_usage().undo_entries != 1 ||
                !document().undo())
                return false;
            qInfo("Native Weights dock document replacement rejected late release and recovered editing");
        }
#endif
        if (!dock->close() || dock->isVisible()) return false;
        qInfo("Native Weights dock selected-vertex numeric assignment verified");
        mesh_tool_ = MeshTool::none;
        mesh_selection_.clear();
        return true;
    }
    return false;
}
bool Viewport::exercise_pinned_weight_dock(QWidget& window) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto fail = [](int line) { qWarning() << "Native pinned Weights dock check failed at line" << line; return false; };
    const auto owner = previewed_character();
    const auto original = document().object(owner);
    const auto* link = original ? std::get_if<CharacterDefinition>(&original->rig) : nullptr;
    if (!link || !link->external || !input_actions_) return fail(__LINE__);
    const auto original_path = project_path();
    const QDir folder = QFileInfo(original_path).absoluteDir();
    const auto path = [](const QString& value) {
        const auto utf8 = value.toUtf8();
        return std::filesystem::path(std::u8string(utf8.cbegin(), utf8.cend()));
    };
    const auto source = ProjectFormat::load_rig_dependency(document(), owner, path(folder.absolutePath()));
    if (!source) return fail(__LINE__);
    const auto source_bytes = ProjectFormat::encode(**source);
    if (!source_bytes) return fail(__LINE__);
    const auto peer_creation = document().execute(CreateObject{"Pinned weight peer", {}, {}, original->asset, *link});
    if (!peer_creation || peer_creation->created_objects.size() != 1) return fail(__LINE__);
    const auto peer = peer_creation->created_objects.front();
    const auto peer_record = document().object(peer);
    scene_.prepare();
    const auto visible = std::ranges::find_if(scene_.items, [&](const render::Item& item) {
        const auto record = weight_source_record(item.id);
        return item.visible && item.mesh && record && std::holds_alternative<MeshAttachmentDefinition>(record->rig);
    });
    if (visible == scene_.items.end()) return fail(__LINE__);
    const auto attachment = visible->id;
    select_object(attachment);
    if (!input_actions_->invoke("mesh.show_weights") || !weight_tool_active()) {
        qWarning() << "Pinned Weights context" << (selected_object() == attachment)
                   << bool(weight_source_record(attachment)) << bool((*source)->object(attachment))
                   << (mesh_tool_target(MeshTool::weights) != nullptr)
                   << input_actions_->available("tool.weights");
        return fail(__LINE__);
    }
    QDockWidget* dock = nullptr;
    for (auto* host : QApplication::topLevelWidgets()) {
        dock = host->findChild<QDockWidget*>("dynamo.viewport-weights");
        if (dock) break;
    }
    if (!dock || !dock->isVisible()) return fail(__LINE__);
    auto* pick = dock->findChild<QCheckBox*>("weights.select_vertices");
    auto* numeric = dock->findChild<QDoubleSpinBox*>("weights.numeric");
    auto* assign = dock->findChild<QPushButton*>("weights.assign");
    auto* reset = dock->findChild<QPushButton*>("weights.inherit");
    auto* automatic = dock->findChild<QPushButton*>("weights.automatic");
    if (!pick || !numeric || !assign || !reset || !automatic) return fail(__LINE__);
    scene_.prepare();
    const auto initial = weight_target();
    const auto* item = mesh_item();
    if (!initial || !item || initial->character != owner) return fail(__LINE__);
    const auto mesh = initial->mesh;
    const auto master = weight_source_record(mesh);
    const auto same_sources = [&] {
        const auto read = ProjectFormat::load_rig_dependency(document(), owner, path(folder.absolutePath()));
        if (!read) return fail(__LINE__);
        const auto reopened_source = ProjectFormat::encode(**read);
        return reopened_source && *reopened_source == *source_bytes && document().object(peer) == peer_record &&
            weight_source_record(mesh) == master;
    };
    const auto effective = std::ranges::find_if(initial->geometry.vertices, [&](const MeshVertex& vertex) {
        return std::ranges::any_of(vertex.influences, [&](const MeshInfluence& influence) {
            return influence.bone != paint_bone_ && influence.weight > 0.05;
        });
    });
    if (effective == initial->geometry.vertices.end()) return fail(__LINE__);
    const auto vertex = static_cast<std::uint32_t>(effective - initial->geometry.vertices.begin());
    const auto screen = camera_.screen(mesh_world(*item, vertex));
    const auto point = QPointF(screen.x, screen.y);
    pick->setChecked(true);
    QMouseEvent press(QEvent::MouseButtonPress, point, point, Qt::LeftButton, Qt::LeftButton, {});
    QMouseEvent release(QEvent::MouseButtonRelease, point, point, Qt::LeftButton, Qt::NoButton, {});
    QCoreApplication::sendEvent(this, &press);
    QCoreApplication::sendEvent(this, &release);
    if (!mesh_selection_.contains({vertex, vertex, vertex})) return fail(__LINE__);
    constexpr double assigned_weight = 0.4375;
    numeric->setValue(assigned_weight);
    const auto revision = document().revision();
    const auto history = document().history_usage();
    assign->click();
    const auto authored = document().object(owner);
    const auto updated = weight_target();
    if (!updated || document().revision() != revision + 1 ||
        document().history_usage().undo_entries != history.undo_entries + 1 || !same_sources())
        return fail(__LINE__);
    const auto& weights = updated->geometry.vertices[vertex].influences;
    const auto active = std::ranges::find(weights, paint_bone_, &MeshInfluence::bone);
    if (active == weights.end() || active->weight != assigned_weight ||
        !document().undo() || document().object(owner) != original ||
        !document().redo() || document().object(owner) != authored)
        return fail(__LINE__);
    automatic->click();
    if (document().object(owner) == authored || !same_sources() ||
        !document().undo() || document().object(owner) != authored)
        return fail(__LINE__);
    reset->click();
    if (document().object(owner) != original || !same_sources() ||
        !document().undo() || document().object(owner) != authored)
        return fail(__LINE__);
    auto* bones = dock->findChild<QComboBox*>("weights.influence");
    auto* lock = dock->findChild<QCheckBox*>("weights.lock");
    auto* mode_field = dock->findChild<QComboBox*>("weights.mode");
    auto* radius = dock->findChild<QDoubleSpinBox*>("weights.radius");
    auto* strength = dock->findChild<QDoubleSpinBox*>("weights.strength");
    if (!bones || !lock || !mode_field || !radius || !strength || bones->count() != 3) return fail(__LINE__);
    const int active_index = bones->currentIndex();
    const auto active_bone = paint_bone_;
    const int locked_index = 2;
    const auto locked_bone = updated->geometry.bones[locked_index].id;
    if (active_index < 0 || active_index == locked_index) return fail(__LINE__);
    const auto amount = [](const auto& row, ObjectId bone) {
        const auto influence = std::ranges::find(row, bone, &MeshInfluence::bone);
        return influence == row.end() ? 0.0 : influence->weight;
    };
    bones->setCurrentIndex(locked_index);
    lock->setChecked(true);
    bones->setCurrentIndex(active_index);
    radius->setValue(1);
    strength->setValue(0.125);
    pick->setChecked(false);
    const auto expected_geometry = updated->geometry;
    const auto& center = expected_geometry.vertices[vertex];
    std::set<MeshVertexId> neighbors;
    for (const auto& triangle : expected_geometry.triangles) {
        if (std::ranges::find(triangle.vertices, center.id) == triangle.vertices.end()) continue;
        for (const auto adjacent : triangle.vertices)
            if (adjacent != center.id) neighbors.insert(adjacent);
    }
    if (neighbors.empty()) return fail(__LINE__);
    double average = 0;
    for (const auto adjacent : neighbors) {
        const auto rest = std::ranges::find(expected_geometry.vertices, adjacent, &MeshVertex::id);
        average += amount(rest->influences, active_bone) / static_cast<double>(neighbors.size());
    }
    const auto fixed = amount(center.influences, locked_bone);
    if (!(fixed > 0 && fixed < 0.4375)) return fail(__LINE__);
    const auto old = amount(center.influences, active_bone);
    QPointF stroke_point;
    double dab_fraction = 1e-9;
    const auto paint_at_vertex = [&](QEvent::Type event_type) {
        if (event_type == QEvent::MouseButtonPress) {
            scene_.prepare();
            const auto* current = mesh_item();
            if (!current) return;
            auto evaluated = mesh_world(*current, vertex);
            const auto& faces = current->mesh->indices;
            for (std::size_t i = 0; i + 2 < faces.size(); i += 3) {
                if (faces[i] != vertex && faces[i + 1] != vertex && faces[i + 2] != vertex) continue;
                const auto interior = (mesh_world(*current, faces[i]) + mesh_world(*current, faces[i + 1]) +
                                       mesh_world(*current, faces[i + 2])) * (1.0 / 3.0);
                evaluated = evaluated + (interior - evaluated) * dab_fraction;
                break;
            }
            const auto projected = camera_.screen(evaluated);
            stroke_point = QPointF(projected.x, projected.y);
        }
        QMouseEvent event(event_type, stroke_point, stroke_point, Qt::LeftButton,
                          event_type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, {});
        QCoreApplication::sendEvent(this, &event);
    };
    const std::array modes{
        std::pair{WeightPaintMode::add, old + 0.125},
        std::pair{WeightPaintMode::subtract, old - 0.125},
        std::pair{WeightPaintMode::replace, std::lerp(old, 1 - fixed, 0.125)},
        std::pair{WeightPaintMode::smooth, std::lerp(old, average, 0.125)}};
    const auto positions = [&] {
        scene_.prepare();
        std::vector<Vector2> sample;
        if (const auto* geometry = mesh_item()) {
            sample.reserve(geometry->mesh->vertices.size());
            for (std::uint32_t i = 0; i < geometry->mesh->vertices.size(); ++i)
                sample.push_back(mesh_world(*geometry, i));
        }
        return sample;
    };
    const auto record_checkpoint = [&](const char* label, const auto& points, const MeshDefinition& geometry) {
        if (!qEnvironmentVariableIsSet("DYNAMO_TRACE_WEIGHT_CHECKPOINTS")) return;
        QJsonArray samples;
        for (std::size_t i = 0; i < points.size(); ++i) {
            QJsonArray weights;
            for (const auto& influence : geometry.vertices[i].influences)
                weights.append(QJsonArray{QString::fromStdString(id_string(influence.bone)), influence.weight});
            samples.append(QJsonArray{points[i].x, points[i].y, weights});
        }
        qInfo().noquote() << "Pinned weight checkpoint" << label
                          << QJsonDocument(samples).toJson(QJsonDocument::Compact);
    };
    QTemporaryDir captures;
    if (!captures.isValid()) return fail(__LINE__);
    const auto capture_frame_once = [&](const QString& name) -> std::shared_ptr<const render::Image> {
        const auto filename = captures.filePath(name);
        QEventLoop loop;
        auto completed = std::make_shared<bool>(false);
        capture(filename, [guard = QPointer(&loop), completed](bool success) {
            *completed = success;
            if (guard) guard->quit();
        });
        QTimer watch;
        watch_fixture_exposure(window, *this, watch);
        const auto stop_watch = qScopeGuard([&watch] { watch.stop(); });
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();
        QFile file(filename);
        if (!*completed || !file.open(QIODevice::ReadOnly)) return {};
        const auto bytes = file.readAll();
        return render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                   static_cast<std::size_t>(bytes.size())});
    };
    const auto capture_frame = [&](const QString& name) -> std::shared_ptr<const render::Image> {
        if (!ensure_fixture_exposed(window, *this)) return {};
        auto frame = capture_frame_once(name);
        if (frame || isExposed()) return frame;
        qInfo() << "Pinned weight capture retrying after restored viewport exposure" << name;
        return ensure_fixture_exposed(window, *this) ? capture_frame_once(name) :
            std::shared_ptr<const render::Image>{};
    };
    const auto feedback_color_error = [&](const render::Image& frame, Vector2 projected, double influence) {
        // The documented scale from dark to bright, mixed in linear light and written here on its own.
        constexpr std::array<std::array<double, 3>, 5> scale_colors{{
            {26, 20, 48}, {90, 33, 80}, {168, 62, 69}, {240, 138, 44}, {255, 224, 138}}};
        const auto linear = [](double value) {
            value /= 255;
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        const auto srgb = [](double value) {
            return 255 * (value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055);
        };
        const double place = influence * 4;
        const auto low = std::min(static_cast<std::size_t>(place), scale_colors.size() - 2);
        std::array<double, 3> expected{};
        for (std::size_t c = 0; c < expected.size(); ++c)
            expected[c] = srgb(std::lerp(linear(scale_colors[low][c]), linear(scale_colors[low + 1][c]),
                                         place - static_cast<double>(low)));
        const double scale = devicePixelRatio();
        const int x = static_cast<int>((projected.x + 2.5) * scale);
        const int y = static_cast<int>(projected.y * scale);
        if (x < 2 || y < 2 || static_cast<std::uint32_t>(x + 2) >= frame.width ||
            static_cast<std::uint32_t>(y + 2) >= frame.height)
            return std::numeric_limits<double>::infinity();
        double closest = std::numeric_limits<double>::infinity();
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                const auto at = (static_cast<std::size_t>(y + dy) * frame.width +
                                 static_cast<std::size_t>(x + dx)) * 4;
                double error = 0;
                for (std::size_t c = 0; c < expected.size(); ++c)
                    error = std::max(error, std::abs(frame.rgba[at + c] - expected[c]));
                closest = std::min(closest, error);
            }
        return closest;
    };
    const auto check_marker = [&](const QString& name, Vector2 world, double influence) {
        const auto frame = capture_frame(name);
        if (!frame) return std::numeric_limits<double>::infinity();
        auto captured_camera = camera_;
        captured_camera.viewport = {frame->width / devicePixelRatio(), frame->height / devicePixelRatio()};
        return feedback_color_error(*frame, captured_camera.screen(world), influence);
    };
    // Present the initial dock layout before sampling from its resized drawable.
    if (!capture_frame(QStringLiteral("weights-dock-layout.png"))) return fail(__LINE__);
    std::array<double, 5> visual_errors{};
    double max_checkpoint_error = 0;
    double max_oracle_error = 0;
    double smooth_displacement = 0;
    const auto same_positions = [&](const auto& left, const auto& right) {
        if (left.empty() || left.size() != right.size()) return false;
        for (std::size_t i = 0; i < left.size(); ++i) {
            const auto delta = left[i] - right[i];
            max_checkpoint_error = std::max(max_checkpoint_error, std::hypot(delta.x, delta.y));
        }
        return max_checkpoint_error <= 1e-4;
    };
    std::optional<ObjectRecord> painted;
    std::optional<WeightTarget> painted_geometry;
    for (const auto& [mode, expected] : modes) {
        mode_field->setCurrentIndex(static_cast<int>(mode));
        const auto before = document().revision();
        const auto prior_history = document().history_usage();
        const auto before_positions = positions();
        if (mode == WeightPaintMode::smooth) {
            if (vertex >= before_positions.size()) return fail(__LINE__);
            visual_errors[0] = check_marker(QStringLiteral("before-stroke.png"), before_positions[vertex], old);
        }
        paint_at_vertex(QEvent::MouseButtonPress);
        if (!paint_gesture_ || paint_gesture_->changes.size() != 1 ||
            !paint_gesture_->changes.contains(center.id) || document().revision() != before) {
            qWarning() << "Pinned non-bind stroke target" << bool(paint_gesture_)
                       << (paint_gesture_ ? paint_gesture_->changes.size() : 0) << mesh_edit_message_;
            return fail(__LINE__);
        }
        const auto row = paint_gesture_->changes.at(center.id);
        const auto preview_positions = positions();
        if (before_positions.size() != expected_geometry.vertices.size() ||
            preview_positions.size() != before_positions.size() || active_bone != expected_geometry.bones.front().id)
            return fail(__LINE__);
        // Only the first bind palette entry in this fixture differs from setup.
        // Its world-X translation is 12, so a weight delta contributes 12 * dw.
        for (std::size_t i = 0; i < before_positions.size(); ++i) {
            const double dx = i == vertex ? 12 * (expected - old) : 0;
            const auto observed = preview_positions[i] - before_positions[i];
            max_oracle_error = std::max(max_oracle_error, std::hypot(observed.x - dx, observed.y));
            if (i == vertex && mode == WeightPaintMode::smooth)
                smooth_displacement = std::hypot(observed.x, observed.y);
        }
        if (max_oracle_error > 1e-4) {
            qWarning() << "Pinned non-bind weight oracle error" << max_oracle_error;
            return fail(__LINE__);
        }
        if (mode == WeightPaintMode::smooth) {
            record_checkpoint("before", before_positions, expected_geometry);
            record_checkpoint("preview", preview_positions, paint_gesture_->geometry);
            visual_errors[1] = check_marker(QStringLiteral("stroke-preview.png"), preview_positions[vertex], expected);
        }
        double total = 0;
        for (const auto& influence : row) total += influence.weight;
        if (amount(row, locked_bone) != fixed || std::abs(amount(row, active_bone) - expected) > 1e-5 ||
            std::abs(total - 1) > 1e-12)
            return fail(__LINE__);
        paint_at_vertex(QEvent::MouseButtonRelease);
        painted = document().object(owner);
        painted_geometry = weight_target();
        const auto committed_positions = positions();
        if (painted_geometry && mode == WeightPaintMode::smooth) {
            if (vertex >= committed_positions.size()) return fail(__LINE__);
            record_checkpoint("commit", committed_positions, painted_geometry->geometry);
            visual_errors[2] = check_marker(QStringLiteral("stroke-commit.png"), committed_positions[vertex], expected);
        }
        if (!painted_geometry || painted_geometry->geometry.vertices[vertex].influences != row ||
            !same_positions(preview_positions, committed_positions) ||
            document().revision() != before + 1 || document().history_usage().undo_entries != prior_history.undo_entries + 1 ||
            !same_sources() || !document().undo() || document().object(owner) != authored ||
            !same_positions(before_positions, positions()))
            return fail(__LINE__);
        const auto undone = weight_target();
        if (!undone || undone->geometry.vertices != expected_geometry.vertices) return fail(__LINE__);
        if (mode == WeightPaintMode::smooth) {
            record_checkpoint("undo", positions(), undone->geometry);
            visual_errors[3] = check_marker(QStringLiteral("stroke-undo.png"), before_positions[vertex], old);
        }
        if (!document().redo() || document().object(owner) != painted ||
            !same_positions(committed_positions, positions()))
            return fail(__LINE__);
        const auto redone = weight_target();
        if (!redone || redone->geometry.vertices != painted_geometry->geometry.vertices) return fail(__LINE__);
        if (mode == WeightPaintMode::smooth) {
            record_checkpoint("redo", positions(), redone->geometry);
            visual_errors[4] = check_marker(QStringLiteral("stroke-redo.png"), committed_positions[vertex], expected);
        }
        if (!document().undo() || document().object(owner) != authored) return fail(__LINE__);
        qInfo() << "Pinned locked weight viewport mode verified" << static_cast<int>(mode);
    }
    qInfo() << "Pinned visual checkpoints before preview commit undo redo" << visual_errors[0] << visual_errors[1]
            << visual_errors[2] << visual_errors[3] << visual_errors[4];
    // The stroke already shows the new weight. The old one would be further away than this limit.
    if (visual_errors[0] > 8 || visual_errors[1] > 2 ||
        visual_errors[2] > 8 || visual_errors[3] > 8 || visual_errors[4] > 8) return fail(__LINE__);
    qInfo() << "Pinned locked weights preview commit undo redo position error" << max_checkpoint_error;
    if (smooth_displacement <= 0.01) return fail(__LINE__);
    qInfo() << "Pinned non-bind weight oracle and Smooth displacement" << max_oracle_error << smooth_displacement;
    auto* falloff_field = dock->findChild<QDoubleSpinBox*>("weights.falloff");
    if (!falloff_field) return fail(__LINE__);
    const auto original_falloff = falloff_field->value();
    mode_field->setCurrentIndex(static_cast<int>(WeightPaintMode::add));
    double falloff_delta[2]{};
    std::shared_ptr<const render::Image> falloff_frames[2];
    dab_fraction = 0.18;
    radius->setValue(12);
    strength->setValue(0.25);
    const auto falloff_revision = document().revision();
    const auto falloff_history = document().history_usage();
    for (int probe = 0; probe < 2; ++probe) {
        const double exponent = probe == 0 ? 1 : 4;
        falloff_field->setValue(exponent);
        paint_at_vertex(QEvent::MouseButtonPress);
        if (!paint_gesture_ || !paint_gesture_->last || !paint_gesture_->changes.contains(center.id))
            return fail(__LINE__);
        const auto brush_offset = *paint_gesture_->last - center.position;
        const auto brush_radius = paint_gesture_->world_to_rest.linear * Vector2{12 / camera_.zoom, 0};
        const double footprint = 1 - std::hypot(brush_offset.x, brush_offset.y) / std::hypot(brush_radius.x, brush_radius.y);
        const double prediction = std::min(1 - fixed - old, 0.25 * std::pow(footprint, exponent));
        falloff_delta[probe] = amount(paint_gesture_->changes.at(center.id), active_bone) - old;
        if (!(footprint > 0 && footprint < 1) || std::abs(falloff_delta[probe] - prediction) > 1e-12 ||
            amount(paint_gesture_->changes.at(center.id), locked_bone) != fixed)
            return fail(__LINE__);
        falloff_frames[probe] = capture_frame(probe == 0 ? QStringLiteral("falloff-linear.png") :
                                                        QStringLiteral("falloff-quartic.png"));
        // The fixture sends Escape straight to the viewport, as a click would focus it.
        if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
        QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, {});
        QCoreApplication::sendEvent(this, &cancel);
        if (!falloff_frames[probe] || paint_gesture_ || document().object(owner) != authored ||
            document().revision() != falloff_revision ||
            document().history_usage().undo_entries != falloff_history.undo_entries ||
            document().history_usage().redo_entries != falloff_history.redo_entries)
            return fail(__LINE__);
    }
    const auto& linear = *falloff_frames[0];
    const auto& quartic = *falloff_frames[1];
    const double pixel_scale = devicePixelRatio();
    const int brush_x = static_cast<int>(stroke_point.x() * pixel_scale);
    const int brush_y = static_cast<int>(stroke_point.y() * pixel_scale);
    const int span = static_cast<int>(12 * pixel_scale);
    if (linear.width != quartic.width || linear.height != quartic.height ||
        brush_x < span || brush_y < span || static_cast<std::uint32_t>(brush_x + span) >= linear.width ||
        static_cast<std::uint32_t>(brush_y + span) >= linear.height)
        return fail(__LINE__);
    int changed_pixels = 0;
    for (int y = brush_y - span; y <= brush_y + span; ++y)
        for (int x = brush_x - span; x <= brush_x + span; ++x) {
            const auto pixel = (static_cast<std::size_t>(y) * linear.width + static_cast<std::size_t>(x)) * 4;
            int delta = 0;
            for (std::size_t c = 0; c < 3; ++c)
                delta = std::max(delta, std::abs(linear.rgba[pixel + c] - quartic.rgba[pixel + c]));
            if (delta > 8) ++changed_pixels;
        }
    qInfo() << "Pinned Weights falloff linear and quartic weight deltas and changed pixels"
            << falloff_delta[0] << falloff_delta[1] << changed_pixels;
    if (falloff_delta[0] <= falloff_delta[1] || changed_pixels == 0) return fail(__LINE__);
    dab_fraction = 1e-9;
    radius->setValue(1);
    strength->setValue(0.125);
    falloff_field->setValue(original_falloff);
    const int other_index = 1 - active_index;
    bones->setCurrentIndex(other_index);
    lock->setChecked(true);
    bones->setCurrentIndex(active_index);
    mode_field->setCurrentIndex(static_cast<int>(WeightPaintMode::subtract));
    const auto rejected_revision = document().revision();
    const auto rejected_history = document().history_usage();
    paint_at_vertex(QEvent::MouseButtonPress);
    paint_at_vertex(QEvent::MouseButtonRelease);
    if (paint_gesture_ || !mesh_edit_message_.contains("No unlocked influence") ||
        document().revision() != rejected_revision || document().object(owner) != authored ||
        document().history_usage().undo_entries != rejected_history.undo_entries ||
        document().history_usage().redo_entries != rejected_history.redo_entries || !same_sources())
        return fail(__LINE__);
    bones->setCurrentIndex(other_index);
    lock->setChecked(false);
    bones->setCurrentIndex(locked_index);
    lock->setChecked(false);
    bones->setCurrentIndex(active_index);
    const auto pinned_asset = document().asset(original->asset);
    if (!pinned_asset || pinned_asset->path != "Pinned Weights Source.dynamo") return fail(__LINE__);
    const auto source_file = folder.filePath(QString::fromStdString(pinned_asset->path));
    QFile raw(source_file);
    if (!raw.open(QIODevice::ReadOnly)) return fail(__LINE__);
    const auto exact_source = raw.readAll();
    raw.close();
    auto changed_source = ProjectFormat::decode(*source_bytes);
    if (!changed_source) return fail(__LINE__);
    auto metadata = (*changed_source)->metadata();
    metadata.name += " (stale pin fixture)";
    if (!(*changed_source)->execute(UpdateMetadata{metadata})) return fail(__LINE__);
    const auto write_source = [&](const QByteArray& bytes) {
        QSaveFile file(source_file);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    };
    const auto reject_changed_source = [&](const Project& modified, QStringView diagnostic) {
        const auto encoded = ProjectFormat::encode(modified);
        if (!encoded) return false;
        const auto bytes = QByteArray::fromStdString(*encoded);
        paint_at_vertex(QEvent::MouseButtonPress);
        if (!paint_gesture_ || paint_gesture_->changes.empty() || !write_source(bytes)) return false;
        paint_at_vertex(QEvent::MouseButtonRelease);
        const bool rejected = !paint_gesture_ && mesh_edit_message_.contains(diagnostic) &&
            document().object(owner) == authored && document().object(peer) == peer_record &&
            document().revision() == rejected_revision &&
            document().history_usage().undo_entries == rejected_history.undo_entries &&
            document().history_usage().redo_entries == rejected_history.redo_entries;
        QFile replacement(source_file);
        const bool intact = replacement.open(QIODevice::ReadOnly) && replacement.readAll() == bytes;
        replacement.close();
        return write_source(exact_source) && rejected && intact && same_sources();
    };
    mode_field->setCurrentIndex(static_cast<int>(WeightPaintMode::add));
    if (!reject_changed_source(**changed_source, u"Pinned weight source changed")) return fail(__LINE__);
    const auto& triangle = expected_geometry.triangles.front();
    for (const auto record_id : (*changed_source)->traversal()) {
        const auto record = (*changed_source)->object(record_id);
        const auto* character = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
        if (!character || !character->mesh_weights.contains(mesh)) continue;
        auto replacement = *character;
        replacement.mesh_weights.erase(mesh);
        if (!(*changed_source)->execute(UpdateRig{record_id, std::move(replacement)})) return fail(__LINE__);
    }
    const auto split = (*changed_source)->execute(SplitMeshEdge{mesh, expected_geometry.topology_revision,
                                                                 triangle.vertices[0], triangle.vertices[1]});
    if (!split) {
        qWarning() << "Pinned topology replacement fixture:" << QString::fromStdString(split.error().detail);
        return fail(__LINE__);
    }
    if (!reject_changed_source(**changed_source, u"Pinned weight source changed")) return fail(__LINE__);
    qInfo("Native pinned weight stroke rejected changed source revision and preserved history");
    qInfo("Native pinned weight stroke rejected replacement with changed topology");
    auto different_identity = *source_bytes;
    const auto old_identity = id_string((*source)->id());
    const auto document_field = std::string{"\"document\": \""} + old_identity + "\"";
    const auto identity_at = different_identity.find(document_field);
    if (identity_at == std::string::npos) return fail(__LINE__);
    const auto new_identity = id_string(Project{}.id());
    different_identity.replace(identity_at + document_field.find(old_identity), old_identity.size(), new_identity);
    const auto other_document = ProjectFormat::decode(different_identity);
    if (!other_document || (*other_document)->id() == (*source)->id() ||
        (*other_document)->revision() != (*source)->revision() ||
        (*other_document)->object(mesh) != master ||
        !reject_changed_source(**other_document, u"Pinned weight source changed"))
        return fail(__LINE__);
    qInfo("Native pinned weight stroke rejected different source identity at the same revision");
    bones->setCurrentIndex(locked_index);
    lock->setChecked(true);
    bones->setCurrentIndex(active_index);
    mode_field->setCurrentIndex(static_cast<int>(WeightPaintMode::smooth));
    paint_at_vertex(QEvent::MouseButtonPress);
    if (!paint_gesture_ || paint_gesture_->changes.empty()) return fail(__LINE__);
    paint_at_vertex(QEvent::MouseButtonRelease);
    if (document().revision() != rejected_revision + 1 || document().object(owner) != painted ||
        document().history_usage().undo_entries != rejected_history.undo_entries + 1 || !same_sources()) {
        qWarning() << "Pinned repeated smooth stroke" << "revision delta"
                   << (document().revision() - rejected_revision) << "object matches"
                   << (document().object(owner) == painted) << "history delta"
                   << (document().history_usage().undo_entries - rejected_history.undo_entries)
                   << "sources match" << same_sources() << "gesture" << bool(paint_gesture_)
                   << mesh_edit_message_;
        return fail(__LINE__);
    }
    scene_.prepare();
    item = mesh_item();
    if (!item || !painted_geometry || item->mesh->vertices.size() != painted_geometry->geometry.vertices.size())
        return fail(__LINE__);
    std::vector<Vector2> assigned_positions;
    assigned_positions.reserve(item->mesh->vertices.size());
    for (std::uint32_t i = 0; i < item->mesh->vertices.size(); ++i)
        assigned_positions.push_back(mesh_world(*item, i));
    qInfo("Native pinned locked weight stroke matrix and impossible edit verified");
    const auto saved_state = ProjectFormat::encode(document());
    QTemporaryFile copy(folder.filePath(QStringLiteral("pinned-weight-XXXXXX.dynamo")));
    if (!saved_state || !copy.open()) return fail(__LINE__);
    const auto copy_path = copy.fileName();
    copy.close();
    if (!ProjectFormat::save(document(), path(copy_path)) || !open_project(copy_path))
        return fail(__LINE__);
    preview_character(owner);
    scene_.prepare();
    select_object(attachment);
    if (!input_actions_->invoke("mesh.show_weights")) return fail(__LINE__);
    const auto reopened = weight_target();
    const auto reopened_state = ProjectFormat::encode(document());
    if (!reopened || !reopened_state || *reopened_state != *saved_state || document().object(owner) != painted ||
        reopened->geometry.vertices != painted_geometry->geometry.vertices || !same_sources() ||
        document().history_usage().undo_entries != 0 || document().history_usage().redo_entries != 0)
        return fail(__LINE__);
    item = mesh_item();
    if (!item || item->mesh->vertices.size() != assigned_positions.size()) return fail(__LINE__);
    double max_position_delta = 0;
    for (std::uint32_t i = 0; i < assigned_positions.size(); ++i) {
        const auto delta = mesh_world(*item, i) - assigned_positions[i];
        max_position_delta = std::max(max_position_delta, std::hypot(delta.x, delta.y));
    }
    // Prepared viewport vertices are float32. One ten-thousandth of a project unit
    // allows float roundoff at the fixture's coordinate scale while rejecting visible drift.
    if (max_position_delta > 1e-4) return fail(__LINE__);
    qInfo() << "Pinned Weights dock reopened position error (project units)" << max_position_delta;
    record_checkpoint("reopen", positions(), reopened->geometry);
    pick->setChecked(true);
    const auto hidden = capture_frame(QStringLiteral("brush-hidden.png"));
    pick->setChecked(false);
    radius->setValue(18);
    const QPointF brush_center(32, 32);
    QMouseEvent hover(QEvent::MouseMove, brush_center, brush_center, Qt::NoButton, Qt::NoButton, {});
    QCoreApplication::sendEvent(this, &hover);
    const auto rim = capture_frame(QStringLiteral("brush-rim.png"));
    if (!rim || !hidden || size().isEmpty()) return fail(__LINE__);
    const double scale = devicePixelRatio();
    const auto gold_count = [&](const render::Image& frame, int offset) {
        int count = 0;
        const int x = static_cast<int>((brush_center.x() + offset) * scale);
        const int y = static_cast<int>(brush_center.y() * scale);
        if (x < 2 || y < 2 || static_cast<std::uint32_t>(x + 2) >= frame.width ||
            static_cast<std::uint32_t>(y + 2) >= frame.height) return -1;
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                const auto at = (static_cast<std::size_t>(y + dy) * frame.width + static_cast<std::size_t>(x + dx)) * 4;
                if (frame.rgba[at] >= 225 && frame.rgba[at + 1] >= 140 &&
                    frame.rgba[at + 1] <= 235 && frame.rgba[at + 2] <= 155)
                    ++count;
            }
        return count;
    };
    const auto rim_pixels = gold_count(*rim, 18);
    const auto left_rim_pixels = gold_count(*rim, -18);
    if (rim_pixels <= 0 || left_rim_pixels <= 0 || gold_count(*rim, 12) != 0 || gold_count(*rim, -12) != 0 ||
        gold_count(*hidden, 18) != 0 || gold_count(*hidden, -18) != 0) {
        qWarning() << "Pinned cursor rim, interior, and hidden samples" << rim_pixels << left_rim_pixels
                   << gold_count(*rim, 12) << gold_count(*rim, -12)
                   << gold_count(*hidden, 18) << gold_count(*hidden, -18);
        return fail(__LINE__);
    }
    qInfo() << "Pinned Weights dock cursor rim region verified with gold pixels" << left_rim_pixels << rim_pixels;
    pick->setChecked(false);
    const auto color_error = [&](int bone_index, ObjectId expected_bone, const QString& name) {
        bones->setCurrentIndex(bone_index);
        const auto* geometry = mesh_item();
        if (!geometry || paint_bone_ != expected_bone) return std::numeric_limits<double>::infinity();
        const auto vertex_point = camera_.screen(mesh_world(*geometry, vertex));
        const auto frame = capture_frame(name);
        if (!frame) return std::numeric_limits<double>::infinity();
        const auto influence = amount(painted_geometry->geometry.vertices[vertex].influences, expected_bone);
        return feedback_color_error(*frame, vertex_point, influence);
    };
    const auto active_error = color_error(active_index, active_bone, QStringLiteral("active-influence.png"));
    const auto fixed_error = color_error(locked_index, locked_bone, QStringLiteral("alternate-influence.png"));
    qInfo() << "Pinned Weights dock influence pixel errors" << active_error << fixed_error;
    if (active_error > 8 || fixed_error > 8) return fail(__LINE__);
    bones->setCurrentIndex(active_index);
    const auto mark_location = positions();
    if (vertex >= mark_location.size() || !input_actions_->invoke("animation.mode") ||
        input_actions_->mode() != input::EditorMode::animate)
        return fail(__LINE__);
    const auto mark_weight = amount(reopened->geometry.vertices[vertex].influences, active_bone);
    const auto animate_frame = capture_frame(QStringLiteral("animate-without-weights.png"));
    if (!animate_frame || gold_count(*animate_frame, 18) != 0 || gold_count(*animate_frame, -18) != 0)
        return fail(__LINE__);
    auto animate_camera = camera_;
    animate_camera.viewport = {animate_frame->width / scale, animate_frame->height / scale};
    const auto animate_error = feedback_color_error(*animate_frame, animate_camera.screen(mark_location[vertex]), mark_weight);
    if (!std::isfinite(animate_error) || animate_error <= 8 || weight_tool_active() ||
        !input_actions_->invoke("animation.mode") || input_actions_->mode() != input::EditorMode::setup)
        return fail(__LINE__);
    select_object(attachment);
    scene_.prepare();
    if (!input_actions_->invoke("mesh.show_weights") || !weight_tool_active()) return fail(__LINE__);
    const auto restored_error = check_marker(QStringLiteral("setup-weights-restored.png"), mark_location[vertex], mark_weight);
    if (restored_error > 8) return fail(__LINE__);
    qInfo() << "Pinned Weights rendered Animate and restored Setup marker errors" << animate_error << restored_error;
    auto* cleanup = dock->findChild<QCheckBox*>("weights.cleanup");
    auto* prune = dock->findChild<QCheckBox*>("weights.cleanup.prune");
    auto* threshold = dock->findChild<QDoubleSpinBox*>("weights.cleanup.threshold");
    auto* cleanup_status = dock->findChild<QLabel*>("weights.status");
    auto* limit = dock->findChild<QSpinBox*>("weights.cleanup.limit");
    auto* preview = dock->findChild<QPushButton*>("weights.cleanup.preview");
    auto* apply = dock->findChild<QPushButton*>("weights.cleanup.apply");
    if (!cleanup || !prune || !threshold || !cleanup_status || !limit || !preview || !apply ||
        cleanup->isChecked() || prune->isChecked() || threshold->isEnabled())
        return fail(__LINE__);
    QElapsedTimer dock_refresh;
    dock_refresh.start();
    while (!cleanup->isEnabled() && dock_refresh.elapsed() < 500)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    if (!cleanup->isEnabled()) return fail(__LINE__);
    cleanup->click();
    const auto cleanup_before = document().revision();
    const auto cleanup_history = document().history_usage();
    preview->click();
    if (weight_cleanup_ready() || apply->isEnabled() || !cleanup_status->text().contains("Select vertices") ||
        document().revision() != cleanup_before ||
        document().history_usage().undo_entries != cleanup_history.undo_entries) {
        qWarning() << "Native cleanup empty-selection feedback" << cleanup_status->text() << mesh_selection_.size();
        return fail(__LINE__);
    }
    bones->setCurrentIndex(locked_index);
    lock->setChecked(true);
    bones->setCurrentIndex(active_index);
    pick->setChecked(true);
    scene_.prepare();
    const auto* cleanup_mesh = mesh_item();
    if (!cleanup_mesh || limit->maximum() != 3) return fail(__LINE__);
    const auto cleanup_screen = camera_.screen(mesh_world(*cleanup_mesh, vertex));
    const QPointF cleanup_point(cleanup_screen.x, cleanup_screen.y);
    QMouseEvent cleanup_press(QEvent::MouseButtonPress, cleanup_point, cleanup_point,
                              Qt::LeftButton, Qt::LeftButton, {});
    QMouseEvent cleanup_release(QEvent::MouseButtonRelease, cleanup_point, cleanup_point,
                                Qt::LeftButton, Qt::NoButton, {});
    QCoreApplication::sendEvent(this, &cleanup_press);
    QCoreApplication::sendEvent(this, &cleanup_release);
    if (!mesh_selection_.contains({vertex, vertex, vertex})) return fail(__LINE__);
    prune->click();
    threshold->setValue(1);
    preview->click();
    if (!threshold->isEnabled() || apply->isEnabled() || weight_cleanup_ready() ||
        document().revision() != cleanup_before || !cleanup_status->text().contains("positive unlocked survivor"))
        return fail(__LINE__);
    threshold->setValue(0.01);
    limit->setValue(2);
    preview->click();
    if (!weight_cleanup_ready() || !apply->isEnabled() || scene_.previewed_weight_vertices() != 1 ||
        document().revision() != cleanup_before || document().object(owner) != painted)
        return fail(__LINE__);
    const auto preview_rows = weight_cleanup_->rows;
    const auto& previous_row = reopened->geometry.vertices[vertex].influences;
    const auto& reduced = preview_rows.at(reopened->geometry.vertices[vertex].id);
    const auto strongest = std::ranges::min_element(previous_row, [locked_bone](const auto& left, const auto& right) {
        if (left.bone == locked_bone || right.bone == locked_bone)
            return left.bone != locked_bone && right.bone == locked_bone;
        return left.weight == right.weight ? left.bone < right.bone : left.weight > right.weight;
    });
    const auto preserved = amount(previous_row, locked_bone);
    if (reduced.size() != 2 || amount(reduced, locked_bone) != preserved ||
        amount(reduced, strongest->bone) != 1 - preserved)
        return fail(__LINE__);
    // Invalidate the pin between preview and Apply without touching the consuming document.
    const auto changed_bytes = ProjectFormat::encode(**changed_source);
    if (!changed_bytes || !write_source(QByteArray::fromStdString(*changed_bytes))) return fail(__LINE__);
    apply->click();
    QFile cleanup_source(source_file);
    const bool preserved_on_disk = cleanup_source.open(QIODevice::ReadOnly) &&
        cleanup_source.readAll() == QByteArray::fromStdString(*changed_bytes);
    cleanup_source.close();
    if (!write_source(exact_source) || !preserved_on_disk || !cleanup_status->text().contains("Pinned weight source changed") ||
        document().revision() != cleanup_before ||
        document().object(owner) != painted || !same_sources() ||
        document().history_usage().undo_entries != cleanup_history.undo_entries ||
        document().history_usage().redo_entries != cleanup_history.redo_entries)
        return fail(__LINE__);
    preview->click();
    if (!apply->isEnabled()) return fail(__LINE__);
    apply->click();
    const auto cleaned_owner = document().object(owner);
    const auto cleaned = weight_target();
    if (!cleaned || !same_sources() || document().revision() != cleanup_before + 1 ||
        document().history_usage().undo_entries != cleanup_history.undo_entries + 1 ||
        scene_.previewed_weight_vertices() != 0)
        return fail(__LINE__);
    for (std::size_t i = 0; i < cleaned->geometry.vertices.size(); ++i) {
        const auto& expected = i == vertex ? reduced : reopened->geometry.vertices[i].influences;
        if (cleaned->geometry.vertices[i].influences != expected) return fail(__LINE__);
    }
    if (!document().undo() || document().object(owner) != painted ||
        !document().redo() || document().object(owner) != cleaned_owner || !same_sources())
        return fail(__LINE__);
    const auto cleaned_state = ProjectFormat::encode(document());
    if (!cleaned_state || !ProjectFormat::save(document(), path(copy_path)) || !open_project(copy_path))
        return fail(__LINE__);
    preview_character(owner);
    scene_.prepare();
    select_object(attachment);
    if (!input_actions_->invoke("mesh.show_weights")) return fail(__LINE__);
    const auto persisted = weight_target();
    const auto persisted_state = ProjectFormat::encode(document());
    if (!persisted || !persisted_state || *persisted_state != *cleaned_state || document().object(owner) != cleaned_owner ||
        persisted->geometry.vertices != cleaned->geometry.vertices || !same_sources() ||
        document().history_usage().undo_entries != 0 || document().history_usage().redo_entries != 0)
        return fail(__LINE__);
    const auto inherited_mesh = std::get_if<MeshDefinition>(&master->rig);
    if (!inherited_mesh) return fail(__LINE__);
    auto equivalent = std::get<CharacterDefinition>(cleaned_owner->rig);
    auto inherited_row = inherited_mesh->vertices[vertex].influences;
    std::ranges::reverse(inherited_row);
    for (auto& influence : inherited_row) influence.weight *= 0.5;
    equivalent.mesh_weights[mesh].vertices.insert_or_assign(inherited_mesh->vertices[vertex].id, inherited_row);
    if (!document().execute(UpdateRig{owner, std::move(equivalent)})) return fail(__LINE__);
    bones->setCurrentIndex(locked_index);
    lock->setChecked(false);
    bones->setCurrentIndex(active_index);
    prune->setChecked(false);
    limit->setValue(0);
    pick->setChecked(true);
    scene_.prepare();
    const auto* equivalent_item = mesh_item();
    if (!equivalent_item) return fail(__LINE__);
    const auto sample = camera_.screen(mesh_world(*equivalent_item, vertex));
    const QPointF equivalent_point(sample.x, sample.y);
    QMouseEvent equivalent_press(QEvent::MouseButtonPress, equivalent_point, equivalent_point,
                                 Qt::LeftButton, Qt::LeftButton, {});
    QMouseEvent equivalent_release(QEvent::MouseButtonRelease, equivalent_point, equivalent_point,
                                   Qt::LeftButton, Qt::NoButton, {});
    QCoreApplication::sendEvent(this, &equivalent_press);
    QCoreApplication::sendEvent(this, &equivalent_release);
    preview->click();
    if (!apply->isEnabled()) return fail(__LINE__);
    apply->click();
    const auto elided = document().object(owner);
    if (!elided || !same_sources()) return fail(__LINE__);
    const auto& sparse = std::get<CharacterDefinition>(elided->rig).mesh_weights;
    if (const auto rows = sparse.find(mesh); rows != sparse.end() && rows->second.vertices.contains(inherited_mesh->vertices[vertex].id))
        return fail(__LINE__);
    qInfo("Native pinned Weights cleanup selected preview apply stale pin and exact history verified");
    qInfo("Native pinned Weights cleanup deterministic reopen and inherited row elision verified");
    cleanup->click();
    dock->close();
    if (!open_project(original_path)) return fail(__LINE__);
    preview_character(owner);
    scene_.prepare();
    qInfo("Native pinned Weights dock numeric auto reset history and deterministic reopen verified");
    return exercise_weight_copy_dock(window, true, true);
#else
    static_cast<void>(window);
    return false;
#endif
}

bool Viewport::exercise_weight_copy_dock(QWidget& window, bool pinned, bool projection) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto* preview_action = projection ? "mesh.preview_weight_projection" : "mesh.preview_weight_copy";
    const auto* apply_action = projection ? "mesh.apply_weight_projection" : "mesh.apply_weight_copy";
    const auto* applied = projection ? "Weight projection applied." : "Weight copy applied.";
    const auto fail = [pinned, projection](int line) {
        qWarning() << (projection ? "Native weight projection failed" : "Native explicit weight copy failed") << (pinned ? "pinned" : "embedded") << "at line" << line;
        return false;
    };
    const auto original_path = project_path();
    const auto original_owner = previewed_character();
    QTemporaryDir files(QFileInfo(original_path).absoluteDir().filePath("weight-copy-XXXXXX"));
    if (!files.isValid() || !input_actions_) return fail(__LINE__);
    if (input_actions_->mode() != input::EditorMode::setup && !input_actions_->invoke("animation.mode"))
        return fail(__LINE__);
    const auto native_path = [](const QString& file) {
        const auto bytes = file.toUtf8();
        return std::filesystem::path(std::u8string(bytes.cbegin(), bytes.cend()));
    };
    const auto source_path = files.filePath("master.dynamo");
    const auto consumer_path = files.filePath("consumer.dynamo");
    const auto topology_path = files.filePath("topology.dynamo");
    const auto write = [](const QString& file, const auto& bytes) {
        QSaveFile output(file);
        const auto size = static_cast<qint64>(bytes.size());
        return output.open(QIODevice::WriteOnly) &&
            output.write(reinterpret_cast<const char*>(bytes.data()), size) == size &&
            output.commit();
    };
    const auto read = [](const QString& file) {
        QFile input(file);
        return input.open(QIODevice::ReadOnly) ? input.readAll() : QByteArray{};
    };
    const auto png = render::encode_png({2, 2, {240, 165, 72, 255, 112, 178, 234, 255,
                                                86, 135, 210, 255, 227, 110, 107, 255}});
    if (png.empty() || !write(files.filePath("texture.png"), png)) return fail(__LINE__);
    Project master;
    const auto artwork = master.execute(RegisterAsset{"texture.png", {}});
    if (!artwork) return fail(__LINE__);
    const auto image = artwork->created_assets.front();
    const auto rig_ref = rig_transaction_ref(0);
    const auto a_ref = rig_transaction_ref(1), b_ref = rig_transaction_ref(2), c_ref = rig_transaction_ref(3);
    const MeshVertexId s1{71, 12}, s2{71, 3}, s3{71, 8}, t1{82, 6}, t2{82, 9}, t3{82, 1};
    MeshDefinition source, target;
    // Align the source in bind space while keeping its artwork out of the destination capture.
    if (projection) source.mesh_to_bind.translation = {-10, 60};
    source.bones = target.bones = {{a_ref, {}}, {b_ref, {}}, {c_ref, {}}};
    source.vertices = {{s2, {40, 0}, {1, 1}, {{b_ref, 1}, {c_ref, 0}}},
                       {s3, {0, 40}, {0, 0}, {{a_ref, 0.875}, {c_ref, 0.125}}},
                       {s1, {}, {0, 1}, {{a_ref, 0.25}, {b_ref, 0.625}, {c_ref, 0.125}}}};
    target.vertices = {{t3, {0, 40}, {0, 0}, {{a_ref, 0.5}, {b_ref, 0.5}}},
                       {t1, {}, {0, 1}, {{a_ref, 0.875}, {c_ref, 0.125}}},
                       {t2, {40, 0}, {1, 1}, {{a_ref, 1}, {c_ref, 0}}}};
    if (projection) std::ranges::reverse(target.vertices[1].influences);
    source.triangles = {{{71, 1}, {s1, s2, s3}}};
    target.triangles = {{{82, 1}, {t1, t2, t3}}};
    std::vector<ProjectCommand> records{
        CreateObject{"Copy Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Fixed", rig_ref, {}, {}, BoneDefinition{.length = 8}},
        CreateObject{"Shifted", rig_ref, {{}, {24, 0}}, {}, BoneDefinition{.length = 8}},
        CreateObject{"Locked", rig_ref, {}, {}, BoneDefinition{.length = 8}},
        CreateObject{"Source Geometry", rig_ref, {}, {}, source},
        CreateObject{"Destination Geometry", rig_ref, {}, {}, target},
        CreateObject{"Source Slot", a_ref, {}, {}, SlotDefinition{0, "source"}},
        CreateObject{"Destination Slot", a_ref, {}, {}, SlotDefinition{1, "target"}},
        CreateObject{"Sibling Slot", a_ref, {}, {}, SlotDefinition{2, "sibling"}},
        CreateObject{"Inactive Slot", a_ref, {}, {}, SlotDefinition{3, "inactive"}},
        CreateObject{"Copy Source", rig_transaction_ref(6), {{}, {-60, -48}}, image,
                     MeshAttachmentDefinition{.mesh = rig_transaction_ref(4), .visible = !projection}},
        CreateObject{"Copy Destination", rig_transaction_ref(7), {{}, {-70, 12}}, image,
                     MeshAttachmentDefinition{rig_transaction_ref(5)}},
        CreateObject{"Visible Copy Sibling", rig_transaction_ref(8), {{}, {15, 12}}, image,
                     MeshAttachmentDefinition{rig_transaction_ref(5)}},
        CreateObject{"Inactive Copy Sibling", rig_transaction_ref(9), {{}, {15, -48}}, image,
                     MeshAttachmentDefinition{rig_transaction_ref(5)}},
        CreateObject{"Default Copy Skin", rig_ref, {}, {}, SkinDefinition{true, {
            {rig_transaction_ref(6), "source", rig_transaction_ref(10)},
            {rig_transaction_ref(7), "target", rig_transaction_ref(11)},
            {rig_transaction_ref(8), "sibling", rig_transaction_ref(12)}}}},
        CreateObject{"Alternate Copy Skin", rig_ref, {}, {}, SkinDefinition{false, {
            {rig_transaction_ref(9), "inactive", rig_transaction_ref(13)}}}}};
    if (projection)
        records.emplace_back(CreateObject{"Projection Elision Source", rig_transaction_ref(6), {{}, {-60, -88}}, image,
            MeshAttachmentDefinition{.mesh = rig_transaction_ref(4), .visible = false}});
    const auto created = master.execute(records);
    if (!created) {
        qWarning().noquote() << QString::fromStdString(created.error().detail);
        return fail(__LINE__);
    }
    const auto& ids = created->created_objects;
    const auto rig = ids[0], a = ids[1], b = ids[2], c = ids[3];
    const auto source_mesh = ids[4], target_mesh = ids[5];
    const auto from = ids[10], to = ids[11], sibling = ids[12], inactive = ids[13], alternate = ids[15];
    const auto elision_source = projection ? ids[16] : ObjectId{};
    const auto source_record = master.object(source_mesh);
    const auto target_record = master.object(target_mesh);
    const std::vector<MeshInfluence> first{{a, 0.25}, {b, 0.625}, {c, 0.125}};
    const std::vector<MeshInfluence> second{{b, 1}, {c, 0}};
    const std::vector<MeshInfluence> effective_second{{a, 0.125}, {b, 0.875}, {c, 0}};
    CharacterDefinition active{.skeleton = rig};
    active.mesh_weights[source_mesh] = {0, {{s2, effective_second}}};
    CharacterDefinition other{.skeleton = rig};
    other.mesh_weights[target_mesh] = {0, {{t1, {{a, 0.875}, {c, 0.125}}}, {t2, {{a, 1}, {c, 0}}},
                                               {t3, {{a, 1}}}}};
    if (!ProjectFormat::save(master, native_path(topology_path))) return fail(__LINE__);
    const std::vector<ProjectCommand> embedded_characters{
        CreateObject{"Copy Actor", {}, {}, {}, active}, CreateObject{"Copy Peer", {}, {}, {}, other}};
    const auto embedded = master.execute(embedded_characters);
    if (!embedded || !ProjectFormat::save(master, native_path(source_path))) return fail(__LINE__);
    const auto source_bytes = read(source_path);
    if (source_bytes.isEmpty()) return fail(__LINE__);
    Project consumer;
    const auto dependency = consumer.execute(RegisterAsset{"master.dynamo", {}});
    if (!dependency) return fail(__LINE__);
    const auto asset = dependency->created_assets.front();
    active.external = other.external = ExternalRigPin{master.id(), master.revision()};
    const auto linked = consumer.execute(std::vector<ProjectCommand>{
        CreateObject{"Copy Actor", {}, {}, asset, active}, CreateObject{"Copy Peer", {}, {}, asset, other},
        CreateObject{"Copy Inheritor", {}, {}, asset, CharacterDefinition{.skeleton = rig, .external = active.external}}});
    if (!linked || !ProjectFormat::save(consumer, native_path(consumer_path))) return fail(__LINE__);
    const auto inheritor = linked->created_objects[2];
    const auto inheritor_record = consumer.object(inheritor);
    const auto fixture = pinned ? consumer_path : source_path;
    const auto& characters = (pinned ? linked : embedded)->created_objects;
    const auto actor = characters[0], peer = characters[1];
    const auto actor_record = (pinned ? consumer : master).object(actor);
    const auto peer_record = (pinned ? consumer : master).object(peer);
    const auto id_text = [](auto id) { return QString::fromStdString(id_string(ObjectId{id.scope, id.sequence})); };
    const auto pair = [&](MeshVertexId src, MeshVertexId dst) { return id_text(src) + " = " + id_text(dst); };
    const auto pairs = pair(s2, t2) + '\n' + pair(s1, t1);
    auto* dock = window.findChild<QDockWidget*>("dynamo.viewport-weights");
    if (!dock) return fail(__LINE__);
    auto* toggle = dock->findChild<QCheckBox*>("weights.copy");
    auto* pick = dock->findChild<QCheckBox*>("weights.select_vertices");
    auto* lock = dock->findChild<QCheckBox*>("weights.lock");
    auto* bone = dock->findChild<QComboBox*>("weights.influence");
    auto* method = dock->findChild<QComboBox*>("weights.transfer.method");
    auto* choice = dock->findChild<QComboBox*>("weights.copy.source");
    auto* source_ids = dock->findChild<QPlainTextEdit*>("weights.copy.source_ids");
    auto* target_ids = dock->findChild<QPlainTextEdit*>("weights.copy.target_ids");
    auto* mapping = dock->findChild<QPlainTextEdit*>("weights.copy.pairs");
    auto* status = dock->findChild<QPlainTextEdit*>("weights.copy.status");
    auto* preview = dock->findChild<QPushButton*>("weights.copy.preview");
    auto* apply = dock->findChild<QPushButton*>("weights.copy.apply");
    if (!toggle || !pick || !lock || !bone || !method || !choice || !source_ids || !target_ids || !mapping ||
        !status || !preview || !apply || !open_project(fixture)) return fail(__LINE__);
    method->setCurrentIndex(projection ? 1 : 0);
    const auto invoke = [&](const char* action) { return input_actions_->invoke(action); };
    const auto wait_for = [](auto condition) {
        QElapsedTimer elapsed;
        elapsed.start();
        while (!condition() && elapsed.elapsed() < 500)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        return condition();
    };
    const auto select_target = [&](int palette_size = 3) {
        scene_.prepare();
        select_object(to);
        if (!invoke("mesh.show_weights") || !weight_tool_active() || mesh_attachment_ != to) return false;
        toggle->setChecked(true);
        return wait_for([&] {
            return preview->isEnabled() && bone->count() == palette_size && choice->findData(id_text(from)) >= 0;
        });
    };
    const auto edit_target = [&](ObjectId owner, int palette_size = 3) {
        dock->close();
        if (previewed_character() != owner) preview_character(owner);
        return select_target(palette_size);
    };
    const auto frame_copy_meshes = [&] {
        camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
        camera_.frame({{-84, -58}, {85, 65}});
        framed_ = true;
    };
    const auto select_vertices = [&](bool both = true, bool close_view = false) {
        pick->setChecked(true);
        scene_.prepare();
        const auto* item = mesh_item();
        if (!item) return false;
        frame_copy_meshes();
        if (close_view) camera_.frame({{-2, -2}, {4, 4}});
        const auto point = [&](std::uint32_t i) {
            const auto at = camera_.screen(mesh_world(*item, i));
            return QPointF(at.x, at.y);
        };
        const auto first_point = point(1), second_point = point(2);
        const auto click = [&](QPointF at, Qt::KeyboardModifiers modifiers) {
            QMouseEvent down(QEvent::MouseButtonPress, at, at, Qt::LeftButton, Qt::LeftButton, modifiers);
            QMouseEvent up(QEvent::MouseButtonRelease, at, at, Qt::LeftButton, {}, modifiers);
            QCoreApplication::sendEvent(this, &down);
            QCoreApplication::sendEvent(this, &up);
        };
        click(first_point, {});
        if (both) click(second_point, input::primary_modifier());
        return mesh_selection_.size() == (both ? 2U : 1U) && mesh_selection_.contains({1, 1, 1}) &&
            (!both || mesh_selection_.contains({2, 2, 2}));
    };
    const auto configure = [&](bool both = true) {
        if (!select_vertices(both)) return false;
        choice->setCurrentIndex(choice->findData(id_text(projection && !both ? elision_source : from)));
        bone->setCurrentIndex(2);
        lock->setChecked(true);
        mapping->setPlainText(both ? pairs : pair(s3, t1));
        return wait_for([&] { return source_ids->toPlainText().contains(id_text(s2)) &&
            target_ids->toPlainText().contains(id_text(t1)) &&
            target_ids->toPlainText().contains(id_text(t2)) == both; });
    };
    const auto stage = [&] {
        preview->setFocus();
        preview->click();
        return weight_copy_ready() && apply->isEnabled() && weight_copy_->rows.size() == 2;
    };
    const auto state = [&] {
        const auto history = document().history_usage();
        return std::tuple{ProjectFormat::encode(document()).value(), document().dirty(),
                          history.undo_entries, history.redo_entries};
    };
    const auto positions = [&](ObjectId attachment) {
        scene_.prepare();
        std::vector<Vector2> result;
        const auto item = std::ranges::find(scene_.items, attachment, &render::Item::id);
        if (item != scene_.items.end() && item->visible && item->mesh && item->texture && scene_.images.contains(item->texture))
            for (std::uint32_t i = 0; i < item->mesh->vertices.size(); ++i) result.push_back(mesh_world(*item, i));
        return result;
    };
    const auto capture_pixels_once = [&]() -> std::shared_ptr<const render::Image> {
        const auto file = files.filePath("viewport.png");
        QEventLoop loop;
        auto completed = std::make_shared<bool>(false);
        capture(file, [guard = QPointer(&loop), completed](bool ok) {
            *completed = ok;
            if (guard) guard->quit();
        });
        QTimer watch;
        watch_fixture_exposure(window, *this, watch);
        const auto stop_watch = qScopeGuard([&watch] { watch.stop(); });
        QTimer::singleShot(2000, &loop, &QEventLoop::quit);
        if (!*completed) loop.exec();
        const auto bytes = read(file);
        return *completed ? render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                                static_cast<std::size_t>(bytes.size())}) : nullptr;
    };
    const auto capture_pixels = [&]() -> std::shared_ptr<const render::Image> {
        if (!ensure_fixture_exposed(window, *this)) return {};
        auto pixels = capture_pixels_once();
        if (pixels || isExposed()) return pixels;
        qInfo() << "Weight copy capture retrying after restored viewport exposure";
        return ensure_fixture_exposed(window, *this) ? capture_pixels_once() :
            std::shared_ptr<const render::Image>{};
    };
    const auto pixel_delta = [&](const auto& left, const auto& right, double x) -> std::optional<std::size_t> {
        if (!left || !right || left->width != right->width || left->height != right->height) return {};
        const auto top = camera_.screen({x - 4, 58}) * devicePixelRatio();
        const auto bottom = camera_.screen({x + 69, 7}) * devicePixelRatio();
        if (top.x < 0 || top.y < 0 || bottom.x >= left->width || bottom.y >= left->height) return {};
        std::size_t different = 0;
        for (int y = static_cast<int>(top.y); y < static_cast<int>(bottom.y); ++y)
            for (int i = static_cast<int>(top.x); i < static_cast<int>(bottom.x); ++i) {
                const auto offset = (static_cast<std::size_t>(y) * left->width + static_cast<std::size_t>(i)) * 4;
                if (!std::equal(left->rgba.data() + offset, left->rgba.data() + offset + 4, right->rgba.data() + offset))
                    ++different;
            }
        return different;
    };
    const auto same_regions = [&](const auto& left, const auto& right) {
        return pixel_delta(left, right, -70) == 0 && pixel_delta(left, right, 15) == 0;
    };
    if (projection && !pinned) {
        const double d = std::ldexp(1.0, -27);
        for (const bool composed : {false, true}) {
            const auto path = files.filePath(composed ? "rounded-composition.dynamo" : "rounded-point.dynamo");
            const auto fixture_project = ProjectFormat::load(native_path(topology_path));
            if (!fixture_project) return fail(__LINE__);
            auto rounded_source = std::get<MeshDefinition>(source_record->rig);
            auto rounded_target = std::get<MeshDefinition>(target_record->rig);
            rounded_source.bones.pop_back();
            rounded_target.bones.pop_back();
            rounded_source.mesh_to_bind = {};
            rounded_source.vertices[0].position = {4, 0};
            rounded_source.vertices[1].position = {0, 4};
            const std::vector<MeshInfluence> rounded_row{{a, 1}};
            for (auto& vertex : rounded_source.vertices) vertex.influences = rounded_row;
            rounded_target.mesh_to_bind = {{1 - d, 0, 0, 1}, {-1, 0}};
            rounded_target.vertices[1].position = {composed ? 0 : 1 + d, 0};
            rounded_target.vertices[2].position = {composed ? 1.0 : 2.0, 0};
            rounded_target.vertices[0].position = {composed ? 1.0 : 2.0, 1};
            for (auto& vertex : rounded_target.vertices) vertex.influences = {{b, 1}};
            const Transform2D local{{}, {composed ? 1 + d : 0, 0}};
            if (!(*fixture_project)->execute(std::vector<ProjectCommand>{
                    UpdateRig{source_mesh, rounded_source}, UpdateRig{target_mesh, rounded_target},
                    UpdateTransform{from, {}}, UpdateTransform{to, local}}) ||
                !ProjectFormat::save(**fixture_project, native_path(path)) ||
                !open_project(path) || !edit_target({}, 2) || !select_vertices(false, true)) return fail(__LINE__);
            choice->setCurrentIndex(choice->findData(id_text(from)));
            const auto before = state();
            const auto before_target = document().object(target_mesh);
            const auto before_source = document().object(source_mesh);
            if (!before_target || !before_source) return fail(__LINE__);
            const auto revision = document().revision();
            preview->setFocus();
            preview->click();
            scene_.prepare();
            if (!weight_copy_ready() || !apply->isEnabled() || scene_.previewed_weight_vertices() != 1 ||
                weight_copy_->rows != ViewportScene::BrushWeights{{t1, rounded_row}} || state() != before)
                return fail(__LINE__);
            apply->click();
            auto expected = *before_target;
            rounded_target.vertices[1].influences = rounded_row;
            expected.rig = rounded_target;
            if (status->toPlainText() != applied || document().object(target_mesh) != expected ||
                document().object(source_mesh) != before_source || document().revision() != revision + 1 ||
                document().history_usage().undo_entries != std::get<2>(before) + 1 ||
                document().history_usage().redo_entries || scene_.previewed_weight_vertices() ||
                !invoke("history.undo") || document().object(target_mesh) != before_target ||
                !invoke("history.redo") || document().object(target_mesh) != expected ||
                !save_project(path) || !open_project(path) || document().object(target_mesh) != expected ||
                document().object(source_mesh) != before_source || document().dirty() ||
                document().history_usage().undo_entries || document().history_usage().redo_entries)
                return fail(__LINE__);
            qInfo(composed ? "Native weight projection rounded composed translation through dock Preview and Apply" :
                             "Native weight projection rounded mapped point through dock Preview and Apply");
        }

        const auto alignment_path = files.filePath("alignment.dynamo");
        const auto alignment = ProjectFormat::load(native_path(source_path));
        if (!alignment) return fail(__LINE__);
        auto aligned_source = std::get<MeshDefinition>(source_record->rig);
        aligned_source.mesh_to_bind = {};
        aligned_source.vertices[0].position = {2, 0};
        aligned_source.vertices[0].influences = {{b, 1}};
        aligned_source.vertices[1].position = {0, 2};
        aligned_source.vertices[1].influences = aligned_source.vertices[2].influences = {{a, 1}};
        auto aligned_target = std::get<MeshDefinition>(target_record->rig);
        aligned_target.mesh_to_bind = {{2, 0, 0, 1}, {0.5, 0.5}};
        aligned_target.vertices[1].influences = {{b, 1}};
        auto aligned_actor = std::get<CharacterDefinition>(actor_record->rig);
        aligned_actor.mesh_weights.clear();
        aligned_actor.regions[to].offset = Transform2D{{}, {0.125, 0}};
        if (!(*alignment)->execute(std::vector<ProjectCommand>{
                UpdateRig{source_mesh, aligned_source}, UpdateRig{target_mesh, aligned_target},
                UpdateTransform{from, {}}, UpdateTransform{to, {{}, {0.125, 0}}},
                UpdateRig{actor, aligned_actor}}) ||
            !ProjectFormat::save(**alignment, native_path(alignment_path))) return fail(__LINE__);

        const std::vector<MeshInfluence> aligned_row{{a, 0.5}, {b, 0.5}};
        const auto stage_alignment = [&] {
            if (!open_project(alignment_path) || !edit_target(actor) || !select_vertices(false)) return false;
            choice->setCurrentIndex(choice->findData(id_text(from)));
            bone->setCurrentIndex(2);
            lock->setChecked(false);
            const auto before_preview = state();
            preview->setFocus();
            preview->click();
            scene_.prepare();
            return weight_copy_ready() && apply->isEnabled() && scene_.previewed_weight_vertices() == 1 &&
                weight_copy_->rows == ViewportScene::BrushWeights{{t1, aligned_row}} && state() == before_preview;
        };
        if (!stage_alignment()) return fail(__LINE__);
        const auto preview_positions = positions(to);
        const auto alignment_revision = document().revision();
        const auto alignment_history = document().history_usage();
        apply->click();
        aligned_actor.mesh_weights[target_mesh] = {aligned_target.topology_revision, {{t1, aligned_row}}};
        const auto applied_owner = document().object(actor);
        const auto applied_target = weight_target();
        if (status->toPlainText() != applied || !applied_owner ||
            std::get<CharacterDefinition>(applied_owner->rig) != aligned_actor || !applied_target ||
            applied_target->geometry.vertices[1].influences != aligned_row || preview_positions.size() != 3 ||
            positions(to) != preview_positions || document().revision() != alignment_revision + 1 ||
            document().history_usage().undo_entries != alignment_history.undo_entries + 1 ||
            document().history_usage().redo_entries != 0) return fail(__LINE__);
        qInfo("Native weight projection Preview and Apply matched authored placement and character offset");

        // The bar below the viewport copies the same weights, and refuses points that the source does not cover.
        if (!stage_alignment()) return fail(__LINE__);
        auto* fix = window.findChild<QWidget*>("dynamo.weight-fix");
        auto* fix_source = fix ? fix->findChild<QComboBox*>("dynamo.weight-fix.source") : nullptr;
        auto* fix_apply = fix ? fix->findChild<QPushButton*>("dynamo.weight-fix.apply") : nullptr;
        auto* fix_message = fix ? fix->findChild<QLabel*>("dynamo.weight-fix.message") : nullptr;
        if (!fix_source || !fix_apply || !fix_message || !invoke("mesh.copy_weights") || !fix->isVisible() ||
            dock->isVisible() || fix_source->findData(id_text(from)) < 0) return fail(__LINE__);
        fix_source->setCurrentIndex(fix_source->findData(id_text(from)));
        const auto fix_before = state();
        const auto fix_owner = document().object(actor);
        if (!wait_for([&] { return weight_copy_ready(); }) || !fix_apply->isEnabled() ||
            !fix_message->text().startsWith("1 of 1 selected points change") ||
            weight_copy_->rows != ViewportScene::BrushWeights{{t1, aligned_row}}) return fail(__LINE__);
        mesh_selection_.clear();
        if (!wait_for([&] { return !fix_apply->isEnabled(); }) || weight_copy_ready() ||
            !fix_message->text().contains("does not cover all of these points") || state() != fix_before)
            return fail(__LINE__);
        mesh_selection_ = {{1, 1, 1}};
        if (!wait_for([&] { return fix_apply->isEnabled(); })) return fail(__LINE__);
        fix_apply->click();
        const auto fixed_target = weight_target();
        if (fix->isVisible() || !fixed_target || fixed_target->geometry.vertices[1].influences != aligned_row ||
            document().history_usage().undo_entries != std::get<2>(fix_before) + 1 ||
            !invoke("history.undo") || document().object(actor) != fix_owner) return fail(__LINE__);
        qInfo("Weight copy bar previewed, explained an uncovered selection and applied one undo step");

        for (const auto endpoint : {from, to}) {
            if (!stage_alignment()) return fail(__LINE__);
            auto owner = std::get<CharacterDefinition>(document().object(actor)->rig);
            owner.regions[endpoint].offset = Transform2D{{}, {0.25, 0}};
            if (!document().execute(UpdateRig{actor, std::move(owner)})) return fail(__LINE__);
            const auto changed = state();
            apply->click();
            if (invoke(apply_action) || state() != changed ||
                !wait_for([&] { return !apply->isEnabled() && scene_.previewed_weight_vertices() == 0; }))
                return fail(__LINE__);
        }
        qInfo("Native weight projection invalidated preview after either endpoint alignment changed");
    }
    if (!pinned) {
        for (const auto& split : {SplitMeshEdge{source_mesh, 0, s1, s2}, SplitMeshEdge{target_mesh, 0, t1, t2}}) {
            if (!open_project(topology_path) || !edit_target({}) || !configure() || !stage() ||
                !document().execute(split)) return fail(__LINE__);
            const auto changed = state();
            apply->click();
            if (weight_copy_ready() || invoke(apply_action) || state() != changed ||
                !wait_for([&] { return !apply->isEnabled() && scene_.previewed_weight_vertices() == 0; }))
                return fail(__LINE__);
        }
        if (!open_project(fixture) || !edit_target({}) || !configure() || !stage()) return fail(__LINE__);
        const auto disclosure = status->toPlainText();
        if (!disclosure.contains("Copy Destination (Destination Geometry)") ||
            !disclosure.contains("Master rig: Copy Rig · 2 linked characters") ||
            !disclosure.contains("Visible Copy Sibling") || !disclosure.contains("Inactive Copy Sibling") ||
            !disclosure.contains("Copy Actor (2 inherited rows)") ||
            !disclosure.contains("Copy Peer (0 inherited rows)") ||
            !disclosure.contains("invalidate external consumers’ existing revision pins") ||
            !ProjectFormat::load_rig_dependency(consumer, inheritor, native_path(files.path())))
            return fail(__LINE__);
        const auto revision = document().revision();
        const auto history = document().history_usage();
        apply->click();
        auto expected = *target_record;
        auto& mesh = std::get<MeshDefinition>(expected.rig);
        mesh.vertices[1].influences = first;
        mesh.vertices[2].influences = second;
        if (status->toPlainText() != applied || document().object(target_mesh) != expected ||
            document().revision() != revision + 1 || document().history_usage().undo_entries != history.undo_entries + 1 ||
            document().object(source_mesh) != source_record || document().object(actor) != actor_record ||
            document().object(peer) != peer_record || !save_project(source_path)) return fail(__LINE__);
        const auto cold_consumer = ProjectFormat::load(native_path(consumer_path));
        if (!cold_consumer) return fail(__LINE__);
        const auto cold_inheritor = (*cold_consumer)->object(inheritor);
        if (!cold_inheritor || cold_inheritor != inheritor_record ||
            !std::get<CharacterDefinition>(cold_inheritor->rig).mesh_weights.empty()) return fail(__LINE__);
        const auto expired = ProjectFormat::load_rig_dependency(**cold_consumer, inheritor, native_path(files.path()));
        if (expired || expired.error().detail != "Missing or incompatible external rig snapshot" ||
            !write(source_path, source_bytes) || !open_project(fixture))
            return fail(__LINE__);
        qInfo(projection ? "Native weight projection master disclosure and old external pin verified" :
              "Native explicit weight copy master disclosure and old external pin without overrides verified");
    }
    if (!edit_target(actor) || !configure()) return fail(__LINE__);
    const auto before = state();
    const auto rejected = [&] {
        apply->click();
        return !weight_copy_ready() && scene_.previewed_weight_vertices() == 0 && state() == before;
    };
    if (!projection) {
        mapping->setPlainText(pair(s1, t1));
        preview->click();
        if (apply->isEnabled() || !status->toPlainText().contains("every selected") || !rejected()) return fail(__LINE__);
        mapping->setPlainText(pair(s2, t2) + '\n' + pair(s2, t1));
        preview->click();
        if (apply->isEnabled() || !status->toPlainText().contains("unique existing") || !rejected()) return fail(__LINE__);
        mapping->setPlainText(pair(s1, t2) + '\n' + pair(s2, t1));
        preview->click();
        if (apply->isEnabled() || !status->toPlainText().contains("locked influence") || !rejected()) return fail(__LINE__);
        mapping->setPlainText(pairs);
    }
    const auto cancellation_cleared = [&] {
        return !weight_copy_ready() && scene_.previewed_weight_vertices() == 0 &&
            !input_actions_->available(apply_action) && state() == before;
    };
    const auto selected_pixels = capture_pixels();
    if (!selected_pixels || !stage()) return fail(__LINE__);
    const auto focus_preview = capture_pixels();
    if (pixel_delta(selected_pixels, focus_preview, -70).value_or(0) == 0 ||
        pixel_delta(selected_pixels, focus_preview, 15) != 0) return fail(__LINE__);
    QFocusEvent focus_out(QEvent::FocusOut, Qt::OtherFocusReason);
    QCoreApplication::sendEvent(this, &focus_out);
    if (!cancellation_cleared() || !same_regions(selected_pixels, capture_pixels()) ||
        !wait_for([&] { return !apply->isEnabled(); })) return fail(__LINE__);

    // Keep the ordinary viewport Deselect check after focus loss clears the preview.
    if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
    QCoreApplication::sendEvent(this, &escape);
    if (!mesh_selection_.empty()) return fail(__LINE__);
    qInfo(projection ? "Native weight projection focus loss restored both framebuffer regions" :
          "Native explicit weight copy focus loss restored both framebuffer regions and viewport Escape deselected");
    if (!edit_target(actor) || !configure() || !stage()) return fail(__LINE__);
    if (!select_vertices(false) || !rejected() || !configure() || !stage()) return fail(__LINE__);
    if (!invoke("animation.mode") || input_actions_->mode() != input::EditorMode::animate ||
        invoke(preview_action) || !rejected() || !invoke("animation.mode")) return fail(__LINE__);
    if (!edit_target(actor) || !configure() || !stage() || !open_project(fixture) ||
        !rejected() || !wait_for([&] { return !apply->isEnabled(); }) ||
        !edit_target(actor) || !configure()) return fail(__LINE__);
    qInfo(projection ? "Native weight projection Setup selection and stale contexts verified" :
          "Native explicit weight copy stable IDs locks and stale contexts verified");
    if (pinned) {
        if (!stage()) return fail(__LINE__);
        const auto expanded_source = ProjectFormat::load(native_path(topology_path));
        auto expanded_commands = embedded_characters;
        expanded_commands.emplace_back(CreateObject{"New Copy Sibling", ids[9], {}, image,
                                                     MeshAttachmentDefinition{target_mesh}});
        if (!expanded_source || !(*expanded_source)->execute(expanded_commands) ||
            !weight_copy_->endpoints_match(**expanded_source) ||
            !ProjectFormat::save(**expanded_source, native_path(source_path))) return fail(__LINE__);
        const auto expanded_bytes = read(source_path);
        const auto expanded_pin = load_weight_pin(actor);
        if (!expanded_pin || !weight_copy_->endpoints_match(**expanded_pin) || expanded_bytes == source_bytes)
            return fail(__LINE__);
        apply->click();
        if (!status->toPlainText().contains("affected scope changed") || apply->isEnabled() || !rejected() ||
            read(source_path) != expanded_bytes || !write(source_path, source_bytes)) return fail(__LINE__);
        qInfo(projection ? "Native weight projection rejected same-pin attachment scope change" :
              "Native explicit weight copy rejected same-pin attachment scope change");
        if (!stage()) return fail(__LINE__);
        auto replacement = source_bytes;
        replacement.replace("\"name\": \"Copy Source\"", "\"name\": \"Replacement Copy Source\"");
        if (replacement == source_bytes || !write(source_path, replacement)) return fail(__LINE__);
        const auto same_pin = load_weight_pin(actor);
        if (!same_pin || (*same_pin)->object(from) == master.object(from)) return fail(__LINE__);
        apply->click();
        if (!status->toPlainText().contains("endpoints changed") || !rejected() ||
            !write(source_path, source_bytes) || !stage()) return fail(__LINE__);
        const auto changed_source = ProjectFormat::load(native_path(source_path));
        if (!changed_source || !(*changed_source)->execute(RenameObject{from, "Changed Copy Source"}) ||
            !ProjectFormat::save(**changed_source, native_path(source_path))) return fail(__LINE__);
        apply->click();
        if (!status->toPlainText().contains("Pinned weight source changed") || !rejected() ||
            !write(source_path, source_bytes) || !stage()) return fail(__LINE__);
        const auto backup = files.filePath("master-backup.dynamo");
        if (!QFile::rename(source_path, backup)) return fail(__LINE__);
        apply->click();
        if (!status->toPlainText().contains("Pinned weight source changed") || !rejected() ||
            !QFile::rename(backup, source_path) || read(source_path) != source_bytes) return fail(__LINE__);
        qInfo(projection ? "Native weight projection stale and missing pins preserved history and source bytes" :
              "Native explicit weight copy changed endpoints stale and missing pins preserved history and source bytes");
    }
    std::vector<Vector2> peer_baseline, peer_sibling_baseline;
    std::shared_ptr<const render::Image> peer_baseline_pixels, actor_switch_baseline_pixels;
    if (!pinned) {
        preview_character(peer);
        frame_copy_meshes();
        peer_baseline = positions(to);
        peer_sibling_baseline = positions(sibling);
        peer_baseline_pixels = capture_pixels();
        preview_character(actor);
        frame_copy_meshes();
        actor_switch_baseline_pixels = capture_pixels();
        if (!peer_baseline_pixels || !actor_switch_baseline_pixels ||
            !edit_target(actor) || !configure()) return fail(__LINE__);
    }
    const auto baseline = positions(to), sibling_baseline = positions(sibling);
    const auto baseline_pixels = capture_pixels();
    if (baseline.size() != 3 || sibling_baseline.size() != 3 || !positions(inactive).empty() ||
        !stage() || weight_copy_->rows != ViewportScene::BrushWeights{{t1, first}, {t2, effective_second}} ||
        !status->toPlainText().contains("Copy Destination (Destination Geometry)") ||
        !status->toPlainText().contains("Linked character: Copy Actor") ||
        !status->toPlainText().contains("Visible Copy Sibling") ||
        !status->toPlainText().contains("Inactive Copy Sibling")) return fail(__LINE__);
    const auto staged = positions(to);
    const auto exact_displacement = [](const auto& before, const auto& after) {
        return after.size() == 3 && before.size() == 3 && after[0] == before[0] &&
            after[1] - before[1] == Vector2{15, 0} && after[2] - before[2] == Vector2{21, 0};
    };
    if (!exact_displacement(baseline, staged) || positions(sibling) != sibling_baseline ||
        scene_.previewed_weight_vertices() != 2 || state() != before) return fail(__LINE__);
    const auto staged_pixels = capture_pixels();
    if (pixel_delta(baseline_pixels, staged_pixels, -70).value_or(0) == 0 ||
        pixel_delta(baseline_pixels, staged_pixels, 15) != 0) return fail(__LINE__);
    if (!pinned) {
        const auto switch_cleared = [&] {
            return cancellation_cleared() && wait_for([&] { return !apply->isEnabled(); }) && dock->isVisible();
        };
        preview_character(peer);
        frame_copy_meshes();
        if (!cancellation_cleared() || peer_baseline == baseline || positions(to) != peer_baseline ||
            positions(sibling) != peer_sibling_baseline || !same_regions(peer_baseline_pixels, capture_pixels()) ||
            !switch_cleared()) return fail(__LINE__);
        preview_character(actor);
        frame_copy_meshes();
        if (!cancellation_cleared() || positions(to) != baseline || positions(sibling) != sibling_baseline ||
            !same_regions(actor_switch_baseline_pixels, capture_pixels()) || !switch_cleared())
            return fail(__LINE__);
        if (!select_target() || !configure() || !stage()) return fail(__LINE__);
        qInfo(projection ? "Native weight projection owner switch cleared framebuffer and disabled Apply" :
              "Native explicit weight copy owner switch cleared framebuffer and disabled Apply with dock open");
    }
    select_object(sibling);
    select_object(to);
    if (!stage()) return fail(__LINE__);
    const auto history_revision = document().revision();
    const auto navigate = [&](const char* action, ObjectId destination) {
        if (!invoke(action) || selected_object() != destination || weight_copy_ ||
            !cancellation_cleared() || document().revision() != history_revision ||
            !wait_for([&] { return !apply->isEnabled(); })) return false;
        // Object selection keeps the brush attachment until the user activates Weights.
        if (!invoke("tool.weights") || mesh_attachment_ != destination ||
            !wait_for([&] { return target_ids->toPlainText().isEmpty(); })) return false;
        if (projection && destination == sibling) return state() == before;
        return configure() && stage() && weight_copy_->target.attachment == destination &&
            state() == before && document().revision() == history_revision;
    };
    if (!navigate("selection.previous", sibling) || !navigate("selection.next", to)) return fail(__LINE__);
    qInfo(projection ? "Native weight projection navigation cleared preview and disabled Apply" :
          "Native explicit weight copy Previous and Next Selection cleared preview and disabled Apply");
    const auto before_escape_revision = document().revision();
    const auto selection_before_escape = mesh_selection_;
    for (auto* control : std::array<QWidget*, 3>{preview, mapping, status}) {
        if (projection && control == mapping) continue;
        control->setFocus(Qt::OtherFocusReason);
        if (QApplication::activeWindow() != control->window() || QApplication::focusWidget() != control) {
            // The fixture sends Qt key events directly, so activate its host even when another app is in front.
            QT_WARNING_PUSH
            QT_WARNING_DISABLE_DEPRECATED
            QApplication::setActiveWindow(control->window());
            QT_WARNING_POP
            control->setFocus(Qt::OtherFocusReason);
        }
        if (!wait_for([&] { return QApplication::focusWidget() == control; }) ||
            !weight_copy_ready() || !apply->isEnabled()) return fail(__LINE__);
        auto* const focused = QApplication::focusWidget();
        QKeyEvent dock_escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(focused, &dock_escape);
        if (weight_copy_ || !cancellation_cleared() || document().revision() != before_escape_revision ||
            mesh_selection_ != selection_before_escape || positions(to) != baseline ||
            positions(sibling) != sibling_baseline || !same_regions(baseline_pixels, capture_pixels()) ||
            !wait_for([&] { return !apply->isEnabled(); }) || !stage()) return fail(__LINE__);
    }
    const auto revision = document().revision();
    apply->click();
    auto expected = *actor_record;
    auto& expected_link = std::get<CharacterDefinition>(expected.rig);
    expected_link.mesh_weights[target_mesh] = {0, {{t1, first}, {t2, effective_second}}};
    const auto geometry = weight_target();
    auto expected_geometry = std::get<MeshDefinition>(target_record->rig);
    expected_geometry.vertices[1].influences = first;
    expected_geometry.vertices[2].influences = effective_second;
    const auto isolated = [&] {
        return document().object(peer) == peer_record && weight_source_record(source_mesh) == source_record &&
            weight_source_record(target_mesh) == target_record && (!pinned || read(source_path) == source_bytes);
    };
    const auto committed = [&] {
        return document().object(actor) == expected && isolated() && positions(to) == staged &&
            exact_displacement(sibling_baseline, positions(sibling));
    };
    if (status->toPlainText() != applied || !geometry || geometry->geometry != expected_geometry ||
        document().revision() != revision + 1 || document().history_usage().undo_entries != std::get<2>(before) + 1 ||
        document().history_usage().redo_entries != 0 || !document().dirty() || !committed() ||
        scene_.previewed_weight_vertices() != 0) return fail(__LINE__);
    qInfo(projection ? "Native weight projection dock Escape preserved state and fresh Preview and Apply succeeded" :
          "Native explicit weight copy dock Escape preserved authored state and a fresh Preview and Apply succeeded");
    const auto applied_pixels = capture_pixels();
    if (pixel_delta(baseline_pixels, applied_pixels, -70).value_or(0) == 0 ||
        pixel_delta(baseline_pixels, applied_pixels, 15).value_or(0) == 0) return fail(__LINE__);
    if (pinned) {
        if (selected_weight_vertices(*geometry) != std::vector{t1, t2}) return fail(__LINE__);
        qInfo(projection ? "Native pinned weight projection retained stable vertex IDs after Apply" :
              "Native pinned explicit weight copy retained stable vertex IDs after Apply and framebuffer capture");
    }
    if (!pinned) {
        choose_skin(alternate, actor);
        const auto hidden_geometry = weight_target(inactive);
        const auto hidden_positions = positions(inactive), visible_positions = positions(sibling);
        if (!hidden_geometry || hidden_geometry->geometry != expected_geometry || hidden_positions.size() != 3 ||
            visible_positions.size() != 3) return fail(__LINE__);
        for (std::size_t i = 0; i < hidden_positions.size(); ++i)
            if (hidden_positions[i] - visible_positions[i] != Vector2{0, -60}) return fail(__LINE__);
        choose_skin({}, actor);
        if (!positions(inactive).empty() || !committed()) return fail(__LINE__);
        qInfo(projection ? "Native weight projection scoped framebuffer and shared attachments verified" :
              "Native explicit weight copy scoped framebuffer and shared attachments verified");
    }
    if (!invoke("history.undo") || document().object(actor) != actor_record || !isolated() ||
        positions(to) != baseline || positions(sibling) != sibling_baseline ||
        document().history_usage().undo_entries != std::get<2>(before) ||
        document().history_usage().redo_entries != 1)
        return fail(__LINE__);
    const auto undone_pixels = capture_pixels();
    if (!same_regions(baseline_pixels, undone_pixels) ||
        !invoke("history.redo") || !committed() || document().history_usage().redo_entries != 0 ||
        document().history_usage().undo_entries != std::get<2>(before) + 1 || !save_project(fixture))
        return fail(__LINE__);
    const auto saved = read(fixture);
    if (saved.isEmpty() || !open_project(fixture) || !edit_target(actor) || !committed() ||
        !weight_target() || weight_target()->geometry != expected_geometry || document().dirty() ||
        document().history_usage().undo_entries || document().history_usage().redo_entries ||
        QByteArray::fromStdString(ProjectFormat::encode(document()).value()) != saved) return fail(__LINE__);
    if (!configure()) return fail(__LINE__);
    const auto reopened_pixels = capture_pixels();
    if (!same_regions(applied_pixels, reopened_pixels)) return fail(__LINE__);
    preview->click();
    if (apply->isEnabled() ||
        !status->toPlainText().contains("already match") || document().dirty() ||
        document().history_usage().undo_entries || !configure(false)) return fail(__LINE__);
    preview->click();
    if (!apply->isEnabled()) return fail(__LINE__);
    apply->click();
    expected_link.mesh_weights.at(target_mesh).vertices.erase(t1);
    if (status->toPlainText() != applied || document().object(actor) != expected ||
        !isolated() || document().history_usage().undo_entries != 1) return fail(__LINE__);
    method->setCurrentIndex(0);
    toggle->setChecked(false);
    lock->setChecked(false);
    pick->setChecked(false);
    dock->close();
    if (!open_project(original_path)) return fail(__LINE__);
    preview_character(original_owner);
    scene_.prepare();
    qInfo(projection ? "Native weight projection isolation history reopen and sparse elision verified" :
          "Native explicit weight copy character isolation exact history and reopen verified");
    return true;
#else
    static_cast<void>(window);
    static_cast<void>(pinned);
    static_cast<void>(projection);
    return false;
#endif
}

bool Viewport::exercise_weight_binding_dock(QWidget& window) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto fail = [](int line) {
        qWarning() << "Native Auto Weights / Reset to Inherited failed at line" << line;
        return false;
    };
    const auto original = project_path();
    const auto original_owner = previewed_character();
    QTemporaryDir files(QFileInfo(original).absoluteDir().filePath("weight-binding-XXXXXX"));
    if (!files.isValid()) return fail(__LINE__);
    const auto path = [](const QString& file) {
        const auto bytes = file.toUtf8();
        return std::filesystem::path(std::u8string(bytes.cbegin(), bytes.cend()));
    };
    const auto fixture = files.filePath("binding.dynamo");
    const auto png = render::encode_png({2, 2, {240, 120, 60, 255, 70, 180, 210, 255,
                                                90, 140, 200, 255, 210, 80, 100, 255}});
    QSaveFile texture(files.filePath("binding.png"));
    if (png.empty() || !texture.open(QIODevice::WriteOnly) ||
        texture.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
            static_cast<qint64>(png.size()) || !texture.commit())
        return fail(__LINE__);

    Project project;
    const auto image = project.execute(RegisterAsset{"binding.png", {}});
    if (!image) return fail(__LINE__);
    const auto rig = rig_transaction_ref(0);
    const auto left = rig_transaction_ref(1), right = rig_transaction_ref(2), locked = rig_transaction_ref(3);
    const auto mesh = rig_transaction_ref(4), slot = rig_transaction_ref(5), attachment = rig_transaction_ref(6);
    const MeshVertexId tie{84, 7}, rigid{84, 3}, lock_nearest{84, 5};
    MeshDefinition geometry;
    // Palette order opposes the tie outcome. The first point is equidistant from
    // the two unlocked bones. The third coincides with the locked bone.
    geometry.bones = {{right, {{}, {18, 0}}}, {left, {{}, {-18, 0}}}, {locked, {{}, {0, 36}}}};
    geometry.vertices = {{tie, {0, 0}, {0, 0}, {{right, 0.75}, {locked, 0.25}}},
                         {rigid, {36, 0}, {1, 0}, {}},
                         {lock_nearest, {0, 36}, {0, 1}, {{right, 1}, {locked, 0}}}};
    geometry.triangles = {{{84, 1}, {tie, rigid, lock_nearest}}};
    const auto created = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Binding Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Left Tie Winner", rig, {{}, {-18, 0}}, {}, BoneDefinition{}},
        CreateObject{"Right Nearest", rig, {{}, {18, 0}}, {}, BoneDefinition{}},
        CreateObject{"Locked Nearest", rig, {{}, {0, 36}}, {}, BoneDefinition{}},
        CreateObject{"Binding Mesh", rig, {}, {}, geometry},
        CreateObject{"Binding Slot", left, {}, {}, SlotDefinition{0, "binding"}},
        CreateObject{"Binding Attachment", slot, {}, image->created_assets.front(), MeshAttachmentDefinition{mesh}},
        CreateObject{"Binding Skin", rig, {}, {}, SkinDefinition{true, {{slot, "binding", attachment}}}}});
    if (!created) return fail(__LINE__);
    const auto& ids = created->created_objects;
    const auto mesh_id = ids[4], attachment_id = ids[6];
    if (!(ids[1] < ids[2])) return fail(__LINE__);
    const std::vector<MeshInfluence> selected_row{{ids[1], 0.75}, {ids[3], 0.25}};
    const std::vector<MeshInfluence> rigid_row{{ids[2], 1}};
    const std::vector<MeshInfluence> excluded_lock_row{{ids[1], 1}, {ids[3], 0}};
    const std::vector<MeshInfluence> actor_initial_row{{ids[2], 0.5}, {ids[3], 0.5}};
    const std::vector<MeshInfluence> actor_auto_row{{ids[1], 0.5}, {ids[3], 0.5}};
    CharacterDefinition actor{.skeleton = ids[0]};
    actor.mesh_weights[mesh_id] = {0, {{lock_nearest, actor_initial_row}}};
    const auto characters = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Binding Actor", {}, {}, {}, actor},
        CreateObject{"Binding Peer", {}, {}, {}, CharacterDefinition{.skeleton = ids[0]}}});
    if (!characters) return fail(__LINE__);
    const auto owner = characters->created_objects[0], peer = characters->created_objects[1];
    const auto mesh_before = project.object(mesh_id), owner_before = project.object(owner), peer_before = project.object(peer);
    if (!mesh_before || !owner_before || !peer_before ||
        !ProjectFormat::save(project, path(fixture)) || !open_project(fixture))
        return fail(__LINE__);
    const auto read_fixture = [&] {
        QFile source(fixture);
        return source.open(QIODevice::ReadOnly) ? source.readAll() : QByteArray{};
    };
    const auto fixture_bytes = read_fixture();
    if (fixture_bytes.isEmpty()) return fail(__LINE__);
    auto* dock = window.findChild<QDockWidget*>("dynamo.viewport-weights");
    auto* automatic = dock ? dock->findChild<QPushButton*>("weights.automatic") : nullptr;
    auto* reset = dock ? dock->findChild<QPushButton*>("weights.inherit") : nullptr;
    auto* pick = dock ? dock->findChild<QCheckBox*>("weights.select_vertices") : nullptr;
    auto* bones = dock ? dock->findChild<QComboBox*>("weights.influence") : nullptr;
    auto* lock = dock ? dock->findChild<QCheckBox*>("weights.lock") : nullptr;
    auto* status = dock ? dock->findChild<QLabel*>("weights.status") : nullptr;
    if (!automatic || !reset || !pick || !bones || !lock || !status || !input_actions_) return fail(__LINE__);
    const auto open_dock = [&](ObjectId character) {
        preview_character(character);
        scene_.prepare();
        select_object(attachment_id);
        if (!input_actions_->invoke("mesh.show_weights")) return false;
        QElapsedTimer ready;
        ready.start();
        while ((!automatic->isEnabled() || bones->count() != 3) && ready.elapsed() < 500)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        const auto target = weight_target();
        return target && target->character == character && target->mesh == mesh_id &&
            automatic->isEnabled() && bones->count() == 3;
    };
    const auto set_lock = [&](bool enabled) {
        const auto at = bones->findText(weight_influence_name(ids[3]));
        if (at < 0) return false;
        bones->setCurrentIndex(at);
        lock->setChecked(enabled);
        return (std::ranges::find(weight_brush_.locked, ids[3]) != weight_brush_.locked.end()) == enabled;
    };
    const auto click_vertex = [&](std::uint32_t index) {
        pick->setChecked(true);
        scene_.prepare();
        const auto* item = mesh_item();
        if (!item || item->mesh->vertices.size() != 3) return false;
        camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
        const auto from = mesh_world(*item, 0), to = mesh_world(*item, 2);
        camera_.frame({{from.x - 20, from.y - 20}, {from.x + 56, to.y + 20}});
        framed_ = true;
        const auto screen = camera_.screen(mesh_world(*item, index));
        const QPointF point(screen.x, screen.y);
        QMouseEvent press(QEvent::MouseButtonPress, point, point, Qt::LeftButton, Qt::LeftButton, {});
        QMouseEvent release(QEvent::MouseButtonRelease, point, point, Qt::LeftButton, Qt::NoButton, {});
        QCoreApplication::sendEvent(this, &press);
        QCoreApplication::sendEvent(this, &release);
        return mesh_selection_.size() == 1 && mesh_selection_.contains({index, index, index});
    };
    const auto clear_vertices = [&] {
        // The fixture sends Escape straight to the viewport, as a click would focus it.
        if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(this, &escape);
        pick->setChecked(false);
        return mesh_selection_.empty();
    };
    const auto effective = [&](const MeshDefinition& expected) {
        const auto target = weight_target();
        return target && target->geometry == expected;
    };
    const auto transact = [&](QPushButton& button, ObjectId changed, const MeshDefinition& expected,
                              ObjectId untouched, const std::optional<ObjectRecord>& unchanged) {
        const auto prior = document().object(changed);
        const auto history = document().history_usage();
        const auto revision = document().revision();
        button.click();
        const auto next = document().object(changed);
        return next && prior != next && status->text() == QStringLiteral("Weights updated.") &&
            document().revision() == revision + 1 && document().history_usage().undo_entries == history.undo_entries + 1 &&
            document().history_usage().redo_entries == 0 && effective(expected) &&
            document().object(untouched) == unchanged && document().object(peer) == peer_before &&
            document().undo() && document().object(changed) == prior &&
            document().redo() && document().object(changed) == next && effective(expected);
    };
    const auto state = [&] {
        const auto history = document().history_usage();
        const auto encoded = ProjectFormat::encode(document());
        return std::tuple{encoded ? std::optional{*encoded} : std::nullopt, document().revision(), document().dirty(),
                          history.undo_entries, history.redo_entries};
    };
    const auto reopen = [&](const QString& file, ObjectId character, const MeshDefinition& expected) {
        const auto before = ProjectFormat::encode(document());
        dock->close();
        if (!before || !ProjectFormat::save(document(), path(file)) || !open_project(file) || !open_dock(character))
            return false;
        const auto after = ProjectFormat::encode(document());
        const auto history = document().history_usage();
        return after && *before == *after && effective(expected) && !document().dirty() &&
            history.undo_entries == 0 && history.redo_entries == 0 && document().object(peer) == peer_before;
    };

    const auto inherited = std::get<MeshDefinition>(mesh_before->rig);
    auto master_selected = inherited;
    master_selected.vertices[0].influences = selected_row;
    auto master_all = master_selected;
    master_all.vertices[1].influences = rigid_row;
    master_all.vertices[2].influences = excluded_lock_row;
    if (!open_dock({})) { qWarning() << "Auto Weights master open"; return fail(__LINE__); }
    if (!set_lock(true)) { qWarning() << "Auto Weights master lock"; return fail(__LINE__); }
    if (!click_vertex(0)) { qWarning() << "Auto Weights master select"; return fail(__LINE__); }
    if (!transact(*automatic, mesh_id, master_selected, owner, owner_before)) {
        qWarning() << "Auto Weights master first reset";
        return fail(__LINE__);
    }
    if (!clear_vertices()) { qWarning() << "Auto Weights master clear"; return fail(__LINE__); }
    if (!transact(*automatic, mesh_id, master_all, owner, owner_before)) {
        qWarning() << "Auto Weights master all reset";
        return fail(__LINE__);
    }
    if (!reopen(files.filePath("master-reopen.dynamo"), {}, master_all)) {
        qWarning() << "Auto Weights master reopen";
        return fail(__LINE__);
    }
    dock->close();
    if (!open_project(fixture) || !open_dock(owner) || !set_lock(true) || !click_vertex(1))
        return fail(__LINE__);
    auto actor_selected = inherited;
    actor_selected.vertices[2].influences = actor_initial_row;
    actor_selected.vertices[1].influences = rigid_row;
    auto actor_all = master_all;
    actor_all.vertices[2].influences = actor_auto_row;
    if (!transact(*automatic, owner, actor_selected, mesh_id, mesh_before) || !clear_vertices() ||
        !transact(*automatic, owner, actor_all, mesh_id, mesh_before) ||
        !reopen(files.filePath("actor-reopen.dynamo"), owner, actor_all) || !set_lock(true) || !click_vertex(1))
        return fail(__LINE__);
    auto reset_selected = actor_all;
    reset_selected.vertices[1] = inherited.vertices[1];
    if (!transact(*reset, owner, reset_selected, mesh_id, mesh_before)) return fail(__LINE__);
    const auto selected_owner = document().object(owner);
    if (!selected_owner || std::get<CharacterDefinition>(selected_owner->rig).mesh_weights.at(mesh_id).vertices.contains(rigid) ||
        !clear_vertices() || !document().undo())
        return fail(__LINE__);
    const auto rejected = state();
    if (!std::get<0>(rejected) || std::get<4>(rejected) == 0) return fail(__LINE__);
    // The two preceding rows are eligible. A locked conflict at the final
    // vertex must reject the complete operation, including those earlier rows.
    reset->click();
    if (state() != rejected || !status->text().contains("locked influence") || !document().redo() ||
        !set_lock(false) || !transact(*reset, owner, inherited, mesh_id, mesh_before))
        return fail(__LINE__);
    const auto reset_record = document().object(owner);
    if (!reset_record || !std::get<CharacterDefinition>(reset_record->rig).mesh_weights.empty() ||
        !reopen(files.filePath("reset-reopen.dynamo"), owner, inherited))
        return fail(__LINE__);
    QElapsedTimer reset_ready;
    reset_ready.start();
    while (!reset->isEnabled() && reset_ready.elapsed() < 500)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    const auto no_op = state();
    if (!reset->isEnabled() || !std::get<0>(no_op) || std::get<2>(no_op) || !mesh_selection_.empty())
        return fail(__LINE__);
    status->setText(QStringLiteral("Waiting for inherited reset result."));
    reset->click();
    if (status->text() != QStringLiteral("Weights updated.") || state() != no_op || read_fixture() != fixture_bytes ||
        document().object(mesh_id) != mesh_before || document().object(owner) != reset_record)
        return fail(__LINE__);
    dock->close();
    if (!open_project(original)) return fail(__LINE__);
    preview_character(original_owner);
    scene_.prepare();
    qInfo("Native Auto Weights exact ownership rows and Reset to Inherited atomic history verified");
    return true;
#else
    static_cast<void>(window);
    return false;
#endif
}

bool Viewport::exercise_weight_cleanup_dock(QWidget& window) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto fail = [](int line) {
        qWarning() << "Native weight cleanup failed at line" << line;
        return false;
    };
    const auto original = project_path();
    const auto original_owner = previewed_character();
    QTemporaryDir files(QFileInfo(original).absoluteDir().filePath("weight-cleanup-XXXXXX"));
    if (!files.isValid()) return fail(__LINE__);
    const auto path = [](const QString& file) {
        const auto bytes = file.toUtf8();
        return std::filesystem::path(std::u8string(bytes.cbegin(), bytes.cend()));
    };
    const auto fixture = files.filePath("cleanup.dynamo");
    const auto png = render::encode_png({2, 2, {240, 120, 60, 255, 70, 180, 210, 255,
                                                90, 140, 200, 255, 210, 80, 100, 255}});
    QSaveFile texture(files.filePath("binding.png"));
    if (png.empty() || !texture.open(QIODevice::WriteOnly) ||
        texture.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) !=
            static_cast<qint64>(png.size()) || !texture.commit())
        return fail(__LINE__);

    Project project;
    const auto image = project.execute(RegisterAsset{"binding.png", {}});
    if (!image) return fail(__LINE__);
    const auto rig = rig_transaction_ref(0);
    const auto left = rig_transaction_ref(1), right = rig_transaction_ref(2), locked = rig_transaction_ref(3);
    const auto mesh = rig_transaction_ref(4), slot = rig_transaction_ref(5), attachment = rig_transaction_ref(6);
    const auto sibling_slot = rig_transaction_ref(7), sibling = rig_transaction_ref(8);
    const MeshVertexId tie{84, 3}, rigid{84, 7}, lock_nearest{84, 5};
    MeshDefinition geometry;
    geometry.bones = {{right, {{}, {18, 0}}}, {left, {{}, {-18, 0}}}, {locked, {{}, {0, 36}}}};
    geometry.vertices = {{tie, {0, 0}, {0, 0}, {{right, 0.375}, {left, 0.375}, {locked, 0.25}}},
                         {rigid, {36, 0}, {1, 0}, {{right, 0.25}, {left, 0.25}, {locked, 0.25}}},
                         {lock_nearest, {0, 36}, {0, 1}, {{right, 1}, {locked, 0}}}};
    geometry.triangles = {{{84, 1}, {tie, rigid, lock_nearest}}};
    const auto created = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Binding Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Left Tie Winner", rig, {{}, {-18, 0}}, {}, BoneDefinition{}},
        CreateObject{"Right Nearest", rig, {{}, {18, 0}}, {}, BoneDefinition{}},
        CreateObject{"Locked Nearest", rig, {{}, {0, 36}}, {}, BoneDefinition{}},
        CreateObject{"Binding Mesh", rig, {}, {}, geometry},
        CreateObject{"Binding Slot", left, {}, {}, SlotDefinition{0, "binding"}},
        CreateObject{"Binding Attachment", slot, {}, image->created_assets.front(), MeshAttachmentDefinition{mesh}},
        CreateObject{"Cleanup Sibling Slot", left, {}, {}, SlotDefinition{1, "sibling"}},
        CreateObject{"Visible Cleanup Sibling", sibling_slot, {{}, {84, 0}},
                     image->created_assets.front(), MeshAttachmentDefinition{mesh}},
        CreateObject{"Binding Skin", rig, {}, {},
                     SkinDefinition{true, {{slot, "binding", attachment}, {sibling_slot, "sibling", sibling}}}}});
    if (!created) return fail(__LINE__);
    const auto& ids = created->created_objects;
    const auto mesh_id = ids[4], attachment_id = ids[6];
    const auto sibling_id = ids[8];
    if (!(ids[1] < ids[2])) return fail(__LINE__);
    CharacterDefinition actor{.skeleton = ids[0]};
    const auto characters = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Binding Actor", {}, {}, {}, actor},
        CreateObject{"Binding Peer", {}, {}, {}, CharacterDefinition{.skeleton = ids[0]}}});
    if (!characters) return fail(__LINE__);
    const auto owner = characters->created_objects[0], peer = characters->created_objects[1];
    const auto mesh_before = project.object(mesh_id), owner_before = project.object(owner), peer_before = project.object(peer);
    if (!mesh_before || !owner_before || !peer_before ||
        !ProjectFormat::save(project, path(fixture)) || !open_project(fixture))
        return fail(__LINE__);
    const auto read_fixture = [&] {
        QFile source(fixture);
        return source.open(QIODevice::ReadOnly) ? source.readAll() : QByteArray{};
    };
    const auto fixture_bytes = read_fixture();
    if (fixture_bytes.isEmpty()) return fail(__LINE__);
    auto* dock = window.findChild<QDockWidget*>("dynamo.viewport-weights");
    auto* cleanup = dock ? dock->findChild<QCheckBox*>("weights.cleanup") : nullptr;
    auto* prune = dock ? dock->findChild<QCheckBox*>("weights.cleanup.prune") : nullptr;
    auto* threshold = dock ? dock->findChild<QDoubleSpinBox*>("weights.cleanup.threshold") : nullptr;
    auto* limit = dock ? dock->findChild<QSpinBox*>("weights.cleanup.limit") : nullptr;
    auto* preview = dock ? dock->findChild<QPushButton*>("weights.cleanup.preview") : nullptr;
    auto* apply = dock ? dock->findChild<QPushButton*>("weights.cleanup.apply") : nullptr;
    auto* pick = dock ? dock->findChild<QCheckBox*>("weights.select_vertices") : nullptr;
    auto* bones = dock ? dock->findChild<QComboBox*>("weights.influence") : nullptr;
    auto* lock = dock ? dock->findChild<QCheckBox*>("weights.lock") : nullptr;
    auto* status = dock ? dock->findChild<QLabel*>("weights.status") : nullptr;
    if (!cleanup || !prune || !threshold || !limit || !preview || !apply || !pick || !bones || !lock || !status || !input_actions_) return fail(__LINE__);
    const auto open_dock = [&](ObjectId character) {
        preview_character(character);
        scene_.prepare();
        select_object(attachment_id);
        if (!input_actions_->invoke("mesh.show_weights")) return false;
        QElapsedTimer ready;
        ready.start();
        while ((!cleanup->isEnabled() || bones->count() != 3) && ready.elapsed() < 500)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        const auto target = weight_target();
        return target && target->character == character && target->mesh == mesh_id &&
            cleanup->isEnabled() && bones->count() == 3;
    };
    const auto set_lock = [&](bool enabled) {
        const auto at = bones->findText(weight_influence_name(ids[3]));
        if (at < 0) return false;
        bones->setCurrentIndex(at);
        lock->setChecked(enabled);
        return (std::ranges::find(weight_brush_.locked, ids[3]) != weight_brush_.locked.end()) == enabled;
    };
    const auto click_vertex = [&](std::uint32_t index, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        pick->setChecked(true);
        scene_.prepare();
        const auto* item = mesh_item();
        if (!item || item->mesh->vertices.size() != 3) return false;
        camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
        const auto from = mesh_world(*item, 0), to = mesh_world(*item, 2);
        camera_.frame({{from.x - 20, from.y - 20}, {from.x + 140, to.y + 20}});
        framed_ = true;
        const auto screen = camera_.screen(mesh_world(*item, index));
        const QPointF point(screen.x, screen.y);
        QMouseEvent press(QEvent::MouseButtonPress, point, point, Qt::LeftButton, Qt::LeftButton, modifiers);
        QMouseEvent release(QEvent::MouseButtonRelease, point, point, Qt::LeftButton, Qt::NoButton, modifiers);
        QCoreApplication::sendEvent(this, &press);
        QCoreApplication::sendEvent(this, &release);
        return mesh_selection_.contains({index, index, index});
    };
    const auto effective = [&](const MeshDefinition& expected) {
        const auto target = weight_target();
        return target && target->geometry == expected;
    };
    const auto transact = [&](QPushButton& button, ObjectId changed, const MeshDefinition& expected,
                              ObjectId untouched, const std::optional<ObjectRecord>& unchanged) {
        const auto prior = document().object(changed);
        const auto history = document().history_usage();
        const auto revision = document().revision();
        button.click();
        const auto next = document().object(changed);
        return next && prior != next && status->text() == QStringLiteral("Weight cleanup applied.") &&
            document().revision() == revision + 1 && document().history_usage().undo_entries == history.undo_entries + 1 &&
            document().history_usage().redo_entries == 0 && effective(expected) &&
            document().object(untouched) == unchanged && document().object(peer) == peer_before &&
            document().undo() && document().object(changed) == prior &&
            document().redo() && document().object(changed) == next && effective(expected);
    };
    const auto state = [&] {
        const auto history = document().history_usage();
        const auto encoded = ProjectFormat::encode(document());
        return std::tuple{encoded ? std::optional{*encoded} : std::nullopt, document().revision(), document().dirty(),
                          history.undo_entries, history.redo_entries};
    };
    const auto reopen = [&](const QString& file, ObjectId character, const MeshDefinition& expected) {
        const auto before = ProjectFormat::encode(document());
        dock->close();
        if (!before || !ProjectFormat::save(document(), path(file)) || !open_project(file) || !open_dock(character))
            return false;
        const auto after = ProjectFormat::encode(document());
        const auto history = document().history_usage();
        return after && *before == *after && effective(expected) && !document().dirty() &&
            history.undo_entries == 0 && history.redo_entries == 0 && document().object(peer) == peer_before;
    };


    const auto inherited = std::get<MeshDefinition>(mesh_before->rig);
    auto normalized = inherited;
    normalized.vertices[1].influences = {{ids[2], 0.375}, {ids[1], 0.375}, {ids[3], 0.25}};
    auto capped = inherited;
    for (auto index : {0u, 1u})
        capped.vertices[index].influences = {{ids[1], 0.75}, {ids[3], 0.25}};
    const auto select_batch = [&] {
        return click_vertex(0) && click_vertex(1, input::primary_modifier()) && mesh_selection_.size() == 2;
    };
    const auto preview_attachment = [&](ObjectId object, const ViewportScene::BrushWeights& rows) {
        const auto item = std::ranges::find(scene_.items, object, &render::Item::id);
        if (item == scene_.items.end() || !item->visible || !item->mesh || !item->texture ||
            item->mesh->vertices.size() != inherited.vertices.size()) return false;
        for (std::size_t i = 0; i < inherited.vertices.size(); ++i) {
            const auto screen = camera_.screen(mesh_world(*item, static_cast<std::uint32_t>(i)));
            if (screen.x < 0 || screen.y < 0 || screen.x >= width() || screen.y >= height()) return false;
            const auto row = rows.find(inherited.vertices[i].id);
            if (row == rows.end()) continue;
            const auto left_weight = std::ranges::find(row->second, ids[1], &MeshInfluence::bone);
            if (left_weight == row->second.end()) return false;
            // Only the selected mesh wears the colors. The other one that shares its geometry changes shape with it.
            const auto& color = item->mesh->vertices[i].color;
            const auto full = ViewportScene::weight_color(static_cast<float>(left_weight->weight));
            if (object != attachment_id ? color != render::white
                    : scene_.shown_weights().size() != inherited.vertices.size() ||
                        std::abs(scene_.shown_weights()[i] - static_cast<float>(left_weight->weight)) > 1e-6f ||
                        std::abs(color[0] - (1 - ViewportScene::weight_strength + ViewportScene::weight_strength * full[0])) > 1e-6f) return false;
        }
        return true;
    };
    const auto pending = [&](const ViewportScene::BrushWeights& rows) {
        const auto influence = bones->findText(weight_influence_name(ids[1]));
        if (influence < 0) return false;
        bones->setCurrentIndex(influence);
        preview->click();
        scene_.prepare();
        show_weights();
        return apply->isEnabled() && weight_cleanup_ready() && weight_cleanup_->rows == rows &&
            preview_attachment(attachment_id, rows) && preview_attachment(sibling_id, rows) &&
            scene_.previewed_weight_vertices() == 2 * rows.size();
    };
    if (!open_dock({}) || !set_lock(true) || !select_batch() || cleanup->isChecked() ||
        prune->isChecked() || limit->value() != 0) return fail(__LINE__);
    cleanup->click();
    // At 0.375 the first row is feasible and the cap would reduce it.
    // The next row has normalized unlocked weights 1/3 and is infeasible.
    prune->setChecked(true);
    threshold->setValue(0.375);
    limit->setValue(2);
    const auto mixed_batch = state();
    preview->click();
    if (apply->isEnabled() || weight_cleanup_ready() || state() != mixed_batch ||
        !status->text().contains("survivor", Qt::CaseInsensitive)) return fail(__LINE__);
    prune->setChecked(false);
    limit->setValue(0);
    const auto baseline = state();
    if (!std::get<0>(baseline) || !pending({{rigid, normalized.vertices[1].influences}}) ||
        state() != baseline || !transact(*apply, mesh_id, normalized, owner, owner_before))
        return fail(__LINE__);

    if (!select_batch()) return fail(__LINE__);
    prune->setChecked(true);
    threshold->setValue(0.375);
    limit->setValue(1);
    const auto rejected = state();
    preview->click();
    if (apply->isEnabled() || weight_cleanup_ready() || state() != rejected ||
        !status->text().contains("survivor", Qt::CaseInsensitive)) return fail(__LINE__);
    limit->setValue(2);
    const ViewportScene::BrushWeights capped_rows{{tie, capped.vertices[0].influences},
                                                 {rigid, capped.vertices[1].influences}};
    if (!pending(capped_rows) || !click_vertex(2) || weight_cleanup_ready() || state() != rejected)
        return fail(__LINE__);
    // A vertex chosen in the Inspector drops the preview like one chosen here.
    if (!select_batch() || !pending(capped_rows)) return fail(__LINE__);
    select_mesh_vertex(mesh_id, inherited.vertices[2].id);
    if (weight_cleanup_ready() || state() != rejected) return fail(__LINE__);
    if (!select_batch() || !pending(capped_rows) ||
        !input_actions_->invoke("tool.translate") || weight_cleanup_ready() || state() != rejected)
        return fail(__LINE__);
    if (!open_dock({}) || !select_batch() || !pending(capped_rows) ||
        !transact(*apply, mesh_id, capped, owner, owner_before) ||
        !reopen(files.filePath("cleanup-master.dynamo"), {}, capped)) return fail(__LINE__);

    dock->close();
    if (!open_project(fixture) || !open_dock(owner) || !set_lock(true) || !select_batch())
        return fail(__LINE__);
    cleanup->setChecked(true);
    prune->setChecked(true);
    threshold->setValue(0.25);
    limit->setValue(2);
    if (!pending(capped_rows)) return fail(__LINE__);
    const auto old_session = project_session();
    if (!open_project(fixture) || project_session() == old_session || weight_cleanup_ready() ||
        input_actions_->available("mesh.apply_weight_cleanup") || document().dirty() ||
        document().history_usage().undo_entries != 0 || document().history_usage().redo_entries != 0 ||
        document().object(mesh_id) != mesh_before || document().object(owner) != owner_before ||
        document().object(peer) != peer_before || !open_dock(owner) || !set_lock(true) || !select_batch())
        return fail(__LINE__);
    cleanup->setChecked(true);
    prune->setChecked(true);
    threshold->setValue(0.25);
    limit->setValue(2);
    if (!pending(capped_rows)) return fail(__LINE__);
    const auto local_before = state();
    if (!open_dock(peer) || weight_cleanup_ready() || state() != local_before ||
        !open_dock(owner) || !select_batch() || !pending(capped_rows) ||
        !transact(*apply, owner, capped, mesh_id, mesh_before))
        return fail(__LINE__);
    const auto local = document().object(owner);
    if (!local || std::get<CharacterDefinition>(local->rig).mesh_weights.at(mesh_id).vertices != capped_rows ||
        !reopen(files.filePath("cleanup-linked.dynamo"), owner, capped)) return fail(__LINE__);
    cleanup->setChecked(true);
    prune->setChecked(false);
    limit->setValue(0);
    if (!select_batch()) return fail(__LINE__);
    const auto already_clean = state();
    status->setText(QStringLiteral("Awaiting cleanup preview."));
    preview->click();
    if (!status->text().contains("already clean") || apply->isEnabled() ||
        state() != already_clean || read_fixture() != fixture_bytes) return fail(__LINE__);

    // The bar below the viewport fixes the whole mesh when no point is selected.
    if (!open_project(fixture) || !open_dock(owner) || !set_lock(false)) return fail(__LINE__);
    auto* fix = window.findChild<QWidget*>("dynamo.weight-fix");
    auto* fix_threshold = fix ? fix->findChild<QDoubleSpinBox*>("dynamo.weight-fix.threshold") : nullptr;
    auto* fix_limit = fix ? fix->findChild<QSpinBox*>("dynamo.weight-fix.limit") : nullptr;
    auto* fix_message = fix ? fix->findChild<QLabel*>("dynamo.weight-fix.message") : nullptr;
    auto* fix_apply = fix ? fix->findChild<QPushButton*>("dynamo.weight-fix.apply") : nullptr;
    auto* fix_cancel = fix ? fix->findChild<QPushButton*>("dynamo.weight-fix.cancel") : nullptr;
    const auto settled = [](auto condition) {
        QElapsedTimer elapsed;
        elapsed.start();
        while (!condition() && elapsed.elapsed() < 500) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        return condition();
    };
    if (!fix_threshold || !fix_limit || !fix_message || !fix_apply || !fix_cancel || !mesh_selection_.empty() ||
        !input_actions_->invoke("mesh.clean_weights") || !fix->isVisible() || dock->isVisible()) return fail(__LINE__);
    const auto untouched = state();
    fix_threshold->setValue(0);
    fix_limit->setValue(1);
    if (!weight_cleanup_ready() || !fix_apply->isEnabled() || !fix_message->text().contains("of 3 points change") ||
        state() != untouched) {
        qWarning() << fix_message->text() << fix_limit->maximum();
        return fail(__LINE__);
    }
    const auto fixed_rows = weight_cleanup_->rows;
    // Selecting a point narrows the fix at once.
    mesh_selection_ = {{0, 0, 0}};
    mesh_selection_topology_ = inherited.topology_revision;
    if (!settled([&] { return fix_message->text().contains("of 1 selected points change"); }) ||
        weight_cleanup_->rows.size() != 1) return fail(__LINE__);
    mesh_selection_.clear();
    if (!settled([&] { return weight_cleanup_ready() && weight_cleanup_->rows == fixed_rows; })) return fail(__LINE__);
    // Escape drops the preview and keeps the tool and the selected object.
    const auto chosen = selected_object();
    QKeyEvent escape_down(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(fix_threshold, &escape_down);
    if (!settled([&] { return !fix->isVisible(); }) || weight_cleanup_ready() || !weight_tool_active() ||
        selected_object() != chosen || state() != untouched ||
        !input_actions_->invoke("mesh.clean_weights") || !settled([&] { return weight_cleanup_ready(); }))
        return fail(__LINE__);
    fix_cancel->click();
    if (fix->isVisible() || weight_cleanup_ready() || scene_.previewed_weight_vertices() || state() != untouched ||
        !input_actions_->invoke("mesh.clean_weights")) return fail(__LINE__);
    // A click on Apply takes the focus from the viewport first. That must not refuse the fix.
    QFocusEvent focus_out(QEvent::FocusOut);
    QCoreApplication::sendEvent(this, &focus_out);
    if (weight_cleanup_ready()) return fail(__LINE__);
    fix_apply->click();
    const auto fixed = weight_target();
    if (fix->isVisible() || !fixed || document().revision() != std::get<1>(untouched) + 1 ||
        document().history_usage().undo_entries != std::get<3>(untouched) + 1 ||
        std::ranges::any_of(fixed->geometry.vertices, [&](const MeshVertex& vertex) {
            const auto row = fixed_rows.find(vertex.id);
            return row != fixed_rows.end() && vertex.influences != row->second;
        }) || !document().undo() || document().object(owner) != owner_before) return fail(__LINE__);
    // The bar ends with the tool.
    if (!input_actions_->invoke("mesh.clean_weights") || !fix->isVisible() || !input_actions_->invoke("animation.mode") ||
        !settled([&] { return !fix->isVisible(); }) || weight_cleanup_ready() ||
        !input_actions_->invoke("animation.mode")) return fail(__LINE__);
    // Without a selected mesh the bar asks for one instead of refusing.
    auto* fix_mesh = fix->findChild<QComboBox*>("dynamo.weight-fix.mesh");
    select_object({});
    scene_.prepare();
    if (!fix_mesh || weight_tool_active() || !input_actions_->available("mesh.clean_weights") ||
        !input_actions_->invoke("mesh.clean_weights") || !fix->isVisible() || !fix_mesh->isVisible() ||
        fix_threshold->isVisible() || fix_apply->isEnabled() || !fix_message->text().contains("Choose")) return fail(__LINE__);
    const auto wanted = fix_mesh->findData(QString::fromStdString(id_string(attachment_id)));
    if (wanted < 0) return fail(__LINE__);
    fix_mesh->setCurrentIndex(wanted);
    Q_EMIT fix_mesh->activated(wanted);
    if (!settled([&] { return weight_cleanup_ready(); }) || !weight_tool_active() || fix_mesh->isVisible() ||
        !fix_threshold->isVisible() || selected_object() != attachment_id) return fail(__LINE__);
    fix_cancel->click();
    fix_threshold->setValue(1);
    fix_limit->setValue(0);
    qInfo("Weight cleanup bar previewed the whole mesh, followed the selection and applied one undo step");

    // Bones are bound by clicking them on the character.
    if (!open_project(fixture) || !open_dock(owner) || !set_lock(false)) return fail(__LINE__);
    auto* bind_bones = fix->findChild<QComboBox*>("dynamo.weight-fix.bones");
    auto* bind_automatic = fix->findChild<QCheckBox*>("dynamo.weight-fix.automatic");
    auto* blend = fix->findChild<QDoubleSpinBox*>("dynamo.weight-fix.blend");
    if (!bind_bones || !bind_automatic || !blend || !input_actions_->invoke("mesh.bind_bones") || !fix->isVisible() ||
        !picking_bones() || !bind_bones->isVisible() || !fix_message->text().contains("Click")) return fail(__LINE__);
    const auto unbound = state();
    const auto before_binding = mesh_binding().bound;
    if (before_binding.size() < 2 || highlighted_bones_ != before_binding) return fail(__LINE__);
    bind_automatic->setChecked(false);
    if (fix_apply->isEnabled() || blend->isVisible()) return fail(__LINE__);
    scene_.prepare();
    ObjectId clicked;
    for (const auto& bone : scene_.bones) {
        const auto place = camera_.screen(bone.origin + (bone.tip - bone.origin) * 0.5);
        const auto found = pick_bone(camera_.world(place));
        if (!std::ranges::contains(before_binding, found) || place.x < 0 || place.y < 0 || place.x > width() ||
            place.y > height()) continue;
        clicked = found;
        const QPointF at(place.x, place.y);
        const auto click = [&] {
            QMouseEvent press(QEvent::MouseButtonPress, at, at, Qt::LeftButton, Qt::LeftButton, {});
            QMouseEvent release(QEvent::MouseButtonRelease, at, at, Qt::LeftButton, Qt::NoButton, {});
            QCoreApplication::sendEvent(this, &press);
            QCoreApplication::sendEvent(this, &release);
        };
        click();
        if (std::ranges::contains(highlighted_bones_, clicked) || !fix_apply->isEnabled()) return fail(__LINE__);
        click();
        if (!std::ranges::contains(highlighted_bones_, clicked)) return fail(__LINE__);
        break;
    }
    if (!clicked || state() != unbound || painting_weights()) return fail(__LINE__);
    bind_automatic->setChecked(true);
    if (!blend->isVisible() || !fix_apply->isEnabled()) return fail(__LINE__);
    fix_apply->click();
    if (fix->isVisible() || picking_bones() || document().revision() != std::get<1>(unbound) + 1 ||
        document().history_usage().undo_entries != std::get<3>(unbound) + 1 || !document().undo()) {
        qWarning() << fix_message->text();
        return fail(__LINE__);
    }
    scene_.prepare();
    // Automatic weights show on the mesh until Apply writes them.
    if (!input_actions_->invoke("mesh.auto_weights") || !blend->isVisible() || picking_bones() ||
        !weight_cleanup_ready() || !fix_message->text().contains("points change")) {
        qWarning() << fix_message->text();
        return fail(__LINE__);
    }
    fix_cancel->click();
    if (fix->isVisible() || weight_cleanup_ready() || !input_actions_->invoke("mesh.bind_bones") || !picking_bones())
        return fail(__LINE__);
    fix_cancel->click();
    if (picking_bones()) return fail(__LINE__);
    qInfo("Clicked bones bound a mesh as one undo step and automatic weights were previewed");
    if (!open_project(files.filePath("cleanup-linked.dynamo")) || !open_dock(owner)) return fail(__LINE__);

    auto* mode = dock->findChild<QComboBox*>("weights.mode");
    auto* radius = dock->findChild<QDoubleSpinBox*>("weights.radius");
    auto* strength = dock->findChild<QDoubleSpinBox*>("weights.strength");
    if (!mode || !radius || !strength || !set_lock(true)) return fail(__LINE__);
    const auto left_index = bones->findText(weight_influence_name(ids[1]));
    if (left_index < 0) return fail(__LINE__);
    bones->setCurrentIndex(left_index);
    mode->setCurrentIndex(static_cast<int>(WeightPaintMode::smooth));
    radius->setValue(1);
    strength->setValue(1);
    pick->setChecked(false);
    scene_.prepare();
    const auto* smooth_item = mesh_item();
    if (!smooth_item) return fail(__LINE__);
    const auto where = camera_.screen(mesh_world(*smooth_item, 2));
    const QPointF center(where.x, where.y);
    QMouseEvent smooth_press(QEvent::MouseButtonPress, center, center, Qt::LeftButton, Qt::LeftButton, {});
    QMouseEvent smooth_release(QEvent::MouseButtonRelease, center, center, Qt::LeftButton, Qt::NoButton, {});
    // Both neighbors have left weight 3/4. A full-strength centered dab gives
    // the third vertex left 3/4 and right 1/4 while keeping its locked zero.
    const std::vector<MeshInfluence> smooth_row{{ids[1], 0.75}, {ids[2], 0.25}, {ids[3], 0}};
    const auto smooth_prior = document().object(owner);
    const auto smooth_revision = document().revision();
    const auto smooth_history = document().history_usage();
    QCoreApplication::sendEvent(this, &smooth_press);
    if (!paint_gesture_ || paint_gesture_->changes.size() != 1 ||
        !paint_gesture_->changes.contains(lock_nearest) || state() != already_clean) return fail(__LINE__);
    const auto smooth_preview = paint_gesture_->changes.at(lock_nearest);
    if (smooth_preview.size() != smooth_row.size() || smooth_preview[2] != smooth_row[2]) return fail(__LINE__);
    // Screen-to-rest inversion may round at the brush center. Keep the
    // expected row independent, then require exact preview/commit agreement.
    for (std::size_t i = 0; i < 2; ++i)
        if (smooth_preview[i].bone != smooth_row[i].bone ||
            std::abs(smooth_preview[i].weight - smooth_row[i].weight) > 1e-12) return fail(__LINE__);
    QCoreApplication::sendEvent(this, &smooth_release);
    auto smoothed = capped;
    smoothed.vertices[2].influences = smooth_preview;
    const auto smooth_owner = document().object(owner);
    if (!effective(smoothed) || document().revision() != smooth_revision + 1 ||
        document().history_usage().undo_entries != smooth_history.undo_entries + 1 ||
        document().object(mesh_id) != mesh_before || document().object(peer) != peer_before ||
        !document().undo() || document().object(owner) != smooth_prior ||
        !document().redo() || document().object(owner) != smooth_owner || !effective(smoothed))
        return fail(__LINE__);

    // Smooth a second vertex with the right influence. Its neighbors now
    // have right weights 0 and 1/4, so smoothing gives right 1/8.
    const auto right_index = bones->findText(weight_influence_name(ids[2]));
    if (right_index < 0) return fail(__LINE__);
    bones->setCurrentIndex(right_index);
    scene_.prepare();
    const auto* second_item = mesh_item();
    if (!second_item) return fail(__LINE__);
    const auto second_screen = camera_.screen(mesh_world(*second_item, 0));
    const QPointF second_center(second_screen.x, second_screen.y);
    QMouseEvent second_press(QEvent::MouseButtonPress, second_center, second_center, Qt::LeftButton, Qt::LeftButton, {});
    QMouseEvent second_release(QEvent::MouseButtonRelease, second_center, second_center, Qt::LeftButton, Qt::NoButton, {});
    const auto second_prior = state();
    QCoreApplication::sendEvent(this, &second_press);
    if (!paint_gesture_ || paint_gesture_->changes.size() != 1 ||
        !paint_gesture_->changes.contains(tie) || state() != second_prior) return fail(__LINE__);
    const auto second_preview = paint_gesture_->changes.at(tie);
    if (second_preview.size() != 3 || second_preview[2] != MeshInfluence{ids[3], 0.25} ||
        second_preview[0].bone != ids[1] || second_preview[1].bone != ids[2] ||
        std::abs(second_preview[0].weight - 0.625) > 1e-12 ||
        std::abs(second_preview[1].weight - 0.125) > 1e-12) return fail(__LINE__);
    QCoreApplication::sendEvent(this, &second_release);
    smoothed.vertices[0].influences = second_preview;
    if (!effective(smoothed) || document().revision() != std::get<1>(second_prior) + 1 ||
        document().history_usage().undo_entries != std::get<3>(second_prior) + 1 ||
        document().object(mesh_id) != mesh_before || document().object(peer) != peer_before)
        return fail(__LINE__);

    dock->close();
    if (!open_project(fixture) || !open_dock(owner) || !set_lock(true)) return fail(__LINE__);
    const auto original_actor = document().object(owner);
    if (!original_actor) return fail(__LINE__);
    auto equivalent = std::get<CharacterDefinition>(original_actor->rig);
    equivalent.mesh_weights[mesh_id] = {inherited.topology_revision, {{tie,
        {{ids[2], 0.125}, {ids[1], 0.125}, {ids[3], 0.25}}}}};
    if (!document().execute(UpdateRig{owner, std::move(equivalent)}) || !click_vertex(0))
        return fail(__LINE__);
    cleanup->setChecked(true);
    prune->setChecked(false);
    limit->setValue(0);
    if (!pending({{tie, inherited.vertices[0].influences}}) ||
        !transact(*apply, owner, inherited, mesh_id, mesh_before) ||
        document().object(owner) != original_actor) return fail(__LINE__);

    Project consumer;
    const auto dependency = consumer.execute(RegisterAsset{"cleanup.dynamo", {}});
    if (!dependency) return fail(__LINE__);
    const auto pin_asset = dependency->created_assets.front();
    const CharacterDefinition pin{.skeleton = ids[0], .external = ExternalRigPin{project.id(), project.revision()}};
    const auto linked = consumer.execute(std::vector<ProjectCommand>{
        CreateObject{"Pinned Cleanup Actor", {}, {}, pin_asset, pin},
        CreateObject{"Pinned Cleanup Peer", {}, {}, pin_asset, pin}});
    if (!linked) return fail(__LINE__);
    const auto pin_owner = linked->created_objects.front(), pin_peer = linked->created_objects.back();
    const auto consumer_path = files.filePath("cleanup-consumer.dynamo");
    const auto open_pinned_batch = [&] {
        if (!open_dock(pin_owner) || !set_lock(true) || !select_batch()) return false;
        cleanup->setChecked(true);
        prune->setChecked(true);
        threshold->setValue(0.25);
        limit->setValue(2);
        return pending(capped_rows);
    };
    dock->close();
    if (!ProjectFormat::save(consumer, path(consumer_path)) || !open_project(consumer_path) ||
        !open_pinned_batch()) return fail(__LINE__);
    const auto changed_source = ProjectFormat::load(path(fixture));
    const auto topology_source = ProjectFormat::load(path(fixture));
    if (!changed_source || !topology_source ||
        !(*changed_source)->execute(RenameObject{mesh_id, "Changed Cleanup Pin"}) ||
        !(*topology_source)->execute(SplitMeshEdge{mesh_id, inherited.topology_revision, tie, rigid}))
        return fail(__LINE__);
    const auto replace_source = [&](const QByteArray& bytes) {
        QSaveFile file(fixture);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    };
    const auto changed_revision = ProjectFormat::encode(**changed_source);
    auto changed_topology = ProjectFormat::encode(**topology_source);
    if (!changed_revision || !changed_topology) return fail(__LINE__);
    // Keep the saved pin identity and document revision while retaining the
    // alternate mesh's authored topology and topology revision.
    const auto restore_stamp = [&](std::string_view prefix, auto value) {
        const auto key = changed_topology->find(prefix);
        if (key == std::string::npos) return false;
        const auto begin = key + prefix.size();
        const auto end = changed_topology->find_first_not_of("0123456789", begin);
        if (end == begin || end == std::string::npos) return false;
        changed_topology->replace(begin, end - begin, std::to_string(value));
        return true;
    };
    const auto original_rig_stamp = project.rig_revision(ids[0]);
    if (!original_rig_stamp || !restore_stamp("\n  \"revision\": ", project.revision()) ||
        !restore_stamp("\n      \"rig_revision\": ", *original_rig_stamp)) return fail(__LINE__);
    const auto same_pin_topology = ProjectFormat::decode(*changed_topology);
    const auto alternate_mesh = same_pin_topology ? (*same_pin_topology)->object(mesh_id) : std::nullopt;
    if (!same_pin_topology || (*same_pin_topology)->id() != project.id() ||
        (*same_pin_topology)->revision() != project.revision() || !alternate_mesh ||
        std::get<MeshDefinition>(alternate_mesh->rig).topology_revision == inherited.topology_revision)
        return fail(__LINE__);
    const std::array<std::pair<const std::string*, QString>, 2> replacements{{
        {&*changed_revision, QStringLiteral("Pinned weight source changed")},
        {&*changed_topology, QStringLiteral("Pinned weight source geometry changed")}}};
    for (const auto& [encoded, diagnostic] : replacements) {
        if (!replace_source(QByteArray::fromStdString(*encoded))) return fail(__LINE__);
        const auto changed_bytes = read_fixture();
        const auto prior = state();
        status->setText(QStringLiteral("Awaiting pinned cleanup result."));
        apply->click();
        const auto rejected_pin = state() == prior && !weight_cleanup_ready() &&
            !apply->isEnabled() && status->text().contains(diagnostic) &&
            read_fixture() == changed_bytes && document().object(pin_owner) == consumer.object(pin_owner) &&
            document().object(pin_peer) == consumer.object(pin_peer);
        if (!replace_source(fixture_bytes) || !rejected_pin || !pending(capped_rows)) return fail(__LINE__);
    }
    const auto pinned_revision = document().revision();
    const auto pinned_history = document().history_usage();
    apply->click();
    const auto pinned_edited = document().object(pin_owner);
    if (!pinned_edited || !effective(capped) ||
        std::get<CharacterDefinition>(pinned_edited->rig).mesh_weights.at(mesh_id).vertices != capped_rows ||
        read_fixture() != fixture_bytes || document().object(mesh_id) ||
        document().object(pin_peer) != consumer.object(pin_peer) || document().revision() != pinned_revision + 1 ||
        document().history_usage().undo_entries != pinned_history.undo_entries + 1 ||
        !document().undo() || document().object(pin_owner) != consumer.object(pin_owner) ||
        !document().redo() || document().object(pin_owner) != pinned_edited || !effective(capped))
        return fail(__LINE__);

    const auto persisted = ProjectFormat::encode(document());
    if (!persisted || !ProjectFormat::save(document(), path(consumer_path))) return fail(__LINE__);
    dock->close();
    if (!open_project(consumer_path) || !open_dock(pin_owner) || !effective(capped) ||
        document().object(pin_owner) != pinned_edited || document().object(pin_peer) != consumer.object(pin_peer) ||
        read_fixture() != fixture_bytes || document().dirty() ||
        document().history_usage().undo_entries != 0 || document().history_usage().redo_entries != 0)
        return fail(__LINE__);
    const auto reopened_bytes = ProjectFormat::encode(document());
    if (!reopened_bytes || *reopened_bytes != *persisted) return fail(__LINE__);

    dock->close();
    if (!open_project(original)) return fail(__LINE__);
    preview_character(original_owner);
    scene_.prepare();
    qInfo("Native PRO-042 multi-row cleanup ownership preview and history verified");
    return true;
#else
    static_cast<void>(window);
    return false;
#endif
}

bool Viewport::exercise_boundary_weld_dock(QWidget& window) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto expect = [](const char* condition, const auto& expected, const auto& actual) {
        if (actual == expected) return true;
        qWarning() << "Boundary weld" << condition << "expected" << expected << "actual" << actual;
        return false;
    };
    const auto succeeded = [](const char* operation, const auto& result) {
        if (result) return true;
        qWarning() << "Boundary weld" << operation << "expected success, actual error"
                   << QString::fromStdString(result.error().detail);
        return false;
    };
    const auto original_path = project_path();
    const auto original_owner = previewed_character();
    QTemporaryDir files(QFileInfo(original_path).absoluteDir().filePath("boundary-weld-XXXXXX"));
    if (!files.isValid()) {
        qWarning() << "Could not create the boundary weld fixture directory:" << files.errorString();
        return false;
    }
    if (!expect("has an action registry", true, input_actions_ != nullptr)) return false;
    if (input_actions_->mode() != input::EditorMode::setup &&
        !expect("enter Setup action dispatched", true, input_actions_->invoke("animation.mode"))) return false;
    if (!expect("fixture mode is Setup", true, input_actions_->mode() == input::EditorMode::setup)) return false;
    const auto native_path = [](const QString& path) {
        const auto bytes = path.toUtf8();
        return std::filesystem::path(std::u8string(bytes.cbegin(), bytes.cend()));
    };
    const auto read = [](const QString& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    const auto master_path = files.filePath("master.dynamo"), consumer_path = files.filePath("consumer.dynamo");
    const render::Image fixture_texture{2, 2, {184, 109, 78, 255, 235, 178, 68, 255,
                                               184, 109, 78, 255, 184, 109, 78, 255}};
    const auto png = render::encode_png(fixture_texture);
    if (png.empty()) {
        qWarning("Could not encode the boundary weld fixture PNG");
        return false;
    }
    QSaveFile texture(files.filePath("weld.png"));
    if (!texture.open(QIODevice::WriteOnly)) {
        qWarning() << "Could not open the boundary weld fixture PNG:" << texture.errorString();
        return false;
    }
    const auto size = static_cast<qint64>(png.size());
    const auto written = texture.write(reinterpret_cast<const char*>(png.data()), size);
    if (written != size) {
        qWarning() << "Boundary weld fixture PNG write" << (written < 0 ? "failed" : "was short")
                   << "expected bytes" << size << "actual bytes" << written << texture.errorString();
        return false;
    }
    if (!texture.commit()) {
        qWarning() << "Could not commit the boundary weld fixture PNG:" << texture.errorString();
        return false;
    }
    Project master;
    const auto image = master.execute(RegisterAsset{"weld.png", {}});
    if (!succeeded("register fixture texture", image)) return false;
    const auto root = rig_transaction_ref(0), bone = rig_transaction_ref(1), mesh = rig_transaction_ref(2);
    const auto slot = rig_transaction_ref(3), sibling_slot = rig_transaction_ref(4), hidden_slot = rig_transaction_ref(5);
    const auto attachment = rig_transaction_ref(6), sibling = rig_transaction_ref(7), hidden = rig_transaction_ref(8);
    const MeshVertexId a{71, 1}, b{71, 2}, c{71, 3}, d{71, 4}, e{71, 5}, f{71, 6};
    MeshDefinition geometry;
    geometry.bones = {{bone, {}}};
    for (const auto point : std::array<Vector2, 6>{{{0, 0}, {22, 0}, {22, 30}, {22, 0}, {44, 0}, {22, 30}}})
        geometry.vertices.push_back({{71, geometry.vertices.size() + 1}, point, {point.x / 44, point.y / 30}, {{bone, 1}}});
    geometry.triangles = {{{72, 1}, {a, b, c}}, {{72, 2}, {d, e, f}}};
    const auto art = image->created_assets.front();
    const auto created = master.execute(std::vector<ProjectCommand>{
        CreateObject{"Weld Master", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Weld Bone", root, {{}, {0, 8}}, {}, BoneDefinition{}},
        CreateObject{"Seam Geometry", root, {}, {}, geometry},
        CreateObject{"Primary Slot", bone, {}, {}, SlotDefinition{0, "primary"}},
        CreateObject{"Sibling Slot", bone, {}, {}, SlotDefinition{1, "sibling"}},
        CreateObject{"Hidden Slot", bone, {}, {}, SlotDefinition{2, "hidden"}},
        CreateObject{"Seam Attachment", slot, {{}, {-66, 0}}, art, MeshAttachmentDefinition{mesh}},
        CreateObject{"Visible Weld Sibling", sibling_slot, {{}, {14, 0}}, art, MeshAttachmentDefinition{mesh}},
        CreateObject{"Inactive Weld Sibling", hidden_slot, {}, art, MeshAttachmentDefinition{mesh}},
        CreateObject{"Default Weld Skin", root, {}, {}, SkinDefinition{true, {{slot, "primary", attachment},
            {sibling_slot, "sibling", sibling}}}},
        CreateObject{"Inactive Weld Skin", root, {}, {}, SkinDefinition{false, {{hidden_slot, "hidden", hidden}}}},
        CreateObject{"Weld Inheritor", {}, {}, {}, CharacterDefinition{.skeleton = root}}});
    if (!succeeded("create master records", created) ||
        !succeeded("save fixture master", ProjectFormat::save(master, native_path(master_path)))) return false;
    const auto& ids = created->created_objects;
    const auto original_mesh = master.object(ids[2]), inheritor = master.object(ids[11]);
    const auto original_bytes = read(master_path);
    Project consumer;
    const auto registered = consumer.execute(RegisterAsset{"master.dynamo", {}});
    if (!succeeded("register master dependency", registered) ||
        !expect("fixture master file is nonempty", true, !original_bytes.isEmpty())) return false;
    const auto dependency = registered->created_assets.front();
    CharacterDefinition pin{.skeleton = ids[0], .external = ExternalRigPin{master.id(), master.revision()}};
    auto sparse = pin;
    sparse.mesh_weights[ids[2]] = {0, {{a, {{ids[1], 1}}}}};
    const auto linked = consumer.execute(std::vector<ProjectCommand>{
        CreateObject{"Old Weld Pin", {}, {}, dependency, pin},
        CreateObject{"Old Weld Sparse Pin", {}, {}, dependency, sparse}});
    if (!succeeded("create consumer records", linked) ||
        !succeeded("save fixture consumer", ProjectFormat::save(consumer, native_path(consumer_path)))) return false;
    const auto pin_id = linked->created_objects[0], sparse_id = linked->created_objects[1];
    const auto directory = native_path(files.path());
    for (const auto id : {pin_id, sparse_id}) {
        if (const auto source = ProjectFormat::load_rig_dependency(consumer, id, directory); !source) {
            qWarning() << "Could not resolve boundary weld fixture pin" << QString::fromStdString(id_string(id))
                       << QString::fromStdString(source.error().detail);
            return false;
        }
    }

    auto* dock = window.findChild<QDockWidget*>("dynamo.viewport-weights");
    if (!expect("found Weights dock", true, dock != nullptr)) return false;
    auto* picking = dock->findChild<QCheckBox*>("weights.select_vertices");
    auto* toggle = dock->findChild<QCheckBox*>("weights.weld");
    auto* mapping = dock->findChild<QPlainTextEdit*>("weights.weld.pairs");
    auto* status = dock->findChild<QPlainTextEdit*>("weights.weld.status");
    auto* preview = dock->findChild<QPushButton*>("weights.weld.preview");
    auto* apply = dock->findChild<QPushButton*>("weights.weld.apply");
    auto* cancel = dock->findChild<QPushButton*>("weights.weld.cancel");
    if (!expect("found vertex picking control", true, picking != nullptr) ||
        !expect("found weld toggle", true, toggle != nullptr) ||
        !expect("found weld pair input", true, mapping != nullptr) ||
        !expect("found weld status", true, status != nullptr) ||
        !expect("found weld Preview button", true, preview != nullptr) ||
        !expect("found weld Apply button", true, apply != nullptr) ||
        !expect("found weld Cancel button", true, cancel != nullptr)) return false;
    const auto invoke = [&](const char* action) { return input_actions_->invoke(action); };
    const auto wait_for = [](auto condition) {
        QElapsedTimer elapsed;
        elapsed.start();
        while (!condition() && elapsed.elapsed() < 700)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        return condition();
    };
    const auto display_id = [](auto id) { return QString::fromStdString(id_string(ObjectId{id.scope, id.sequence})); };
    const auto pairs = display_id(b) + " = " + display_id(d) + '\n' + display_id(c) + " = " + display_id(f);
    const auto activate = [&](const char* checkpoint, ObjectId owner) {
        toggle->setChecked(false);
        preview_character(owner);
        scene_.prepare();
        select_object(ids[6]);
        if (!expect(checkpoint, true, invoke("mesh.show_weights")) ||
            !expect("active Weights attachment ID", display_id(ids[6]), display_id(mesh_attachment_))) return false;
        toggle->setChecked(true);
        if (!wait_for([&] {
            return dock->isVisible() && preview->isVisible() && preview->isEnabled() &&
                input_actions_->available("mesh.preview_boundary_weld");
        })) {
            qWarning() << "Boundary weld" << checkpoint
                       << "expected visible dock, visible and enabled Preview, available action. Actual"
                       << dock->isVisible() << preview->isVisible() << preview->isEnabled()
                       << input_actions_->available("mesh.preview_boundary_weld") << "status" << status->toPlainText();
            return false;
        }
        camera_.viewport = {static_cast<double>(width()), static_cast<double>(height())};
        camera_.frame({{-82, -18}, {79, 60}});
        framed_ = true;
        mapping->setPlainText(pairs);
        return true;
    };
    const auto state = [&] {
        const auto history = document().history_usage();
        return std::tuple{ProjectFormat::encode(document()), document().dirty(), history.undo_entries, history.redo_entries};
    };
    const auto same_bytes = [](const char* checkpoint, std::string_view expected, std::string_view actual) {
        if (actual == expected) return true;
        const auto [left, right] = std::ranges::mismatch(expected, actual);
        const auto byte = [](auto at, auto end) { return at == end ? -1 : static_cast<int>(static_cast<unsigned char>(*at)); };
        qWarning() << "Boundary weld" << checkpoint << "serialized bytes first differ at offset" << (left - expected.begin())
                   << "expected byte/length" << byte(left, expected.end()) << expected.size()
                   << "actual byte/length" << byte(right, actual.end()) << actual.size() << "(-1 means end of file)";
        return false;
    };
    const auto unchanged = [&](const char* checkpoint, const auto& expected_state) {
        const auto& [expected_bytes, expected_dirty, expected_undo, expected_redo] = expected_state;
        const auto [actual_bytes, actual_dirty, actual_undo, actual_redo] = state();
        if (!succeeded("encode expected document state", expected_bytes) ||
            !succeeded("encode current document state", actual_bytes)) return false;
        if (expected_dirty != actual_dirty || expected_undo != actual_undo || expected_redo != actual_redo) {
            qWarning() << "Boundary weld" << checkpoint << "expected dirty/undo/redo"
                       << expected_dirty << expected_undo << expected_redo << "actual"
                       << actual_dirty << actual_undo << actual_redo;
            return false;
        }
        return same_bytes(checkpoint, *expected_bytes, *actual_bytes);
    };
    const auto stage = [&](const char* checkpoint, bool should_stage = true) {
        preview->click();
        const auto ready = boundary_weld_ready();
        const auto apply_enabled = apply->isEnabled();
        const auto cancel_enabled = cancel->isEnabled();
        if (ready == should_stage && apply_enabled == should_stage && cancel_enabled == should_stage) return true;
        qWarning() << "Boundary weld" << checkpoint << "expected readiness/Apply enabled/Cancel enabled all" << should_stage
                   << "actual readiness/Apply enabled/Cancel enabled" << ready << apply_enabled << cancel_enabled
                   << "status" << status->toPlainText();
        return false;
    };
    const auto cleared = [&](const char* checkpoint) {
        if (wait_for([&] { return !boundary_weld_ && !apply->isEnabled(); })) return true;
        qWarning() << "Boundary weld" << checkpoint << "expected no staged weld and disabled Apply"
                   << "actual staged weld/Apply enabled" << boundary_weld_.has_value() << apply->isEnabled()
                   << "status" << status->toPlainText();
        return false;
    };
    const auto select_vertex = [&](std::uint32_t index) {
        picking->setChecked(true);
        scene_.prepare();
        const auto* item = mesh_item();
        if (!expect("vertex picking has a mesh item", true, item != nullptr)) return false;
        if (index >= item->mesh->vertices.size()) {
            qWarning() << "Boundary weld vertex picking expected index" << index << "within the actual vertex count"
                       << item->mesh->vertices.size();
            return false;
        }
        const auto screen = camera_.screen(mesh_world(*item, index));
        const QPointF at(screen.x, screen.y);
        QMouseEvent down(QEvent::MouseButtonPress, at, at, Qt::LeftButton, Qt::LeftButton, {});
        QMouseEvent up(QEvent::MouseButtonRelease, at, at, Qt::LeftButton, {}, {});
        QCoreApplication::sendEvent(this, &down);
        QCoreApplication::sendEvent(this, &up);
        if (mesh_selection_.size() == 1 && mesh_selection_.contains({index, index, index})) return true;
        qWarning() << "Boundary weld expected a single selected vertex" << index
                   << "actual selection size" << mesh_selection_.size();
        for (const auto& element : mesh_selection_)
            qWarning() << "Boundary weld selected element" << element[0] << element[1] << element[2];
        return false;
    };
    if (!expect("open pinned consumer", true, open_project(consumer_path)) || !activate("activate pinned consumer", pin_id))
        return false;
    const auto before_pin = state();
    if (!stage("pinned preview denied", false)) return false;
    if (!status->toPlainText().contains("pinned previews")) {
        qWarning() << "Boundary weld expected pinned previews refusal, actual status" << status->toPlainText();
        return false;
    }
    if (!unchanged("pinned preview document", before_pin) ||
        !same_bytes("pinned preview master file", original_bytes.toStdString(), read(master_path).toStdString()) ||
        !expect("open master after pinned refusal", true, open_project(master_path)) ||
        !activate("activate master after pinned refusal", {})) return false;
    const auto* host = qobject_cast<QMainWindow*>(&window);
    auto* container = host ? host->findChild<QWidget*>("dynamo.viewport") : nullptr;
    if (!expect("found viewport container", true, container != nullptr)) return false;
    const auto minimum = container->minimumSize(), maximum = container->maximumSize();
    const auto capture_size = container->size();
    // Compare the same framebuffer coordinates while dock contents and layouts change.
    container->setFixedSize(capture_size);
    const auto restore_container = qScopeGuard([container, minimum, maximum] {
        container->setMinimumSize(minimum);
        container->setMaximumSize(maximum);
    });
    const auto before = state();

    const auto rgba = [](const render::Image& image, int x, int y) {
        const auto offset = (static_cast<std::size_t>(y) * image.width + static_cast<std::size_t>(x)) * 4;
        return std::array<int, 4>{image.rgba[offset], image.rgba[offset + 1], image.rgba[offset + 2], image.rgba[offset + 3]};
    };
    const auto image_size = [](const render::Image& image) {
        return QSize(static_cast<int>(image.width), static_cast<int>(image.height));
    };
    const auto log_pixel = [](const char* checkpoint, int x, int y, const auto& expected, const auto& actual) {
        qWarning() << "Boundary weld" << checkpoint << "pixel" << QPoint(x, y) << "expected RGBA"
                   << expected[0] << expected[1] << expected[2] << expected[3] << "actual RGBA"
                   << actual[0] << actual[1] << actual[2] << actual[3];
    };
    const auto has_fixture_texture = [&](const char* checkpoint) {
        scene_.prepare();
        const auto* item = mesh_item();
        if (!expect(checkpoint, true, item != nullptr) ||
            !expect("textured fixture attachment ID", display_id(ids[6]), display_id(item->id))) return false;
        const auto loaded = scene_.images.find(item->texture);
        if (!expect("fixture texture loaded", true, loaded != scene_.images.end() && loaded->second != nullptr)) return false;
        const auto& image = *loaded->second;
        if (!expect("fixture texture dimensions", image_size(fixture_texture), image_size(image)) ||
            !expect("fixture texture RGBA byte count", fixture_texture.rgba.size(), image.rgba.size())) return false;
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 2; ++x) {
                const auto expected = rgba(fixture_texture, x, y), actual = rgba(image, x, y);
                if (actual != expected) {
                    log_pixel(checkpoint, x, y, expected, actual);
                    return false;
                }
            }
        return true;
    };
    const auto capture_pixels = [&](const char* checkpoint, bool hide_weight_indicators = true)
        -> std::shared_ptr<const render::Image> {
        if (!expect(checkpoint, capture_size, this->size())) return {};
        const auto scale = devicePixelRatio();
        const auto camera = camera_;
        // The selection outline follows mesh connectivity and loses the internal seam after welding.
        // Keep the Weights tool active so the dedicated weld preview markers still draw.
        const QScopedValueRollback hide_outlines(overlays_, false);
        const QScopedValueRollback hide_wire(wire_, false);
        const QScopedValueRollback hide_indicators(hide_weight_indicators_for_weld_capture_, hide_weight_indicators);
        const auto path = files.filePath(QString::fromLatin1(checkpoint) + ".png");
        QEventLoop loop;
        const auto completed = std::make_shared<std::optional<bool>>();
        capture(path, [guard = QPointer(&loop), completed](bool ok) {
            *completed = ok;
            if (guard) guard->quit();
        });
        QTimer::singleShot(2000, &loop, &QEventLoop::quit);
        if (!completed->has_value()) loop.exec();
        if (!completed->has_value()) {
            qWarning() << "Boundary weld framebuffer capture timed out after 2000 ms" << checkpoint;
            return {};
        }
        if (!completed->value()) {
            qWarning() << "Boundary weld framebuffer capture callback returned false" << checkpoint;
            return {};
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            qWarning() << "Boundary weld framebuffer PNG read failed opening" << checkpoint << file.errorString();
            return {};
        }
        const auto bytes = file.readAll();
        if (file.error() != QFileDevice::NoError) {
            qWarning() << "Boundary weld framebuffer PNG read failed" << checkpoint << file.errorString();
            return {};
        }
        const auto decoded = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                                 static_cast<std::size_t>(bytes.size())});
        if (!decoded) qWarning() << "Boundary weld framebuffer PNG decode failed" << checkpoint
                                 << "bytes read" << bytes.size();
        else if (!expect(checkpoint, capture_size * scale, image_size(*decoded)) ||
                 !expect(checkpoint, scale, devicePixelRatio()) ||
                 camera.viewport != camera_.viewport || camera.center != camera_.center ||
                 camera.zoom != camera_.zoom || camera.flipped_x != camera_.flipped_x) {
            qWarning() << "Boundary weld framebuffer coordinates changed during capture" << checkpoint;
            return {};
        }
        return decoded;
    };
    const auto compare_pixels = [&](const char* checkpoint, const auto& left, const auto& right,
                                    Vector2 low, Vector2 high, bool should_differ = false) {
        if (!expect(checkpoint, true, left != nullptr && right != nullptr)) return false;
        if (!expect(checkpoint, image_size(*left), image_size(*right))) return false;
        const auto top = camera_.screen({low.x, high.y}) * devicePixelRatio();
        const auto bottom = camera_.screen({high.x, low.y}) * devicePixelRatio();
        if (top.x < 0 || top.y < 0 || bottom.x >= left->width || bottom.y >= left->height) {
            qWarning() << "Boundary weld" << checkpoint << "expected region within framebuffer"
                       << image_size(*left) << "actual corners"
                       << QPointF(top.x, top.y) << QPointF(bottom.x, bottom.y);
            return false;
        }
        for (int y = static_cast<int>(top.y); y < static_cast<int>(bottom.y); ++y)
            for (int x = static_cast<int>(top.x); x < static_cast<int>(bottom.x); ++x) {
                const auto expected = rgba(*left, x, y), actual = rgba(*right, x, y);
                if (expected == actual) continue;
                if (should_differ) return true;
                log_pixel(checkpoint, x, y, expected, actual);
                return false;
            }
        if (should_differ) qWarning() << "Boundary weld" << checkpoint << "expected changed pixels, actual region identical";
        return !should_differ;
    };
    if (!has_fixture_texture("baseline fixture texture")) return false;
    const auto* baseline_item = mesh_item();
    if (!expect("baseline vertex count", geometry.vertices.size(), baseline_item->mesh->vertices.size())) return false;
    const auto sibling_item = std::ranges::find(scene_.items, ids[7], &render::Item::id);
    if (!expect("baseline sibling has fixture geometry", true,
                sibling_item != scene_.items.end() && sibling_item->mesh &&
                    sibling_item->mesh->vertices.size() == geometry.vertices.size())) return false;
    const auto texture_probe = [&](const render::Item& item) {
        // Inside face d-e-f at UV (0.825, 0.15), in the flat gold texel and away from the seam markers.
        return mesh_world(item, 3) * 0.2 + mesh_world(item, 4) * 0.65 + mesh_world(item, 5) * 0.15;
    };
    const auto primary_texture_point = texture_probe(*baseline_item);
    const auto sibling_texture_point = texture_probe(*sibling_item);
    const auto has_visible_texture = [&](const char* checkpoint, const render::Image& image, Vector2 point) {
        const auto pixel = camera_.screen(point) * devicePixelRatio();
        if (pixel.x < 0 || pixel.y < 0 || pixel.x >= image.width || pixel.y >= image.height) {
            qWarning() << "Boundary weld" << checkpoint << "expected texture probe within" << image_size(image)
                       << "actual coordinate" << QPointF(pixel.x, pixel.y);
            return false;
        }
        const int x = static_cast<int>(pixel.x), y = static_cast<int>(pixel.y);
        const auto expected = rgba(fixture_texture, 1, 0), actual = rgba(image, x, y);
        if (actual == expected) return true;
        log_pixel(checkpoint, x, y, expected, actual);
        return false;
    };
    const auto indicator_vertex = mesh_world(*baseline_item, 0);
    // The designated seam endpoints are vertices b and c in the fixture's vertex order.
    const auto lower_seam = mesh_world(*baseline_item, 1), upper_seam = mesh_world(*baseline_item, 2);
    const auto lower_retired = mesh_world(*baseline_item, 3), upper_retired = mesh_world(*baseline_item, 5);
    const auto seam_center = (lower_seam + upper_seam) * 0.5;
    const auto seam_low = seam_center - Vector2{4, 1.5}, seam_high = seam_center + Vector2{4, 1.5};
    // The left arcs at vertex a lie outside the texture and away from the weld markers.
    const auto unit = 1 / camera_.zoom;
    const auto indicator_low = indicator_vertex + Vector2{-5, -5} * unit;
    const auto indicator_high = indicator_vertex + Vector2{-1, 5} * unit;
    constexpr Vector2 sibling_low{7, 2}, sibling_high{65, 45};
    const auto indicator_selected = [&] {
        return mesh_selection_.size() == 1 && mesh_selection_.contains({0, 0, 0});
    };
    if (!select_vertex(0)) return false;
    std::shared_ptr<const render::Image> baseline;
    {
        baseline = capture_pixels("baseline");
        if (!baseline) return false;
        const auto ordinary = capture_pixels("ordinary weight indicators", false);
        if (!compare_pixels("ordinary indicator control", baseline, ordinary, indicator_low, indicator_high, true))
            return false;
        const auto scale = devicePixelRatio();
        const auto center = camera_.screen(indicator_vertex) * scale;
        const auto top = camera_.screen({indicator_low.x, indicator_high.y}) * scale;
        const auto bottom = camera_.screen({indicator_high.x, indicator_low.y}) * scale;
        bool influence_visible = false, selection_visible = false;
        for (int y = static_cast<int>(top.y); y < static_cast<int>(bottom.y); ++y)
            for (int x = static_cast<int>(top.x); x < static_cast<int>(bottom.x); ++x) {
                if (rgba(*ordinary, x, y) == rgba(*baseline, x, y)) continue;
                // The 1 px strokes centered at 2.5 and 4 px leave a gap at 3.25 px.
                const auto radius = std::hypot(x + 0.5 - center.x, y + 0.5 - center.y) / scale;
                if (radius < 3.25) influence_visible = true;
                else selection_visible = true;
            }
        if (!expect("ordinary influence ring visible in control only", true, influence_visible) ||
            !expect("ordinary selection ring visible in control only", true, selection_visible)) return false;
    }
    const auto capture_clean_pixels = [&](const char* checkpoint) -> std::shared_ptr<const render::Image> {
        const auto image = capture_pixels(checkpoint);
        if (!image) return {};
        if (!compare_pixels("ordinary indicator region", baseline, image, indicator_low, indicator_high)) {
            qWarning() << "Boundary weld ordinary indicator check failed in capture" << checkpoint;
            return {};
        }
        return image;
    };
    const auto has_seam_coverage = [&](const char* checkpoint, const auto& image) {
        if (!expect(checkpoint, true, image != nullptr)) return false;
        // At v = 0.8 both triangle interiors sample the flat bottom row, even with linear filtering.
        const auto center = lower_seam + (upper_seam - lower_seam) * 0.8;
        const auto scale = devicePixelRatio();
        const auto left = camera_.screen(center - Vector2{2, 0}) * scale;
        const auto seam = camera_.screen(center) * scale;
        const auto right = camera_.screen(center + Vector2{2, 0}) * scale;
        if (left.x < 0 || right.x >= image->width || seam.y < 0 || seam.y >= image->height) {
            qWarning() << "Boundary weld" << checkpoint << "expected seam strip within" << image_size(*image)
                       << "actual endpoints" << QPointF(left.x, left.y) << QPointF(right.x, right.y);
            return false;
        }
        const int first = static_cast<int>(left.x), last = static_cast<int>(right.x);
        const int seam_column = static_cast<int>(seam.x), y = static_cast<int>(seam.y);
        if (first >= seam_column || seam_column >= last) {
            qWarning() << "Boundary weld" << checkpoint << "expected pixels on both sides of the seam"
                       << "actual first/seam/last columns" << first << seam_column << last;
            return false;
        }
        const auto expected = rgba(fixture_texture, 0, 1);
        for (int x = first; x <= last; ++x) {
            const auto actual = rgba(*image, x, y);
            if (actual == expected) continue;
            log_pixel(checkpoint, x, y, expected, actual);
            return false;
        }
        return true;
    };
    if (!has_seam_coverage("baseline seam coverage", baseline) ||
        !has_visible_texture("baseline primary texture", *baseline, primary_texture_point) ||
        !has_visible_texture("baseline sibling texture", *baseline, sibling_texture_point)) return false;
    if (!stage("initial master preview") || !unchanged("initial master preview", before)) return false;
    const auto disclosure = status->toPlainText();
    for (const auto* expected : {"Weld Master", "Seam Attachment", "Seam Geometry", "Visible Weld Sibling",
                                 "Inactive Weld Sibling", "Weld Inheritor", "resolving the rig on reopen", "later refresh"}) {
        if (disclosure.contains(expected)) continue;
        qWarning() << "Boundary weld disclosure expected to contain" << expected << "actual" << disclosure;
        return false;
    }
    if (!expect("preview capture starts with selected vertex a", true, indicator_selected()) ||
        !expect("preview capture starts with a ready weld", true, boundary_weld_ready())) return false;
    const auto staged = capture_clean_pixels("preview");
    if (!staged || !expect("preview capture retained selected vertex a", true, indicator_selected()) ||
        !expect("preview capture retained a ready weld", true, boundary_weld_ready()) ||
        !has_visible_texture("preview primary texture", *staged, primary_texture_point) ||
        !has_visible_texture("preview sibling texture", *staged, sibling_texture_point) ||
        !compare_pixels("primary preview", baseline, staged, {-52, 2}, {-35, 45}, true) ||
        !compare_pixels("unaffected sibling", baseline, staged, sibling_low, sibling_high)) return false;
    const auto has_marker = [&](const char* checkpoint, Vector2 endpoint, int radius, bool survivor) {
        // Sample the right arc of each ring, away from the turquoise connector.
        const auto center = (camera_.screen(endpoint) + Vector2{static_cast<double>(radius), 0}) * devicePixelRatio();
        if (center.x < 0 || center.x >= staged->width || center.y < 0 || center.y >= staged->height) {
            qWarning() << "Boundary weld" << checkpoint << "expected marker probe within"
                       << image_size(*staged) << "actual coordinate" << QPointF(center.x, center.y);
            return false;
        }
        const int x = static_cast<int>(center.x), y = static_cast<int>(center.y);
        const auto pixel = rgba(*staged, x, y), rest = rgba(*baseline, x, y);
        const auto [red, green, blue, alpha] = pixel;
        // Channel ordering survives the conversion from linear render colors to sRGB capture bytes.
        const bool color = survivor ? green > blue && blue > red : red == 255 && red > green && green > blue;
        if (pixel != rest && color && alpha == 255) return true;
        qWarning() << "Boundary weld" << checkpoint << "expected changed opaque" << (survivor ? "turquoise" : "amber")
                   << "marker at" << QPoint(x, y) << "baseline RGBA" << rest[0] << rest[1] << rest[2] << rest[3]
                   << "actual preview RGBA" << red << green << blue << alpha;
        return false;
    };
    if (!has_marker("lower survivor marker", lower_seam, 5, true) ||
        !has_marker("upper survivor marker", upper_seam, 5, true) ||
        !has_marker("lower retired marker", lower_retired, 9, false) ||
        !has_marker("upper retired marker", upper_retired, 9, false)) return false;

    cancel->click();
    if (!cleared("Cancel button") || !unchanged("Cancel button document", before) ||
        !compare_pixels("cancelled preview", baseline, capture_clean_pixels("cancelled"), {-52, 2}, {-35, 45}) ||
        !stage("restage after Cancel")) return false;
    QFocusEvent lost(QEvent::FocusOut, Qt::OtherFocusReason);
    QCoreApplication::sendEvent(this, &lost);
    if (!cleared("focus loss") || !unchanged("focus loss document", before) || !stage("restage after focus loss"))
        return false;
    mapping->setFocus();
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(mapping, &escape);
    if (!cleared("dock Escape") || !unchanged("dock Escape document", before) || !stage("restage after dock Escape"))
        return false;
    preview_character(ids[11]);
    if (!cleared("preview owner switch") || !unchanged("owner switch document", before) ||
        !activate("activate linked owner", ids[11]) || !stage("linked owner Preview denied", false) ||
        !activate("return to master owner", {}) || !stage("restage after owner switch")) return false;
    const auto apply_rejected = [&](const char* checkpoint) {
        if (!invoke("mesh.apply_boundary_weld")) return true;
        qWarning() << "Boundary weld" << checkpoint << "expected Apply rejection, actual action dispatched"
                   << "status" << status->toPlainText();
        return false;
    };
    if (!succeeded("rename weld inheritor", document().execute(RenameObject{ids[11], "Changed Weld Inheritor"})))
        return false;
    const auto changed = state();
    if (!apply_rejected("stale inheritor Apply") || !cleared("stale inheritor") ||
        !unchanged("stale inheritor rejection document", changed) ||
        !expect("open master after stale inheritor rejection", true, open_project(master_path)) ||
        !activate("activate master after stale inheritor rejection", {}) || !stage("restage after stale inheritor"))
        return false;
    if (!expect("enter Animate action dispatched", true, invoke("animation.mode")) ||
        !expect("Animate Preview denied", false, invoke("mesh.preview_boundary_weld")) ||
        !apply_rejected("Animate Apply") ||
        !expect("Animate has staged weld", false, boundary_weld_.has_value()) ||
        !unchanged("Animate rejection document", before) ||
        !expect("return to Setup action dispatched", true, invoke("animation.mode")) ||
        !activate("activate master after Animate", {}) || !stage("restage after Animate")) return false;
    if (!succeeded("split weld mesh edge", document().execute(SplitMeshEdge{ids[2], 0, a, b}))) return false;
    const auto split = state();
    if (!apply_rejected("stale topology Apply") || !cleared("stale topology") ||
        !unchanged("stale topology rejection document", split) ||
        !expect("open master after stale topology rejection", true, open_project(master_path)) ||
        !activate("activate master after stale topology rejection", {}) || !stage("restage after stale topology") ||
        !expect("replace master during Preview", true, open_project(master_path)) || !cleared("document replacement") ||
        !activate("activate replacement master", {}) || !select_vertex(0) || !stage("stage with first vertex selected"))
        return false;
    if (!select_vertex(4) || !cleared("vertex selection change") || !unchanged("selection change document", before) ||
        !stage("restage after selection change")) return false;

    const auto serialized_record = [&](const QByteArray& bytes, ObjectId id) -> QJsonValue {
        const auto records = QJsonDocument::fromJson(bytes).object().value("objects").toArray();
        for (const auto record : records)
            if (record.toObject().value("id").toString() == display_id(id)) return record;
        return QJsonValue::Undefined;
    };
    const auto report_difference = [](const auto& recurse, const char* checkpoint, const QString& path,
                                      const QJsonValue& expected, const QJsonValue& actual) -> bool {
        if (expected == actual) return false;
        if (expected.isObject() && actual.isObject()) {
            const auto left = expected.toObject(), right = actual.toObject();
            for (auto field = left.constBegin(); field != left.constEnd(); ++field)
                if (recurse(recurse, checkpoint, path + '/' + field.key(), field.value(), right.value(field.key())))
                    return true;
            for (auto field = right.constBegin(); field != right.constEnd(); ++field)
                if (recurse(recurse, checkpoint, path + '/' + field.key(), left.value(field.key()), field.value()))
                    return true;
        }
        if (expected.isArray() && actual.isArray()) {
            const auto left = expected.toArray(), right = actual.toArray();
            for (qsizetype i = 0; i < std::max(left.size(), right.size()); ++i)
                if (recurse(recurse, checkpoint, path + '/' + QString::number(i), left.at(i), right.at(i))) return true;
        }
        qWarning() << "Boundary weld" << checkpoint << "first differing field" << path
                   << "expected" << expected << "actual" << actual;
        return true;
    };
    const auto record_matches = [&](const char* checkpoint, const auto& expected, const QJsonValue& reference) {
        const auto actual = document().object(expected->id);
        if (actual == expected) return true;
        const auto bytes = ProjectFormat::encode(document());
        if (succeeded("encode document for record mismatch", bytes) &&
            !report_difference(report_difference, checkpoint, display_id(expected->id), reference,
                               serialized_record(QByteArray::fromStdString(*bytes), expected->id))) {
            qWarning() << "Boundary weld" << checkpoint << "expected exact record" << display_id(expected->id)
                       << "actual record differs despite identical serialized fields";
        }
        return false;
    };
    if (!expect("original master mesh exists", true, original_mesh.has_value())) return false;
    if (!expect("original inheritor exists", true, inheritor.has_value())) return false;
    auto expected = original_mesh;
    auto& expected_geometry = std::get<MeshDefinition>(expected->rig);
    expected_geometry.vertices.erase(expected_geometry.vertices.begin() + 5);
    expected_geometry.vertices.erase(expected_geometry.vertices.begin() + 3);
    expected_geometry.triangles[1].vertices = {b, e, c};
    expected_geometry.topology_revision = master.revision() + 1;
    // Mirror the expected topology in the diagnostic reference. Record equality remains the assertion.
    const auto original_mesh_json = serialized_record(original_bytes, ids[2]);
    auto welded_mesh_json = original_mesh_json.toObject();
    auto rig_json = welded_mesh_json.value("rig").toObject();
    auto vertices_json = rig_json.value("vertices").toArray();
    auto triangles_json = rig_json.value("triangles").toArray();
    vertices_json.removeAt(5);
    vertices_json.removeAt(3);
    auto face_json = triangles_json.at(1).toObject();
    QJsonArray corners;
    for (const auto id : expected_geometry.triangles[1].vertices) corners.append(display_id(id));
    face_json["vertices"] = corners;
    triangles_json.replace(1, face_json);
    rig_json["vertices"] = vertices_json;
    rig_json["triangles"] = triangles_json;
    rig_json["topology_revision"] = static_cast<qint64>(expected_geometry.topology_revision);
    welded_mesh_json["rig"] = rig_json;
    apply->click();
    const auto welded = document().object(ids[2]);
    if (!expect("Apply status", QStringLiteral("Boundary weld applied."), status->toPlainText())) return false;
    if (!record_matches("Apply mesh", expected, welded_mesh_json) ||
        !record_matches("Apply inheritor", inheritor, serialized_record(original_bytes, ids[11]))) return false;
    if (!expect("Apply undo entries", std::size_t{1}, document().history_usage().undo_entries) ||
        !expect("Apply selection size", std::size_t{0}, mesh_selection_.size()) || !cleared("Apply")) return false;
    if (!has_fixture_texture("applied fixture texture")) return false;
    const auto applied = capture_clean_pixels("applied");
    if (!has_seam_coverage("applied seam coverage", applied) ||
        !compare_pixels("applied seam", baseline, applied, seam_low, seam_high) ||
        !compare_pixels("applied interior", baseline, applied, {-40, 13}, {-32, 16}) ||
        !compare_pixels("applied sibling", baseline, applied, sibling_low, sibling_high)) return false;
    if (!expect("Undo action dispatched", true, invoke("history.undo")) ||
        !record_matches("Undo mesh", original_mesh, original_mesh_json)) return false;
    const auto undone = capture_clean_pixels("undone");
    if (!has_seam_coverage("Undo seam coverage", undone) ||
        !compare_pixels("Undo seam", baseline, undone, seam_low, seam_high) ||
        !compare_pixels("Undo primary attachment", baseline, undone, {-52, 2}, {-35, 45}) ||
        !compare_pixels("Undo sibling", baseline, undone, sibling_low, sibling_high)) return false;
    if (!expect("Redo action dispatched", true, invoke("history.redo")) ||
        !record_matches("Redo mesh", welded, welded_mesh_json)) return false;
    const auto redone = capture_clean_pixels("redone");
    if (!has_seam_coverage("Redo seam coverage", redone) ||
        !compare_pixels("Redo seam", baseline, redone, seam_low, seam_high) ||
        !compare_pixels("Redo interior", baseline, redone, {-40, 13}, {-32, 16}) ||
        !compare_pixels("Redo sibling", baseline, redone, sibling_low, sibling_high) ||
        !expect("save welded master", true, save_project(master_path))) return false;
    const auto saved = read(master_path);
    if (!expect("saved welded master is nonempty", true, !saved.isEmpty()) ||
        !expect("reopen welded master", true, open_project(master_path)) ||
        !activate("activate reopened welded master", {}) ||
        !record_matches("reopened mesh", welded, welded_mesh_json)) return false;
    const auto reopened_bytes = ProjectFormat::encode(document());
    if (!succeeded("encode reopened master", reopened_bytes) ||
        !same_bytes("reopened master file", saved.toStdString(), *reopened_bytes) ||
        !expect("reopened master dirty", false, document().dirty()) ||
        !has_fixture_texture("reopened fixture texture")) return false;
    const auto reopened_frame = capture_clean_pixels("reopened");
    if (!has_seam_coverage("reopened seam coverage", reopened_frame) ||
        !compare_pixels("reopened seam", baseline, reopened_frame, seam_low, seam_high) ||
        !compare_pixels("reopened sibling", baseline, reopened_frame, sibling_low, sibling_high) ||
        !compare_pixels("reopened attachments", applied, reopened_frame, {-72, 2}, {65, 45})) return false;
    const auto reopened = ProjectFormat::load(native_path(consumer_path));
    if (!succeeded("reopen pinned consumer", reopened)) return false;
    const auto pinned_bytes = ProjectFormat::encode(**reopened);
    if (!succeeded("encode pinned consumer before resolution", pinned_bytes)) return false;
    const auto old_pin = ProjectFormat::load_rig_dependency(**reopened, pin_id, directory);
    const auto refresh = ProjectFormat::refresh_rig_dependency(**reopened, sparse_id, directory);
    const auto outcome = [](const auto& result) {
        return result ? QStringLiteral("<success>") : QString::fromStdString(result.error().detail);
    };
    if (!expect("old external pin resolution", QStringLiteral("Missing or incompatible external rig snapshot"),
                outcome(old_pin))) return false;
    if (refresh || refresh.error().detail.find("topology revision") == std::string::npos) {
        qWarning() << "Boundary weld sparse pin refresh expected error containing topology revision, actual" << outcome(refresh);
        return false;
    }
    const auto after_pin = ProjectFormat::encode(**reopened);
    if (!succeeded("encode pinned consumer after refresh rejection", after_pin) ||
        !same_bytes("rejected pin refresh document", *pinned_bytes, *after_pin) ||
        !expect("pinned consumer dirty", false, (*reopened)->dirty()) ||
        !expect("pinned consumer undo entries", std::size_t{0}, (*reopened)->history_usage().undo_entries) ||
        !expect("pinned consumer redo entries", std::size_t{0}, (*reopened)->history_usage().redo_entries)) return false;
    toggle->setChecked(false);
    dock->close();
    if (!expect("restore original project after fixture", true, open_project(original_path))) return false;
    preview_character(original_owner);
    scene_.prepare();
    qInfo("Native boundary weld dock markers cancellation history reopen and external pins verified");
    return true;
#else
    static_cast<void>(window);
    return false;
#endif
}

} // namespace foundation
