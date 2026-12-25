#include "viewport.hpp"
#include "../application/animation_panel.hpp"
#include "../application/menu_organizer.hpp"
#include "../application/openraster.hpp"
#include <QImage>
#include "offline_render.hpp"
#include "surface.hpp"
#include <QApplication>
#include <QMenu>
#include <QInputDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <limits>
#include <ranges>

#include "renderer/png.hpp"
#include "foundation/animation.hpp"
#ifdef FOUNDATION_VIEWPORT_FORMAT
#include "foundation/project_format.hpp"
#endif
#include <QDebug>
#include <QEvent>
#include <QEventLoop>
#include <QPointer>
#include <QTemporaryDir>
#include <QDir>
#include <thread>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLocale>
#include <QMimeData>
#include <QMouseEvent>
#include <QUrl>
#include <QPlatformSurfaceEvent>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cstdint>
#include <utility>

namespace foundation {

bool Viewport::prepare_batch_export(Vector2 center, double zoom, int width, int height) {
    renderer_ = make_offscreen_renderer();
    camera_ = {center, {static_cast<double>(width), static_cast<double>(height)}, zoom, false};
    return static_cast<bool>(renderer_);
}

QString Viewport::export_openraster(const QString& destination, ObjectId clip, int width, int height,
                                   int fps, int index) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    if (!renderer_ || renderer_->capture_pending()) return "The renderer is unavailable or busy.";
    if (width < 1 || height < 1 || width > 4096 || height > 4096 || fps < 1 || fps > 240 ||
        index < 0 || (!clip && index != 0)) return "Invalid frame or resolution.";
    const QFileInfo target(destination);
    if (target.suffix().compare("ora", Qt::CaseInsensitive) != 0 || target.exists() || target.isSymLink())
        return "Choose a new OpenRaster (.ora) file.";
    const auto snapshot = ProjectFormat::encode(document());
    if (!snapshot) return QString::fromStdString(snapshot.error().detail);
    auto frozen = ProjectFormat::decode(*snapshot);
    if (!frozen) return QString::fromStdString(frozen.error().detail);
    ViewportScene scene(std::move(*frozen), project_path());
    if (clip) {
        const auto compiled = compile_animation(*scene.document(), clip);
        if (!compiled) return QString::fromStdString(compiled.error().detail);
        const auto tick = static_cast<AnimationTick>(index) * animation_ticks_per_second / fps;
        if (tick > (*compiled)->clip().duration) return "The frame is outside the clip.";
        scene.animate_clip(*compiled, tick);
    }
    scene.prepare();
    if (!scene.animation_error().isEmpty()) return scene.animation_error();
    auto camera = camera_;
    camera.zoom *= std::min(width / std::max(1.0, camera.viewport.x),
                            height / std::max(1.0, camera.viewport.y));
    camera.viewport = {static_cast<double>(width), static_cast<double>(height)};
    render::Geometry geometry;
    const auto render_frame = [&](std::span<const render::Item> items) {
        geometry.rebuild(items);
        return offline_frame(*renderer_, geometry, camera, scene.images,
                             static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), {});
    };
    if (std::ranges::any_of(scene.items, [](const auto& item) {
            return item.visible && item.blend != render::Blend::normal;
        })) return "OpenRaster export currently requires Normal blending on all visible attachments.";
    if (scene.items.size() > 256) return "The frame exceeds the OpenRaster layer limit.";
    const auto merged = render_frame(scene.items);
    if (!merged) return "Cannot render the merged frame.";
    const auto png_bytes = [](const render::Image& image) {
        const auto png = render::encode_png(image);
        return QByteArray(reinterpret_cast<const char*>(png.data()), static_cast<qsizetype>(png.size()));
    };
    const QImage source(merged->rgba.data(), width, height, QImage::Format_RGBA8888);
    const auto thumb = source.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    render::Image thumbnail{static_cast<std::uint32_t>(thumb.width()), static_cast<std::uint32_t>(thumb.height()), {}};
    for (int row = 0; row < thumb.height(); ++row)
        thumbnail.rgba.insert(thumbnail.rgba.end(), thumb.constScanLine(row), thumb.constScanLine(row) + thumb.width() * 4);
    std::vector<editor::OraLayer> layers;
    qsizetype total = 0;
    QElapsedTimer budget;
    budget.start();
    for (auto item : scene.items | std::views::reverse) {
        if (!item.visible) continue;
        if (budget.elapsed() > 60000) return "Layer export exceeded its execution budget.";
        const auto name = scene.document()->object(item.id);
        const auto frame = render_frame(std::span{&item, 1});
        if (!frame) return "Cannot render an attachment layer.";
        auto png = png_bytes(*frame);
        total += png.size();
        if (png.isEmpty() || total > 256LL * 1024 * 1024) return "Layer output exceeds the archive budget.";
        layers.push_back({name ? QString::fromStdString(name->name) : QStringLiteral("Attachment"), std::move(png), QStringLiteral("svg:src-over")});
    }
    if (layers.empty()) return "No visible attachments to export.";
    return editor::write_openraster(destination, width, height, layers, png_bytes(*merged), png_bytes(thumbnail));
#else
    static_cast<void>(destination); static_cast<void>(clip); static_cast<void>(width);
    static_cast<void>(height); static_cast<void>(fps); static_cast<void>(index);
    return "Project format support is unavailable.";
#endif
}

QString Viewport::export_png_frames(const QString& destination, ObjectId clip, int width, int height,
                                   int fps, int first, int last, bool transparent) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    if (!renderer_ || renderer_->capture_pending()) return "The renderer is unavailable or busy.";
    if (width < 1 || height < 1 || width > 4096 || height > 4096 ||
        fps < 1 || fps > 240 || first < 0 || last < first || last - first >= 1000 ||
        (!clip && (first != 0 || last != 0)))
        return "Invalid frame range or resolution.";
    const QFileInfo target(destination);
    auto parent = target.absoluteDir();
    if (destination.trimmed().isEmpty() || target.fileName().isEmpty() || target.exists() || target.isSymLink())
        return "Choose a new output directory.";
    const auto snapshot = ProjectFormat::encode(document());
    if (!snapshot) return QString::fromStdString(snapshot.error().detail);
    auto frozen = ProjectFormat::decode(*snapshot);
    if (!frozen) return QString::fromStdString(frozen.error().detail);
    ViewportScene scene(std::move(*frozen), project_path());
    std::shared_ptr<const CompiledAnimation> animation;
    if (clip) {
        const auto compiled = compile_animation(*scene.document(), clip);
        if (!compiled) return QString::fromStdString(compiled.error().detail);
        animation = *compiled;
        if (static_cast<AnimationTick>(last) * animation_ticks_per_second / fps > animation->clip().duration)
            return "The last frame is outside the clip.";
    }
    QTemporaryDir stage(parent.filePath(".dynamo-frames-XXXXXX"));
    if (!stage.isValid()) return "Cannot create an output staging directory.";
    auto camera = camera_;
    camera.zoom *= std::min(width / std::max(1.0, camera.viewport.x),
                            height / std::max(1.0, camera.viewport.y));
    camera.viewport = {static_cast<double>(width), static_cast<double>(height)};
    const wgpu::Color clear = transparent ? wgpu::Color{0, 0, 0, 0} : wgpu::Color{0.04, 0.05, 0.07, 1};
    render::Geometry geometry;
    QElapsedTimer budget;
    budget.start();
    for (int index = first; index <= last; ++index) {
        if (budget.elapsed() > 60000) return "Frame export exceeded its execution budget.";
        scene.animate_clip(animation, static_cast<AnimationTick>(index) * animation_ticks_per_second / fps);
        scene.prepare();
        if (!scene.animation_error().isEmpty()) return scene.animation_error();
        geometry.rebuild(scene.items);
        const auto frame = offline_frame(*renderer_, geometry, camera, scene.images,
                                         static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), clear);
        if (!frame) return "Offline frame readback failed.";
        const auto png = render::encode_png(*frame);
        QSaveFile output(stage.filePath(QStringLiteral("frame-%1.png").arg(index, 6, 10, QLatin1Char('0'))));
        const auto bytes = static_cast<qint64>(png.size());
        if (!bytes || !output.open(QIODevice::WriteOnly) ||
            output.write(reinterpret_cast<const char*>(png.data()), bytes) != bytes || !output.commit())
            return "Cannot write an exported PNG frame.";
        if (index == last) break;
    }
    if (target.exists() || target.isSymLink() || !parent.rename(QFileInfo(stage.path()).fileName(), target.fileName()))
        return "Cannot publish the exported frame directory.";
    return {};
#else
    static_cast<void>(destination); static_cast<void>(clip); static_cast<void>(width); static_cast<void>(height);
    static_cast<void>(fps); static_cast<void>(first); static_cast<void>(last); static_cast<void>(transparent);
    return "Project format support is unavailable.";
#endif
}


namespace {
constexpr auto bone_name_texture = std::numeric_limits<render::TextureKey>::max();
constexpr auto pose_frame_texture = bone_name_texture - 1;
constexpr auto image_steps_texture = pose_frame_texture - 1;
constexpr auto point_list_texture = image_steps_texture - 1;
constexpr int label_width = 184;
constexpr int label_height = 18;
constexpr int label_columns = 4;
constexpr int label_limit = 256;
}

namespace {
/// Distance from the pivot to the transform handles, in screen pixels.
constexpr double handle_length = 54;

double coverage_fringe(double unit, double pixel_ratio) { return unit * 0.7 / pixel_ratio; }

float linear_component(std::uint32_t value) {
    const auto channel = static_cast<float>(value & 255U) / 255.0f;
    return channel <= 0.04045f ? channel / 12.92f : std::pow((channel + 0.055f) / 1.055f, 2.4f);
}

/// A tapered bone: a joint at the origin, the widest part near it, and a point at the tip. Sizes are screen pixels.
void append_bone_shape(render::Geometry& geometry, Vector2 origin, Vector2 tip, double unit, double fringe,
                       render::Color fill, render::Color outline, bool dark_edge = false) {
    // White alone disappears on light artwork.
    constexpr render::Color edge{0.004f, 0.006f, 0.01f, 0.85f};
    const auto d = tip - origin;
    const auto length = std::hypot(d.x, d.y);
    const auto pixels = length / unit;
    const double joint = std::clamp(pixels * 0.08, 2.5, 4.5);
    if (pixels > 3 && std::isfinite(pixels)) {
        const auto along = d * (1 / length);
        const Vector2 across{-along.y, along.x};
        const auto half = std::clamp(pixels * 0.09, 2.0, 7.0) * unit;
        const auto shoulder = origin + along * (std::min(pixels * 0.2, 16.0) * unit);
        const std::array points{origin, shoulder + across * half, tip, shoulder - across * half};
        if (dark_edge) {
            geometry.polygon(points, 2.5 * unit, fringe, edge);
            geometry.disc(origin, (joint + 2.5) * unit, fringe, edge);
        }
        geometry.polygon(points, 1.25 * unit, fringe, outline);
        geometry.polygon(points, 0, fringe, fill);
    }
    geometry.disc(origin, (joint + 1.25) * unit, fringe, outline);
    geometry.disc(origin, joint * unit, fringe, fill);
    auto center = outline;
    center[3] = std::min(1.0f, outline[3] * 1.1f);
    geometry.disc(origin, joint * 0.42 * unit, fringe, center);
}
}

ObjectId Viewport::hovered_bone() const {
    // The list of the chosen points and a ringed point take the click before a bone.
    if (outline_pointer_ && (over_point_list(*outline_pointer_) || hovered_weight_point())) return {};
    if (bone_picked_)
        return outline_pointer_ && pressed_button_ == Qt::NoButton && !pan_key_ && !zoom_key_
            ? pick_bone(camera_.world(*outline_pointer_)) : ObjectId{};
    if (picks_paint_bone())
        return outline_pointer_ && pressed_button_ == Qt::NoButton ? pick_paint_bone(camera_.world(*outline_pointer_))
                                                                   : ObjectId{};
    if (mesh_tool_ == MeshTool::weights) {
        const auto bone = outline_pointer_ && pressed_button_ == Qt::NoButton ? bone_beside_brush(*outline_pointer_) : ObjectId{};
        const auto target = bone ? weight_target() : std::nullopt;
        // Only a bone that a click can choose lights up. A click on another one says why it cannot be painted.
        return target && std::ranges::contains(target->geometry.bones, bone, &MeshBindBone::id) ? bone : ObjectId{};
    }
    if (!overlays_ || !show_bones_ || !outline_pointer_ || pressed_button_ != Qt::NoButton ||
        mesh_tool_ != MeshTool::none || pan_key_ || zoom_key_ || mode_ == 'n')
        return {};
    // The highlight follows the order of a click: handle, target, bone, name.
    const auto world = camera_.world(*outline_pointer_);
    if (gizmo_part(*outline_pointer_) != GizmoPart::none || pick_target(world)) return {};
    if (const auto bone = pick_bone(world)) return held_image(world) ? ObjectId{} : bone;
    if (pick_link(world)) return {};
    if (hovered_label_) return hovered_label_;
    return {};
}
bool Viewport::poses_bones() const {
    return scene_.posed() || (input_actions_ && input_actions_->mode() == input::EditorMode::animate);
}
std::vector<ObjectId> Viewport::moved_objects() const {
    if (!poses_bones()) return selected_;
    std::vector<ObjectId> moved;
    for (const auto id : selected_) {
        // An image that is put away does not move what is still shown.
        const auto bone = std::ranges::contains(scene_.items, id, &render::Item::id) && !scene_.is_put_away(id)
            ? scene_.bone_of(id) : ObjectId{};
        const auto object = bone ? bone : id;
        if (!std::ranges::contains(moved, object)) moved.push_back(object);
    }
    return moved;
}
ObjectId Viewport::chosen_target() const {
    const auto id = selected_.size() == 1 ? selected_.front() : ObjectId{};
    return id && shows_targets() && transforms_enabled() && mesh_tool_ == MeshTool::none && scene_.target_movable(id) ? id : ObjectId{};
}
bool Viewport::drags_selection(Vector2 screen) const {
    return free_place(screen) && (transform_gizmo() || chosen_target());
}
bool Viewport::free_place(Vector2 screen) const {
    // Without the overlays nothing shows what is selected, so a drag takes the image under the pointer as it always did.
    if (selected_.empty() || !overlays_ || mode_ == 'n' || mesh_tool_ != MeshTool::none || pan_key_ || zoom_key_ ||
        bone_picked_ || picks_paint_bone() || drawing_outline() || !transforms_enabled()) return false;
    const auto world = camera_.world(screen);
    if (gizmo_part(screen) != GizmoPart::none || pick_target(world)) return false;
    if (pick_bone(world)) return held_image(world) != nullptr;
    return !bone_names_ || std::ranges::none_of(bone_label_hits_, [&](const auto& label) {
        return label.bone && label.bounds.contains(QPointF(screen.x, screen.y));
    });
}
void Viewport::hold_selection() {
    // A handle, bone, name or target under the pointer is taken directly.
    if (command_drag_ || pressed_target_ || !free_place(press_at_)) return;
    const auto world = camera_.world(press_at_);
    if (!pressed_below_ && !pick_bone(world)) {
        const auto* image = image_at(world);
        pressed_below_ = image ? image->id : ObjectId{};
    }
    if (!drags_selection(press_at_)) {
        // The drag says why nothing moves. It never takes something else.
        pressed_object_ = {};
        drag_refused_ = true;
        return;
    }
    pressed_object_ = moved_objects().front();
    if (const auto target = transform_gizmo() ? ObjectId{} : chosen_target()) {
        const auto overlay = std::ranges::find(scene_.targets, target, &ViewportScene::TargetOverlay::id);
        target_grab_ = overlay->position - world;
        pressed_target_ = target;
        pressed_object_ = {};
    }
    capture_transform_scope(selected_object());
}
void Viewport::refuse_move() {
    for (const auto id : selected_) {
        if (!poses_bones() || !std::ranges::contains(scene_.items, id, &render::Item::id)) continue;
        const auto bone = scene_.bone_of(id);
        if (scene_.is_put_away(id) || (bone && scene_.is_put_away(bone)))
            return show_notice(QStringLiteral("The selected image or its bone is put away."));
        if (!bone) return show_notice(QStringLiteral("This image has no bone to pose."));
        if (!scene_.authoring_transform(bone))
            return show_notice(QStringLiteral("This image belongs to a character that is not being posed."));
    }
    show_notice(QStringLiteral("The selection cannot be moved here. Click the part to move first."));
}
bool Viewport::shows_targets() const {
    if (!overlays_ || bone_picked_) return false;
    if (scene_.showing_put_away()) return true;
    switch (tab_) {
    case input::EditorTab::mesh: return false;
    case input::EditorTab::weights: return scene_.posed() && mesh_tool_ == MeshTool::none;
    case input::EditorTab::animate: return mesh_tool_ == MeshTool::none;
    default: return true;
    }
}
ObjectId Viewport::pick_target(Vector2 world) const {
    return shows_targets() ? scene_.pick_target(world, 11 / camera_.zoom) : ObjectId{};
}
bool Viewport::shows_link(const ViewportScene::TargetOverlay& target) const {
    if (!target.link || !shows_targets()) return false;
    if (std::ranges::contains(selected_, target.id)) return true;
    const auto record = scene_.document()->object(target.id);
    const auto* constraint = record ? std::get_if<ConstraintDefinition>(&record->rig) : nullptr;
    return constraint && std::ranges::contains(selected_, constraint->bone);
}
Vector2 Viewport::link_mark(const ViewportScene::TargetOverlay& target) const {
    const auto middle = target.origin + (target.position - target.origin) * 0.5;
    const auto step = 26 / camera_.zoom;
    for (const auto beside : {Vector2{}, Vector2{0, -step}, Vector2{0, step}, Vector2{-step, 0}, Vector2{step, 0}})
        if (!scene_.pick_bone(middle + beside, 14 / camera_.zoom, picked_rig())) return middle + beside;
    return middle;
}
const render::Item* Viewport::held_image(Vector2 world) const {
    // In a pose the handles are those of the bone, so nothing covers it.
    if (selected_.empty() || mode_ == 'n' || !transforms_enabled() || poses_bones()) return nullptr;
    const auto selected = std::ranges::find(scene_.items, selected_.front(), &render::Item::id);
    if (selected == scene_.items.end() || !selected->visible) return nullptr;
    const auto away = world - selected->transform.translation;
    return std::hypot(away.x, away.y) <= 9 / camera_.zoom && transform_gizmo() ? &*selected : nullptr;
}
std::vector<const render::Item*> Viewport::images_at(Vector2 world) const {
    return scene_.images_at(world, {}, 3 / camera_.zoom, false, true);
}
render::Color Viewport::background_color() const {
    return alternate_background_ ? render::Color{0.065f, 0.073f, 0.09f, 1} : render::Color{0.014f, 0.019f, 0.029f, 1};
}
const render::Item* Viewport::image_at(Vector2 world) const {
    // A click takes what is seen in front.
    if (const auto* raised = raised_mesh())
        if (std::ranges::contains(images_at(world), raised)) return raised;
    const auto found = scene_.images_at(world, picked_rig(), 3 / camera_.zoom, true);
    return found.empty() ? nullptr : found.front();
}
bool Viewport::steps_images(Vector2 screen) const {
    if (mesh_tool_ != MeshTool::none || mode_ == 'n' || pan_key_ || zoom_key_ || bone_picked_ || picks_paint_bone() ||
        drawing_outline() || scene_.posed() || (input_actions_ && input_actions_->mode() == input::EditorMode::animate)) return false;
    const auto world = camera_.world(screen);
    if (pick_target(world) || pick_bone(world) || pick_link(world)) return false;
    if (overlays_ && bone_names_ && std::ranges::any_of(bone_label_hits_, [&](const auto& label) {
            return label.bone && label.bounds.contains(QPointF(screen.x, screen.y));
        })) return false;
    return image_at(world) != nullptr;
}
std::vector<const render::Item*> Viewport::stepped_images(Vector2 screen) const {
    if (!image_steps_ || selected_.size() != 1 || camera_.zoom != image_steps_->zoom || camera_.center != image_steps_->center ||
        camera_.flipped_x != image_steps_->flipped ||
        std::hypot(screen.x - image_steps_->at.x, screen.y - image_steps_->at.y) > 4 || !steps_images(image_steps_->at)) return {};
    auto images = images_at(camera_.world(image_steps_->at));
    if (!std::ranges::contains(images, selected_.front(), &render::Item::id)) images.clear();
    return images;
}
void Viewport::step_image(Vector2 screen) {
    std::vector<ObjectId> ids;
    for (const auto* image : stepped_images(screen)) ids.push_back(image->id);
    std::size_t next = 0;
    if (!ids.empty()) {
        const auto now = std::ranges::find(ids, selected_.front());
        next = (static_cast<std::size_t>(now - ids.begin()) + 1) % ids.size();
    } else {
        for (const auto* image : images_at(camera_.world(screen))) ids.push_back(image->id);
        // The first click stays in the rig of the selection. The next ones reach every image below.
        if (const auto* first = image_at(camera_.world(screen)))
            next = static_cast<std::size_t>(std::ranges::find(ids, first->id) - ids.begin());
        image_steps_ = ImageSteps{screen, camera_.center, camera_.zoom, camera_.flipped_x};
    }
    if (ids.empty()) return;
    if (next >= ids.size()) next = 0;
    change_selection({ids[next]});
    schedule_draw();
}
void Viewport::follow_mesh_tool() {
    if (mesh_attachment_ || (mesh_tool_ != MeshTool::vertex && mesh_tool_ != MeshTool::edge && mesh_tool_ != MeshTool::face)) return;
    if (const auto* next = mesh_tool_target(mesh_tool_)) mesh_attachment_ = next->id;
}
double Viewport::left_edge() const {
    double left = 0;
    for (const QWindow* window = this; window->parent(); window = window->parent()) left += window->position().x();
    return left;
}
ObjectId Viewport::pick_link(Vector2 world) const {
    for (const auto& target : scene_.targets) {
        if (!shows_link(target)) continue;
        const auto away = link_mark(target) - world;
        if (std::hypot(away.x, away.y) <= 9 / camera_.zoom) return target.id;
    }
    return {};
}
ObjectId Viewport::hovered_target() const {
    if (!outline_pointer_ || pressed_button_ != Qt::NoButton || mesh_tool_ != MeshTool::none || pan_key_ || zoom_key_ ||
        mode_ == 'n' || gizmo_part(*outline_pointer_) != GizmoPart::none)
        return {};
    const auto world = camera_.world(*outline_pointer_);
    if (const auto target = pick_target(world)) return target;
    return pick_bone(world) ? ObjectId{} : pick_link(world);
}
ObjectId Viewport::hovered_object() const {
    if (const auto target = hovered_target()) return target;
    if (const auto bone = hovered_bone()) return bone;
    const auto* item = hovered_attachment();
    return item ? item->id : ObjectId{};
}
std::vector<Vector2> Viewport::exercise_mesh_points(ObjectId attachment) {
    scene_.prepare();
    std::vector<Vector2> result;
    const auto item = std::ranges::find(scene_.items, attachment, &render::Item::id);
    if (item != scene_.items.end() && item->mesh)
        for (const auto& vertex : item->mesh->vertices) result.push_back({vertex.x, vertex.y});
    return result;
}
bool Viewport::exercise_ghost_images() {
    QTemporaryDir captures;
    const auto pixels = [&](const char* name) {
        const auto path = captures.filePath(QString::fromLatin1(name));
        QEventLoop wait;
        const auto result = std::make_shared<std::optional<bool>>();
        capture(path, [guard = QPointer(&wait), result](bool ok) {
            *result = ok;
            if (guard) guard->quit();
        });
        QTimer::singleShot(2000, &wait, &QEventLoop::quit);
        if (!result->has_value()) wait.exec();
        QFile file(path);
        QByteArray bytes;
        if (result->value_or(false) && file.open(QIODevice::ReadOnly)) bytes = file.readAll();
        return render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                   static_cast<std::size_t>(bytes.size())});
    };
    const auto settings = scene_.ghost_settings();
    const auto grid = std::exchange(grid_, false), bones = std::exchange(show_bones_, false),
               names = std::exchange(bone_names_, false), background = std::exchange(alternate_background_, false);
    const auto selected = std::exchange(selected_, {});
    const auto shown = [&](bool images) {
        auto options = settings;
        options.textured = images;
        options.opacity = 100;
        if (!images) options.previous = options.next = 0;
        configure_ghosts(options);
    };
    shown(false);
    const auto plain = pixels("plain.png");
    alternate_background_ = true;
    const auto other = pixels("other.png");
    alternate_background_ = false;
    shown(true);
    const auto ghosts = pixels("ghosts.png");
    grid_ = grid;
    show_bones_ = bones;
    bone_names_ = names;
    alternate_background_ = background;
    selected_ = selected;
    configure_ghosts(settings);
    if (!plain || !other || !ghosts || plain->rgba.size() != other->rgba.size() ||
        plain->rgba.size() != ghosts->rgba.size()) {
        qWarning("Ghost images could not be captured");
        return false;
    }
    const auto differs = [&](const render::Image& image, std::size_t at, int limit) {
        for (std::size_t c = 0; c < 3; ++c)
            if (std::abs(int{image.rgba[at * 4 + c]} - int{plain->rgba[at * 4 + c]}) > limit) return true;
        return false;
    };
    std::size_t solid = 0, changed = 0, outside = 0;
    const std::size_t columns = plain->width, rows = plain->height;
    for (std::size_t y = 1; y + 1 < rows; ++y)
        for (std::size_t x = 1; x + 1 < columns; ++x) {
            // A pixel is a solid part of the character when the background shows neither in it nor beside it.
            bool covered = true;
            for (std::size_t near = 0; near < 9 && covered; ++near)
                covered = !differs(*other, (y + near / 3 - 1) * columns + x + near % 3 - 1, 0);
            const bool different = differs(*ghosts, y * columns + x, 2);
            solid += covered;
            (covered ? changed : outside) += different;
        }
    qInfo() << "Ghost images solid, changed and outside pixels" << solid << changed << outside;
    return solid > 100 && changed == 0 && outside > 20;
}
const ViewportScene::MotionPath& Viewport::motion_path() {
    scene_.prepare();
    if (!motion_path_ || selected_.empty()) return scene_.motion_path({});
    return scene_.motion_path(selected_.front(), posed_clip_ ? posed_clip_(scene_.pose_drag()) : nullptr);
}
void Viewport::draw_motion_path(double unit) {
    const auto& path = motion_path();
    if (path.points.size() < 2) return;
    const auto fringe = coverage_fringe(unit, devicePixelRatio());
    const auto now = scene_.authoring_tick();
    const auto present = path.at(now);
    constexpr render::Color edge{0.004f, 0.006f, 0.01f, 0.7f};
    const auto color = [&](AnimationTick time, float strength = 1) {
        auto result = ghost_color(time > now, 1);
        result[3] = strength;
        return result;
    };
    // The line is faint, so that the dots carry the speed. It changes its color at the playhead, also between two points.
    const auto lines = [&](double width, std::optional<render::Color> flat) {
        for (std::size_t i = 1; i < path.points.size(); ++i) {
            const auto& from = path.points[i - 1];
            const auto& to = path.points[i];
            const auto part = [&](Vector2 a, Vector2 b, AnimationTick time) {
                if (a != b) geometry_.antialiased_line(a, b, width * unit, fringe, flat ? *flat : color(time, 0.6f));
            };
            if (from.time < now && now < to.time) {
                part(from.position, present, from.time);
                part(present, to.position, to.time);
            } else {
                part(from.position, to.position, to.time);
            }
        }
    };
    lines(2.5, render::Color{0.004f, 0.006f, 0.01f, 0.4f});
    lines(1, {});
    const auto apart = [&](Vector2 a, Vector2 b, double pixels) { return std::hypot(a.x - b.x, a.y - b.y) >= pixels * unit; };
    // Dots that would touch their neighbors say nothing about the speed. The plain line shows that part.
    for (std::size_t i = 0; i < path.points.size(); ++i) {
        const auto& point = path.points[i];
        if ((i > 0 && !apart(point.position, path.points[i - 1].position, 5)) ||
            (i + 1 < path.points.size() && !apart(point.position, path.points[i + 1].position, 5))) continue;
        geometry_.disc(point.position, 1.8 * unit, fringe, color(point.time));
    }
    std::optional<Vector2> last;
    for (const auto time : path.keys) {
        if (time > path.points.back().time) break;
        const auto place = path.at(time);
        if (last && !apart(place, *last, 1)) continue;
        last = place;
        geometry_.disc(place, 3.6 * unit, fringe, edge);
        geometry_.disc(place, 2.8 * unit, fringe, color(time));
    }
    if (now > path.points.back().time) return;
    geometry_.ring(present, 5 * unit, 3 * unit, fringe, edge);
    geometry_.ring(present, 5 * unit, 1.5 * unit, fringe, {1, 1, 1, 1});
}
render::Color Viewport::ghost_color(bool future, float strength) const {
    const auto& settings = scene_.ghost_settings();
    const auto rgb = future ? settings.future_rgb : settings.past_rgb;
    return {static_cast<float>((rgb >> 16) & 255U) / 255.0f, static_cast<float>((rgb >> 8) & 255U) / 255.0f,
            static_cast<float>(rgb & 255U) / 255.0f, strength * static_cast<float>(settings.opacity) / 100.0f};
}
void Viewport::append_artwork(std::size_t first, std::span<const render::Item> items) {
    const auto layer = scene_.ghost_layer;
    if (!overlays_ || !scene_.ghost_settings().textured || scene_.ghost_samples.empty() || layer < first ||
        layer >= first + items.size()) {
        geometry_.append(items);
        return;
    }
    geometry_.append(items.first(layer - first));
    for (const auto& sample : scene_.ghost_samples) {
        geometry_.append(sample.items);
        for (const auto& [origin, tip] : sample.bone_lines)
            geometry_.line(origin, tip, 1 / camera_.zoom, ghost_color(sample.future, sample.strength));
    }
    geometry_.append(items.subspan(layer - first));
}
void Viewport::point_at(std::vector<ObjectId> ids) {
    if (ids == pointed_) return;
    pointed_ = std::move(ids);
    schedule_draw();
}
bool Viewport::can_step_pose(bool redo) const {
    if (drawing_outline()) return can_step_outline(redo);
    return scene_.can_step_test_pose(redo) || (deformation_animation_ && deformation_animation_->can_step_pose(redo));
}
QString Viewport::history_label(bool redo) const {
    const auto base = redo ? QStringLiteral("Redo") : QStringLiteral("Undo");
    if (drawing_outline()) return base + QStringLiteral(" Drawing Step");
    if (can_step_pose(redo)) return base + QStringLiteral(" Pose Change");
    const auto& project = *scene_.document();
    const auto description = redo ? project.redo_description() : project.undo_description();
    return description.empty() ? base : base + u' ' +
        QString::fromUtf8(description.data(), static_cast<qsizetype>(description.size()));
}
bool Viewport::images_first() const {
    return tab_ == input::EditorTab::mesh && !bone_picked_ && !scene_.posed() && !scene_.showing_put_away();
}
ObjectId Viewport::pick_bone(Vector2 world) const {
    // A hidden bone takes no click, except for a tool that asks for one and shows them.
    if ((!show_bones_ || !overlays_) && !bone_picked_ && !picks_paint_bone()) return {};
    if (images_first() && image_at(world)) return {};
    return scene_.pick_bone(world, 8 / camera_.zoom, bone_picked_ ? scene_.rig_of(mesh_attachment_) : picked_rig());
}

void Viewport::pick_bones(std::function<void(ObjectId)> picked, std::vector<ObjectId> highlighted) {
    bone_picked_ = std::move(picked);
    highlighted_bones_ = std::move(highlighted);
    schedule_draw();
}

void Viewport::draw_bones(double unit) {
    const auto fringe = coverage_fringe(unit, devicePixelRatio());
    const auto hovered = hovered_bone();
    // Point and weight tools need a clear view of the artwork.
    const float tool_strength = shaping_mesh() ? 0.25f : !images_first() && (mesh_tool_ == MeshTool::none || bone_picked_ || picks_paint_bone()) ? 1.0f : 0.4f;
    // The clip moves one rig. The others stay visible in the background.
    const bool has_clip = std::ranges::any_of(scene_.bones, [](const auto& bone) { return bone.in_active_clip; });
    const auto strength_of = [&](const auto& bone) {
        return tool_strength * (has_clip && !bone.in_active_clip ? 0.22f : 1.0f);
    };
    // The bone whose weights are shown looks like a selected one. While bones are bound, only those are marked.
    const auto weighted = bone_picked_ ? ObjectId{} : colored_bone_;
    const auto& marked = bone_picked_ ? highlighted_bones_ : selected_;
    const auto is_selected = [&](ObjectId id) { return (id && id == weighted) || std::ranges::find(marked, id) != marked.end(); };
    for (const auto& bone : scene_.bones) {
        if (!bone.parent || !bone.parent_tip || shaping_mesh()) continue;
        const auto apart = [&](Vector2 joint) {
            return std::hypot(bone.origin.x - joint.x, bone.origin.y - joint.y) > 6 * unit;
        };
        if (!apart(*bone.parent) || !apart(*bone.parent_tip)) continue;
        // Dashes tell a parent link from a bone.
        const auto link = bone.origin - *bone.parent;
        const auto length = std::hypot(link.x, link.y);
        const auto dashes = std::clamp(length / (9 * unit), 1.0, 80.0);
        for (double at = 0; at < dashes; ++at)
            geometry_.antialiased_line(*bone.parent + link * (at / dashes),
                                       *bone.parent + link * (std::min(at + 0.5, dashes) / dashes), 1.2 * unit, fringe,
                                       {0.35f, 0.42f, 0.55f, 0.75f * strength_of(bone)});
    }
    // Selected and hovered bones stay on top of their neighbors.
    const auto is_hovered = [&](ObjectId id) { return id == hovered || std::ranges::contains(pointed_, id); };
    // The bones that the selected images pose take half the color of a selected bone.
    const auto posed = bone_picked_ || shaping_mesh() || !transform_gizmo() ? std::vector<ObjectId>{} : moved_objects();
    // While a mesh shows its weights, its bones wear their colors above the others, which turn grey.
    const auto& palette = scene_.shown_bone_colors();
    const bool weights = colored_attachment_ && !bone_picked_;
    for (const int layer : {0, 1, 2})
        for (const auto& bone : scene_.bones) {
            const bool selected = is_selected(bone.id), hover = is_hovered(bone.id);
            const bool through = !selected && std::ranges::contains(posed, bone.id);
            const auto owned = weights ? palette.find(bone.id) : palette.end();
            if ((selected || hover || through ? 2 : owned != palette.end() ? 1 : 0) != layer) continue;
            render::Color fill{linear_component(bone.rgb >> 16), linear_component(bone.rgb >> 8),
                               linear_component(bone.rgb), 0.92f * strength_of(bone)};
            render::Color outline{0.004f, 0.006f, 0.01f, 0.95f * strength_of(bone)};
            if (owned != palette.end()) {
                fill = owned->second;
            } else if (weights) {
                fill = {linear_component(0x8a), linear_component(0x95), linear_component(0xa3), 0.55f * strength_of(bone)};
                outline[3] *= 0.55f;
            }
            if (selected) fill = {1, 0.36f, 0.04f, 1};
            if (through) fill = {0.5f * (fill[0] + 1), 0.5f * (fill[1] + 0.36f), 0.5f * (fill[2] + 0.04f), 1};
            if (hover) {
                if (!selected)
                    for (std::size_t i = 0; i < 3; ++i) fill[i] += (1 - fill[i]) * 0.45f;
                outline = {1, 1, 1, 1};
            } else if (selected) {
                outline = {0.02f, 0.008f, 0, 1};
            }
            append_bone_shape(geometry_, bone.origin, bone.tip, unit, fringe, fill, outline, hover);
        }
}

/// How many bones the rectangle covers on the screen.
static int covered_bones(const QRectF& bounds, std::span<const QLineF> bones) {
    const std::array sides{QLineF(bounds.topLeft(), bounds.topRight()), QLineF(bounds.topRight(), bounds.bottomRight()),
                           QLineF(bounds.bottomRight(), bounds.bottomLeft()), QLineF(bounds.bottomLeft(), bounds.topLeft())};
    return static_cast<int>(std::ranges::count_if(bones, [&](const QLineF& bone) {
        const auto [left, right] = std::minmax({bone.x1(), bone.x2()});
        const auto [top, bottom] = std::minmax({bone.y1(), bone.y2()});
        if (right < bounds.left() || left > bounds.right() || bottom < bounds.top() || top > bounds.bottom()) return false;
        return bounds.contains(bone.p1()) || bounds.contains(bone.p2()) || std::ranges::any_of(sides, [&](const QLineF& side) {
            return side.intersects(bone) == QLineF::BoundedIntersection;
        });
    }));
}

void Viewport::draw_pose_frame(double unit) {
    constexpr render::Color color{1, 0.75f, 0.36f, 0.9f};
    const auto corner = [&](double x, double y) { return camera_.world({x, y}); };
    const double right = width() - 1.0, bottom = height() - 1.0;
    const std::array corners{corner(1, 1), corner(right, 1), corner(right, bottom), corner(1, bottom)};
    for (std::size_t i = 0; i < corners.size(); ++i)
        geometry_.line(corners[i], corners[(i + 1) % corners.size()], 2 * unit, color);
    const double dpr = devicePixelRatio();
    constexpr double label_x = 8, label_y = 7, text_width = 84, text_height = 20;
    if (!pose_label_ || pose_label_dpr_ != dpr) {
        QImage raster(qRound(text_width * dpr), qRound(text_height * dpr), QImage::Format_RGBA8888);
        if (raster.isNull()) return;
        raster.fill(Qt::transparent);
        QPainter painter(&raster);
        auto font = QApplication::font();
        font.setPixelSize(qRound(12 * dpr));
        font.setBold(true);
        QPainterPath text;
        text.addText(4 * dpr, 14 * dpr, font, QStringLiteral("Test pose"));
        painter.setRenderHint(QPainter::Antialiasing);
        painter.strokePath(text, QPen(QColor(12, 15, 20, 235), 3 * dpr, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.fillPath(text, QColor(255, 224, 160));
        painter.end();
        pose_label_ = std::make_shared<render::Image>(render::Image{
            static_cast<std::uint32_t>(raster.width()), static_cast<std::uint32_t>(raster.height()),
            {raster.constBits(), raster.constBits() + static_cast<std::size_t>(raster.sizeInBytes())}});
        pose_label_dpr_ = dpr;
    }
    auto mesh = render::quad(static_cast<float>(text_width * unit), static_cast<float>(text_height * unit));
    if (camera_.flipped_x)
        for (auto& vertex : mesh.vertices) vertex.u = 1 - vertex.u;
    const render::Item item{{}, {{}, corner(label_x + text_width / 2, label_y + text_height / 2)}, &mesh, pose_frame_texture};
    geometry_.append(std::span{&item, 1});
    scene_.images.emplace(pose_frame_texture, pose_label_);
}

void Viewport::draw_image_steps(double unit) {
    if (!outline_pointer_ || moved_) return;
    const auto images = stepped_images(*outline_pointer_);
    if (images.size() < 2) return;
    const auto record = document().object(selected_object());
    if (!record) return;
    auto name = QString::fromStdString(record->name).simplified();
    if (name.size() > 24) name = name.left(23).trimmed() + QChar(0x2026);
    const auto place = std::ranges::find(images, selected_object(), &render::Item::id) - images.begin() + 1;
    const auto text = QStringLiteral("%1 %2/%3").arg(name).arg(place).arg(images.size());
    // It stays where the steps began.
    draw_pointer_text(text, image_steps_->at, unit);
}
void Viewport::draw_drag_change(double unit) {
    if (!moved_ || (!scene_.dragging() && !scene_.dragging_target())) return;
    const auto change = scene_.drag_change();
    if (!change) return;
    const auto number = [](double value, int digits) {
        // The same digits and decimal sign as in the number fields.
        const auto text = QLocale().toString(std::abs(value), 'f', digits);
        return (value < 0 && std::abs(value) * std::pow(10, digits) >= 0.5 ? QChar(0x2212) : QChar('+')) + text;
    };
    const auto factor = [](double value) { return QLocale().toString(value, 'f', 2).replace(QChar('-'), QChar(0x2212)); };
    if (change->mode == 'g')
        draw_pointer_text(QStringLiteral("X %1  Y %2").arg(number(change->offset.x, 1), number(change->offset.y, 1)), last_, unit);
    else if (change->mode == 'h')
        draw_pointer_text(number(change->angle, 2), last_, unit);
    else if (change->mode == 'r')
        draw_pointer_text(number(change->angle * 180 / std::numbers::pi, 1) + QChar(0x00b0), last_, unit);
    else if (change->mode == 's')
        draw_pointer_text(pressed_axis_ == ViewportScene::TransformAxis::x ? QStringLiteral("X \u00d7 %1").arg(factor(change->factors.x))
                          : pressed_axis_ == ViewportScene::TransformAxis::y ? QStringLiteral("Y \u00d7 %1").arg(factor(change->factors.y))
                                                                              : QStringLiteral("\u00d7 %1").arg(factor(change->factors.x)), last_, unit);
}
void Viewport::draw_pointer_text(const QString& text, Vector2 at, double unit) {
    const double dpr = devicePixelRatio();
    constexpr double text_height = 22;
    if (!image_steps_label_ || image_steps_text_ != text || image_steps_dpr_ != dpr) {
        auto font = QApplication::font();
        font.setPixelSize(qRound(13 * dpr));
        font.setWeight(QFont::Medium);
        const QFontMetrics metrics(font);
        QImage raster(metrics.horizontalAdvance(text) + qRound(14 * dpr), qRound(text_height * dpr), QImage::Format_RGBA8888);
        if (raster.isNull()) return;
        raster.fill(Qt::transparent);
        QPainter painter(&raster);
        QPainterPath path;
        path.addText(7 * dpr, 15.5 * dpr, font, text);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(18, 23, 30, 225));
        painter.drawRoundedRect(raster.rect(), 5 * dpr, 5 * dpr);
        painter.fillPath(path, QColor(225, 231, 239));
        painter.end();
        image_steps_label_ = std::make_shared<render::Image>(render::Image{
            static_cast<std::uint32_t>(raster.width()), static_cast<std::uint32_t>(raster.height()),
            {raster.constBits(), raster.constBits() + static_cast<std::size_t>(raster.sizeInBytes())}});
        image_steps_text_ = text;
        image_steps_dpr_ = dpr;
        image_steps_width_ = raster.width() / dpr;
        image_steps_height_ = text_height;
    }
    place_pointer_label(at, unit);
}
void Viewport::draw_weight_rows(double unit) {
    // The name of a stepped image comes first. It goes away when the pointer moves.
    if (outline_pointer_ && stepped_images(*outline_pointer_).size() > 1) return;
    // The list of a chosen point already shows its weights.
    if (const auto point = hovered_weight_point(); point && !weight_point_chosen(*point)) draw_pointer_rows(weight_rows(*point), *outline_pointer_, unit);
}
void Viewport::draw_pointer_rows(std::span<const PointerRow> rows, Vector2 at, double unit) {
    if (rows.empty()) return;
    const double dpr = devicePixelRatio();
    constexpr double row_height = 18, border = 7;
    const auto swatch_color = [](const render::Color& color) {
        const auto encoded = [](float value) {
            return qRound(255 * (value <= 0.0031308f ? 12.92f * value : 1.055f * std::pow(value, 1 / 2.4f) - 0.055f));
        };
        return QColor(encoded(color[0]), encoded(color[1]), encoded(color[2]));
    };
    QString key;
    for (const auto& row : rows)
        key += (row.color ? swatch_color(*row.color).name() : QString{}) + QChar(0x1f) + row.name + QChar(0x1f) + row.value + QChar(0x1e);
    if (!image_steps_label_ || image_steps_text_ != key || image_steps_dpr_ != dpr) {
        auto font = QApplication::font();
        font.setPixelSize(qRound(12 * dpr));
        const QFontMetrics metrics(font);
        const bool swatches = std::ranges::any_of(rows, [](const auto& row) { return row.color.has_value(); });
        const double left = border + (swatches ? 15 : 0);
        QStringList names;
        int names_width = 0, values_width = 0;
        for (const auto& row : rows) {
            names.append(metrics.elidedText(row.name, Qt::ElideRight, qRound(150 * dpr)));
            names_width = std::max(names_width, metrics.horizontalAdvance(names.back()));
            values_width = std::max(values_width, metrics.horizontalAdvance(row.value));
        }
        const double height = row_height * static_cast<double>(rows.size()) + 6;
        QImage raster(names_width + values_width + qRound((left + border + (values_width ? 14 : 0)) * dpr), qRound(height * dpr),
                      QImage::Format_RGBA8888);
        if (raster.isNull()) return;
        raster.fill(Qt::transparent);
        QPainter painter(&raster);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(16, 19, 24, 224));
        painter.drawRoundedRect(raster.rect(), 4 * dpr, 4 * dpr);
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto top = (3 + row_height * static_cast<double>(i)) * dpr;
            if (rows[i].color) {
                painter.setBrush(swatch_color(*rows[i].color));
                painter.drawRoundedRect(QRectF(border * dpr, top + 4 * dpr, 10 * dpr, 10 * dpr), 2 * dpr, 2 * dpr);
            }
            const auto base = top + (row_height * dpr + metrics.ascent() - metrics.descent()) / 2;
            QPainterPath path;
            path.addText(left * dpr, base, font, names[static_cast<qsizetype>(i)]);
            path.addText(raster.width() - border * dpr - metrics.horizontalAdvance(rows[i].value), base, font, rows[i].value);
            painter.fillPath(path, QColor(225, 231, 239));
        }
        painter.end();
        image_steps_label_ = std::make_shared<render::Image>(render::Image{
            static_cast<std::uint32_t>(raster.width()), static_cast<std::uint32_t>(raster.height()),
            {raster.constBits(), raster.constBits() + static_cast<std::size_t>(raster.sizeInBytes())}});
        image_steps_text_ = key;
        image_steps_dpr_ = dpr;
        image_steps_width_ = raster.width() / dpr;
        image_steps_height_ = height;
    }
    place_pointer_label(at, unit);
}
void Viewport::place_pointer_label(Vector2 at, double unit) {
    const auto text_height = image_steps_height_;
    // Right of and below the pointer, or on another side at a border or a handle.
    std::optional<QRectF> spot;
    const auto gizmo = transform_gizmo();
    const auto pivot = gizmo ? std::optional{camera_.screen(gizmo->center)} : std::nullopt;
    for (const bool clear_of_handles : {true, false})
        for (const auto side : {QPointF(at.x + 14, at.y + 14), QPointF(at.x - 14 - image_steps_width_, at.y + 14),
                                QPointF(at.x + 14, at.y - 14 - text_height), QPointF(at.x - 14 - image_steps_width_, at.y - 14 - text_height)}) {
            const QRectF place_there(side, QSizeF(image_steps_width_, text_height));
            if (spot || !QRectF(0, 0, width(), height()).contains(place_there)) continue;
            // It also keeps clear of the pivot.
            bool covers_handle = pivot && clear_of_handles && place_there.adjusted(-12, -12, 12, 12).contains(QPointF(pivot->x, pivot->y));
            for (int step = 0; clear_of_handles && step <= 12 && !covers_handle; ++step)
                for (const auto y : {place_there.top(), place_there.center().y(), place_there.bottom()})
                    covers_handle |= gizmo_part({place_there.left() + place_there.width() * step / 12, y}) != GizmoPart::none;
            if (!covers_handle) spot = place_there;
        }
    // A narrow viewport has no free side, so the text stays inside it above or below the pointer.
    if (!spot) spot = QRectF(std::clamp(at.x + 14, 0.0, std::max(0.0, width() - image_steps_width_)),
                             at.y + 14 + text_height <= height() ? at.y + 14 : std::max(0.0, at.y - 14 - text_height),
                             image_steps_width_, text_height);
    const auto left = spot->left(), top = spot->top();
    auto mesh = render::quad(static_cast<float>(image_steps_width_ * unit), static_cast<float>(text_height * unit));
    if (camera_.flipped_x)
        for (auto& vertex : mesh.vertices) vertex.u = 1 - vertex.u;
    const render::Item item{{}, {{}, camera_.world({left + image_steps_width_ / 2, top + text_height / 2})}, &mesh, image_steps_texture};
    geometry_.append(std::span{&item, 1});
    scene_.images.emplace(image_steps_texture, image_steps_label_);
}

void Viewport::append_bone_names(double unit) {
    const auto hovered = hovered_bone();
    QStringList names;
    std::vector<std::pair<ObjectId, Vector2>> origins;
    const auto collect = [&](bool selected) {
        for (const auto& bone : scene_.bones) {
            if (names.size() == label_limit) return;
            if ((std::ranges::find(selected_, bone.id) != selected_.end()) != selected) continue;
            const bool named = bone.id == hovered;
            if (!bone_names_ && !named) continue;
            if (!selected && !bone.in_active_clip && !named) continue;
            const auto screen = camera_.screen(bone.origin);
            if (screen.x < -label_width || screen.x > width() ||
                screen.y < -label_height || screen.y > height()) continue;
            if (const auto record = document().object(bone.id)) {
                const auto name = QString::fromStdString(record->name);
                bool duplicate = false;
                for (std::size_t i = 0; i < origins.size(); ++i) {
                    if (origins[i].first == bone.id) { duplicate = true; break; }
                    if (names[static_cast<int>(i)] != name) continue;
                    const auto other = camera_.screen(origins[i].second);
                    if (std::hypot(other.x - screen.x, other.y - screen.y) < label_height) {
                        duplicate = true;
                        break;
                    }
                }
                if (duplicate) continue;
                names.append(name);
                origins.emplace_back(bone.id, bone.origin);
            }
        }
    };
    const auto target_id = hovered_target();
    if (const auto target = std::ranges::find(scene_.targets, target_id, &ViewportScene::TargetOverlay::id);
        target != scene_.targets.end())
        if (const auto record = document().object(target_id)) {
            names.append(QString::fromStdString(record->name));
            origins.emplace_back(target_id, target->link ? link_mark(*target) : target->position);
        }
    if (bone_names_ || hovered) {
        collect(true);
        collect(false);
    }
    if (names.empty()) return;
    const int columns = std::min(label_columns, static_cast<int>(names.size()));
    const int rows = (static_cast<int>(names.size()) + columns - 1) / columns;
    const double dpr = devicePixelRatio();
    const int cell_width = qRound(label_width * dpr);
    const int cell_height = qRound(label_height * dpr);
    if (names != bone_name_lines_ || dpr != bone_name_dpr_) {
        QImage raster(cell_width * columns, cell_height * rows, QImage::Format_RGBA8888);
        if (raster.isNull()) return;
        raster.fill(Qt::transparent);
        QPainter painter(&raster);
        auto font = QApplication::font();
        font.setPixelSize(qRound(11 * dpr));
        painter.setFont(font);
        const int padding = qRound(5 * dpr);
        bone_name_widths_.clear();
        for (int i = 0; i < names.size(); ++i) {
            const QRect cell(i % columns * cell_width, i / columns * cell_height, cell_width, cell_height);
            const auto label = painter.fontMetrics().elidedText(names[i], Qt::ElideRight, cell_width - 2 * padding);
            const int text_width = painter.fontMetrics().horizontalAdvance(label);
            bone_name_widths_.push_back((text_width + padding * 2) / dpr);
            // A dark edge keeps the name readable without a box that covers the artwork.
            QPainterPath text;
            const auto metrics = painter.fontMetrics();
            text.addText(cell.left() + padding, cell.top() + (cell.height() + metrics.ascent() - metrics.descent()) / 2.0,
                         font, label);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.strokePath(text, QPen(QColor(12, 15, 20, 235), 3 * dpr, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.fillPath(text, QColor(246, 238, 225));
        }
        painter.end();
        const auto size = static_cast<std::size_t>(raster.sizeInBytes());
        bone_name_atlas_ = std::make_shared<render::Image>(render::Image{
            static_cast<std::uint32_t>(raster.width()), static_cast<std::uint32_t>(raster.height()),
            {raster.constBits(), raster.constBits() + size}});
        bone_name_lines_ = names;
        bone_name_dpr_ = dpr;
    }
    std::vector<QLineF> shafts;
    // Names of a rig start on the side that faces away from its middle.
    std::map<ObjectId, std::pair<double, int>> middles;
    std::map<ObjectId, ObjectId> rigs;
    for (const auto& bone : scene_.bones) {
        const auto from = camera_.screen(bone.origin), to = camera_.screen(bone.tip);
        shafts.emplace_back(from.x, from.y, to.x, to.y);
        auto& [sum, count] = middles[rigs[bone.id] = scene_.rig_of(bone.id)];
        sum += from.x;
        ++count;
    }
    if (target_id) rigs[target_id] = scene_.rig_of(target_id);
    for (std::size_t i = 0; i < origins.size(); ++i) {
        auto mesh = render::quad(static_cast<float>(label_width * unit), static_cast<float>(label_height * unit));
        const auto column = static_cast<float>(i % static_cast<std::size_t>(columns));
        const auto row = static_cast<float>(i / static_cast<std::size_t>(columns));
        for (auto& vertex : mesh.vertices) {
            vertex.u = ((camera_.flipped_x ? 1 - vertex.u : vertex.u) + column) / static_cast<float>(columns);
            vertex.v = (vertex.v + row) / static_cast<float>(rows);
        }
        const auto [bone, origin] = origins[i];
        const auto screen = camera_.screen(origin);
        const auto label_size = QSizeF(bone_name_widths_[i], label_height);
        const QPointF top_right(screen.x + 8, screen.y - label_height - 2);
        const QPointF top_left(screen.x - label_size.width() - 8, top_right.y());
        const std::array corners{top_right, top_left, QPointF(top_right.x(), screen.y + 3),
                                 QPointF(top_left.x(), screen.y + 3)};
        QRectF bounds;
        const auto fits = [&](const QRectF& candidate) {
            return QRectF(0, 0, width(), height()).contains(candidate) &&
                std::ranges::none_of(bone_label_hits_, [&](const auto& placed) {
                    return candidate.intersects(placed.bounds.adjusted(-2, -2, 2, 2));
                });
        };
        // A name that would sit at another joint misinforms. The selected and the hovered bone always keep theirs.
        const bool keep = bone == hovered || bone == target_id || std::ranges::find(selected_, bone) != selected_.end();
        const auto misleading = [&](const QRectF& candidate) {
            const auto distance = [&](Vector2 joint) {
                const auto at = camera_.screen(joint);
                return std::hypot(at.x - std::clamp(at.x, candidate.left(), candidate.right()),
                                  at.y - std::clamp(at.y, candidate.top(), candidate.bottom()));
            };
            const auto own = distance(origin);
            return std::ranges::any_of(origins, [&](const auto& other) {
                return other.first != bone && other.second != origin && distance(other.second) < own;
            });
        };
        for (int ring = 0; ring <= (keep ? 4 : 0) && bounds.isEmpty(); ++ring) {
            const auto offset = ring * (label_height + 3);
            // The clearest corner wins. An equal one keeps the last place, and then the side away from the rig's middle.
            const auto& [sum, count] = middles[rigs[bone]];
            const std::size_t outward = screen.x < sum / count - 1 ? 1 : 0;
            const auto last = bone_name_corners_.find(bone);
            std::array<std::tuple<int, bool, bool, std::size_t>, 4> order;
            for (std::size_t corner = 0; corner < order.size(); ++corner) {
                const QRectF at(corners[corner] + QPointF(0, corner < 2 ? -offset : offset), label_size);
                order[corner] = {covered_bones(at, shafts), last == bone_name_corners_.end() || last->second != corner,
                                 corner % 2 != outward, corner};
            }
            std::ranges::sort(order);
            for (const auto& candidate_place : order) {
                const auto place = std::get<3>(candidate_place);
                const auto& corner = corners[place];
                const bool above = corner.y() < screen.y;
                const QRectF candidate(corner + QPointF(0, above ? -offset : offset), label_size);
                if (!fits(candidate) || (!keep && misleading(candidate))) continue;
                bounds = candidate;
                bone_name_corners_[bone] = place;
                if (ring > 0) {
                    const auto edge = bounds.center().x() > screen.x ? bounds.left() : bounds.right();
                    geometry_.line(origin, camera_.world({edge, bounds.center().y()}), unit,
                                   {0.68f, 0.77f, 0.86f, 0.78f});
                }
                break;
            }
        }
        if (bounds.isEmpty()) continue;
        // The name of a target goes when the pointer leaves the target, so it cannot be clicked.
        bone_label_hits_.push_back({bounds, bone == target_id ? ObjectId{} : bone});
        const auto center = camera_.world({bounds.left() + label_width / 2., bounds.center().y()});
        const render::Item item{{}, {{}, center}, &mesh, bone_name_texture};
        geometry_.append(std::span{&item, 1});
    }
    scene_.images.emplace(bone_name_texture, bone_name_atlas_);
}

Viewport::Viewport(std::function<void(QSize)> presented, std::function<void()> failed,
                   bool test_device_failure, const QString& project_file)
    : presented_(std::move(presented)), failed_(std::move(failed)), test_device_failure_(test_device_failure),
      scene_(project_file) {
    setSurfaceType(viewport_surface_type());
}

Viewport::~Viewport() = default;

bool Viewport::event(QEvent* event) {
    if ((event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut ||
         event->type() == QEvent::Show || event->type() == QEvent::Hide ||
         event->type() == QEvent::PlatformSurface) &&
        qEnvironmentVariableIsSet("DYNAMO_TRACE_CAPTURE")) {
        qInfo() << "Capture viewport lifecycle" << capture_sequence_ << event->type()
                << "active" << isActive() << "exposed" << isExposed();
    }
    if (point_weights_ && point_weights_->edit == PointEdit::typing) {
        if (event->type() == QEvent::ShortcutOverride) {
            event->accept();
            return true;
        }
        if (event->type() == QEvent::KeyPress && type_point_share(*static_cast<QKeyEvent*>(event))) return true;
    }
    switch (event->type()) {
    case QEvent::PlatformSurface:
        if (static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() ==
            QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
            renderer_.reset();
            retry_window_.invalidate();
        }
        break;
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
        if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Control) hold_command_key(event->type() == QEvent::KeyPress);
        break;
    case QEvent::FocusOut:
        hold_command_key(false);
        if (mesh_gesture_ && mesh_gesture_->transform != FfdTransform::translate)
            cancel_input();
        break;
    case QEvent::Leave:
        if (outline_pointer_) {
            outline_pointer_.reset();
            schedule_draw();
        }
        break;
    case QEvent::DragEnter:
    case QEvent::DragMove:
    case QEvent::DragLeave:
    case QEvent::Drop:
        if (drag_images(*event)) return true;
        break;
    case QEvent::Resize:
        schedule_draw();
        break;
    case QEvent::DevicePixelRatioChange:
        if (renderer_) {
            update_surface_scale(*this);
        }
        schedule_draw();
        break;
    default:
        break;
    }
    return QWindow::event(event);
}

QStringList Viewport::image_files(const QMimeData& mime) {
    QStringList files;
    for (const auto& url : mime.urls())
        if (const auto file = url.toLocalFile(); file.endsWith(".png", Qt::CaseInsensitive)) files.push_back(file);
    return files;
}

bool Viewport::drag_images(QEvent& event) {
    if (event.type() == QEvent::DragLeave) return true;
    auto& drag = static_cast<QDropEvent&>(event);
    const auto files = image_files(*drag.mimeData());
    if (files.empty() || !images_dropped_ || pressed_button_ != Qt::NoButton ||
        !drag.possibleActions().testFlag(Qt::CopyAction)) {
        drag.ignore();
        return true;
    }
    drag.setDropAction(Qt::CopyAction);
    drag.accept();
    const Vector2 position{drag.position().x(), drag.position().y()};
    if (event.type() != QEvent::Drop) return true;
    scene_.prepare();
    const auto world = camera_.world(position);
    // The drag ends first, because the other application waits for this event.
    QTimer::singleShot(0, this, [this, files, world] { images_dropped_(files, world); });
    schedule_draw();
    return true;
}

void Viewport::exposeEvent(QExposeEvent*) {
    if (qEnvironmentVariableIsSet("DYNAMO_TRACE_CAPTURE"))
        qInfo() << "Capture viewport exposure" << capture_sequence_ << isExposed()
                << "active" << isActive() << "size" << size();
    if (isExposed()) {
        // Reset the retry window on exposure return so transient exposure
        // loss during startup does not consume the 5 s deadline.
        retry_window_.invalidate();
        schedule_draw();
    } else {
        if (paint_gesture_) cancel_input();
        // Do not invalidate the retry window on transient exposure loss;
        // keep the existing deadline so recovery can still occur.
    }
}

void Viewport::schedule_draw(int delay_ms) {
    if (draw_pending_) {
        return;
    }
    draw_pending_ = true;
    QTimer::singleShot(delay_ms, this, [this] {
        draw_pending_ = false;
        draw();
    });
}

void Viewport::draw() {
    if (pixel_test_) ++pixel_draw_attempts_;
    if (failed_permanently_) return;
    if (resize_timing_ && resize_timing_->draw_start_ns == 0 && isExposed() && !size().isEmpty() &&
        size() * devicePixelRatio() != resize_previous_pixels_) {
        resize_timing_->draw_start_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - resize_timing_->requested_at).count();
    }
    if (!isExposed() || size().isEmpty()) {
        if (startup_draw_observer_ && !isExposed())
            startup_draw_observer_(StartupDraw::unexposed);
        if (!capture_path_.isEmpty() && qEnvironmentVariableIsSet("DYNAMO_TRACE_CAPTURE"))
            qInfo() << "Capture waiting for exposure" << capture_request_ << isExposed() << size() << capture_timer_.elapsed();
        if (renderer_) {
            if (pixel_test_ && renderer_->capture_pending()) ++pixel_hidden_polls_;
            if (renderer_->poll_capture()) schedule_draw(16);
        }
        // Retry draw after a short delay when exposure is transiently lost
        // during startup, instead of giving up immediately.
        if (!isExposed() && startup_draw_observer_)
            schedule_draw(32);
        return;
    }
    if (!renderer_) {
        renderer_ = make_renderer(*this, test_device_failure_);
        renderer_->gpu_deformation(gpu_deformation_);
        renderer_->profile(benchmark_count_ != 0 || rig_benchmark_ || animation_bench_count_ != 0 ||
                           outline_benchmark_.has_value());
    }
    QElapsedTimer elapsed;
    elapsed.start();
    if (weight_cleanup_ && !weight_cleanup_ready()) cancel_weight_cleanup();
    if (weight_copy_ && !weight_copy_ready()) cancel_weight_copy();
    if (boundary_weld_ && !boundary_weld_ready()) cancel_boundary_weld();
    scene_.prepare();
    const bool revision_changed = selection_revision_ != document().revision();
    prune_object_selection();
    if (stack_preview_ && !stack_preview_current()) stack_preview_.reset();
    show_weights();
    if (input_actions_) {
        const bool animate = input_actions_->mode() == input::EditorMode::animate;
        if (availability_dirty_ || revision_changed || availability_animate_ != animate) {
            input_actions_->refresh_availability();
            availability_dirty_ = false;
            availability_animate_ = animate;
        }
    }
    if (animation_bench_count_)
        scene_.profile_animation_frame(animation_bench_count_);
    if (rig_benchmark_) {
        QElapsedTimer update;
        update.start();
        scene_.benchmark_pose();
        rig_update_ms_ = static_cast<double>(update.nsecsElapsed()) / 1e6;
    }
    // A mesh that was made and selected before this frame is only drawn now.
    follow_mesh_tool();
    update_camera_size();
    auto& items = scene_.items;
    for (auto& item : items)
        item.filter = nearest_ ? render::Filter::nearest : render::Filter::linear;
    const auto previous_layout = animate_layout_previous_size_;
    const bool layout_shrank = previous_layout.isValid() &&
        (width() < previous_layout.width() || height() < previous_layout.height());
    if ((!framed_ || layout_shrank) && !items.empty()) {
        BoundingBox2D all;
        for (const auto& item : items) {
            const auto item_bounds = render::bounds(item);
            if (!item_bounds.empty()) {
                all.expand(item_bounds.minimum);
                all.expand(item_bounds.maximum);
            }
        }
        for (const auto& hitbox : scene_.evaluated_hitboxes) {
            all.expand(hitbox.bounds.minimum); all.expand(hitbox.bounds.maximum);
        }
        if (!framed_) {
            camera_.frame(all);
        } else if (!all.empty()) {
            const auto a = camera_.screen(all.minimum), b = camera_.screen(all.maximum);
            if (std::min(a.x, b.x) < 0 || std::max(a.x, b.x) > camera_.viewport.x ||
                std::min(a.y, b.y) < 0 || std::max(a.y, b.y) > camera_.viewport.y) {
                const auto zoom = camera_.zoom;
                camera_.frame(all);
                camera_.zoom = std::min(camera_.zoom, zoom);
            }
        }
        framed_ = true;
    }
    if (previous_layout.isValid() && size() != previous_layout) animate_layout_previous_size_ = {};
    if (animated_)
        scene_.animate();
    geometry_.rebuild({});
    const auto first_corner = camera_.world({0, 0}), last_corner = camera_.world(camera_.viewport);
    const Vector2 top_left{std::min(first_corner.x, last_corner.x), first_corner.y};
    const Vector2 bottom_right{std::max(first_corner.x, last_corner.x), last_corner.y};
    const auto unit = 1 / camera_.zoom;
    if (grid_) {
        const auto step = std::pow(2.0, std::ceil(std::log2(34 * unit)));
        // Quiet lines keep the artwork in front. Every fourth line is slightly stronger.
        const auto grid = [step](double at) {
            const bool major = std::fmod(std::abs(std::round(at / step)), 4) == 0;
            return major ? render::Color{0.060f, 0.080f, 0.110f, 0.75f} : render::Color{0.036f, 0.048f, 0.068f, 0.7f};
        };
        for (double x = std::ceil(top_left.x / step) * step; x <= bottom_right.x; x += step)
            geometry_.line({x, top_left.y}, {x, bottom_right.y}, unit, grid(x));
        for (double y = std::ceil(bottom_right.y / step) * step; y <= top_left.y; y += step)
            geometry_.line({top_left.x, y}, {bottom_right.x, y}, unit, grid(y));
        geometry_.line({top_left.x, 0}, {bottom_right.x, 0}, unit, {0.43f, 0.14f, 0.12f, 0.8f});
        geometry_.line({0, top_left.y}, {0, bottom_right.y}, unit, {0.13f, 0.39f, 0.24f, 0.8f});
        geometry_.circle({}, 5 * unit, unit, {0.8f, 0.83f, 0.9f, 0.8f});
    }
    if (pixel_test_) {
        geometry_.rebuild({});
        camera_.center = {};
        camera_.zoom = 1;
        const auto tile =
            render::quad(static_cast<float>(camera_.viewport.x / 4), static_cast<float>(camera_.viewport.y));
        std::array<render::Item, 8> sample{};
        for (std::size_t i = 0; i < 4; ++i) {
            const auto pos = (static_cast<double>(i) - 1.5) * camera_.viewport.x / 4;
            sample[i * 2] = {{},
                             {{}, {pos, 0}},
                             &tile,
                             0,
                             render::Blend::normal,
                             render::Filter::nearest,
                             {0.28f, 0.52f, 0.72f, 1}};
            sample[i * 2 + 1] = {{},
                                 {{}, {pos, 0}},
                                 &tile,
                                 0,
                                 static_cast<render::Blend>(i),
                                 render::Filter::nearest,
                                 {0.62f, 0.30f, 0.16f, 0.47f}};
        }
        geometry_.append(sample);
        if (pixels_done_ && !renderer_->capture_pending())
            renderer_->capture([this](render::Image image) {
                bool ok = image.width >= 4 && image.height > 0;
                for (unsigned i = 0; i < 4 && ok; ++i) {
                    const auto expected =
                        render::composite({0.62f, 0.30f, 0.16f, 0.47f}, {0.28f, 0.52f, 0.72f, 1},
                                          static_cast<render::Blend>(i));
                    const auto offset =
                        (std::size_t{image.height / 2} * image.width + image.width * (2 * i + 1) / 8) * 4;
                    for (std::size_t c = 0; c < 3; ++c) {
                        const auto linear = expected[c];
                        const auto encoded = linear <= 0.0031308f
                                                 ? 12.92f * linear
                                                 : 1.055f * std::pow(linear, 1 / 2.4f) - 0.055f;
                        ok &= std::abs(static_cast<float>(image.rgba[offset + c]) - 255 * encoded) <= 3;
                    }
                }
                auto callback = std::exchange(pixels_done_, {});
                if (callback)
                    QTimer::singleShot(0, this, [callback = std::move(callback), ok] { callback(ok); });
            });
    } else if (benchmark_count_) {
        const auto n = static_cast<std::size_t>(std::ceil(std::sqrt(static_cast<double>(benchmark_count_))));
        std::vector<render::Item> workload;
        workload.reserve(benchmark_count_);
        const auto across = camera_.viewport.x / camera_.zoom / static_cast<double>(n);
        const auto down = camera_.viewport.y / camera_.zoom / static_cast<double>(n);
        const auto scale = std::min(across, down) / 200;
        for (std::size_t i = 0; i < benchmark_count_; ++i) {
            const Vector2 center{top_left.x + (static_cast<double>(i % n) + 0.5) * across,
                                 top_left.y - (static_cast<double>(i / n) + 0.5) * down};
            workload.push_back(
                {{}, {{scale, 0, 0, scale}, center}, &scene_.sprite, multiple_textures_ ? i % 3 + 1 : 1});
        }
        geometry_.append(workload);
    } else {
        draw_mesh_edit();
        draw_stack_preview();
    }
    if (wire_)
        for (const auto& item : items) {
            if (!item.mesh || !item.visible)
                continue;
            const auto& m = *item.mesh;
            const auto vertex = [&](std::uint32_t i) {
                const auto v = m.vertices[i];
                return item.transform.local_to_world({v.x, v.y});
            };
            for (std::size_t i = 0; i < m.indices.size(); i += 3)
                for (std::size_t j = 0; j < 3; ++j)
                    geometry_.line(vertex(m.indices[i + j]), vertex(m.indices[i + (j + 1) % 3]), unit,
                                   {0.8f, 0.85f, 0.95f, 0.62f});
            for (const auto& v : m.vertices) {
                const auto p = item.transform.local_to_world({v.x, v.y});
                geometry_.line(p - Vector2{2 * unit, 0}, p + Vector2{2 * unit, 0}, 3 * unit,
                               {0.9f, 0.95f, 1, 1});
            }
        }
    if (overlays_) {
        for (const auto& path : scene_.evaluated_paths) {
            if (path.knots.size() < 2) continue;
            const bool selected = std::ranges::find(selected_, path.id) != selected_.end();
            constexpr render::Color color{0.25f, 0.9f, 0.8f, 1};
            const auto segments = path.knots.size() - (path.closed ? 0 : 1);
            for (std::size_t i = 0; i < segments; ++i) {
                const auto& start = path.knots[i];
                const auto& end = path.knots[(i + 1) % path.knots.size()];
                auto previous = start.position.position;
                for (int step = 1; step <= 24; ++step) {
                    const double t = step / 24.0;
                    const auto a = lerp(start.position.position, start.outgoing.position, t);
                    const auto b = lerp(start.outgoing.position, end.incoming.position, t);
                    const auto c = lerp(end.incoming.position, end.position.position, t);
                    const auto point = lerp(lerp(a, b, t), lerp(b, c, t), t);
                    geometry_.line(previous, point, 2 * unit, color);
                    previous = point;
                }
            }
            if (selected) for (const auto& knot : path.knots) {
                geometry_.line(knot.position.position, knot.incoming.position, unit, color);
                geometry_.line(knot.position.position, knot.outgoing.position, unit, color);
                geometry_.circle(knot.position.position, 4 * unit, unit, color);
            }
        }
        for (const auto& clip : scene_.clipping_overlay) {
            if (std::ranges::find(selected_, clip.id) == selected_.end() || scene_.is_put_away(clip.id)) continue;
            const auto& vertices = clip.mesh.vertices;
            for (std::size_t i = 0; i < vertices.size(); ++i) {
                const auto& a = vertices[i];
                const auto& b = vertices[(i + 1) % vertices.size()];
                geometry_.line({a.x, a.y}, {b.x, b.y}, 2 * unit, {0.75f, 0.5f, 1, 1});
            }
        }
        for (const auto& hitbox : scene_.evaluated_hitboxes) {
            const bool selected = std::ranges::find(selected_, hitbox.id) != selected_.end();
            const render::Color color = selected ? render::Color{1, 0.67f, 0.18f, 1} :
                                                   render::Color{0.25f, 0.9f, 0.65f, 0.85f};
            for (std::size_t i = 0; i < hitbox.vertices.size(); ++i)
                geometry_.line(hitbox.vertices[i], hitbox.vertices[(i + 1) % hitbox.vertices.size()],
                               (selected ? 2 : 1.5) * unit, color);
        }
        if (const auto& ghosts = scene_.ghost_settings(); !ghosts.textured)
            for (const auto& ghost : scene_.ghosts)
                geometry_.line(ghost.origin, ghost.tip, 2 * unit, ghost_color(ghost.future, 1));
        hovered_label_ = {};
        if (bone_names_ && outline_pointer_ && pressed_button_ == Qt::NoButton)
            for (const auto& label : std::views::reverse(bone_label_hits_))
                if (label.bounds.contains(QPointF(outline_pointer_->x, outline_pointer_->y))) {
                    hovered_label_ = label.bone;
                    break;
                }
        if (show_bones_ || bone_picked_ || picks_paint_bone()) draw_bones(unit);
        if (motion_path_ && !pixel_test_ && !benchmark_count_) draw_motion_path(unit);
        for (const auto id : selected_) {
            const auto point = evaluated_point(id);
            if (!point) continue;
            const auto axis = point->linear * Vector2{1, 0};
            const auto size = std::hypot(axis.x, axis.y);
            if (!(size > 0) || !std::isfinite(size)) continue;
            constexpr render::Color yellow{1, 0.8f, 0.3f, 1};
            geometry_.circle(point->translation, 4 * unit, unit, yellow);
            geometry_.line(point->translation, point->translation + axis * (18 * unit / size), 2 * unit, yellow);
        }
        const auto lit_target = hovered_target();
        // The clip moves one rig. The rings of the others fade with their bones.
        const bool clip_rig = std::ranges::contains(scene_.targets, true, &ViewportScene::TargetOverlay::in_active_clip);
        for (const auto& target : scene_.targets) {
            if (target.link ? !shows_link(target) : !shows_targets()) continue;
            const auto selected = std::ranges::find(selected_, target.id) != selected_.end();
            const bool lit = target.id == lit_target || std::ranges::contains(pointed_, target.id);
            const float strength = clip_rig && !target.in_active_clip ? 0.22f : 1.0f;
            render::Color pink = !target.diagnostic.isEmpty() ? render::Color{1, 0.25f, 0.20f, 1}
                : selected ? render::Color{1, 0.75f, 0.36f, 1} : render::Color{1, 0.30f, 0.60f, 0.92f};
            pink[3] *= strength;
            const auto fringe = coverage_fringe(unit, devicePixelRatio());
            const render::Color edge{0.004f, 0.006f, 0.01f, 0.85f * strength};
            const render::Color ring_color = lit ? render::Color{1, 1, 1, 1} : pink;
            geometry_.antialiased_line(target.origin, target.position, (selected ? 2 : 1) * unit, fringe,
                                       selected ? pink : render::Color{0.64f, 0.25f, 0.40f, 0.5f * strength});
            if (target.link) {
                // Two links of a chain along the line.
                const auto mark = link_mark(target);
                const auto along = target.position - target.origin;
                const auto length = std::hypot(along.x, along.y);
                const auto step = length > 0 ? along * (4 * unit / length) : Vector2{4 * unit, 0};
                for (const auto center : {mark - step, mark + step})
                    geometry_.ring(center, 5 * unit, 4 * unit, fringe, edge);
                for (const auto center : {mark - step, mark + step})
                    geometry_.ring(center, 5 * unit, 1.8 * unit, fringe, ring_color);
                continue;
            }
            if (selected && target.elbow) {
                geometry_.antialiased_line(target.origin, *target.elbow, 2 * unit, fringe, pink);
                geometry_.ring(*target.elbow, 5 * unit, 1.5 * unit, fringe, pink);
            }
            if (!target.diagnostic.isEmpty())
                geometry_.ring(target.position, 12 * unit, 1.5 * unit, fringe, pink);
            const auto arm = [&](Vector2 from, Vector2 to, double width, render::Color color) {
                geometry_.antialiased_line(target.position + from * unit, target.position + to * unit, width * unit, fringe, color);
            };
            geometry_.ring(target.position, 8 * unit, (lit ? 6 : 4.5) * unit, fringe, edge);
            // Four ticks point at the target and leave its joint visible.
            for (const auto direction : {Vector2{1, 0}, Vector2{-1, 0}, Vector2{0, 1}, Vector2{0, -1}})
                arm(direction * 8, direction * 13, 2, ring_color);
            geometry_.ring(target.position, 8 * unit, (lit ? 3 : 2) * unit, fringe, ring_color);
        }
    }
    if (overlays_) {
        constexpr render::Color outline{1, 0.61f, 0.22f, 1};
        if (!pixel_test_ && !benchmark_count_) {
            if (outline_benchmark_) {
                QElapsedTimer outline_timer;
                outline_timer.start();
                if (*outline_benchmark_) {
                    for (const auto& item : items)
                        if (std::ranges::find(selected_, item.id) != selected_.end())
                            geometry_.rectangle(render::bounds(item), unit, outline);
                } else {
                    draw_attachment_outlines(unit);
                }
                outline_preparation_ms_ = static_cast<double>(outline_timer.nsecsElapsed()) / 1e6;
            } else {
                draw_attachment_outlines(unit);
            }
        }
        draw_mesh_selection(unit);
        draw_shown_mesh(unit);
        draw_image_trace(unit);
        if (const auto gizmo = transform_gizmo()) draw_gizmo(*gizmo, unit);
    }
    if (box_) {
        BoundingBox2D box;
        box.expand(camera_.world(box_start_));
        box.expand(camera_.world(last_));
        geometry_.rectangle(box, unit, {0.5f, 0.8f, 1, 1});
    }
    if (bone_creation_) {
        const auto& shape = *bone_creation_;
        constexpr render::Color color{1, 0.63f, 0.2f, 1};
        append_bone_shape(geometry_, shape.start, shape.end, unit, coverage_fringe(unit, devicePixelRatio()), color,
                          {1, 1, 1, 0.9f});
    }
    if (overlays_ && scene_.posed() && !pixel_test_ && !benchmark_count_) draw_pose_frame(unit);
    if (overlays_ && !pixel_test_ && !benchmark_count_) {
        draw_image_steps(unit);
        draw_drag_change(unit);
        draw_weight_rows(unit);
        draw_point_list(unit, point_list_texture);
    }
    bone_label_hits_.clear();
    if (overlays_ && (hovered_target() || bone_names_ || ((show_bones_ || bone_picked_ || picks_paint_bone()) && hovered_bone()))) append_bone_names(unit);
    const auto [background_red, background_green, background_blue, opaque] = background_color();
    const wgpu::Color background{background_red, background_green, background_blue, opaque};
    if (!capture_path_.isEmpty() && !renderer_->capture_pending()) {
        const bool trace = qEnvironmentVariableIsSet("DYNAMO_TRACE_CAPTURE");
        const auto capture_id = capture_request_;
        const auto timer = capture_timer_;
        if (trace) qInfo() << "Capture frame offered" << capture_id << document().revision()
                           << size() * devicePixelRatio() << "elapsed ms" << timer.elapsed();
        renderer_->capture([this, capture_id, trace, timer, path = std::exchange(capture_path_, {}),
                            finished = std::exchange(capture_done_, {})](render::Image image) mutable {
            if (trace) qInfo() << "Capture mapped pixels" << capture_id << image.width << image.height << image.rgba.size();
            const auto png = render::encode_png(image);
            QSaveFile file(path);
            const auto size = static_cast<qint64>(png.size());
            bool saved = false;
            if (!png.empty() && file.open(QIODevice::WriteOnly)) {
                const auto written = file.write(reinterpret_cast<const char*>(png.data()), size);
                if (written == size) saved = file.commit();
                else qWarning() << "Capture PNG write" << (written < 0 ? "failed" : "was short") << capture_id
                                << "expected bytes" << size << "actual bytes" << written << file.errorString();
            }
            if (trace) qInfo() << "Capture PNG publication" << capture_id << saved << size
                               << "elapsed ms" << timer.elapsed();
            if (finished)
                QTimer::singleShot(0, this, [finished = std::move(finished), saved, trace, capture_id] {
                    if (trace) qInfo() << "Capture completion delivered" << capture_id << saved;
                    finished(saved);
                });
        }, trace ? capture_id : 0);
    }
    const QSize pixels = size() * devicePixelRatio();
    const auto frame = renderer_->draw(static_cast<std::uint32_t>(pixels.width()),
                                       static_cast<std::uint32_t>(pixels.height()), geometry_, camera_, scene_.images,
                                       background, pixels != resize_previous_pixels_ ? resize_timing_ : nullptr);
    if (resize_timing_ && resize_timing_->submitted)
        resize_timing_.reset();
    scene_.images.erase(bone_name_texture);
    scene_.images.erase(pose_frame_texture);
    scene_.images.erase(image_steps_texture);
    scene_.images.erase(point_list_texture);
    switch (frame) {
    case FrameResult::waiting:
        if (pixel_test_) ++pixel_waits_;
        if (!retry_window_.isValid()) {
            if (qEnvironmentVariableIsSet("DYNAMO_TRACE_CAPTURE"))
                qInfo() << "Viewport waiting for drawable" << pixels << "exposed" << isExposed();
            retry_window_.start();
        }
        if (retry_window_.hasExpired(5000)) {
            qCritical("GPU viewport timed out waiting for a frame");
            fail();
            break;
        }
        schedule_draw(16);
        if (startup_draw_observer_) startup_draw_observer_(StartupDraw::waiting);
        break;
    case FrameResult::presented:
        if (pixel_test_) ++pixel_presentations_;
        retry_window_.invalidate();
        frame_ms_ = static_cast<double>(elapsed.nsecsElapsed()) / 1e6;
        // Event processing during draw may finish a readback after the handoff check.
        if (animated_ || renderer_->capture_pending() || !capture_path_.isEmpty())
            schedule_draw(16);
        if (outline_observer_) outline_observer_();
        presented_(pixels);
        break;
    case FrameResult::lost:
        if (pixel_test_) ++pixel_losses_;
        renderer_.reset();
        if (recovered_)
            fail();
        else {
            recovered_ = true;
            schedule_draw(16);
        }
        break;
    case FrameResult::failed:
        fail();
        break;
    }
}

void Viewport::fail() {
    renderer_.reset();
    failed_permanently_ = true;
    failed_();
}

namespace {
Vector2 point(QPointF position) { return {position.x(), position.y()}; }
} // namespace

void Viewport::fit_animate_layout(bool timeline_opened, QSize previous_size) {
    animate_layout_previous_size_ = timeline_opened ? previous_size : QSize{};
    if (timeline_opened) schedule_draw();
}

void Viewport::measure_resize(QSize previous_pixels, std::shared_ptr<ResizeTiming> timing) {
    resize_previous_pixels_ = previous_pixels;
    resize_timing_ = std::move(timing);
}

void Viewport::poll_resize_timing() {
    if (renderer_) renderer_->poll_resize_timing();
}

void Viewport::capture(const QString& path, std::function<void(bool)> done, std::uint64_t request) {
    capture_request_ = request ? request : reserve_capture_id();
    if (qEnvironmentVariableIsSet("DYNAMO_TRACE_CAPTURE")) {
        capture_timer_.start();
        qInfo() << "Capture requested" << capture_request_ << document().revision() << isExposed() << size();
    }
    capture_path_ = path;
    capture_done_ = std::move(done);
    schedule_draw();
}
bool Viewport::exercise_capture_teardown() {
    QTemporaryDir directory;
    if (!directory.isValid()) return false;
    const auto first = directory.filePath("in-flight.png");
    const auto second = directory.filePath("queued.png");
    struct Observations { int callbacks = 0, frames = 0; };
    const auto observed = std::make_shared<Observations>();
    auto first_owner = std::make_shared<int>(0);
    auto second_owner = std::make_shared<int>(0);
    const std::weak_ptr<int> in_flight = first_owner, queued = second_owner;
    QEventLoop wait;
    QTimer deadline;
    deadline.setSingleShot(true);
    connect(&deadline, &QTimer::timeout, &wait, &QEventLoop::quit);
    bool destroyed_pending = false;
    bool verified = false;
    std::unique_ptr<Viewport> window;
    window = std::make_unique<Viewport>([&](QSize) {
        const auto frame = ++observed->frames;
        if (frame == 1) {
            window->capture(first, [observed, owner = std::move(first_owner)](bool) { ++observed->callbacks; });
        } else if (frame == 2 && window->renderer_->capture_pending()) {
            window->capture(second, [observed, owner = std::move(second_owner)](bool) { ++observed->callbacks; });
            QTimer::singleShot(0, &wait, [&] {
                destroyed_pending = window->renderer_ && window->renderer_->capture_pending() &&
                    !window->capture_path_.isEmpty() && !in_flight.expired() && !queued.expired();
                QPointer<Viewport> lifetime(window.get());
                window.reset();
                QTimer::singleShot(0, &wait, [&, lifetime] {
                    verified = destroyed_pending && lifetime.isNull() && in_flight.expired() && queued.expired() &&
                        observed->callbacks == 0 && observed->frames == 2 &&
                        !QFileInfo::exists(first) && !QFileInfo::exists(second);
                    wait.quit();
                });
            });
        }
    }, [&] { wait.quit(); });
    window->resize(320, 240);
    window->show();
    deadline.start(5000);
    wait.exec();
    if (!verified)
        qWarning() << "Capture teardown failed" << destroyed_pending << observed->frames << observed->callbacks;
    else
        qInfo("Native capture teardown released queued and in-flight callbacks without publication or delivery");
    return verified;
}

void Viewport::benchmark(std::size_t count, bool multiple) {
    benchmark_count_ = count;
    multiple_textures_ = multiple;
}
void Viewport::pixel_test(std::function<void(bool)> done) {
    pixel_test_ = true;
    pixels_done_ = std::move(done);
    grid_ = false;
}
QString Viewport::pixel_test_status() const {
    return QStringLiteral("Pixel smoke exposed=%1 drawPending=%2 attempts=%3 presented=%4 waiting=%5 "
                          "losses=%6 renderer=%7 capturePending=%8 awaitingResult=%9 hiddenPolls=%10")
        .arg(isExposed()).arg(draw_pending_).arg(pixel_draw_attempts_).arg(pixel_presentations_)
        .arg(pixel_waits_).arg(pixel_losses_).arg(renderer_ != nullptr)
        .arg(renderer_ && renderer_->capture_pending()).arg(static_cast<bool>(pixels_done_)).arg(pixel_hidden_polls_);
}
std::optional<ViewportScene::BoneOverlay> Viewport::exercise_bone(ObjectId bone) {
    scene_.prepare();
    const auto found = std::ranges::find(scene_.bones, bone, &ViewportScene::BoneOverlay::id);
    return found == scene_.bones.end() ? std::nullopt : std::optional{*found};
}
void Viewport::exercise_drag(std::span<const Vector2> path, bool release) {
    scene_.prepare();
    const auto send = [this](QEvent::Type type, Vector2 world, Qt::MouseButton button, Qt::MouseButtons buttons) {
        const auto at = camera_.screen(world);
        const QPointF position(at.x, at.y);
        QMouseEvent event(type, position, position, button, buttons, {});
        QCoreApplication::sendEvent(this, &event);
    };
    send(QEvent::MouseButtonPress, path.front(), Qt::LeftButton, Qt::LeftButton);
    for (const auto world : path.subspan(1)) send(QEvent::MouseMove, world, Qt::NoButton, Qt::LeftButton);
    if (release) send(QEvent::MouseButtonRelease, path.back(), Qt::LeftButton, {});
}
bool Viewport::exercise_images_first() {
    const auto fail = [](int line) { qWarning() << "Mesh tab click check failed" << line; return false; };
    scene_.prepare();
    const auto kept = tab_;
    const auto selection = selected_;
    const bool showed_bones = std::exchange(show_bones_, true);
    int checked = 0;
    for (const auto& bone : scene_.bones) {
        const auto middle = bone.origin + (bone.tip - bone.origin) * 0.5;
        select_objects(std::vector<ObjectId>{});
        tab_ = input::EditorTab::rig;
        const auto* image = image_at(middle);
        if (!image || pick_bone(middle) != bone.id || pick_target(middle)) continue;
        const auto expected = image->id;
        const auto at = camera_.screen(middle);
        const QPointF position(at.x, at.y);
        tab_ = input::EditorTab::mesh;
        outline_pointer_ = at;
        const bool lit = hovered_object() == expected;
        QMouseEvent press(QEvent::MouseButtonPress, position, position, Qt::LeftButton, Qt::LeftButton, {});
        QMouseEvent release(QEvent::MouseButtonRelease, position, position, Qt::LeftButton, {}, {});
        QCoreApplication::sendEvent(this, &press);
        QCoreApplication::sendEvent(this, &release);
        const bool chosen = selected_.size() == 1 && selected_object() == expected;
        outline_pointer_.reset();
        if (!lit || !chosen) { tab_ = kept; return fail(__LINE__); }
        ++checked;
    }
    tab_ = kept;
    show_bones_ = showed_bones;
    select_objects(selection);
    if (!checked) return fail(__LINE__);
    qInfo() << "Mesh tab clicks choose the image over the bone on" << checked;
    return true;
}
bool Viewport::exercise_held_image(ObjectId image) {
    const auto fail = [](int line) { qWarning() << "Held image check failed" << line; return false; };
    select_object(image);
    scene_.prepare();
    const auto item = std::ranges::find(scene_.items, image, &render::Item::id);
    if (item == scene_.items.end()) return fail(__LINE__);
    const auto saved_mode = std::exchange(mode_, 'r');
    const auto saved_pointer = outline_pointer_;
    const auto restore = qScopeGuard([&] {
        mode_ = saved_mode;
        outline_pointer_ = saved_pointer;
        cancel_input();
    });
    const auto origin = camera_.screen(item->transform.translation);
    int other_parts = 0, bones = 0;
    for (int y = -40; y <= 40; y += 4)
        for (int x = -40; x <= 40; x += 4) {
            const Vector2 at{origin.x + x, origin.y + y};
            const auto world = camera_.world(at);
            if (std::hypot(x, y) > 40 || gizmo_part(at) != GizmoPart::none || pick_target(world)) continue;
            const auto* below = image_at(world);
            if (!pick_bone(world) && (!below || below->id == image)) continue;
            // Another part lies here, but a drag moves the selected image. The light shows what a click takes.
            // Only the white middle of the handles lies over a bone.
            const auto bone = held_image(world) ? ObjectId{} : pick_bone(world);
            const auto expected = bone ? bone : pick_bone(world) || !below ? image : below->id;
            bones += bone ? 1 : 0;
            outline_pointer_ = at;
            const auto lit = hovered_object();
            press_at_ = at;
            command_drag_ = false;
            pressed_object_ = pressed_target_ = {};
            pressed_below_.reset();
            press_below({at.x, at.y}, world);
            hold_selection();
            const auto pressed = pressed_object_;
            const auto below_press = pressed_below_.value_or(pressed);
            cancel_input();
            if (lit != expected || below_press != expected || pressed != (bone ? bone : image)) return fail(__LINE__);
            ++other_parts;
        }
    return (other_parts > 0 && bones > 0) || fail(__LINE__);
}
std::vector<ObjectId> Viewport::exercise_steps_at(Vector2 world) {
    change_selection({});
    image_steps_.reset();
    scene_.prepare();
    const auto at = camera_.screen(world);
    std::vector<ObjectId> chosen;
    for (int i = 0; i < 3; ++i) {
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, QPointF{at.x, at.y}, QPointF{at.x, at.y}, Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, {});
            QCoreApplication::sendEvent(this, &event);
        }
        chosen.push_back(selected_object());
        scene_.prepare();
    }
    image_steps_.reset();
    return chosen;
}
bool Viewport::exercise_image_steps() {
    const auto fail = [](int line) { qWarning() << "Image step check failed" << line; return false; };
    const auto selection = selected_;
    const auto saved_mode = std::exchange(mode_, 'g');
    const auto saved_pointer = outline_pointer_;
    const auto restore = qScopeGuard([&] {
        cancel_input();
        mode_ = saved_mode;
        outline_pointer_ = saved_pointer;
        change_selection(selection);
    });
    change_selection({});
    scene_.prepare();
    std::vector<ObjectId> stack;
    Vector2 at;
    for (int y = 20; y < height() - 20 && stack.empty(); y += 4)
        for (int x = 20; x < width() - 20 && stack.empty(); x += 4) {
            const Vector2 here{double(x), double(y)};
            const auto images = images_at(camera_.world(here));
            if (images.size() < 2 || !steps_images(here)) continue;
            // The handles of a chosen image must not lie over the place that is clicked.
            if (std::ranges::any_of(images, [&](const auto* image) {
                    const auto origin = camera_.screen(image->transform.translation);
                    return std::hypot(origin.x - x, origin.y - y) < 60;
                })) continue;
            for (const auto* image : images) stack.push_back(image->id);
            at = here;
        }
    if (stack.empty()) return fail(__LINE__);
    const auto send = [&](QEvent::Type type, Vector2 to, bool down, Qt::KeyboardModifiers keys = {}) {
        const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent event(type, QPointF{to.x, to.y}, QPointF{to.x, to.y}, button, down ? Qt::LeftButton : Qt::NoButton, keys);
        QCoreApplication::sendEvent(this, &event);
    };
    const auto click = [&](Vector2 to, bool quick = false, Qt::KeyboardModifiers keys = {}) {
        send(quick ? QEvent::MouseButtonDblClick : QEvent::MouseButtonPress, to, true, keys);
        send(QEvent::MouseButtonRelease, to, false, keys);
    };
    const auto revision = document().revision();
    send(QEvent::MouseMove, at, false);
    // Slow and quick clicks take one image after the other and begin again after the last.
    for (std::size_t i = 0; i < 2 * stack.size() + 1; ++i) {
        click(at, i % 2 == 1);
        if (selected_ != std::vector{stack[i % stack.size()]}) return fail(__LINE__);
        const auto images = stepped_images(at);
        if (images.size() != stack.size() || hovered_attachment() != images[i % stack.size()]) return fail(__LINE__);
        geometry_ = {};
        draw_image_steps(1 / camera_.zoom);
        if (!image_steps_text_.endsWith(QStringLiteral(" %1/%2").arg(i % stack.size() + 1).arg(stack.size())) ||
            geometry_.vertices.empty()) return fail(__LINE__);
    }
    // Shift keeps the image, a small tremble goes on, and a move away starts over, also after the pointer came back.
    click(at, false, Qt::ShiftModifier);
    if (selected_ != std::vector{stack[0]}) return fail(__LINE__);
    send(QEvent::MouseMove, at + Vector2{2, 1}, false);
    click(at + Vector2{2, 1});
    if (selected_ != std::vector{stack[1]}) return fail(__LINE__);
    send(QEvent::MouseMove, at + Vector2{12, 0}, false);
    send(QEvent::MouseMove, at, false);
    if (!stepped_images(at).empty()) return fail(__LINE__);
    click(at);
    if (selected_ != std::vector{stack[0]}) return fail(__LINE__);
    click(at);
    // A view that moved starts over as well.
    camera_.pan({9, 0});
    if (!stepped_images(at).empty()) return fail(__LINE__);
    camera_.pan({-9, 0});
    image_steps_.reset();
    // Hidden bones take no click.
    const bool showed = std::exchange(show_bones_, false);
    const bool hidden_answer = std::ranges::any_of(scene_.bones, [&](const auto& bone) { return bool(pick_bone(bone.origin)); });
    show_bones_ = showed;
    if (hidden_answer) return fail(__LINE__);
    change_selection({});
    image_steps_.reset();
    click(at);
    click(at);
    send(QEvent::MouseMove, at + Vector2{12, 0}, false);
    send(QEvent::MouseMove, at, false);
    // A drag takes the image that was chosen behind the others, although the pointer left the place before. The light
    // shows what a click takes there.
    if (document().revision() != revision || hovered_attachment()->id != stack[0]) return fail(__LINE__);
    const auto before = document().object(stack[1]);
    const auto front = document().object(stack[0]);
    send(QEvent::MouseButtonPress, at, true);
    for (const double way : {8.0, 24.0, 40.0}) send(QEvent::MouseMove, at + Vector2{way, 0}, true);
    send(QEvent::MouseButtonRelease, at + Vector2{40, 0}, false);
    if (document().revision() != revision + 1 || document().object(stack[0]) != front || document().object(stack[1]) == before ||
        selected_ != std::vector{stack[1]}) return fail(__LINE__);
    if (!document().undo() || document().object(stack[1]) != before) return fail(__LINE__);
    scene_.prepare();
    qInfo("Clicks at one place step through %zu images", stack.size());
    return true;
}
bool Viewport::exercise_drag_anywhere(ObjectId bone, ObjectId target) {
    const auto fail = [](int line) { qWarning() << "Drag from anywhere failed" << line; return false; };
    const auto saved_mode = mode_;
    const auto selection = selected_;
    const auto restore = qScopeGuard([&] {
        cancel_input();
        mode_ = saved_mode;
        change_selection(selection);
    });
    const auto send = [&](QEvent::Type type, Vector2 to, bool down) {
        const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent event(type, QPointF{to.x, to.y}, QPointF{to.x, to.y}, button, down ? Qt::LeftButton : Qt::NoButton, {});
        QCoreApplication::sendEvent(this, &event);
    };
    const auto drag = [&](Vector2 from, Vector2 way) {
        send(QEvent::MouseMove, from, false);
        send(QEvent::MouseButtonPress, from, true);
        for (const double part : {0.3, 0.6, 1.0}) send(QEvent::MouseMove, from + way * part, true);
    };
    const auto place = [&](const auto& accepts) -> std::optional<Vector2> {
        for (int y = 30; y < height() - 30; y += 6)
            for (int x = 30; x < width() - 30; x += 6)
                if (const Vector2 at{double(x), double(y)}; drags_selection(at) && accepts(at)) return at;
        return {};
    };
    const auto pivot_way = [&](Vector2 at) {
        const auto away = at - camera_.screen(transform_gizmo()->center);
        return std::hypot(away.x, away.y);
    };
    const auto before = document().object(bone);
    for (const char tool : {'g', 'r', 's'})
        for (const bool over_image : {false, true}) {
            mode_ = tool;
            change_selection({bone});
            scene_.prepare();
            const auto at = place([&](Vector2 here) { return bool(image_at(camera_.world(here))) == over_image && pivot_way(here) > 25; });
            if (!at) { if (over_image) continue; return fail(__LINE__); }
            const auto revision = document().revision();
            drag(*at, {18, 26});
            const auto change = scene_.drag_change();
            geometry_ = {};
            draw_drag_change(1 / camera_.zoom);
            if (!change || change->mode != tool || geometry_.vertices.empty() || selected_ != std::vector{bone}) return fail(__LINE__);
            // Escape restores the bone, and a finished drag is one step.
            cancel_input();
            if (document().revision() != revision) return fail(__LINE__);
            drag(*at, {18, 26});
            send(QEvent::MouseButtonRelease, *at + Vector2{18, 26}, false);
            if (document().revision() != revision + 1 || document().object(bone) == before || !document().undo() ||
                document().object(bone) != before) return fail(__LINE__);
            scene_.prepare();
        }
    // A press right after a click arrives as a double click. It keeps the selection and drags as well.
    mode_ = 'g';
    change_selection({bone});
    scene_.prepare();
    if (const auto at = place([&](Vector2 here) { return pivot_way(here) > 25; })) {
        QMouseEvent quick(QEvent::MouseButtonDblClick, QPointF{at->x, at->y}, QPointF{at->x, at->y}, Qt::LeftButton, Qt::LeftButton, {});
        QCoreApplication::sendEvent(this, &quick);
        send(QEvent::MouseMove, *at + Vector2{20, 0}, true);
        const bool drags = scene_.dragging() && selected_ == std::vector{bone};
        cancel_input();
        if (!drags) return fail(__LINE__);
    }
    // A selection without handles says so, and nothing else moves instead.
    if (const auto owner = document().object(bone)->parent) {
        change_selection({owner});
        scene_.prepare();
        std::optional<Vector2> at;
        for (int y = 30; y < height() - 30 && !at; y += 6)
            for (int x = 30; x < width() - 30 && !at; x += 6)
                if (const Vector2 here{double(x), double(y)}; free_place(here) && image_at(camera_.world(here))) at = here;
        if (at && !transform_gizmo()) {
            drag(*at, {20, 0});
            const bool still = !scene_.dragging() && selected_ == std::vector{owner} && notice_.startsWith(QStringLiteral("The selection cannot"));
            cancel_input();
            if (!still) return fail(__LINE__);
        }
    }
    change_selection({bone});
    scene_.prepare();
    // Close to the pivot a small way stays a small factor.
    mode_ = 's';
    if (const auto near_pivot = place([&](Vector2 here) { return pivot_way(here) < 30; })) {
        drag(*near_pivot, {20, 0});
        const auto change = scene_.drag_change();
        cancel_input();
        if (!change || change->factors.x > 1.25 || change->factors.x < 0.75) return fail(__LINE__);
    }
    // A selected target keeps its distance to the pointer.
    if (target) {
        mode_ = 'g';
        change_selection({target});
        scene_.prepare();
        const auto at = place([&](Vector2 here) { return !image_at(camera_.world(here)); });
        const auto old = std::get<ConstraintDefinition>(document().object(target)->rig).position;
        if (!at) return fail(__LINE__);
        drag(*at, {15, 10});
        send(QEvent::MouseButtonRelease, *at + Vector2{15, 10}, false);
        const auto moved = std::get<ConstraintDefinition>(document().object(target)->rig).position - old;
        const auto wanted = camera_.world(*at + Vector2{15, 10}) - camera_.world(*at);
        if (std::hypot(moved.x - wanted.x, moved.y - wanted.y) > 1e-6 || !document().undo()) return fail(__LINE__);
        scene_.prepare();
    }
    // A click in empty space clears the selection, and a drag there then draws a box.
    change_selection({bone});
    scene_.prepare();
    const auto empty = place([&](Vector2 here) { return !image_at(camera_.world(here)) && !pick_link(camera_.world(here)); });
    if (!empty) return fail(__LINE__);
    send(QEvent::MouseButtonPress, *empty, true);
    send(QEvent::MouseButtonRelease, *empty, false);
    if (!selected_.empty() || drags_selection(*empty)) return fail(__LINE__);
    drag(*empty, {12, 12});
    const bool box = box_;
    cancel_input();
    if (!box) return fail(__LINE__);
    qInfo("Drags from anywhere move, turn and scale the selection");
    return true;
}
bool Viewport::exercise_turn(ObjectId bone) {
    const auto saved_mode = std::exchange(mode_, 'r');
    const bool saved_axes = std::exchange(world_axes_, false);
    const auto restore = qScopeGuard([&] {
        cancel_input();
        mode_ = saved_mode;
        world_axes_ = saved_axes;
    });
    select_object(bone);
    scene_.prepare();
    const auto gizmo = transform_gizmo();
    if (!gizmo) return false;
    const auto unit = 1 / camera_.zoom;
    for (const double turn : {0.7, -0.7, 2.6, -2.6}) {
        const auto at = [&](double angle) { return gizmo->center + Vector2{std::cos(angle), std::sin(angle)} * (handle_length * unit); };
        // The filled part ends at the pointer, whatever the scale of the bone is.
        const std::array path{at(1.1), at(1.1 + turn / 2), at(1.1 + turn)};
        exercise_drag(path, false);
        const auto change = scene_.drag_change();
        const auto lit = lit_part();
        cancel_input();
        scene_.prepare();
        if (!change || std::abs(change->turn - turn) > 0.03 || lit != GizmoPart::all) return false;
    }
    // A selection box from a handle lights nothing.
    const auto on = camera_.screen(gizmo->x);
    QMouseEvent press(QEvent::MouseButtonPress, QPointF{on.x, on.y}, QPointF{on.x, on.y}, Qt::LeftButton, Qt::LeftButton,
                      input::primary_modifier());
    QCoreApplication::sendEvent(this, &press);
    return lit_part() == GizmoPart::none;
}
bool Viewport::exercise_posed_image(ObjectId image) {
    const auto fail = [](int line) { qWarning() << "Posed image check failed" << line; return false; };
    const auto bone = scene_.bone_of(image);
    const auto saved_mode = mode_;
    const auto restore = qScopeGuard([&] {
        cancel_input();
        mode_ = saved_mode;
    });
    for (const char tool : {'g', 'r'}) {
        mode_ = tool;
        select_object(bone);
        scene_.prepare();
        const auto handles = transform_gizmo();
        select_object(image);
        scene_.prepare();
        // The image shows the handles of its bone, and the tool stays.
        const auto shown = transform_gizmo();
        if (!handles || !shown || shown->center != handles->center || shown->x != handles->x || mode_ != tool ||
            moved_objects() != std::vector{bone} || posed_bone() != bone) return fail(__LINE__);
        // An image that is put away moves nothing that is still shown, and the arrow keys say why.
        scene_.put_away({image});
        const auto untouched = scene_.authoring_transform(bone);
        const bool hidden = transform_gizmo() || scene_.nudge(moved_objects(), {5, 0});
        refuse_move();
        const bool told = status().contains(QStringLiteral("put away"));
        scene_.put_away({});
        scene_.prepare();
        if (hidden || !told || scene_.authoring_transform(bone) != untouched) return fail(__LINE__);
        std::optional<Vector2> place;
        for (int y = 6; y < height() - 6 && !place; y += 4)
            for (int x = 6; x < width() - 50 && !place; x += 4) {
                const auto away = Vector2{double(x), double(y)} - camera_.screen(shown->center);
                if (drags_selection({double(x), double(y)}) && std::hypot(away.x, away.y) > 25) place = Vector2{double(x), double(y)};
            }
        if (!place) return fail(__LINE__);
        const auto revision = document().revision();
        const auto item = std::ranges::find(scene_.items, image, &render::Item::id);
        const auto before = item->transform;
        const auto corner = item->mesh ? item->mesh->vertices.front() : render::Vertex{};
        const auto from = camera_.world(*place);
        const std::array path{from, from + Vector2{20 / camera_.zoom, 0}, from + Vector2{40 / camera_.zoom, 24 / camera_.zoom}};
        exercise_drag(path, false);
        scene_.prepare();
        const auto moved = std::ranges::find(scene_.items, image, &render::Item::id);
        const bool follows = moved != scene_.items.end() && (moved->transform != before ||
            (moved->mesh && (moved->mesh->vertices.front().x != corner.x || moved->mesh->vertices.front().y != corner.y)));
        const bool drags = (scene_.dragging() || scene_.dragging_target()) && selected_ == std::vector{image};
        cancel_input();
        scene_.prepare();
        if (!follows || !drags || document().revision() != revision) return fail(__LINE__);
    }
    return true;
}
bool Viewport::exercise_handle_click(std::size_t selected) {
    scene_.prepare();
    const auto saved = std::exchange(mode_, 'r');
    const auto gizmo = transform_gizmo();
    bool clicked = false;
    for (int step = 0; gizmo && step < 16 && !clicked; ++step) {
        const auto angle = step * std::numbers::pi / 8;
        const auto at = camera_.screen(gizmo->center) + Vector2{std::cos(angle), std::sin(angle)} * handle_length;
        const auto world = camera_.world(at);
        if (gizmo_part(at) == GizmoPart::none || pick_bone(world) || pick_target(world) || pick_link(world) ||
            image_at(world)) continue;
        const QPointF position(at.x, at.y);
        QMouseEvent press(QEvent::MouseButtonPress, position, position, Qt::LeftButton, Qt::LeftButton, {});
        QMouseEvent release(QEvent::MouseButtonRelease, position, position, Qt::LeftButton, {}, {});
        mousePressEvent(&press);
        mouseReleaseEvent(&release);
        clicked = true;
    }
    mode_ = saved;
    outline_pointer_.reset();
    if (!clicked || selected_.size() != selected) qWarning() << "Handle click" << clicked << selected_.size() << selected;
    return clicked && selected_.size() == selected;
}
bool Viewport::exercise_target_handle(ObjectId id, bool shown) {
    const auto fail = [&](int line) { qWarning() << "Target handle check failed" << line << "shown" << shown; return false; };
    scene_.prepare();
    const auto target = std::ranges::find(scene_.targets, id, &ViewportScene::TargetOverlay::id);
    if (target == scene_.targets.end()) return fail(__LINE__);
    const auto at = camera_.screen(target->link ? link_mark(*target) : target->position);
    const auto selection = selected_;
    const auto revision = document().revision();
    // The pointer comes from an empty place, so only the target can ask for a new picture.
    outline_pointer_ = Vector2{-10000, -10000};
    draw_pending_ = false;
    const QPointF over(at.x, at.y);
    QMouseEvent hover(QEvent::MouseMove, over, over, Qt::NoButton, Qt::NoButton, {});
    mouseMoveEvent(&hover);
    const bool drawn = draw_pending_;
    draw_pending_ = false;
    schedule_draw();
    const bool lit = hovered_object() == id;
    if (shown && !drawn) return fail(__LINE__);
    bone_label_hits_.clear();
    bone_name_lines_.clear();
    append_bone_names(1 / camera_.zoom);
    scene_.images.erase(bone_name_texture);
    const bool named = bone_name_lines_.contains(QString::fromStdString(document().object(id)->name));
    outline_pointer_.reset();
    bone_label_hits_.clear();
    if (lit != shown || named != shown) return fail(__LINE__);
    const auto pointer = [this](QEvent::Type type, Vector2 position, Qt::MouseButton button, Qt::MouseButtons buttons) {
        const QPointF pos(position.x, position.y);
        QMouseEvent event(type, pos, pos, button, buttons, {});
        QCoreApplication::sendEvent(this, &event);
    };
    pointer(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
    pointer(QEvent::MouseButtonRelease, at, Qt::LeftButton, {});
    const bool chosen = selected_object() == id && selected_.size() == 1;
    if (chosen != shown || document().revision() != revision) return fail(__LINE__);
    outline_pointer_.reset();
    select_objects(selection);
    return true;
}
bool Viewport::exercise_rig() {
    if (scene_.bones.empty() || scene_.items.empty() || scene_.targets.empty())
        return false;
    const auto selected = scene_.bones.front();
    const auto original = document().object(selected.id);
    const auto old = scene_.items.front().transform;
    const auto original_region = scene_.items.front().id;
    for (const auto id : document().traversal()) {
        const auto record = document().object(id);
        const auto* skin = std::get_if<SkinDefinition>(&record->rig);
        if (skin && !skin->fallback) {
            scene_.skin(id);
            break;
        }
    }
    if (scene_.items.empty() || scene_.items.front().id == original_region)
        return false;
    scene_.skin({});
    if (scene_.items.empty() || scene_.items.front().id != original_region)
        return false;
    const auto pointer = [this](QEvent::Type type, Vector2 at, Qt::MouseButton button,
                                Qt::MouseButtons buttons) {
        const QPointF pos(at.x, at.y);
        QMouseEvent event(type, pos, pos, button, buttons, {});
        QCoreApplication::sendEvent(this, &event);
    };
    const auto free_target = std::ranges::find_if(scene_.targets, [this](const auto& target) {
        const auto definition = std::get<ConstraintDefinition>(document().object(target.id)->rig);
        return definition.kind == ConstraintKind::two_bone && !definition.target;
    });
    if (free_target == scene_.targets.end()) return false;
    const auto target_id = free_target->id;
    const auto exercise_target = [&] {
        const auto before_target = document().object(target_id);
        if (!before_target) return false;
        const auto definition = std::get<ConstraintDefinition>(before_target->rig);
        const auto joint = definition.child ? definition.child : definition.bone;
        const auto tip = [&]() -> std::optional<Vector2> {
            const auto row = std::ranges::find(scene_.bones, joint, &ViewportScene::BoneOverlay::id);
            if (row == scene_.bones.end()) return std::nullopt;
            return row->tip;
        };
        const auto before_tip = tip();
        const auto target = std::ranges::find(scene_.targets, target_id, &ViewportScene::TargetOverlay::id);
        if (!before_tip || target == scene_.targets.end()) return false;
        const auto revision = document().revision();
        const auto from = camera_.screen(target->position);
        const auto to = from + Vector2{28, -22};
        pointer(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        pointer(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        if (!scene_.dragging_target() || document().revision() != revision || tip() == before_tip) return false;
        cancel_input();
        scene_.prepare();
        if (document().object(target_id) != before_target || scene_.dragging_target() || tip() != before_tip)
            return false;
        pointer(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        pointer(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        pointer(QEvent::MouseButtonRelease, to, Qt::LeftButton, {});
        const auto changed_target = document().object(target_id);
        if (!changed_target || changed_target == before_target || document().revision() != revision + 1 ||
            std::get<ConstraintDefinition>(changed_target->rig).position != camera_.world(to) ||
            !document().undo() || document().object(target_id) != before_target ||
            !document().redo() || document().object(target_id) != changed_target || !document().undo()) return false;
        scene_.prepare();
        return tip() == before_tip;
    };
    if (!exercise_target()) return false;
    auto aim = std::get<ConstraintDefinition>(document().object(target_id)->rig);
    aim.kind = ConstraintKind::aim;
    aim.child = {};
    if (!document().execute(UpdateRig{target_id, aim})) return false;
    scene_.prepare();
    if (!exercise_target() || !document().undo()) return false;
    scene_.prepare();
    qInfo("Native IK and aim target drags verified evaluated preview, cancellation and atomic history");
    const auto copy = std::ranges::find_if(scene_.targets, [this](const auto& target) {
        const auto definition = std::get<ConstraintDefinition>(document().object(target.id)->rig);
        return definition.kind == ConstraintKind::transform && definition.target;
    });
    if (copy == scene_.targets.end()) return false;
    const auto constraint = std::get<ConstraintDefinition>(document().object(copy->id)->rig);
    const auto driver = document().object(constraint.target);
    const auto follower_tip = [this, &constraint]() -> std::optional<Vector2> {
        const auto bone = std::ranges::find(scene_.bones, constraint.bone, &ViewportScene::BoneOverlay::id);
        if (bone == scene_.bones.end()) return std::nullopt;
        return bone->tip;
    };
    const auto tip = follower_tip();
    if (!driver || !tip) return false;
    select_object(driver->id);
    select_tool('r');
    const auto ring = transform_gizmo();
    if (!ring) return false;
    const auto center = camera_.screen(ring->center);
    pointer(QEvent::MouseButtonPress, center + Vector2{handle_length, 0}, Qt::LeftButton, Qt::LeftButton);
    pointer(QEvent::MouseMove, center + Vector2{0, -handle_length}, Qt::NoButton, Qt::LeftButton);
    if (!scene_.dragging() || follower_tip() == tip || document().object(driver->id) != driver) return false;
    pointer(QEvent::MouseButtonRelease, center + Vector2{0, -handle_length}, Qt::LeftButton, {});
    scene_.prepare();
    const auto changed_driver = document().object(driver->id);
    const auto edited_tip = follower_tip();
    if (!changed_driver || changed_driver == driver || edited_tip == tip || !document().undo()) return false;
    scene_.prepare();
    if (document().object(driver->id) != driver || follower_tip() != tip ||
        !document().redo() || document().object(driver->id) != changed_driver) return false;
    scene_.prepare();
    if (follower_tip() != edited_tip || !document().undo()) return false;
    scene_.prepare();
    select_tool('g');
    qInfo("Native rotation of a transform-constraint driver verified dependent preview and history");
    const auto pose_revision = document().revision();
    scene_.pose_mode(true);
    const auto target = scene_.targets.front();
    scene_.begin_target(target.id);
    const auto moved_target = target.position + Vector2{7, -11};
    scene_.preview_target(moved_target);
    if (scene_.targets.empty() || scene_.targets.front().position != moved_target)
        return false;
    scene_.finish_target(false);
    if (scene_.targets.empty() || scene_.targets.front().position != target.position ||
        document().revision() != pose_revision)
        return false;
    scene_.begin(selected.id, selected.origin, 'g', true);
    scene_.preview(selected.origin + Vector2{24, 13});
    scene_.finish(true);
    if (document().revision() != pose_revision || document().object(selected.id) != original ||
        scene_.items.front().transform == old)
        return false;
    {
        // The pose has steps of its own, and an edit of the project leaves it as it is.
        const auto posed = scene_.items.front().transform;
        const auto shown = [&] {
            scene_.prepare();
            return scene_.items.front().transform;
        };
        if (!scene_.step_test_pose(false) || shown() != old || scene_.can_step_test_pose(false) ||
            !scene_.step_test_pose(true) || shown() != posed || scene_.can_step_test_pose(true) ||
            document().revision() != pose_revision) return false;
        const auto name = original->name;
        if (!document().execute(RenameObject{selected.id, name + " posed"}) || shown() != posed ||
            scene_.can_step_test_pose(false)) return false;
        scene_.history(false);
        if (document().object(selected.id)->name != name || shown() != posed || !scene_.step_test_pose(false) ||
            shown() != old || !scene_.step_test_pose(true) || scene_.can_step_test_pose(true)) return false;
        scene_.history(true);
        if (document().object(selected.id)->name != name + " posed" || shown() != posed) return false;
        scene_.history(false);
        scene_.reset_pose();
        if (shown() != old || !scene_.step_test_pose(false) || shown() != posed) return false;
        qInfo("Test pose steps verified in order with project edits");
    }
    const auto edit_revision = document().revision();
    scene_.reset_pose();
    if (scene_.items.front().transform != old)
        return false;
    scene_.pose_mode(false);
    scene_.begin(selected.id, selected.origin, 'g', true);
    scene_.preview(selected.origin + Vector2{12, 14});
    scene_.finish(true);
    scene_.prepare();
    if (document().revision() != edit_revision + 1 || document().object(selected.id) == original)
        return false;
    scene_.history(false);
    scene_.prepare();
    if (document().object(selected.id) != original || scene_.items.front().transform != old)
        return false;
    const auto slot_id = document().object(original_region)->parent;
    auto slot = std::get<SlotDefinition>(document().object(slot_id)->rig);
    slot.order = 1000000;
    if (!document().execute(UpdateRig{slot_id, slot}))
        return false;
    scene_.prepare();
    if (scene_.items.back().id != original_region)
        return false;
    scene_.history(false);
    scene_.prepare();
    if (scene_.items.front().id != original_region)
        return false;
    scene_.history(true);
    scene_.prepare();
    if (scene_.items.back().id != original_region)
        return false;
    scene_.history(false);
    scene_.prepare();
    const auto path = scene_.path();
    const auto before = document().revision();
    if (scene_.open(path + QStringLiteral(".absent")) || document().revision() != before)
        return false;
    QTemporaryFile output(QFileInfo(path).absolutePath() + QStringLiteral("/rig-save-XXXXXX"));
    if (!output.open())
        return false;
    const auto destination = output.fileName();
    output.close();
    if (!scene_.save(destination) || scene_.dirty() || !scene_.open(destination))
        return false;
    scene_.prepare();
    return !scene_.bones.empty() && !scene_.items.empty() && document().object(selected.id) == original;
}
bool Viewport::exercise_group_drag(char tool, const std::function<void()>& interrupt) {
    scene_.prepare();
    select_tool(tool);
    const auto gizmo = transform_gizmo();
    if (!gizmo) {
        qWarning() << "Group gesture has no gizmo, selected" << selected_.size() << "bones" << scene_.bones.size();
        return false;
    }
    const auto from = camera_.screen(tool == 'h' ? gizmo->y : gizmo->x);
    const auto to = from + (tool == 'g' ? Vector2{24, 0} : Vector2{-20, 18});
    const auto send = [&](QEvent::Type type, Vector2 position, Qt::MouseButton button, Qt::MouseButtons held) {
        const QPointF at(position.x, position.y);
        QMouseEvent event(type, at, at, button, held, {});
        return route_pointer(event);
    };
    if (tool == 'g' && qEnvironmentVariableIsSet("DYNAMO_MEASURE_TRANSFORM")) {
        QElapsedTimer timer;
        std::array<qint64, 100> samples{};
        const auto revision = document().revision();
        for (auto& sample : samples) {
            timer.start();
            if (!send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton) ||
                !send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton) || !scene_.dragging())
                return false;
            scene_.prepare();
            sample = timer.nsecsElapsed();
            cancel_input();
        }
        if (document().revision() != revision) return false;
        std::ranges::sort(samples);
        qInfo("Group translate input to prepared preview (%s, 100 samples): median %.4f ms, P95 %.4f ms, P99 %.4f ms",
              input_actions_->mode() == input::EditorMode::animate ? "Animate" : "Setup",
              static_cast<double>(samples[49]) / 1e6, static_cast<double>(samples[94]) / 1e6,
              static_cast<double>(samples[98]) / 1e6);
    }
    const auto expected = input_actions_->mode() == input::EditorMode::setup
        ? write_scope(scene_.posed() && previewed_character() ? previewed_character() : selected_object()) : QString{};
    const auto matches_scope = [&] {
        const auto displayed = status();
        if (expected.isEmpty() || displayed.contains(expected)) return true;
        qWarning() << "Transform gesture scope mismatch" << tool << expected << displayed;
        return false;
    };
    const auto pointer = [&](QEvent::Type type, Vector2 at, Qt::MouseButton button, Qt::MouseButtons held) {
        const QPointF point(at.x, at.y);
        QMouseEvent event(type, point, point, button, held, {});
        QCoreApplication::sendEvent(this, &event);
    };
    if (!expected.isEmpty()) {
        const auto revision = document().revision();
        const auto history = document().history_usage();
        pointer(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        if (!matches_scope()) return false;
        pointer(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        if (!scene_.dragging() || !matches_scope()) return false;
        if (interrupt) interrupt();
        else {
            if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QCoreApplication::sendEvent(this, &escape);
        }
        pointer(QEvent::MouseButtonRelease, to, Qt::LeftButton, {});
        const auto after = document().history_usage();
        if (scene_.dragging() || document().revision() != revision ||
            history.undo_entries != after.undo_entries || history.redo_entries != after.redo_entries) {
            qWarning() << "Transform gesture cancellation changed state" << tool << revision << document().revision();
            return false;
        }
        if (interrupt) {
            qInfo() << "Native transform interruption preserved revision and history" << tool << expected;
            return true;
        }
    }
    pointer(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    if (!matches_scope()) return false;
    pointer(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    if (!scene_.dragging() || !matches_scope()) {
        qWarning() << "Group gesture did not start" << pressed_object_.sequence << "selection" << selected_.size()
                   << "button" << pressed_button_ << "moved" << moved_ << "start" << from.x << from.y;
        cancel_input();
        return false;
    }
    pointer(QEvent::MouseButtonRelease, to, Qt::LeftButton, {});
    if (!expected.isEmpty()) qInfo() << "Native transform gesture scope and Escape verified" << tool << expected;
    return !scene_.dragging();
}
bool Viewport::exercise_character_group_pose(const std::function<bool()>& numeric) {
    auto& project = document();
    const auto character = scene_.previewed_character();
    const auto active = project.object(character);
    if (!active || !std::holds_alternative<CharacterDefinition>(active->rig)) return false;
    const auto skeleton = std::get<CharacterDefinition>(active->rig).skeleton;
    std::vector<ObjectId> group;
    std::map<ObjectId, ObjectRecord> others;
    for (const auto id : project.traversal())
        if (const auto record = project.object(id); record && id != character &&
            std::holds_alternative<CharacterDefinition>(record->rig))
            others.emplace(id, *record);
    for (const auto& bone : scene_.bones) {
        const auto record = project.object(bone.id);
        if (!record) continue;
        group.clear();
        for (const auto id : project.children(record->parent))
            if (std::ranges::find(scene_.bones, id, &ViewportScene::BoneOverlay::id) != scene_.bones.end())
                group.push_back(id);
        if (group.size() >= 2) break;
    }
    if (group.size() < 2 || others.empty()) return false;
    group.resize(2);
    const auto first = project.object(group.front());
    const auto stamp = project.rig_revision(skeleton);
    const auto revision = project.revision();
    select_objects(group);
    scene_.pose_mode(true);
    if (!exercise_group_drag()) return false;
    const auto changed = project.object(character);
    if (!changed || changed == active || project.revision() != revision + 1 ||
        project.object(group.front()) != first || project.rig_revision(skeleton) != stamp)
        return false;
    const auto& overrides = std::get<CharacterDefinition>(changed->rig).bones;
    for (const auto id : group)
        if (!overrides.contains(id) || !overrides.at(id).setup) return false;
    for (const auto& [id, before] : others)
        if (project.object(id) != before) return false;
    if (!project.undo() || project.object(character) != active ||
        !project.redo() || project.object(character) != changed ||
        !input_actions_ || !input_actions_->invoke("character.reset_transform"))
        return false;
    const auto reset = project.object(character);
    if (!reset || reset == changed) return false;
    const auto& inherited = std::get<CharacterDefinition>(reset->rig).bones;
    for (const auto id : group) {
        const auto length = overrides.at(id).length;
        const auto found = inherited.find(id);
        if (length ? found == inherited.end() || found->second != CharacterBoneOverride{std::nullopt, length}
                   : found != inherited.end())
            return false;
    }
    if (!project.undo() || project.object(character) != changed ||
        !project.redo() || project.object(character) != reset || !project.undo() || !project.undo())
        return false;
    qInfo("Character transform reset preserved independent length overrides and history");
    scene_.prepare();
    const bool ok = !numeric || numeric();
    scene_.pose_mode(false);
    return ok;
}
bool Viewport::exercise_bone_names() {
    scene_.prepare();
    if (scene_.bones.empty() || bone_names_ || !show_bones_) return false;
    QKeyEvent visibility(QEvent::KeyPress, Qt::Key_B, input::primary_modifier(), "b");
    QCoreApplication::sendEvent(this, &visibility);
    if (show_bones_) return false;
    QCoreApplication::sendEvent(this, &visibility);
    if (!show_bones_) return false;
    QKeyEvent key(QEvent::KeyPress, Qt::Key_B,
                  input::primary_modifier() | Qt::ShiftModifier | Qt::AltModifier, "B");
    QCoreApplication::sendEvent(this, &key);
    if (!bone_names_) return false;
    bone_label_hits_.clear();
    append_bone_names(1 / camera_.zoom);
    if (bone_label_hits_.empty()) return false;
    for (const auto& label : bone_label_hits_) {
        if (!QRectF(0, 0, width(), height()).contains(label.bounds)) return false;
        for (const auto& other : bone_label_hits_)
            if (&label != &other && (label.bone == other.bone || label.bounds.intersects(other.bounds)))
                return false;
    }
    return exercise_bone_name_places() && exercise_bone_hover();
}
bool Viewport::exercise_bone_name_places() {
    // Real bones of one rig stand at places where the clearest corner is known.
    std::vector<ViewportScene::BoneOverlay> bones;
    for (const auto& bone : scene_.bones)
        if (bones.size() < 4 && bone.in_active_clip && scene_.rig_of(bone.id) == scene_.rig_of(scene_.bones.front().id) &&
            std::ranges::find(bones, bone.id, &ViewportScene::BoneOverlay::id) == bones.end()) bones.push_back(bone);
    if (bones.size() < 4) return false;
    const auto saved_bones = scene_.bones;
    const auto saved_selection = std::exchange(selected_, {});
    const auto saved_pointer = std::exchange(outline_pointer_, {});
    const auto restore = qScopeGuard([&] {
        scene_.bones = saved_bones;
        selected_ = saved_selection;
        outline_pointer_ = saved_pointer;
        bone_name_corners_.clear();
        bone_label_hits_.clear();
        schedule_draw();
    });
    const Vector2 middle{width() / 2., height() / 2.};
    const auto place = [&](std::size_t index, Vector2 from, Vector2 to) {
        bones[index].origin = camera_.world(middle + from);
        bones[index].tip = camera_.world(middle + to);
    };
    // Reports on which side of its joint each name is: -1 left, 1 right, 0 not drawn.
    const auto sides = [&](std::size_t count) {
        scene_.bones.assign(bones.begin(), bones.begin() + static_cast<std::ptrdiff_t>(count));
        bone_label_hits_.clear();
        append_bone_names(1 / camera_.zoom);
        std::array<int, 3> found{};
        for (const auto& label : bone_label_hits_)
            for (std::size_t i = 0; i < found.size(); ++i)
                if (label.bone == bones[i].id)
                    found[i] = label.bounds.center().x() < camera_.screen(bones[i].origin).x ? -1 : 1;
        return found;
    };
    const auto arm = std::min(200., width() / 2. - 100);
    place(0, {-arm, 0}, {-arm, 60});
    place(1, {0, 0}, {0, 60});
    place(2, {arm, 0}, {arm, 60});
    bone_name_corners_.clear();
    const bool outward = sides(3) == std::array{-1, 1, 1};
    // A bone beside the left joint covers its outer side, and the name stays on the other side afterwards.
    place(3, {-arm - 20, -60}, {-arm - 20, 60});
    const bool clear = sides(4)[0] == 1;
    const bool steady = sides(3)[0] == 1;
    if (!outward || !clear || !steady) qWarning() << "Bone name places failed" << outward << clear << steady;
    return outward && clear && steady;
}
bool Viewport::exercise_bone_hover() {
    const auto saved_pointer = outline_pointer_;
    const auto saved_selection = selected_;
    const auto saved_names = bone_names_;
    const auto hover = [&](Vector2 world) {
        const auto at = camera_.screen(world);
        QMouseEvent move(QEvent::MouseMove, QPointF(at.x, at.y), QPointF(at.x, at.y), Qt::NoButton, {}, {});
        QCoreApplication::sendEvent(this, &move);
    };
    bool ok = false;
    for (const auto& bone : scene_.bones) {
        const auto middle = bone.origin + (bone.tip - bone.origin) * 0.4;
        if (scene_.pick_bone(middle, 8 / camera_.zoom) != bone.id || scene_.pick_target(middle, 11 / camera_.zoom)) continue;
        const auto at = camera_.screen(middle);
        if (at.x < 0 || at.y < 0 || at.x >= width() || at.y >= height()) continue;
        selected_.clear();
        bone_names_ = false;
        hover(middle);
        geometry_.rebuild({});
        bone_label_hits_.clear();
        draw_bones(1 / camera_.zoom);
        const auto plain = geometry_.indices.size();
        append_bone_names(1 / camera_.zoom);
        // Only the bone that a click would pick is named, and hiding bones ends the highlight.
        // Linked characters can overlap exactly, so either of two equal bones may win.
        const auto hovered = hovered_bone();
        ok = hovered && hovered == pick_bone(camera_.world(*outline_pointer_)) && plain > 0 &&
            bone_label_hits_.size() == 1 && bone_label_hits_.front().bone == hovered;
        show_bones_ = false;
        ok = ok && !hovered_bone();
        show_bones_ = true;
        ok = ok && exercise_name_clicks(middle, false);
        break;
    }
    outline_pointer_ = saved_pointer;
    selected_ = saved_selection;
    bone_names_ = saved_names;
    bone_label_hits_.clear();
    schedule_draw();
    return ok;
}
bool Viewport::exercise_bone_drag(ObjectId bone) {
    scene_.prepare();
    const auto shown = std::ranges::find(scene_.bones, bone, &ViewportScene::BoneOverlay::id);
    if (shown == scene_.bones.end()) return false;
    const auto at = camera_.screen((shown->origin + shown->tip) * 0.5);
    const auto send = [&](QEvent::Type type, double dx, Qt::MouseButton button) {
        const QPointF position(at.x + dx, at.y);
        QMouseEvent event(type, position, position, button, Qt::LeftButton, {});
        type == QEvent::MouseButtonPress ? mousePressEvent(&event) : mouseMoveEvent(&event);
    };
    send(QEvent::MouseButtonPress, 0, Qt::LeftButton);
    send(QEvent::MouseMove, 40, Qt::NoButton);
    const bool moves = scene_.dragging();
    cancel_input();
    return moves;
}
bool Viewport::exercise_image_drag(ObjectId bone, ObjectId image) {
    const auto failed = [](int line) { qWarning() << "Drag from an image failed" << line; return false; };
    const auto saved_mode = std::exchange(mode_, 'r');
    const auto saved_pointer = outline_pointer_;
    const auto restore = qScopeGuard([&] {
        mode_ = saved_mode;
        outline_pointer_ = saved_pointer;
    });
    const auto send = [&](QEvent::Type type, Vector2 at, Qt::MouseButton button, Qt::MouseButtons held,
                          Qt::KeyboardModifiers keys = {}) {
        const QPointF position(at.x, at.y);
        QMouseEvent event(type, position, position, button, held, keys);
        type == QEvent::MouseButtonPress ? mousePressEvent(&event)
            : type == QEvent::MouseMove  ? mouseMoveEvent(&event)
                                         : mouseReleaseEvent(&event);
    };
    const auto click = [&](Vector2 at) {
        send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, at, Qt::LeftButton, {});
    };
    const auto select = [&](ObjectId id) {
        select_object(id);
        scene_.prepare();
    };
    // A place where only the wanted image lies, on or beside the ring of the selected bone.
    const auto place = [&](ObjectId wanted, bool on_ring) -> std::optional<Vector2> {
        for (int y = 6; y < height(); y += 3)
            for (int x = 6; x < width(); x += 3) {
                const Vector2 at{static_cast<double>(x), static_cast<double>(y)};
                const auto world = camera_.world(at);
                if ((gizmo_part(at) != GizmoPart::none) != on_ring || pick_bone(world) ||
                    scene_.pick_target(world, 11 / camera_.zoom)) continue;
                const auto* item = image_at(world);
                if ((item ? item->id : ObjectId{}) == wanted) return at;
            }
        return {};
    };
    select(bone);
    const auto revision = document().revision();
    const auto at = place(image, false);
    if (!at) return failed(__LINE__);
    outline_pointer_ = at;
    if (hovered_object() != image) return failed(__LINE__);
    show_bones_ = false;
    const auto without_bones = hovered_object();
    show_bones_ = true;
    if (without_bones != image) return failed(__LINE__);
    send(QEvent::MouseButtonPress, *at, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, *at + Vector2{24, 12}, Qt::NoButton, Qt::LeftButton);
    if (!(scene_.dragging() || scene_.dragging_target()) || selected_object() != bone) return failed(__LINE__);
    cancel_input();
    // A click still chooses the image. A drag then moves that image, or its bone in a pose.
    select(bone);
    click(*at);
    if (selected_object() != image) return failed(__LINE__);
    scene_.prepare();
    send(QEvent::MouseButtonPress, *at, Qt::LeftButton, Qt::LeftButton);
    if (pressed_object_ != (poses_bones() ? scene_.bone_of(image) : image)) return failed(__LINE__);
    cancel_input();
    // A click on the ring chooses the part below it, but keeps the bone over its own image and beside the artwork.
    select(bone);
    const auto own = place(image, true), empty = place({}, true);
    if (own) click(*own);
    if (selected_object() != bone) return failed(__LINE__);
    if (empty) click(*empty);
    if (selected_object() != bone || (!own && !empty)) return failed(__LINE__);
    std::vector<ObjectId> others;
    for (const auto& item : scene_.items)
        if (item.id != image && item.visible && scene_.bone_of(item.id) != bone) others.push_back(item.id);
    for (const auto other : others) {
        const auto behind = place(other, true);
        if (!behind) continue;
        // A drag on the ring turns the bone, whatever lies below.
        send(QEvent::MouseButtonPress, *behind, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, *behind + Vector2{24, 12}, Qt::NoButton, Qt::LeftButton);
        if (selected_object() != bone || !(scene_.dragging() || scene_.dragging_target())) return failed(__LINE__);
        cancel_input();
        click(*behind);
        if (selected_object() != other) return failed(__LINE__);
        qInfo("A click through the ring chose the part below it");
        break;
    }
    select(bone);
    return document().revision() == revision || failed(__LINE__);
}
bool Viewport::exercise_posing_from_images() {
    scene_.prepare();
    const auto selected = selected_;
    std::vector<ObjectId> images;
    for (const auto& item : scene_.items) images.push_back(item.id);
    int checked = 0;
    for (const auto image : images) {
        const auto bone = scene_.bone_of(image);
        if (!bone) continue;
        select_object(bone);
        scene_.prepare();
        const auto saved = std::exchange(mode_, 'r');
        bool reachable = false;
        for (int y = 6; y < height() && !reachable; y += 3)
            for (int x = 6; x < width() && !reachable; x += 3) {
                const Vector2 at{static_cast<double>(x), static_cast<double>(y)};
                const auto world = camera_.world(at);
                const auto* item = image_at(world);
                reachable = item && item->id == image && gizmo_part(at) == GizmoPart::none && !pick_bone(world) &&
                    !scene_.pick_target(world, 11 / camera_.zoom);
            }
        mode_ = saved;
        if (!reachable || !transform_gizmo()) continue;
        if (!exercise_image_drag(bone, image)) return false;
        ++checked;
    }
    select_objects(selected);
    qInfo() << "Posing from images verified on" << checked;
    return checked > 0;
}
bool Viewport::exercise_arrow_drag(ObjectId image) {
    const auto saved_mode = std::exchange(mode_, 'g');
    const auto restore = qScopeGuard([&] { mode_ = saved_mode; });
    const auto drawn = [&] {
        std::vector<Vector2> points;
        const auto item = std::ranges::find(scene_.items, image, &render::Item::id);
        if (item != scene_.items.end() && item->mesh)
            for (const auto& vertex : item->mesh->vertices)
                points.push_back(item->transform.local_to_world({vertex.x, vertex.y}));
        return points;
    };
    const auto gizmo = transform_gizmo();
    if (!gizmo) return false;
    const auto center = camera_.screen(gizmo->center), tip = camera_.screen(gizmo->x);
    const auto on_shaft = center + (tip - center) * 0.5, to = on_shaft + (tip - center) * 0.75;
    const auto send = [&](QEvent::Type type, Vector2 at, Qt::MouseButton button, Qt::MouseButtons held) {
        const QPointF position(at.x, at.y);
        QMouseEvent event(type, position, position, button, held, {});
        type == QEvent::MouseButtonPress ? mousePressEvent(&event)
            : type == QEvent::MouseMove  ? mouseMoveEvent(&event)
                                         : mouseReleaseEvent(&event);
    };
    const auto near = [](Vector2 a, Vector2 b, double limit) { return std::hypot(a.x - b.x, a.y - b.y) <= limit; };
    if (gizmo_part(on_shaft) != GizmoPart::x || gizmo_part(center + (tip - center) * 0.1) != GizmoPart::none) return false;
    const auto before = drawn();
    const auto revision = document().revision();
    send(QEvent::MouseButtonPress, on_shaft, Qt::LeftButton, Qt::LeftButton);
    if (pressed_axis_ != ViewportScene::TransformAxis::x || !pressed_below_) return false;
    send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    const auto preview = drawn();
    const auto moved = transform_gizmo();
    const auto step = camera_.world(to) - camera_.world(on_shaft);
    if (!scene_.dragging() || !moved || before.empty() || !near(moved->center, gizmo->center + step, 1e-6)) return false;
    for (std::size_t i = 0; i < before.size(); ++i)
        if (!near(preview[i], before[i] + step, 1e-3)) return false;
    send(QEvent::MouseButtonRelease, to, Qt::LeftButton, {});
    scene_.prepare();
    const auto after = drawn();
    if (document().revision() != revision + 1 || after.size() != preview.size()) return false;
    for (std::size_t i = 0; i < after.size(); ++i)
        if (!near(preview[i], after[i], 1e-3)) return false;
    // Escape puts the picture back.
    send(QEvent::MouseButtonPress, on_shaft, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    cancel_input();
    if (drawn() != after || document().revision() != revision + 1 || !document().undo()) return false;
    scene_.prepare();
    return drawn() == before;
}
bool Viewport::exercise_name_clicks(Vector2 on_bone, bool with_handle) {
    const auto saved_names = std::exchange(bone_names_, true);
    const auto saved_mode = std::exchange(mode_, 'g');
    const auto saved_selection = std::exchange(selected_, {});
    const auto restore = qScopeGuard([&] {
        bone_names_ = saved_names;
        mode_ = saved_mode;
        selected_ = saved_selection;
        bone_label_hits_.clear();
    });
    // Equal bones of linked characters can tie, so both picks use the same rounded point.
    const auto bone = pick_bone(camera_.world(point(QPointF(camera_.screen(on_bone).x, camera_.screen(on_bone).y))));
    if (!bone) return false;
    const ObjectId named{bone.scope, bone.sequence + 1};
    const auto press = [&](Vector2 at) {
        // The name of another bone covers this point.
        bone_label_hits_ = {{QRectF(at.x - 20, at.y - 6, 40, 12), named}};
        QMouseEvent event(QEvent::MouseButtonPress, QPointF(at.x, at.y), QPointF(at.x, at.y), Qt::LeftButton,
                          Qt::LeftButton, {});
        mousePressEvent(&event);
        const auto picked = pressed_object_;
        const auto axis = pressed_axis_;
        cancel_input();
        return std::pair{picked, axis};
    };
    if (press(camera_.screen(on_bone)).first != bone) return false;
    // A name keeps its click where only artwork or empty space lies below it.
    std::optional<Vector2> empty;
    for (double y = 12; y < height() && !empty; y += 24)
        for (double x = 24; x < width() && !empty; x += 24)
            if (const auto world = camera_.world({x, y}); !pick_bone(world) && !scene_.pick_target(world, 11 / camera_.zoom))
                empty = Vector2{x, y};
    if (!empty || press(*empty).first != named) return false;
    // The handle of the selected bone also comes before a name.
    if (!with_handle) return true;
    selected_ = {bone};
    const auto gizmo = transform_gizmo();
    return gizmo && press(camera_.screen(gizmo->x)).second == ViewportScene::TransformAxis::x;
}
bool Viewport::exercise_document_replacement(Vector2 release) {
    const auto session = project_session();
    const auto revision = document().revision();
    const auto ids = document().traversal();
    const auto snapshot = [&] {
        std::vector<std::optional<ObjectRecord>> result;
        result.reserve(ids.size());
        for (const auto id : ids) result.push_back(document().object(id));
        return result;
    };
    const auto records = snapshot();
    const auto path = project_path();
    if (path.isEmpty() || !open_project(path) || project_session() == session ||
        document().revision() != revision || document().traversal() != ids || snapshot() != records)
        return false;
    const auto history = document().history_usage();
    const QPointF at(release.x, release.y);
    QMouseEvent move(QEvent::MouseMove, at, at, Qt::NoButton, Qt::LeftButton, {});
    QMouseEvent up(QEvent::MouseButtonRelease, at, at, Qt::LeftButton, Qt::NoButton, {});
    QCoreApplication::sendEvent(this, &move);
    QCoreApplication::sendEvent(this, &up);
    const auto after = document().history_usage();
    return document().revision() == revision && document().traversal() == ids && snapshot() == records &&
        history.undo_entries == after.undo_entries && history.redo_entries == after.redo_entries &&
        !bone_creation_ && !mesh_gesture_ && !paint_gesture_ && !mesh_pointer_ &&
        pressed_button_ == Qt::NoButton && gesture_scope_.isEmpty() && !scene_.dragging() &&
        !scene_.has_mesh_preview() && scene_.previewed_weight_vertices() == 0;
}

bool Viewport::exercise_bone_tool(ObjectId interrupt_character, bool replace_document) {
    const auto failed = [](int line) { qWarning() << "Viewport Create Tool interaction failed" << line; return false; };
    scene_.prepare();
    const auto parent = selected_object();
    const auto frame = scene_.bone_creation_parent(parent);
    if (!frame) return failed(__LINE__);
    QKeyEvent tool(QEvent::KeyPress, Qt::Key_N, Qt::NoModifier, "n");
    select_object({});
    select_tool('g');
    QCoreApplication::sendEvent(this, &tool);
    if (mode_ == 'n' || input_actions_->invoke("tool.create")) return failed(__LINE__);
    select_object(parent);
    QCoreApplication::sendEvent(this, &tool);
    if (mode_ != 'n') return failed(__LINE__);
    const auto screen = camera_.screen(frame->local_to_world({12, 9}));
    const auto tip = camera_.screen(frame->local_to_world({40, 26}));
    const QPointF start(screen.x, screen.y), end(tip.x, tip.y);
    const auto send = [this](QEvent::Type type, QPointF pos, Qt::MouseButton button,
                             Qt::MouseButtons buttons, Qt::KeyboardModifiers mods = {}) {
        QMouseEvent event(type, pos, pos, button, buttons, mods);
        QCoreApplication::sendEvent(this, &event);
    };
    const auto revision = document().revision();
    const auto expected_scope = write_scope(parent);
    const auto history = document().history_usage();
    send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    if (expected_scope.isEmpty() || !status().contains(expected_scope)) return failed(__LINE__);
    send(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
    if (!status().contains(expected_scope)) return failed(__LINE__);
    if (!bone_creation_ || document().revision() != revision) return failed(__LINE__);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(this, &escape);
    send(QEvent::MouseButtonRelease, end, Qt::LeftButton, {});
    const auto cancelled_history = document().history_usage();
    if (bone_creation_ || document().revision() != revision || selected_object() != parent ||
        cancelled_history.undo_entries != history.undo_entries ||
        cancelled_history.redo_entries != history.redo_entries) return failed(__LINE__);
    qInfo() << "Native Create Bone scope and Escape verified" << expected_scope;
    if (interrupt_character) {
        const auto peer = document().object(interrupt_character);
        send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
        if (!bone_creation_ || !status().contains(expected_scope)) return failed(__LINE__);
        preview_character(interrupt_character);
        send(QEvent::MouseButtonRelease, end, Qt::LeftButton, {});
        const auto after = document().history_usage();
        if (bone_creation_ || document().revision() != revision || document().object(interrupt_character) != peer ||
            after.undo_entries != history.undo_entries || after.redo_entries != history.redo_entries)
            return failed(__LINE__);
        preview_character({});
        select_object(parent);
        scene_.prepare();
        if (!input_actions_->invoke("tool.create")) return failed(__LINE__);
        qInfo("Native Create Bone owner switch cancelled the active gesture");
    }
    send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
    if (replace_document) {
        if (!bone_creation_ || !status().contains(expected_scope) ||
            !exercise_document_replacement(point(end))) return failed(__LINE__);
        select_object(parent);
        scene_.prepare();
        if (!input_actions_->invoke("tool.create")) return failed(__LINE__);
        send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
        if (!bone_creation_ || !status().contains(expected_scope)) return failed(__LINE__);
        QCoreApplication::sendEvent(this, &escape);
        send(QEvent::MouseButtonRelease, end, Qt::LeftButton, {});
        return !bone_creation_ && document().revision() == revision && document().history_usage().undo_entries == 0;
    }
    send(QEvent::MouseButtonRelease, end, Qt::LeftButton, {});
    const auto child = selected_object();
    const auto object = document().object(child);
    if (!object || object->parent != parent || document().revision() != revision + 1) return failed(__LINE__);
    const auto* bone = std::get_if<BoneDefinition>(&object->rig);
    if (!bone || std::abs(bone->length - std::hypot(28., 17.)) > 1e-6 ||
        std::hypot(object->local.translation.x - 12, object->local.translation.y - 9) > 1e-6 ||
        !document().undo() || document().object(child) ||
        !document().redo() || document().object(child) != object) return failed(__LINE__);
    select_object(parent);
    send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
    send(QEvent::MouseButtonRelease, start, Qt::LeftButton, {}, Qt::ShiftModifier);
    const auto siblings = document().children(parent);
    if (document().revision() != revision + 4 || selected_object() != parent ||
        std::ranges::none_of(siblings, [this](ObjectId id) {
            const auto row = document().object(id);
            const auto* value = row ? std::get_if<BoneDefinition>(&row->rig) : nullptr;
            return value && value->length == 0;
        })) return failed(__LINE__);
    const auto before_mode_switch = document().revision();
    send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
    if (!bone_creation_ || !input_actions_ || !input_actions_->invoke("animation.mode") ||
        bone_creation_ || mode_ == 'n' || input_actions_->invoke("tool.create"))
        return failed(__LINE__);
    send(QEvent::MouseButtonRelease, end, Qt::LeftButton, {});
    if (document().revision() != before_mode_switch || selected_object() != parent ||
        !input_actions_->invoke("animation.mode"))
        return failed(__LINE__);
    qInfo("Viewport Create Tool verified transient drag, Escape, click, Shift, atomic history and mode-switch cancellation");
    return true;
}
bool Viewport::exercise_first_bone() {
    const auto failed = [](int line) { qWarning() << "First bone failed" << line; return false; };
    new_project();
    scene_.prepare();
    const auto send = [this](QEvent::Type type, Vector2 world, Qt::MouseButton button, Qt::MouseButtons buttons,
                             Qt::KeyboardModifiers mods = {}) {
        const auto at = camera_.screen(world);
        const QPointF pos(at.x, at.y);
        QMouseEvent event(type, pos, pos, button, buttons, mods);
        QCoreApplication::sendEvent(this, &event);
    };
    const auto drag = [&](Vector2 from, Vector2 to, Qt::KeyboardModifiers mods = {}) {
        send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, mods);
        send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton, mods);
        send(QEvent::MouseButtonRelease, to, Qt::LeftButton, {}, mods);
    };
    const auto revision = document().revision();
    if (!input_actions_ || !input_actions_->invoke("tool.create") || mode_ != 'n') return failed(__LINE__);
    // Escape leaves the project empty.
    send(QEvent::MouseButtonPress, {5, 5}, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, {60, 5}, Qt::NoButton, Qt::LeftButton);
    if (!bone_creation_) return failed(__LINE__);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(this, &escape);
    send(QEvent::MouseButtonRelease, {60, 5}, Qt::LeftButton, {});
    if (document().revision() != revision || !document().children({}).empty()) return failed(__LINE__);
    // One drag creates the skeleton and its bone, and one Undo removes both.
    for (const bool keep : {false, true}) {
        drag({10, 0}, {40, 40}, keep ? Qt::ShiftModifier : Qt::NoModifier);
        const auto roots = document().children({});
        if (roots.size() != 1) return failed(__LINE__);
        const auto bones = document().children(roots.front());
        const auto record = bones.size() == 1 ? document().object(bones.front()) : std::nullopt;
        const auto* bone = record ? std::get_if<BoneDefinition>(&record->rig) : nullptr;
        if (!bone || record->name != "Root" || std::abs(bone->length - 50) > 1e-6 ||
            std::hypot(record->local.translation.x - 10, record->local.translation.y) > 1e-6 ||
            selected_object() != (keep ? roots.front() : record->id)) return failed(__LINE__);
        if (!document().undo() || !document().children({}).empty()) return failed(__LINE__);
        prune_object_selection();
        scene_.prepare();
        if (!can_create_bone()) return failed(__LINE__);
    }
    // The next drag continues from the new bone. With a skeleton in the project a parent is needed again.
    drag({0, 0}, {50, 0});
    const auto first = selected_object();
    scene_.prepare();
    drag({50, 0}, {90, 0});
    const auto child = document().object(selected_object());
    if (!child || child->parent != first || document().children({}).size() != 1) return failed(__LINE__);
    select_object({});
    if (can_create_bone() || input_actions_->invoke("tool.create")) return failed(__LINE__);
    select_tool('g');
    return true;
}
bool Viewport::exercise_attachment_hover(ObjectId id, bool reposition) {
    if (reposition) select_tool('g');
    scene_.prepare();
    const auto matches = [&] {
        const auto* item = hovered_attachment();
        return item && item->id == id;
    };
    if (!reposition) return matches();
    const auto saved = outline_pointer_;
    for (int y = 4; y < height(); y += 4) {
        for (int x = 4; x < width(); x += 4) {
            outline_pointer_ = Vector2{static_cast<double>(x), static_cast<double>(y)};
            if (matches()) {
                schedule_draw();
                return true;
            }
        }
    }
    outline_pointer_ = saved;
    return false;
}
void Viewport::redraw_outline_sample() {
    if (qEnvironmentVariableIsSet("DYNAMO_OUTLINE_COLD")) region_contours_.clear();
    if (qEnvironmentVariableIsSet("DYNAMO_OUTLINE_TRANSITION") && benchmark_hover_point_) {
        const auto at = outline_pointer_ == benchmark_hover_point_
            ? QPointF{-50, -50} : QPointF{benchmark_hover_point_->x, benchmark_hover_point_->y};
        QMouseEvent event(QEvent::MouseMove, at, at, Qt::NoButton, {}, {});
        QElapsedTimer timer;
        timer.start();
        // Match the former idle-move path, which did no picking.
        if (!outline_benchmark_.value_or(false)) mouseMoveEvent(&event);
        else outline_pointer_ = point(at);
        outline_transition_ms_ = static_cast<double>(timer.nsecsElapsed()) / 1e6;
    }
    schedule_draw();
}

void Viewport::build_outlines() {
    scene_.prepare();
    geometry_.rebuild({});
    draw_attachment_outlines(1 / camera_.zoom);
    draw_bones(1 / camera_.zoom);
}
bool Viewport::prepare_outline_mesh_benchmark() {
    for (const auto id : document().children()) {
        const auto row = document().object(id);
        if (!row || row->name != "Torso Bend") continue;
        const auto clip = compile_animation(document(), id);
        if (!clip) return false;
        scene_.animate_clip(*clip, (*clip)->clip().duration / 2);
        scene_.prepare();
        const auto mesh = std::ranges::find_if(scene_.items, [](const auto& item) {
            return item.mesh_attachment && item.skin.mesh && item.skin.warps.size() >= 2;
        });
        if (mesh == scene_.items.end()) return false;
        select_object(mesh->id);
        return true;
    }
    return false;
}

bool Viewport::exercise_attachment_outlines() {
    const auto& items = scene_.items;
    if (items.size() < 3 || !items.back().mesh_attachment) return false;
    const auto selected_region = items.front().id;
    const auto mesh = items.back().id;
    // Indent a convex demo vertex to exercise a concave boundary without changing the document.
    scene_.mesh.vertices[3].x = 24;
    scene_.mesh.vertices[3].y = 17;
    constexpr std::uint32_t side = 48;
    auto pattern = std::make_shared<render::Image>(
        render::Image{side, side, std::vector<std::uint8_t>(side * side * 4)});
    for (std::uint32_t y = 0; y < side; ++y) {
        for (std::uint32_t x = 0; x < side; ++x) {
            const bool shape = x >= 5 && x < 41 && y >= 6 && y < 40 &&
                !(x >= 14 && x < 29 && y >= 14 && y < 29) && !(x > 29 && y < 17);
            const bool island = x > 34 && y > 3 && y < 12 && x < 44;
            const auto i = (std::size_t{y} * side + x) * 4;
            pattern->rgba[i] = 110;
            pattern->rgba[i + 1] = 52;
            pattern->rgba[i + 2] = 146;
            pattern->rgba[i + 3] = shape || island ? 255 : 0;
        }
    }
    scene_.images[items.front().texture] = pattern;
    const auto locate = [&](ObjectId id, bool visible = true) -> std::optional<QPointF> {
        for (int y = 16; y < height(); y += 7) {
            for (int x = 16; x < width(); x += 7) {
                const auto world = camera_.world({static_cast<double>(x), static_cast<double>(y)});
                const auto item = std::ranges::find(items, id, &render::Item::id);
                if (item != items.end() && render::pick(items, world) == id && scene_.shows_at(*item, world) == visible)
                    return QPointF{x * 1.0, y * 1.0};
            }
        }
        return {};
    };
    const auto hover = [&](QPointF at) {
        QMouseEvent event(QEvent::MouseMove, at, at, Qt::NoButton, {}, {});
        QCoreApplication::sendEvent(this, &event);
    };
    const auto hovered_id = [&] {
        const auto* item = hovered_attachment();
        return item ? item->id : ObjectId{};
    };
    const auto mesh_at = locate(mesh);
    const auto hole_at = locate(mesh, false);
    if (!mesh_at || !hole_at) return false;
    const auto revision = document().revision();
    const auto was_dirty = document().dirty();
    const auto usage = document().history_usage();
    // A transparent place of the image takes no pointer.
    hover(*hole_at);
    if (hovered_id() == mesh) return false;
    hover(*mesh_at);
    if (hovered_id() != mesh || !selected_.empty()) return false;
    geometry_.rebuild({});
    draw_attachment_outlines(1 / camera_.zoom);
    if (geometry_.vertices.size() <= 8 * 6) return false; // Six long outer edges must generate multiple dashes.
    const auto has_white = [&] {
        return std::ranges::contains(geometry_.vertices, render::white, &render::Vertex::color);
    };
    const bool white = has_white();
    select_objects({mesh});
    geometry_.rebuild({});
    draw_attachment_outlines(1 / camera_.zoom);
    if (geometry_.vertices.size() != 8 * 6 || !white || has_white()) return false;
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(this, &leave);
    if (hovered_attachment()) return false;
    // A row of the hierarchy outlines its image like the pointer does.
    const auto chosen = std::exchange(selected_, {});
    const auto outlined = [&] {
        geometry_.rebuild({});
        draw_attachment_outlines(1 / camera_.zoom);
        return has_white();
    };
    if (outlined()) return false;
    point_at({mesh});
    const bool pointed = outlined();
    point_at({});
    if (!pointed || outlined()) return false;
    selected_ = chosen;
    const auto end = document().history_usage();
    if (document().revision() != revision || document().dirty() != was_dirty ||
        end.undo_entries != usage.undo_entries || end.redo_entries != usage.redo_entries ||
        end.estimated_bytes != usage.estimated_bytes) return false;

    hover(*mesh_at);
    if (!document().execute(DeleteObject{mesh})) return false;
    scene_.prepare();
    if (hovered_id() == mesh || !document().undo()) return false;
    scene_.prepare();
    if (hovered_id() != mesh) return false;

    if (qEnvironmentVariableIsSet("DYNAMO_OUTLINE_ZOOM")) {
        camera_.zoom_at(camera_.viewport * 0.5, 1.35);
    }
    const bool region_hover = qEnvironmentVariableIsSet("DYNAMO_OUTLINE_REGION_HOVER");
    const auto target = region_hover ? selected_region : mesh;
    const auto at = locate(target);
    if (!at) return false;
    select_objects({region_hover ? mesh : selected_region, items[2].id});
    hover(*at);
    benchmark_hover_point_ = point(*at);
    return hovered_id() == target && selected_.size() == 2;
}

bool Viewport::exercise_input(QWidget& host) {
    if (scene_.items.empty())
        return false;
    auto send = [&](QEvent::Type type, int key, Qt::KeyboardModifiers mods, const QString& characters) {
        QKeyEvent event(type, key, mods, characters);
        QCoreApplication::sendEvent(this, &event);
    };
    const auto command = input::primary_modifier();
    send(QEvent::KeyPress, Qt::Key_C, {}, "c");
    if (mode_ != 'r')
        return false;
    send(QEvent::KeyPress, Qt::Key_X, {}, "x");
    if (mode_ != 's')
        return false;
    send(QEvent::KeyPress, Qt::Key_V, {}, "v");
    if (mode_ != 'g')
        return false;
    const auto pointer = [&](QEvent::Type type, QPointF at, Qt::MouseButton button,
                             Qt::MouseButtons buttons) {
        QMouseEvent event(type, at, at, button, buttons, {});
        QCoreApplication::sendEvent(this, &event);
    };
    pointer(QEvent::MouseButtonPress, {30, 30}, Qt::RightButton, Qt::RightButton);
    pointer(QEvent::MouseButtonRelease, {30, 30}, Qt::RightButton, {});
    if (mode_ != 's')
        return false;
    const auto center = camera_.center;
    pointer(QEvent::MouseButtonPress, {30, 30}, Qt::RightButton, Qt::RightButton);
    pointer(QEvent::MouseMove, {90, 60}, Qt::NoButton, Qt::RightButton);
    pointer(QEvent::MouseButtonRelease, {90, 60}, Qt::RightButton, {});
    if (mode_ != 's' || camera_.center == center)
        return false;
    send(QEvent::KeyPress, Qt::Key_J, {}, "j");
    if (!pan_key_)
        return false;
    QFocusEvent focus(QEvent::FocusOut);
    QCoreApplication::sendEvent(this, &focus);
    if (pan_key_)
        return false;
    const auto id = scene_.items.front().id;
    change_selection({id});
    send(QEvent::KeyPress, Qt::Key_1, command, "1");
    send(QEvent::KeyPress, Qt::Key_Space, {}, " ");
    if (!selected_.empty())
        return false;
    send(QEvent::KeyPress, Qt::Key_1, {}, "1");
    if (selected_object() != id)
        return false;
    send(QEvent::KeyPress, Qt::Key_Escape, {}, {});
    if (!selected_.empty())
        return false;
    const auto old = document().object(id)->name;
    if (!document().execute(RenameObject{id, "Shortcut Check"}))
        return false;
    send(QEvent::KeyPress, Qt::Key_Z, command, "z");
    if (document().object(id)->name != old)
        return false;
    send(QEvent::KeyPress, Qt::Key_Y, command, "y");
    if (document().object(id)->name != "Shortcut Check")
        return false;
    send(QEvent::KeyPress, Qt::Key_Z, command, "z");
    send(QEvent::KeyPress, Qt::Key_Z, command | Qt::ShiftModifier, "Z");
    if (document().object(id)->name != "Shortcut Check" || scene_.items.size() < 2)
        return false;
    const auto independent = std::ranges::find_if(scene_.items, [&](const auto& item) {
        const auto record = document().object(item.id);
        return item.id != id && record && !record->parent;
    });
    if (independent == scene_.items.end()) return false;
    const auto other = independent->id;
    const auto initial = document().object(id)->local;
    const auto other_initial = document().object(other)->local;
    const auto children = document().children(id);
    if (children.empty()) return false;
    const auto child = children.front();
    const auto child_local = document().object(child)->local;
    const auto original_child = *document().world_transform(child);
    if (child_local.linear.determinant() >= 0) return false;
    const auto screen = camera_.screen(scene_.items.front().transform.translation);
    const QPointF start(screen.x, screen.y);
    const QPointF end = start + QPointF(24, -12);
    send(QEvent::KeyPress, Qt::Key_V, {}, "v");
    select_objects({id, child, other});
    const auto revision = document().revision();
    pointer(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    pointer(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
    if (!scene_.dragging() || document().revision() != revision) return false;
    send(QEvent::KeyPress, Qt::Key_Escape, {}, {});
    pointer(QEvent::MouseButtonRelease, end, Qt::LeftButton, {});
    if (document().revision() != revision || document().object(id)->local != initial) return false;
    select_objects({id, child, other});
    pointer(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    pointer(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
    pointer(QEvent::MouseButtonRelease, end, Qt::LeftButton, {});
    const auto moved = document().object(id)->local.translation - initial.translation;
    const auto child_error = document().world_transform(child)->translation - original_child.translation - moved;
    if (document().revision() != revision + 1 || std::hypot(moved.x, moved.y) < 1 ||
        document().object(other)->local == other_initial ||
        document().object(child)->local != child_local ||
        std::hypot(child_error.x, child_error.y) > 1e-6)
        return false;
    send(QEvent::KeyPress, Qt::Key_Z, command, "z");
    if (document().object(id)->local != initial || document().object(other)->local != other_initial) return false;
    send(QEvent::KeyPress, Qt::Key_Y, command, "y");
    if (document().object(id)->local == initial || document().object(other)->local == other_initial) return false;
    const auto before_nudge = document().object(id)->local.translation;
    send(QEvent::KeyPress, Qt::Key_Right, Qt::ShiftModifier, {});
    if (document().object(id)->local.translation != before_nudge + Vector2{1, 0}) return false;
    const auto drag_handle = [&](Vector2 handle, QPointF delta) {
        const auto position = camera_.screen(handle);
        const QPointF a(position.x, position.y);
        pointer(QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton);
        pointer(QEvent::MouseMove, a + delta, Qt::NoButton, Qt::LeftButton);
        if (!scene_.dragging()) return false;
        pointer(QEvent::MouseButtonRelease, a + delta, Qt::LeftButton, {});
        return true;
    };
    const auto axes = transform_gizmo();
    const auto axis_before = document().object(id)->local;
    if (!axes || !drag_handle(axes->x, {28, 19})) return false;
    const auto axis_after = document().object(id)->local;
    if (axis_after.translation.x == axis_before.translation.x ||
        axis_after.translation.y != axis_before.translation.y)
        return false;
    if (!input_actions_) return false;
    for (const auto* axes_action : {"editor.tools.local_axes", "editor.tools.world_axes"}) {
        if (!input_actions_->invoke(QString::fromLatin1(axes_action))) return false;
        for (const auto& [key, text, required] : std::array{
                std::tuple{Qt::Key_C, "c", 'r'}, std::tuple{Qt::Key_X, "x", 's'}, std::tuple{Qt::Key_Z, "z", 'h'}}) {
            send(QEvent::KeyPress, key, {}, QString::fromLatin1(text));
            const auto gizmo = transform_gizmo();
            const auto before_group = document().revision();
            const auto first = document().object(id)->local;
            const auto second = document().object(other)->local;
            if (mode_ != required || !gizmo || !drag_handle(required == 'h' ? gizmo->y : gizmo->x, {-20, 18}) ||
                document().revision() != before_group + 1 ||
                document().object(id)->local.linear == first.linear ||
                document().object(other)->local.linear == second.linear ||
                document().object(child)->local != child_local)
                return false;
            send(QEvent::KeyPress, Qt::Key_Z, command, "z");
            if (document().object(id)->local != first || document().object(other)->local != second)
                return false;
        }
    }
    send(QEvent::KeyPress, Qt::Key_X, {}, QStringLiteral("x"));
    const auto uniform = transform_gizmo();
    const auto before_uniform = document().object(id)->local.linear;
    const auto before_uniform_revision = document().revision();
    if (!uniform || !drag_handle(uniform->uniform, {22, -13}) ||
        document().revision() != before_uniform_revision + 1)
        return false;
    const auto after_uniform = document().object(id)->local.linear;
    const auto inverse_uniform = before_uniform.inverse();
    if (!inverse_uniform) return false;
    const auto ratio = after_uniform * *inverse_uniform;
    if (std::abs(ratio.m00 - ratio.m11) > 1e-8 || std::abs(ratio.m01) > 1e-8 ||
        std::abs(ratio.m10) > 1e-8 || std::abs(ratio.m00 - 1) < 1e-8 ||
        !document().undo() || document().object(id)->local.linear != before_uniform)
        return false;
    const auto base = document().object(id)->local;
    const auto reflected = Transform2D::from_components(base.translation, 0.6, {-1.3, 0.9}, {0.25, 0});
    if (!document().execute(UpdateTransform{id, reflected}) || !input_actions_ ||
        !input_actions_->invoke("editor.tools.local_axes")) return false;
    scene_.prepare();
    send(QEvent::KeyPress, Qt::Key_V, {}, QStringLiteral("v"));
    const auto local_axes = transform_gizmo();
    if (!local_axes || !drag_handle(local_axes->x, {-32, 0})) return false;
    const auto local_delta = document().object(id)->local.translation - reflected.translation;
    const auto local_x = reflected.linear * Vector2{1, 0};
    if (std::hypot(local_delta.x, local_delta.y) < 1 ||
        std::abs(local_delta.x * local_x.y - local_delta.y * local_x.x) > 1e-6 ||
        document().object(id)->local.linear != reflected.linear ||
        document().object(child)->local != child_local || !document().undo() ||
        document().object(id)->local != reflected || !document().undo() ||
        !input_actions_->invoke("editor.tools.world_axes")) return false;
    qInfo("Reflected and sheared local-axis translation verified against authored basis");
    qInfo("Multi-object transform preserved descendants and verified pointer translate, rotate, scale, shear and nudge");
    const auto navigation_revision = document().revision();
    const auto navigation_history = document().history_usage();
    const auto camera_before_navigation = camera_;
    const auto nav_action = [this](const char* action) { return input_actions_->invoke(QString::fromLatin1(action)); };
    select_objects({id});
    const auto nav_fail = [](const char* step) {
        qWarning() << "Native viewport navigation failed at" << step;
        return false;
    };
    auto bounds = render::bounds(scene_.items.front());
    const auto child_item = std::ranges::find(scene_.items, child, &render::Item::id);
    if (child_item == scene_.items.end()) return nav_fail("hierarchy fixture");
    const auto child_bounds = render::bounds(*child_item);
    bounds.expand(child_bounds.minimum);
    bounds.expand(child_bounds.maximum);
    const auto expected_center = (bounds.minimum + bounds.maximum) * 0.5;
    if (bounds.empty() || !nav_action("viewport.frame_selection") ||
        std::hypot(camera_.center.x - expected_center.x, camera_.center.y - expected_center.y) > 1e-8 ||
        !nav_action("viewport.frame_all") || camera_.center == expected_center)
        return nav_fail("framing");
    const auto point_world = scene_.items.front().transform.translation;
    const auto unflipped = camera_.screen(point_world);
    QTemporaryDir captures;
    const auto pixels = [&](const char* name) {
        const auto path = captures.filePath(QString::fromLatin1(name));
        if (!isExposed()) {
            qInfo() << "Activating native test host before capture" << name;
            host.raise();
            host.activateWindow();
        }
        QEventLoop wait;
        const auto result = std::make_shared<std::optional<bool>>();
        capture(path, [guard = QPointer(&wait), result](bool ok) {
            *result = ok;
            if (guard) guard->quit();
        });
        QTimer::singleShot(2000, &wait, &QEventLoop::quit);
        if (!result->has_value()) wait.exec();
        QFile file(path);
        QByteArray bytes;
        if (result->value_or(false) && file.open(QIODevice::ReadOnly)) bytes = file.readAll();
        return render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                   static_cast<std::size_t>(bytes.size())});
    };
    if (!captures.isValid() || !overlays_ || !nav_action("viewport.overlays")) return false;
    const auto before_flip = pixels("normal.png");
    if (!nav_action("viewport.flip_horizontal")) return false;
    const auto flipped = camera_.screen(point_world);
    const auto round_trip = camera_.world(flipped) - point_world;
    if (std::abs(unflipped.x + flipped.x - width()) > 1e-8 ||
        std::abs(unflipped.y - flipped.y) > 1e-8 || std::hypot(round_trip.x, round_trip.y) > 1e-8)
        return false;
    const auto flipped_image = pixels("flipped.png");
    if (!nav_action("viewport.overlays")) return false;
    const auto overlay_image = pixels("overlays.png");
    const auto physical = size() * devicePixelRatio();
    const auto expected_size = [&](const auto& image) {
        return image && image->width == static_cast<std::uint32_t>(physical.width()) &&
            image->height == static_cast<std::uint32_t>(physical.height());
    };
    if (!expected_size(before_flip) || !expected_size(flipped_image) || !expected_size(overlay_image)) {
        qWarning() << "Expected framebuffer size" << physical << "capture availability"
                   << bool(before_flip) << bool(flipped_image) << bool(overlay_image);
        return nav_fail("framebuffer size");
    }
    const auto difference = [](const auto& a, std::size_t offset_a, const auto& b, std::size_t offset_b) {
        int max_delta = 0;
        for (std::size_t channel = 0; channel < 3; ++channel)
            max_delta = std::max(max_delta, std::abs(int(a.rgba[offset_a + channel]) - int(b.rgba[offset_b + channel])));
        return max_delta;
    };
    std::size_t mirrored_changes = 0, overlay_changes = 0;
    for (std::size_t y = 0; y < before_flip->height; ++y) {
        for (std::size_t x = 0; x < before_flip->width; ++x) {
            const auto offset = (y * before_flip->width + x) * 4;
            const auto reflected_offset = (y * before_flip->width + (before_flip->width - 1 - x)) * 4;
            if (difference(*before_flip, offset, *flipped_image, offset) > 16 &&
                difference(*before_flip, reflected_offset, *flipped_image, offset) <= 3) ++mirrored_changes;
            if (difference(*flipped_image, offset, *overlay_image, offset) > 16) ++overlay_changes;
        }
    }
    if (mirrored_changes < 64 || overlay_changes < 16) {
        qWarning() << "Mirrored and overlay pixel changes" << mirrored_changes << overlay_changes;
        return nav_fail("framebuffer differences");
    }
    const auto unflipped_camera = [&] {
        auto camera = camera_;
        camera.flipped_x = false;
        return camera;
    }();
    std::optional<QPointF> pick_point;
    for (int y = 12; y < height() - 12 && !pick_point; y += 8) {
        for (int x = 12; x < width() - 12; x += 8) {
            const auto* visible = image_at(unflipped_camera.world({double(x), double(y)}));
            if (!visible || visible->id != id) continue;
            pick_point = QPointF(width() - x, y);
            break;
        }
    }
    if (!pick_point) return nav_fail("visible fixture pick point");
    send(QEvent::KeyPress, Qt::Key_Escape, {}, {});
    pointer(QEvent::MouseButtonPress, *pick_point, Qt::LeftButton, Qt::LeftButton);
    pointer(QEvent::MouseButtonRelease, *pick_point, Qt::LeftButton, {});
    if (selected_object() != id) {
        qWarning() << "Reflected pointer selected a different target at" << *pick_point;
        return nav_fail("flipped picking");
    }
    if (!nav_action("viewport.flip_horizontal") || camera_.flipped_x) return nav_fail("restore view");
    if (document().revision() != navigation_revision ||
        document().history_usage().undo_entries != navigation_history.undo_entries ||
        document().history_usage().redo_entries != navigation_history.redo_entries) return nav_fail("history");
    camera_ = camera_before_navigation;
    qInfo() << "Native viewport framing, flip, flipped picking and overlays verified at DPR"
            << devicePixelRatio() << "physical pixels" << physical << "mirrored and overlay changes"
            << mirrored_changes << overlay_changes;
    for (auto* menu : host.window()->findChildren<QMenu*>()) {
        const auto items = menu->actions();
        const auto find = [&](const char* id) {
            return std::ranges::find_if(items, [id](const QAction* action) { return action->data().toString() == id; });
        };
        const auto undo = find("history.undo"), redo = find("history.redo");
        if (undo == items.end() || redo == items.end()) continue;
        const auto original = document().object(id);
        if (!original || !document().execute(RenameObject{id, original->name + " fixture"})) return false;
        const auto refresh_labels = [&] { return QMetaObject::invokeMethod(menu, "aboutToShow", Qt::DirectConnection); };
        if (!refresh_labels() || !(*undo)->text().startsWith("Undo Rename ") || (*redo)->text() != "Redo") return false;
        (*undo)->trigger();
        if (document().object(id) != original || !refresh_labels() || !(*redo)->text().startsWith("Redo Rename ")) return false;
        (*redo)->trigger();
        if (document().object(id)->name != original->name + " fixture" || !refresh_labels() ||
            !(*undo)->text().startsWith("Undo Rename ") || (*redo)->text() != "Redo") return false;
        qInfo("Native history descriptions follow Undo and Redo transactions");
        return true;
    }
    return nav_fail("history menu actions");
}
bool Viewport::exercise_editing() {
    if (scene_.items.empty())
        return false;
    const auto item = scene_.items.front();
    auto& project = *scene_.document();
    const auto revision = project.revision();
    const auto before = project.object(item.id)->local;
    const auto start = item.transform.translation;
    const auto end = start + Vector2{22, 37};
    scene_.begin(item.id, start, 'g', true);
    scene_.preview(end);
    if (project.revision() != revision || project.object(item.id)->local != before ||
        scene_.items.front().transform.translation != end)
        return false;
    scene_.finish(false);
    scene_.prepare();
    if (scene_.items.front().transform != item.transform || project.revision() != revision)
        return false;
    scene_.begin(item.id, start, 'g', true);
    scene_.preview(end);
    scene_.finish(true);
    scene_.prepare();
    if (project.revision() != revision + 1 || scene_.items.front().transform.translation != end)
        return false;
    scene_.history(false);
    scene_.prepare();
    if (project.object(item.id)->local != before || scene_.items.front().transform != item.transform)
        return false;
    scene_.history(true);
    scene_.prepare();
    if (scene_.items.front().transform.translation != end)
        return false;
    const render::Image pixel{1, 1, {195, 57, 116, 110}};
    const auto encoded = render::encode_png(pixel);
    const auto decoded = render::decode_png(encoded);
    const std::array<std::uint8_t, 4> invalid{1, 2, 3, 4};
    return decoded && decoded->rgba == pixel.rgba && !render::decode_png(invalid);
}
void Viewport::force_device_loss() {
    if (renderer_) {
        renderer_->simulate_loss();
        schedule_draw();
    }
}
std::size_t Viewport::gpu_deformed_vertices() const noexcept {
    return renderer_ ? renderer_->stats().skinned_vertices : 0;
}
QString Viewport::sample() const {
    if (!renderer_)
        return {};
    const auto& s = renderer_->stats();
    const auto gpu = renderer_->gpu_ms();
    const auto sample = QStringLiteral("%1 %2 %3 %4 %5 %6 %7 %8")
                            .arg(frame_ms_, 0, 'f', 3)
                            .arg(s.cpu_ms, 0, 'f', 3)
                            .arg(gpu ? QString::number(*gpu, 'f', 4) : QStringLiteral("unavailable"))
                            .arg(s.draws)
                            .arg(s.vertices)
                            .arg(s.triangles)
                            .arg(s.uploaded)
                            .arg(s.bytes);
    if (animation_bench_count_) {
        const auto deformation = renderer_->deformation_gpu_ms();
        return sample + QStringLiteral(" %1 %2 %3 %4 %5 %6 %7 %8 %9")
                            .arg(scene_.animation_evaluation_ms, 0, 'f', 4)
                            .arg(scene_.animation_extraction_ms, 0, 'f', 4)
                            .arg(scene_.animation_instances)
                            .arg(scene_.animation_channels_ms, 0, 'f', 4)
                            .arg(scene_.animation_pose_ms, 0, 'f', 4)
                            .arg(renderer_->submit_ms(), 0, 'f', 4)
                            .arg(deformation ? QString::number(*deformation, 'f', 4) : QStringLiteral("unavailable"))
                            .arg(s.deformation_cpu_ms, 0, 'f', 4)
                            .arg(s.skinned_vertices);
    }
    return rig_benchmark_ ? sample + QStringLiteral(" %1").arg(rig_update_ms_, 0, 'f', 4) : sample;
}
void Viewport::animate_clip(std::shared_ptr<const CompiledAnimation> clip, AnimationTick time,
                            std::span<const AnimationPreviewValue> preview) {
    scene_.animate_clip(std::move(clip), time, preview);
    schedule_draw();
}
void Viewport::blend_clip(std::shared_ptr<const CompiledAnimation> clip, AnimationTick time, double weight) {
    scene_.blend_clip(std::move(clip), time, weight);
    schedule_draw();
}
void Viewport::preview_layers(std::vector<ViewportScene::PreviewLayer> layers) {
    scene_.preview_layers(std::move(layers));
    schedule_draw();
}
void Viewport::preview_character(ObjectId id) {
    if (id != previewed_character()) {
        ++mesh_edit_context_epoch_;
        cancel_input();
    }
    scene_.preview_character(id);
    availability_dirty_ = true;
    framed_ = false;
    select_object(id);
}
void Viewport::select_stack_stage(StackSelection value) {
    const auto record = document().object(value.mesh);
    const auto* mesh = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
    if (!mesh) return;
    const auto stage = std::ranges::find(mesh->stack, value.operation, &DeformerOperation::id);
    if (value.implicit_kind ? (!mesh->stack.empty() || value.operation != 0 ||
                               *value.implicit_kind == DeformerKind::affine) : stage == mesh->stack.end())
        return;
    const auto kind = value.implicit_kind ? *value.implicit_kind : stage->kind;
    const auto warps = kind == DeformerKind::warp && selected_.size() == 1
        ? mesh_warps(value.mesh) : std::vector<ObjectRecord>{};
    const auto selected = document().object(selected_object());
    const auto lattice = selected && std::holds_alternative<WarpPointDefinition>(selected->rig)
        ? selected->parent : selected_object();
    const auto* binding = selected ? std::get_if<MeshAttachmentDefinition>(&selected->rig) : nullptr;
    const bool selected_attachment = selected_.size() == 1 && binding && binding->mesh == value.mesh;
    if (!selected_attachment && std::ranges::find(selected_, value.mesh) == selected_.end() &&
        std::ranges::find(warps, lattice, &ObjectRecord::id) == warps.end())
        select_object(value.mesh);
    if (stack_selection_ != value) stack_preview_.reset();
    stack_selection_ = value;
    availability_dirty_ = true;
    schedule_draw();
}
void Viewport::select_object(ObjectId id) {
    change_selection(id ? std::vector{id} : std::vector<ObjectId>{});
    schedule_draw();
}
void Viewport::select_objects(std::vector<ObjectId> ids) {
    change_selection(std::move(ids));
}
void Viewport::show_other_document(std::uint64_t session) {
    auto selected = selected_;
    auto selections = selections_;
    const auto index = selection_index_;
    auto groups = groups_;
    const bool framed = framed_;
    reset_project_tools();
    project_session_ = session;
    observe_animation_panel_document();
    framed_ = framed;
    groups_ = std::move(groups);
    selections_ = std::move(selections);
    selection_index_ = index;
    scene_.prepare();
    std::erase_if(selected, [this](ObjectId id) {
        return !document().object(id) && !scene_.external_inspector_record(id);
    });
    change_selection(std::move(selected), false);
    if (deformation_animation_) deformation_animation_->refresh();
}

void Viewport::preview_project(std::unique_ptr<Project> copy) {
    if (!copy) return;
    end_project_preview();
    cancel_input();
    if (deformation_animation_) deformation_animation_->hold_view();
    own_session_ = project_session_;
    scene_.begin_project_preview(std::move(copy));
    show_other_document(++latest_session_);
    if (deformation_animation_) deformation_animation_->show_held_view(false);
}

void Viewport::end_project_preview() {
    if (!scene_.previewing_project()) return;
    cancel_input();
    if (deformation_animation_) deformation_animation_->pause();
    static_cast<void>(scene_.end_project_preview());
    show_other_document(own_session_);
    if (deformation_animation_) deformation_animation_->show_held_view(true);
    if (project_preview_ended_) project_preview_ended_();
}

void Viewport::new_project() {
    end_project_preview();
    cancel_input();
    scene_.new_project();
    reset_project_tools();
}

bool Viewport::open_project(const QString& file) {
    end_project_preview();
    cancel_input();
    if (!scene_.open(file))
        return false;
    reset_project_tools();
    return true;
}

bool Viewport::open_recovery(const QString& path) {
    end_project_preview();
    cancel_input();
    if (!scene_.open_recovery(path))
        return false;
    reset_project_tools();
    return true;
}

void Viewport::use_animation_panel(AnimationPanel& panel) {
    deformation_animation_ = &panel;
    observe_animation_panel_document();
}

void Viewport::observe_animation_panel_document() {
    if (!deformation_animation_) return;
    const auto session = project_session();
    const QPointer<AnimationPanel> panel(deformation_animation_);
    const auto schedule_refresh = [this, session, panel] {
        // Refresh after the command and its notification have unwound.
        QMetaObject::invokeMethod(this, [this, session, panel] {
            if (panel && project_session() == session)
                panel->refresh();
        }, Qt::QueuedConnection);
    };
    animation_panel_subscription_ = document().subscribe([schedule_refresh](const ProjectChange&) {
        schedule_refresh();
    });
    schedule_refresh();
}

void Viewport::reset_project_tools() {
    project_session_ = ++latest_session_;
    availability_dirty_ = true;
    outline_pointer_.reset();
    region_contours_.clear();
    mesh_contours_.clear();
    selection_revision_ = document().revision();
    mesh_tool_ = MeshTool::none;
    mesh_bind_overlay_ = false;
    ffd_foldover_overlay_ = false;
    mesh_attachment_ = mesh_warp_ = {};
    mesh_selection_.clear();
    warp_selection_.clear();
    stack_selection_.reset();
    selected_.clear();
    selections_ = {{}};
    selection_index_ = 0;
    groups_ = {};
    framed_ = false;
    observe_animation_panel_document();
    schedule_draw();
}
QString Viewport::write_scope(ObjectId target) const {
    const auto& project = *scene_.document();
    auto record = project.object(target);
    if (record && std::holds_alternative<CharacterDefinition>(record->rig))
        return QStringLiteral("Linked character: %1").arg(QString::fromStdString(record->name));
    while (record && record->parent) record = project.object(record->parent);
    if (!record || !std::holds_alternative<SkeletonDefinition>(record->rig)) return {};
    return QStringLiteral("Master rig: %1").arg(QString::fromStdString(record->name)) +
        linked_character_note(project.rig_dependents(record->id).size());
}

void Viewport::capture_transform_scope(ObjectId target) {
    if (input_actions_ && input_actions_->mode() == input::EditorMode::animate) return;
    if (scene_.posed() && previewed_character()) {
        gesture_scope_ = write_scope(previewed_character());
        return;
    }
    if (!target) return;
    QStringList scopes;
    const auto add = [&](ObjectId id) {
        const auto scope = write_scope(id);
        if (!scope.isEmpty() && !scopes.contains(scope)) scopes.append(scope);
    };
    if (std::ranges::find(selected_, target) != selected_.end()) {
        for (const auto id : selected_) add(id);
    } else add(target);
    gesture_scope_ = scopes.join(QStringLiteral("  •  "));
}

QString Viewport::project_metrics() const {
    const auto usage = scene_.document()->structure_usage();
    return QStringLiteral("Project objects: %1 · Rigs: %2 · Bones: %3 · Meshes: %4 · Regions: %5 · Characters: %6 · Assets: %7")
        .arg(usage.objects).arg(usage.rigs).arg(usage.bones).arg(usage.meshes)
        .arg(usage.regions).arg(usage.characters).arg(usage.assets);
}

QString Viewport::frame_metrics() const {
    if (!renderer_) return QStringLiteral("No viewport frame has been presented.");
    const auto& stats = renderer_->stats();
    return QStringLiteral("Viewport: %1 draws · %2 triangles · %3 GPU-deformed vertices · %4 KiB estimated GPU scene memory")
        .arg(stats.draws).arg(stats.triangles).arg(stats.skinned_vertices)
        .arg(static_cast<double>(stats.bytes) / 1024, 0, 'f', 1);
}

QString Viewport::attachment_metrics() const {
    if (selected_.size() != 1) return QStringLiteral("Select one attachment to inspect its geometry and texture.");
    const auto id = selected_object();
    std::size_t instances = 0, vertices = 0, triangles = 0;
    render::TextureKey texture_key = 0;
    bool mixed_textures = false;
    for (const auto& item : scene_.items) {
        if (item.id != id || !item.visible || !item.mesh) continue;
        if (instances == 0) texture_key = item.texture;
        else mixed_textures |= texture_key != item.texture;
        ++instances;
        vertices += item.mesh->vertices.size();
        triangles += item.mesh->indices.size() / 3;
    }
    if (!instances) return QStringLiteral("No attachment for this selection is drawn in the current pose or skin.");
    const auto record = scene_.document()->object(id);
    const auto name = record ? QString::fromStdString(record->name) : QStringLiteral("Selected attachment");
    auto texture = QStringLiteral("No resolved artwork texture");
    if (mixed_textures) {
        texture = QStringLiteral("Multiple artwork textures");
    } else if (const auto found = scene_.images.find(texture_key);
               texture_key != ViewportScene::missing_artwork_texture && found != scene_.images.end() && found->second) {
        const auto& image = *found->second;
        texture = QStringLiteral("%1 × %2 px · %3 KiB decoded RGBA")
            .arg(image.width).arg(image.height).arg(static_cast<double>(image.rgba.size()) / 1024, 0, 'f', 1);
    }
    auto detail = QStringLiteral("%1 · Vertices: %2 · Triangles: %3 · %4")
        .arg(name).arg(vertices).arg(triangles).arg(texture);
    if (instances > 1) detail += QStringLiteral(" · Visible instances: %1").arg(instances);
    return detail;
}

Viewport::DisplayPreferences Viewport::display_preferences() const noexcept {
    return {grid_, overlays_, show_bones_, bone_names_, wire_, nearest_, alternate_background_, motion_path_};
}

void Viewport::set_display_preferences(DisplayPreferences preferences) {
    grid_ = preferences.grid;
    overlays_ = preferences.overlays;
    show_bones_ = preferences.bones;
    bone_names_ = preferences.bone_names;
    wire_ = preferences.wireframe;
    nearest_ = preferences.nearest;
    alternate_background_ = preferences.light_background;
    motion_path_ = preferences.motion_path;
    if (display_changed_) display_changed_();
    // Buttons and menu rows show the new state.
    if (input_actions_) input_actions_->refresh_availability();
    schedule_draw();
}

void Viewport::on_display_preferences_changed(std::function<void()> callback) {
    display_changed_ = std::move(callback);
}

void Viewport::show_notice(QString text) {
    notice_ = std::move(text);
    const auto shown = ++notice_count_;
    QTimer::singleShot(4000, this, [this, shown] {
        if (shown == notice_count_) clear_notice();
    });
    schedule_draw();
}
void Viewport::clear_notice() {
    if (notice_.isEmpty()) return;
    notice_.clear();
    schedule_draw();
}
QString Viewport::status() const {
    if (!notice_.isEmpty()) return notice_;
    const auto& edit_scope = paint_gesture_ ? paint_gesture_->scope
        : gesture_scope_.isEmpty() ? edit_scope_status_ : gesture_scope_;
    auto scope = edit_scope.isEmpty() ? QString{} : edit_scope + QStringLiteral("  •  ");
    // Points of a rig that several characters use move in all of them.
    const auto shared_points = [this](ObjectId rig) {
        return scene_.document()->rig_dependents(rig).empty() ? QString{} :
            QStringLiteral("Mesh points · %1  •  ").arg(ffd_rig_scope(rig));
    };
    if (ffd_pose_clipboard_ && ffd_pose_clipboard_->session == project_session() && input_actions_ &&
        input_actions_->mode() == input::EditorMode::animate && mesh_tool_ == MeshTool::vertex) {
        const auto target = viewport_mesh_record();
        if (target && target->id == ffd_pose_clipboard_->mesh &&
            std::get<MeshDefinition>(target->rig).topology_revision == ffd_pose_clipboard_->topology)
            return scope + shared_points(target->parent) + mesh_edit_message_;
    }
    if (mesh_tool_ == MeshTool::vertex && !mesh_selection_.empty()) {
        if (const auto target = viewport_mesh_record())
            scope += shared_points(target->parent);
    }
    if (stack_preview_current()) {
        const auto& stage = stack_preview_->stage;
        const std::array names{"FFD", "Warp", "Affine", "Skinning"};
        return scope + QStringLiteral("Stage %1 · %2 · %3%4").arg(stage.operation)
            .arg(QString::fromLatin1(names[static_cast<unsigned>(stage.kind)]),
                 stage.posed_space ? QStringLiteral("Posed result") : QStringLiteral("Bind-space result"),
                 stage.enabled ? QString{} : QStringLiteral(" · Disabled"));
    }
    if (!mesh_edit_message_.isEmpty())
        return scope + mesh_edit_message_;
    if (mesh_tool_ == MeshTool::warp && mesh_item()) {
        const auto hovered = hovered_warp_selector();
        const auto warp = scene_.document()->object(hovered.value_or(mesh_warp_));
        const auto parent = warp ? scene_.document()->object(warp->parent) : std::nullopt;
        if (warp && parent) {
            const auto name = QString::fromStdString(warp->name);
            if (hovered && *hovered != mesh_warp_) scope += QStringLiteral("Select ");
            return scope + (std::holds_alternative<WarpDefinition>(parent->rig)
                ? QStringLiteral("Child Warp · %1 (parent: %2)").arg(name, QString::fromStdString(parent->name))
                : QStringLiteral("Parent Warp · %1").arg(name));
        }
    }
    if (!scene_.message().isEmpty())
        return scope + scene_.message();
    if (!mesh_gesture_ && mesh_tool_ == MeshTool::vertex && mesh_selection_.size() == 1) {
        const auto record = viewport_mesh_record();
        const auto* mesh = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
        const auto selected = mesh_selection_.begin()->front();
        if (mesh && mesh_selection_topology_ == mesh->topology_revision && selected < mesh->vertices.size()) {
            const auto uv = mesh->vertices[selected].uv;
            return scope + QStringLiteral("Vertex %1 · UV %2, %3").arg(selected + 1).arg(uv.x).arg(uv.y);
        }
    }
    if (!renderer_)
        return {};
    const auto& s = renderer_->stats();
    QString name;
    if (selected_.size() == 1)
        if (const auto record = scene_.document()->object(selected_.front()))
            name = QString::fromStdString(record->name) + QStringLiteral("  •  ");
    // The handles of an image in a pose are those of its bone.
    const auto moved = selected_.size() == 1 && transforms_enabled() ? moved_objects() : selected_;
    if (moved != selected_ && transform_gizmo())
        if (const auto bone = scene_.document()->object(moved.front()))
            name += QStringLiteral("Poses %1  •  ").arg(QString::fromStdString(bone->name));
    const auto editor_mode = input_actions_ && input_actions_->mode() == input::EditorMode::animate
        ? QStringLiteral("Animate  •  ") : QStringLiteral("Setup  •  ");
    const auto selection = selected_.size() == 1 ? QStringLiteral("1 object selected")
        : QStringLiteral("%1 objects selected").arg(static_cast<qulonglong>(selected_.size()));
    if (mode_ == 'r' && mesh_tool_ == MeshTool::none && selected_.size() == 1 && transforms_enabled()) {
        if (const auto target = scene_.rotation_target(moved.front()))
            return editor_mode + scope + name + QStringLiteral("Rotating this bone moves the target of %1.")
                .arg(QString::fromStdString(scene_.document()->object(target)->name));
        if (const auto driver = scene_.rotation_driver(moved.front()))
            return editor_mode + scope + name + QStringLiteral("Rotation is set by %1. Move its target to pose this bone.")
                .arg(QString::fromStdString(scene_.document()->object(driver)->name));
    }
    return editor_mode + (scene_.posed() ? QStringLiteral("Pose  •  ") : QString{}) + scope + name +
           QStringLiteral("%1%   %2   %3 draws   %4 triangles")
               .arg(camera_.zoom * 100, 0, 'f', 0)
               .arg(selection)
               .arg(s.draws)
               .arg(s.triangles);
}
bool Viewport::route_pointer(QEvent& event) {
    switch (event.type()) {
    case QEvent::MouseButtonPress:
        mousePressEvent(static_cast<QMouseEvent*>(&event));
        break;
    case QEvent::MouseButtonRelease:
        mouseReleaseEvent(static_cast<QMouseEvent*>(&event));
        break;
    case QEvent::MouseButtonDblClick:
        mouseDoubleClickEvent(static_cast<QMouseEvent*>(&event));
        break;
    case QEvent::MouseMove:
        mouseMoveEvent(static_cast<QMouseEvent*>(&event));
        break;
    case QEvent::Wheel:
        wheelEvent(static_cast<QWheelEvent*>(&event));
        break;
    default:
        return false;
    }
    event.accept();
    return true;
}
void Viewport::wheelEvent(QWheelEvent* event) {
    const double delta = event->pixelDelta().isNull() ? event->angleDelta().y() : event->pixelDelta().y() * 3;
    camera_.zoom_at(point(event->position()), std::exp(delta / 600));
    schedule_draw();
}
void Viewport::change_selection(std::vector<ObjectId> selection, bool record_history) {
    if (selection == selected_)
        return;
    clear_notice();
    if (scene_.dragging() || scene_.dragging_target() || bone_creation_ || paint_gesture_ || mesh_gesture_)
        cancel_input();
    ++mesh_edit_context_epoch_;
    cancel_weight_copy();
    cancel_boundary_weld();
    synchronize_mesh_selection(selection);
    stack_preview_.reset();
    if (stack_selection_ && std::ranges::find(selection, stack_selection_->mesh) == selection.end())
        stack_selection_.reset();
    selected_ = std::move(selection);
    // A point tool stays on for the next mesh and shows its points at once.
    follow_mesh_tool();
    follow_weight_selection();
    availability_dirty_ = true;
    if (input_actions_) input_actions_->refresh_availability();
    if (record_history) {
        selections_.resize(selection_index_ + 1);
        if (selections_.size() == 128)
            selections_.erase(selections_.begin());
        selections_.push_back(selected_);
        selection_index_ = selections_.size() - 1;
    }
    schedule_draw();
}
void Viewport::prune_object_selection() {
    if (selection_revision_ == document().revision()) return;
    selection_revision_ = document().revision();
    if (mesh_attachment_ && !mesh_selection_.empty()) {
        const auto record = [this](ObjectId id) {
            return mesh_tool_ == MeshTool::weights ? weight_source_record(id) : document().object(id);
        };
        const auto attachment = record(mesh_attachment_);
        const auto* binding = attachment ? std::get_if<MeshAttachmentDefinition>(&attachment->rig) : nullptr;
        const auto mesh = binding ? record(binding->mesh) : std::nullopt;
        const auto* geometry = mesh ? std::get_if<MeshDefinition>(&mesh->rig) : nullptr;
        if (!geometry || geometry->topology_revision != mesh_selection_topology_) mesh_selection_.clear();
    }
    if (stack_selection_) {
        const auto record = document().object(stack_selection_->mesh);
        const auto* mesh = record ? std::get_if<MeshDefinition>(&record->rig) : nullptr;
        if (!mesh || (stack_selection_->implicit_kind ? !mesh->stack.empty() :
                std::ranges::find(mesh->stack, stack_selection_->operation, &DeformerOperation::id) == mesh->stack.end()))
            stack_selection_.reset();
    }
    if (std::erase_if(selected_, [this](ObjectId id) {
            return !document().object(id) && !scene_.external_inspector_record(id) &&
                std::ranges::find(scene_.items, id, &render::Item::id) == scene_.items.end() &&
                std::ranges::find(scene_.bones, id, &ViewportScene::BoneOverlay::id) == scene_.bones.end();
        })) synchronize_mesh_selection(selected_);
}
void Viewport::selection_history(bool next) {
    if (next && selection_index_ + 1 < selections_.size())
        ++selection_index_;
    else if (!next && selection_index_ > 0)
        --selection_index_;
    auto selection = selections_[selection_index_];
    std::erase_if(selection, [&](ObjectId id) {
        return !scene_.document()->object(id) && !scene_.external_inspector_record(id) &&
               std::ranges::find(scene_.items, id, &render::Item::id) == scene_.items.end() &&
               std::ranges::find(scene_.bones, id, &ViewportScene::BoneOverlay::id) == scene_.bones.end();
    });
    change_selection(std::move(selection), false);
}
void Viewport::update_camera_size() {
    const Vector2 next{static_cast<double>(width()), static_cast<double>(height())};
    // The camera center is the middle of the viewport. A bar takes its height from the bottom, so the center moves by
    // half of it, and the artwork stays where it was below the pointer.
    // The next frame can come late on a busy computer.
    constexpr qint64 bar_change_ms = 2000;
    const auto left = left_edge();
    if (framed_ && bar_change_.isValid() && bar_change_.elapsed() < bar_change_ms)
    {
        camera_.center.y += (camera_.viewport.y - next.y) / (2 * camera_.zoom);
        // Side panels that open or close with the tab move the middle as well.
        const auto shift = (left + next.x / 2 - camera_left_ - camera_.viewport.x / 2) / camera_.zoom;
        camera_.center.x += camera_.flipped_x ? -shift : shift;
    }
    camera_left_ = left;
    camera_.viewport = next;
}
bool Viewport::creates_first_skeleton() const {
    const auto& project = *scene_.document();
    return mesh_tool_ == MeshTool::none && !scene_.posed() && !previewed_character() &&
        (!deformation_animation_ || !deformation_animation_->is_animating()) &&
        std::ranges::none_of(project.children({}), [&](ObjectId id) {
            const auto record = project.object(id);
            return record && std::holds_alternative<SkeletonDefinition>(record->rig);
        });
}
bool Viewport::can_create_bone() const {
    if (creates_first_skeleton()) return true;
    if (mesh_tool_ != MeshTool::none || selected_.size() != 1 || !scene_.document()->object(selected_object()))
        return false;
    const auto frame = scene_.bone_creation_parent(selected_object());
    return frame && frame->inverse().has_value();
}
void Viewport::select_tool(char tool) {
    if (tool == 'n' && (!can_create_bone() ||
        (input_actions_ && input_actions_->mode() == input::EditorMode::animate))) return;
    if (mode_ != tool || mesh_tool_ != MeshTool::none) {
        ++mesh_edit_context_epoch_;
        cancel_input();
        if (mode_ != tool) last_tool_ = mode_;
        mesh_tool_ = MeshTool::none;
        mesh_selection_.clear();
        warp_selection_.clear();
        availability_dirty_ = true;
    }
    mode_ = tool;
    transform_chosen_ = true;
    // Re-selecting the same transform also restores its checked Qt action.
    if (input_actions_) input_actions_->refresh_availability();
    schedule_draw();
}
bool Viewport::transforms_enabled() const {
    if (tab_ != input::EditorTab::mesh && tab_ != input::EditorTab::weights) return true;
    if (input_actions_ && input_actions_->mode() == input::EditorMode::animate) return true;
    return scene_.posed() || (transform_chosen_ && mesh_tool_ == MeshTool::none);
}
void Viewport::leave_tools_for(input::EditorTab tab) {
    using input::EditorTab;
    if (scene_.dragging() || scene_.dragging_target()) cancel_input();
    tab_ = tab;
    // A mesh that was chosen in another tab stays the one to paint when a bone is chosen next.
    follow_weight_selection();
    image_steps_.reset();
    const bool offered = [&] {
        switch (mesh_tool_) {
        case MeshTool::none: return mode_ != 'n' || tab == EditorTab::rig;
        case MeshTool::weights: return tab == EditorTab::weights;
        case MeshTool::vertex:
        case MeshTool::warp: return tab == EditorTab::mesh || tab == EditorTab::animate;
        case MeshTool::edge:
        case MeshTool::face: return tab == EditorTab::mesh;
        }
        return true;
    }();
    if (!offered) select_tool(mode_ == 'n' ? 'g' : mode_);
    transform_chosen_ = false;
    if (input_actions_) input_actions_->refresh_availability();
    schedule_draw();
}
void Viewport::enter_animate_mode() {
    ++mesh_edit_context_epoch_;
    cancel_weight_copy();
    cancel_boundary_weld();
    if (mode_ == 'n') select_tool('g');
    if (last_tool_ == 'n') last_tool_ = 'g';
    if (mesh_tool_ == MeshTool::weights) mesh_tool_ = MeshTool::none;
}
void Viewport::cancel_animated_mesh_gesture() {
    if (mesh_gesture_ && mesh_gesture_->animate && !mesh_gesture_->marquee &&
        (mesh_tool_ == MeshTool::warp ||
         std::ranges::any_of(mesh_gesture_->vertices, [this](const auto&) { return mesh_gesture_->ffd; })))
        cancel_input();
}

void Viewport::cancel_input() {
    stack_preview_.reset();
    cancel_weight_cleanup();
    cancel_weight_copy();
    cancel_boundary_weld();
    gesture_scope_.clear();
    outline_pointer_.reset();
    bone_creation_.reset();
    mesh_gesture_.reset();
    mesh_edit_message_.clear();
    mesh_pointer_ = false;
    point_list_pressed_ = false;
    cancel_point_edit();
    if (paint_gesture_) {
        paint_gesture_.reset();
        scene_.clear_weight_preview();
    }
    scene_.preview_warp_points({});
    scene_.preview_ffd_points({});
    cancel_outline_drag();
    if (outline_) show_whole_picture();
    else scene_.preview_mesh_rest();
    scene_.finish(false);
    scene_.finish_target(false);
    pressed_button_ = Qt::NoButton;
    pointer_mode_ = input::GestureBinding::none;
    moved_ = box_ = false;
    schedule_draw();
}
std::optional<Viewport::TransformGizmo> Viewport::transform_gizmo() const {
    if (!selected_object() || mesh_tool_ != MeshTool::none || !transforms_enabled()) return std::nullopt;
    const auto moved = moved_objects();
    const auto frame = scene_.transform_gizmo(moved.front());
    if (!frame) return std::nullopt;
    auto pivot = scene_.active_transform_pivot();
    if (!pivot) pivot = scene_.transform_pivot(moved);
    if (!pivot) return std::nullopt;
    const auto center = *pivot;
    const auto basis = world_axes_ ? Matrix2{} : frame->linear;
    const auto handle = [&](Vector2 axis) {
        const auto direction = basis * axis;
        return center + direction * (handle_length / (camera_.zoom * std::max(0.001, std::hypot(direction.x, direction.y))));
    };
    const auto x = handle({1, 0}), y = handle({0, 1});
    return TransformGizmo{center, x, y, x + y - center};
}
Viewport::GizmoPart Viewport::gizmo_part(Vector2 at) const {
    const auto gizmo = overlays_ ? transform_gizmo() : std::nullopt;
    if (!gizmo) return GizmoPart::none;
    const auto distance = [&](Vector2 p) {
        const auto delta = camera_.screen(p) - at;
        return std::hypot(delta.x, delta.y);
    };
    if (mode_ == 'r')
        return std::abs(distance(gizmo->center) - handle_length) <= 8 ? GizmoPart::all : GizmoPart::none;
    if (mode_ == 's' && distance(gizmo->uniform) <= 8) return GizmoPart::all;
    const auto x = distance(gizmo->x), y = distance(gizmo->y);
    if (std::min(x, y) > 9) return move_shaft(at);
    return x < y ? GizmoPart::x : GizmoPart::y;
}
Viewport::GizmoPart Viewport::move_shaft(Vector2 at) const {
    const auto gizmo = overlays_ && mode_ == 'g' ? transform_gizmo() : std::nullopt;
    if (!gizmo) return GizmoPart::none;
    const auto offset = at - camera_.screen(gizmo->center);
    const auto away = [&](Vector2 tip) {
        const auto along = (camera_.screen(tip) - camera_.screen(gizmo->center)) * (1 / handle_length);
        const auto length = offset.x * along.x + offset.y * along.y;
        // The middle stays free for a drag in every direction.
        return length < 14 || length > handle_length ? std::numeric_limits<double>::infinity()
                                                      : std::abs(offset.x * along.y - offset.y * along.x);
    };
    const auto x = away(gizmo->x), y = away(gizmo->y);
    if (std::min(x, y) > 5) return GizmoPart::none;
    return x < y ? GizmoPart::x : GizmoPart::y;
}

Viewport::GizmoPart Viewport::lit_part() const {
    if (pressed_button_ == Qt::NoButton) return outline_pointer_ ? gizmo_part(*outline_pointer_) : GizmoPart::none;
    // A box, a pan or a zoom takes no handle.
    if (pressed_button_ != Qt::LeftButton || pressed_target_ || command_drag_ || pan_key_ || zoom_key_) return GizmoPart::none;
    if (!moved_ || !scene_.dragging()) return gizmo_part(press_at_);
    if (pressed_axis_ != ViewportScene::TransformAxis::free)
        return pressed_axis_ == ViewportScene::TransformAxis::x ? GizmoPart::x : GizmoPart::y;
    // A drag from elsewhere turns or scales both axes. Move and Shear have no part for that.
    return mode_ == 'r' || mode_ == 's' ? GizmoPart::all : GizmoPart::none;
}
void Viewport::draw_gizmo(const TransformGizmo& gizmo, double unit) {
    const auto fringe = coverage_fringe(unit, devicePixelRatio());
    const auto rgb = [](std::uint32_t value) {
        return render::Color{linear_component(value >> 16), linear_component(value >> 8), linear_component(value), 1};
    };
    const auto red = rgb(0xf2555a), green = rgb(0x62d47e), white = rgb(0xf2f5f9), dark = rgb(0x0b0e13);
    const auto lit = lit_part();
    const bool dragged = pressed_button_ == Qt::LeftButton && moved_ && scene_.dragging() && !pressed_target_;
    const auto change = dragged ? scene_.drag_change() : std::nullopt;
    // The part in use turns light. During its drag the others step back.
    const auto strength = [&](GizmoPart part) { return dragged && lit != GizmoPart::none && lit != part ? 0.3f : 1.0f; };
    const auto with = [](render::Color color, float alpha) {
        color[3] *= alpha;
        return color;
    };
    const auto tint = [&](GizmoPart part, render::Color color) {
        if (lit == part) for (std::size_t i = 0; i < 3; ++i) color[i] += (1 - color[i]) * 0.55f;
        return with(color, strength(part));
    };
    const auto edge = [&](float alpha) { return with(dark, 0.9f * alpha); };
    const auto shape = [&](std::span<const Vector2> points, render::Color color) {
        geometry_.polygon(points, 1.25 * unit, fringe, edge(color[3]));
        geometry_.polygon(points, 0, fringe, color);
    };
    const auto line = [&](Vector2 from, Vector2 to, double width, render::Color color) {
        geometry_.antialiased_line(from, to, (width + 2.5) * unit, fringe, edge(color[3]));
        geometry_.antialiased_line(from, to, width * unit, fringe, color);
    };
    const auto ring = [&](Vector2 center, double radius, double width, render::Color color) {
        geometry_.ring(center, radius * unit, (width + 2.5) * unit, fringe, edge(color[3]));
        geometry_.ring(center, radius * unit, width * unit, fringe, color);
    };
    const auto disc = [&](Vector2 center, double radius, render::Color color) {
        geometry_.disc(center, (radius + 1.25) * unit, fringe, edge(color[3]));
        geometry_.disc(center, radius * unit, fringe, color);
    };
    // From the pivot to the pointer, below the handles.
    const auto pointer_line = [&] {
        const auto to = camera_.world(last_), way = to - gizmo.center;
        const auto length = std::hypot(way.x, way.y);
        if (!change || length <= 8 * unit) return;
        const auto from = gizmo.center + way * (6 * unit / length);
        geometry_.antialiased_line(from, to, 2.75 * unit, fringe, {0.004f, 0.006f, 0.01f, 0.75f});
        geometry_.antialiased_line(from, to, 1.25 * unit, fringe, {0.88f, 0.91f, 0.94f, 1});
    };
    if (mode_ == 's') pointer_line();
    if (mode_ == 'r') {
        const auto radius = handle_length * unit;
        if (change && change->mode == 'r') {
            // The turn so far, from where the drag began.
            const auto away = change->start - change->pivot;
            const auto first = std::atan2(away.y, away.x);
            const auto on_ring = [&](double angle) { return gizmo.center + Vector2{std::cos(angle), std::sin(angle)} * radius; };
            std::vector<Vector2> turn{gizmo.center};
            const auto angle = std::clamp(change->turn, -2 * std::numbers::pi, 2 * std::numbers::pi);
            const auto steps = std::max(1, static_cast<int>(std::ceil(std::abs(angle) * 10)));
            for (int i = 0; i <= steps; ++i) turn.push_back(on_ring(first + angle * i / steps));
            geometry_.polygon(turn, 0, fringe, with(white, 0.2f));
            line(gizmo.center, on_ring(first), 1, with(white, 0.55f));
            disc(on_ring(first), 3, with(white, 0.55f));
        }
        pointer_line();
        ring(gizmo.center, handle_length, lit == GizmoPart::all ? 3.5 : 2, white);
        // The dot shows the direction of X.
        disc(gizmo.x, 4.5, tint(GizmoPart::all, red));
    } else {
        if (change && change->mode == 'g' && mode_ == 'g') {
            const auto way = gizmo.center - change->pivot;
            const auto length = std::hypot(way.x, way.y);
            if (length > 8 * unit) {
                line(change->pivot + way * (3 * unit / length), gizmo.center - way * (5 * unit / length), 1.25, with(white, 0.55f));
                ring(change->pivot, 3, 1.25, with(white, 0.55f));
            }
        }
        const auto handle = [&](Vector2 tip, GizmoPart part, render::Color base) {
            const auto color = tint(part, base);
            const auto along = (tip - gizmo.center) * (1 / handle_length);
            const Vector2 across{-along.y, along.x};
            // Shear heads lean the way a drag along their axis slants the artwork.
            const double side = part == GizmoPart::x ? -1 : 1;
            const auto at = [&](double forward, double aside) { return tip + along * forward + across * aside; };
            // The space at the pivot keeps the joint visible.
            line(gizmo.center + along * 12, tip - along * (mode_ == 'g' ? 7 : mode_ == 's' ? 4 : 5), lit == part ? 3 : 2, color);
            // An open head tells Y from X without the color.
            const auto head = [&](std::span<const Vector2> outline, std::span<const Vector2> hole) {
                shape(outline, color);
                // The hole stays readable while the head is faded.
                if (part == GizmoPart::y) geometry_.polygon(hole, 0, fringe, with(dark, strength(part) < 1 ? 0.7f : 0.9f));
            };
            if (mode_ == 's')
                head(std::array{at(-5, -5), at(5, -5), at(5, 5), at(-5, 5)},
                     std::array{at(-2.4, -2.4), at(2.4, -2.4), at(2.4, 2.4), at(-2.4, 2.4)});
            else if (mode_ == 'h')
                head(std::array{at(-10, 4.5 * side), at(3, 4.5 * side), at(10, -4.5 * side), at(-3, -4.5 * side)},
                     std::array{at(-5.4, 2 * side), at(1.8, 2 * side), at(5.4, -2 * side), at(-1.8, -2 * side)});
            else
                head(std::array{at(-8, -5.5), at(7, 0), at(-8, 5.5)}, std::array{at(-5.7, -2.4), at(1, 0), at(-5.7, 2.4)});
        };
        handle(gizmo.y, GizmoPart::y, green);
        handle(gizmo.x, GizmoPart::x, red);
        if (mode_ == 's') {
            // The corner of a frame scales both axes.
            const auto x = (gizmo.x - gizmo.center) * (1 / handle_length), y = (gizmo.y - gizmo.center) * (1 / handle_length);
            const auto color = with(white, strength(GizmoPart::all));
            const double width = lit == GizmoPart::all ? 4 : 2.5;
            for (const auto& [grow, paint] : {std::pair{1.25, edge(color[3])}, std::pair{0.0, color}}) {
                const auto half = width / 2 + grow;
                const auto corner = gizmo.uniform;
                geometry_.polygon(std::array{corner - x * (11 + grow) - y * half, corner + x * half - y * half,
                                             corner + x * half + y * half, corner - x * (11 + grow) + y * half}, 0, fringe, paint);
                geometry_.polygon(std::array{corner - y * (11 + grow) - x * half, corner - y * half - x * half,
                                             corner - y * half + x * half, corner - y * (11 + grow) + x * half}, 0, fringe, paint);
            }
        }
    }
    ring(gizmo.center, 4, 1.75, white);
}

void Viewport::mousePressEvent(QMouseEvent* event) {
    if (pressed_button_ != Qt::NoButton)
        return;
    requestActivate();
    clear_notice();
    gesture_scope_.clear();
    press_at_ = last_ = point(event->position());
    pressed_button_ = event->button();
    command_drag_ = event->modifiers().testFlag(input::primary_modifier());
    subtract_drag_ = command_drag_ && event->modifiers().testFlag(Qt::ShiftModifier);
    picks_any_edge_ = command_drag_;
    // Shift alone also adds to the selected points and edges.
    if (event->modifiers() == Qt::ShiftModifier && event->button() == Qt::LeftButton && mesh_item() &&
        (mesh_tool_ == MeshTool::vertex || mesh_tool_ == MeshTool::edge || mesh_tool_ == MeshTool::face)) command_drag_ = true;
    moved_ = false;
    pressed_object_ = pressed_target_ = {};
    pressed_below_.reset();
    target_grab_ = {};
    drag_refused_ = false;
    keep_selection_ = false;
    pressed_axis_ = ViewportScene::TransformAxis::free;
    if (pressed_button_ != Qt::LeftButton || pan_key_ || zoom_key_)
        return;
    if (press_point_list(press_at_)) return;
    if (drawing_outline() && !bone_picked_) return press_outline(press_at_, event->modifiers().testFlag(input::primary_modifier()));
    if (bone_picked_) {
        mesh_pointer_ = true;
        scene_.prepare();
        if (const auto bone = pick_bone(camera_.world(press_at_))) {
            // The function can replace or end the pick, so call a copy.
            const auto picked = bone_picked_;
            picked(bone);
        }
        return;
    }
    if (mode_ == 'n' && mesh_tool_ == MeshTool::none && !command_drag_ &&
        (!deformation_animation_ || !deformation_animation_->is_animating())) {
        scene_.prepare();
        if (creates_first_skeleton()) {
            const auto world = camera_.world(press_at_);
            bone_creation_ = BoneCreation{{}, {document().id(), document().revision()}, {}, world, world,
                                          event->modifiers().testFlag(Qt::ShiftModifier)};
            gesture_scope_ = QStringLiteral("New skeleton");
            schedule_draw();
            return;
        }
        if (selected_.size() == 1) {
            const auto frame = scene_.bone_creation_parent(selected_object());
            const auto inverse = frame ? frame->inverse() : std::nullopt;
            if (inverse) {
                const auto world = camera_.world(press_at_);
                bone_creation_ = BoneCreation{selected_object(), {document().id(), document().revision()},
                                              *inverse, world, world,
                                              event->modifiers().testFlag(Qt::ShiftModifier)};
                gesture_scope_ = write_scope(bone_creation_->parent);
                schedule_draw();
                return;
            }
        }
    }
    hold_command_key(command_drag_);
    if (picks_paint_bone()) {
        mesh_pointer_ = true;
        scene_.prepare();
        choose_paint_bone(camera_.world(press_at_));
        return;
    }
    // A press right after an edit or Undo comes before the next frame and must find the points at their new places.
    if (mesh_tool_ != MeshTool::none) scene_.prepare();
    if (mesh_tool_ != MeshTool::none && begin_mesh_gesture(press_at_, command_drag_, subtract_drag_)) {
        mesh_pointer_ = true;
        return;
    }
    const auto world = camera_.world(press_at_);
    if (!command_drag_)
        if (const auto part = gizmo_part(press_at_); part != GizmoPart::none) {
            const auto tip = [&](Vector2 at) {
                const auto delta = camera_.screen(at) - press_at_;
                return std::hypot(delta.x, delta.y) <= 9;
            };
            const auto gizmo = transform_gizmo();
            const bool shaft = move_shaft(press_at_) != GizmoPart::none && !tip(gizmo->x) && !tip(gizmo->y);
            press_below(event->position(), world);
            const auto below = pressed_target_ ? pressed_target_ : pressed_object_ ? pressed_object_ : pressed_below_.value_or(ObjectId{});
            const auto bone = pressed_target_ ? ObjectId{} : scene_.bone_of(below);
            pressed_target_ = {};
            pressed_below_.reset();
            // A click over an image of the selected bone keeps the bone. Beside the artwork the selection stays,
            // except on a shaft, which covers empty space.
            if (std::ranges::contains(selected_, bone)) pressed_below_ = bone;
            else if (below || shaft) pressed_below_ = below;
            else keep_selection_ = true;
            pressed_object_ = moved_objects().front();
            capture_transform_scope(selected_object());
            if (part == GizmoPart::x) pressed_axis_ = ViewportScene::TransformAxis::x;
            if (part == GizmoPart::y) pressed_axis_ = ViewportScene::TransformAxis::y;
            return;
        }
    press_below(event->position(), world);
    hold_selection();
}
void Viewport::press_below(QPointF at, Vector2 world) {
    if (!command_drag_)
        pressed_target_ = pick_target(world);
    if (pressed_target_)
        return;
    // A press between the clicks takes the image that is chosen, also behind others.
    if (!command_drag_ && !stepped_images(press_at_).empty()) {
        pressed_object_ = selected_object();
        capture_transform_scope(pressed_object_);
        return;
    }
    pressed_object_ = pick_bone(world);
    // The mark can be chosen, but it has no position to drag.
    if (!pressed_object_ && !command_drag_)
        if (const auto link = pick_link(world)) {
            pressed_below_ = link;
            return;
        }
    // Names lie over the artwork, but never cover a handle, target or bone.
    if (!pressed_object_ && overlays_ && bone_names_)
        for (const auto& label : std::views::reverse(bone_label_hits_))
            if (label.bone && label.bounds.contains(at)) {
                pressed_object_ = label.bone;
                capture_transform_scope(pressed_object_);
                return;
            }
    if (!pressed_object_)
        if (const auto* item = image_at(world)) {
            pressed_object_ = item->id;
        }
    if (const auto* held = command_drag_ ? nullptr : held_image(world)) pressed_object_ = held->id;
    if (!command_drag_) capture_transform_scope(pressed_object_);
}
const render::Item* Viewport::hovered_attachment() const {
    if (!overlays_ || !outline_pointer_ || pressed_button_ != Qt::NoButton || mesh_tool_ != MeshTool::none ||
        pan_key_ || zoom_key_ || mode_ == 'n' || over_point_list(*outline_pointer_) || hovered_weight_point())
        return {};
    const auto world = camera_.world(*outline_pointer_);
    // While clicks step through images the light stays on the chosen one.
    for (const auto* image : stepped_images(*outline_pointer_))
        if (image->id == selected_.front()) return image;
    if (hovered_label_ || gizmo_part(*outline_pointer_) != GizmoPart::none ||
        pick_target(world))
        return {};
    if (pick_bone(world)) return held_image(world);
    if (pick_link(world)) return {};
    const auto* image = image_at(world);
    // The light shows what a click takes. A drag from there changes the selection.
    return image;
}

void Viewport::draw_attachment_outlines(double unit) {
    const auto hovered = hovered_attachment();
    const auto* editing = mesh_tool_ == MeshTool::none ? nullptr : mesh_item();
    if (!hovered && !editing && selected_.empty() && pointed_.empty()) return;
    constexpr render::Color selection{0.055f, 0.76f, 0.62f, 1};
    constexpr std::size_t cache_limit = 128;
    const auto fringe = unit * 0.7 / devicePixelRatio();
    const auto draw = [&](const render::Item& item, bool selected, double width, render::Color color) {
        // The preview of another shape draws the outline that will be there.
        if (reshaping(item.id)) return;
        const auto line = [&](Vector2 a, Vector2 b) {
            geometry_.antialiased_line(a, b, width * unit, fringe, color);
        };
        if (item.mesh_attachment) {
            if (mesh_contours_.size() >= cache_limit && !mesh_contours_.contains(item.id))
                mesh_contours_.clear();
            auto [entry, inserted] = mesh_contours_.try_emplace(item.id);
            auto& cache = entry->second;
            if (inserted || cache.topology != item.mesh->indices) {
                cache.topology = item.mesh->indices;
                cache.paths = render::boundary_paths(render::mesh_boundary(cache.topology));
            }
            const auto world = [&](std::uint32_t i) {
                const auto& v = item.mesh->vertices[i];
                return item.transform.local_to_world({v.x, v.y});
            };
            for (const auto& path : cache.paths) {
                constexpr double period = 11, dash = 6;
                double phase = 0;
                for (std::size_t i = 1; i < path.size(); ++i) {
                    if (std::max(path[i-1], path[i]) >= item.mesh->vertices.size()) continue;
                    const auto a = world(path[i-1]), b = world(path[i]);
                    if (selected) {
                        line(a, b);
                        continue;
                    }
                    // Preserve the dash phase through corners and across offscreen segments.
                    const auto start = camera_.screen(a), end = camera_.screen(b);
                    const auto delta = end - start;
                    const auto length = std::hypot(delta.x, delta.y);
                    if (!(length > 0) || !std::isfinite(length)) continue;
                    const auto initial = phase;
                    phase = std::fmod(initial + length, period);
                    double lo = 0, hi = 1;
                    const auto clip = [&](double origin, double direction, double size) {
                        if (direction == 0) return origin >= -2 && origin <= size + 2;
                        const auto first = (-2 - origin) / direction;
                        const auto last = (size + 2 - origin) / direction;
                        const auto [near, far] = std::minmax(first, last);
                        lo = std::max(lo, near);
                        hi = std::min(hi, far);
                        return lo <= hi;
                    };
                    if (!clip(start.x, delta.x, camera_.viewport.x) ||
                        !clip(start.y, delta.y, camera_.viewport.y)) continue;
                    const auto offset = std::floor((initial + lo * length) / period) * period - initial;
                    const auto extent = hi * length - offset;
                    for (double distance = 0; distance < extent; distance += period) {
                        const auto from = std::max(lo, (offset + distance) / length);
                        const auto to = std::min(hi, (offset + distance + dash) / length);
                        if (from < to) line(a + (b - a) * from, a + (b - a) * to);
                    }
                }
            }
            return;
        }
        if (item.mesh->vertices.size() != 4) return;
        const auto& lower = item.mesh->vertices[0];
        const auto& upper = item.mesh->vertices[2];
        if (lower.u == upper.u || lower.v == upper.v) return;
        const auto crop = std::array{lower.u, upper.v, upper.u, lower.v};
        const auto key = std::pair{item.texture, crop};
        if (region_contours_.size() >= cache_limit && !region_contours_.contains(key))
            region_contours_.clear();
        auto [entry, inserted] = region_contours_.try_emplace(key);
        const auto found = scene_.images.find(item.texture);
        const auto source = found == scene_.images.end() ? nullptr : found->second;
        auto& cache = entry->second;
        if (inserted || cache.has_source != static_cast<bool>(source) || cache.source.lock() != source) {
            cache.source = source;
            cache.has_source = static_cast<bool>(source);
            constexpr std::array<std::uint8_t, 4> solid{255, 255, 255, 255};
            cache.segments = source ? render::alpha_outline(source->rgba, source->width, source->height, crop)
                                    : render::alpha_outline(solid, 1, 1, crop);
        }
        const auto world = [&](Vector2 uv) {
            return item.transform.local_to_world({
                std::lerp(lower.x, upper.x, (uv.x - lower.u) / (upper.u - lower.u)),
                std::lerp(lower.y, upper.y, (uv.y - lower.v) / (upper.v - lower.v))});
        };
        for (const auto& segment : cache.segments)
            line(world(segment.a), world(segment.b));
    };
    for (const auto& item : scene_.items) {
        if (!item.id || !item.visible || !item.mesh || item.tint[3] <= 0) continue;
        const bool selected = &item == editing || std::ranges::find(selected_, item.id) != selected_.end();
        if (!selected && &item != hovered && !std::ranges::contains(pointed_, item.id)) continue;
        // A dark edge below the white line keeps the hover light readable on light artwork.
        if (!selected) draw(item, false, 3.5, {0.004f, 0.006f, 0.01f, 0.85f});
        draw(item, selected, 1.5, selected ? selection : render::white);
    }
}

void Viewport::mouseMoveEvent(QMouseEvent* event) {
    const auto now = point(event->position());
    // The key may go down while another part of the window has the focus.
    hold_command_key(event->modifiers().testFlag(input::primary_modifier()));
    if (point_list_pressed_) return drag_point_share(now);
    if (pressed_button_ == Qt::NoButton) {
        const auto previous = hovered_attachment();
        const auto previous_bone = hovered_bone();
        const auto previous_target = hovered_target();
        const auto previous_part = outline_pointer_ ? gizmo_part(*outline_pointer_) : GizmoPart::none;
        outline_pointer_ = now;
        show_point_cursor();
        // Moving away ends the steps, also when the pointer comes back.
        if (image_steps_ && std::hypot(now.x - image_steps_->at.x, now.y - image_steps_->at.y) > 4) {
            image_steps_.reset();
            schedule_draw();
        }
        if (previous != hovered_attachment() || previous_bone != hovered_bone() ||
            previous_target != hovered_target() || previous_part != gizmo_part(now) || outline_ || colored_attachment_ || point_weights_ || (mesh_tool_ != MeshTool::none && mesh_item()))
            schedule_draw();
        return;
    }
    if (dragging_outline()) return drag_outline(now, event->modifiers().testFlag(input::primary_modifier()));
    if (bone_creation_) {
        const auto delta = now - press_at_;
        moved_ |= std::abs(delta.x) + std::abs(delta.y) >= QApplication::startDragDistance();
        if (moved_) bone_creation_->end = camera_.world(now);
        schedule_draw();
        return;
    }
    if (paint_gesture_) {
        const auto delta = now - press_at_;
        moved_ |= std::abs(delta.x) + std::abs(delta.y) >= QApplication::startDragDistance();
        dab_mesh_weights(now);
        return;
    }
    if (mesh_pointer_ && !mesh_gesture_)
        return;
    if (mesh_gesture_) {
        const auto displacement = now - mesh_gesture_->start;
        if (moved_ || std::abs(displacement.x) + std::abs(displacement.y) >= QApplication::startDragDistance()) {
            moved_ = true;
            mesh_gesture_->delta = camera_.world(now) - (mesh_tool_ == MeshTool::warp ||
                (mesh_gesture_->transform == FfdTransform::translate && !mesh_gesture_->soft)
                ? camera_.world(mesh_gesture_->start) : mesh_gesture_->pointer_start);
            if (mesh_tool_ == MeshTool::warp && !mesh_gesture_->marquee)
                apply_lattice_gesture(mesh_gesture_->delta, false);
            else if (!mesh_gesture_->marquee)
                preview_mesh_gesture(*mesh_gesture_);
        }
        last_ = now;
        schedule_draw();
        return;
    }
    if (!moved_) {
        const auto delta = now - press_at_;
        if (std::abs(delta.x) + std::abs(delta.y) < QApplication::startDragDistance())
            return;
        moved_ = true;
        image_steps_.reset();
        pointer_mode_ = input::gesture(pressed_button_, command_drag_, pan_key_, zoom_key_, true,
                                       !pressed_object_ && !pressed_target_ && selected_.empty());
        if (pointer_mode_ == input::GestureBinding::box) {
            box_ = true;
            box_start_ = press_at_;
        } else if (pointer_mode_ == input::GestureBinding::select && transforms_enabled()) {
            if (pressed_target_) {
                change_selection({pressed_target_});
                scene_.begin_target(pressed_target_);
            } else if (pressed_object_ && mode_ != 'n') {
                if (!std::ranges::contains(moved_objects(), pressed_object_)) change_selection({pressed_object_});
                // Near the pivot a small way would be a large factor. Handles lie far enough away.
                scene_.begin_transform(moved_objects(), pressed_object_, camera_.world(press_at_), mode_, world_axes_, pressed_axis_, true,
                                       gizmo_part(press_at_) == GizmoPart::none ? 100 / camera_.zoom : 0);
                if (!scene_.dragging() && !scene_.dragging_target()) refuse_move();
            } else if (drag_refused_) {
                refuse_move();
            }
        }
    }
    if (pointer_mode_ == input::GestureBinding::pan)
        camera_.pan(now - last_);
    else if (pointer_mode_ == input::GestureBinding::zoom)
        camera_.zoom_at(press_at_, std::exp((last_.y - now.y) / 140));
    else if (scene_.dragging_target())
        scene_.preview_target(camera_.world(now) + target_grab_);
    else if (scene_.dragging())
        scene_.preview(camera_.world(now));
    last_ = now;
    schedule_draw();
}
void Viewport::mouseReleaseEvent(QMouseEvent* event) {
    if (mesh_gesture_ && mesh_gesture_->soft && qEnvironmentVariableIsSet("DYNAMO_TRACE_FFD_RELEASE"))
        qInfo() << "FFD release delivered" << event->position() << "button" << event->button()
                << "pressed" << pressed_button_ << "mesh pointer" << mesh_pointer_;
    if (event->button() != pressed_button_)
        return;
    mouseMoveEvent(event);
    const auto cursor = point(event->position());
    if (QRectF(QPointF{}, QSizeF(size())).contains(event->position()))
        outline_pointer_ = cursor;
    else
        outline_pointer_.reset();
    if (point_list_pressed_) {
        release_point_list();
        pressed_button_ = Qt::NoButton;
        return schedule_draw();
    }
    if (dragging_outline() || (pressed_button_ == Qt::LeftButton && drawing_outline() && pointer_mode_ == input::GestureBinding::none)) {
        if (dragging_outline()) release_outline();
        pressed_button_ = Qt::NoButton;
        moved_ = false;
        schedule_draw();
        return;
    }
    if (bone_creation_) {
        const auto gesture = *std::exchange(bone_creation_, std::nullopt);
        pressed_button_ = Qt::NoButton;
        const bool ready = gesture.parent
            ? selected_object() == gesture.parent && scene_.bone_creation_parent(gesture.parent).has_value()
            : creates_first_skeleton();
        if (ready &&
            (!deformation_animation_ || !deformation_animation_->is_animating())) {
            const auto start = gesture.inverse.local_to_world(gesture.start);
            const auto direction = gesture.inverse.local_to_world(gesture.end) - start;
            BoneDefinition bone;
            bone.length = std::hypot(direction.x, direction.y);
            const auto local = Transform2D::from_components(start, std::atan2(direction.y, direction.x));
            const auto name = new_bone_name(document(), gesture.parent);
            const auto result = gesture.parent
                ? document().execute(CreateObject{name, gesture.parent, local, {}, bone}, gesture.context)
                : document().execute(std::array<ProjectCommand, 2>{
                      CreateObject{"Skeleton", {}, {}, {}, SkeletonDefinition{}},
                      CreateObject{name, rig_transaction_ref(0), local, {}, bone}}, gesture.context);
            // Shift keeps the parent selected, which is the new skeleton for the first bone.
            if (result && !gesture.keep_parent) select_object(result->created_objects.back());
            else if (result && !gesture.parent) select_object(result->created_objects.front());
            if (!result) qWarning().noquote() << QString::fromStdString(result.error().detail);
        }
        gesture_scope_.clear();
        schedule_draw();
        return;
    }
    if (mesh_pointer_) {
        if (paint_gesture_) {
            // A stroke may begin beside the mesh, so only a click that painted nothing chooses the bone.
            const bool chooses = !moved_ && paint_gesture_->changes.empty() && bone_beside_brush(press_at_);
            finish_mesh_weights();
            if (chooses) choose_paint_bone(camera_.world(press_at_));
        } else
            finish_mesh_gesture(point(event->position()));
        picks_any_edge_ = false;
        mesh_pointer_ = false;
        pressed_button_ = Qt::NoButton;
        gesture_scope_.clear();
        schedule_draw();
        return;
    }
    if (!moved_) {
        const auto mode = input::gesture(pressed_button_, command_drag_, pan_key_, zoom_key_, false, false);
        if (mode == input::GestureBinding::last_tool) {
            if (input_actions_)
                static_cast<void>(input_actions_->invoke(QStringLiteral("tool.last")));
        } else if (mode == input::GestureBinding::select && !command_drag_ &&
                   click_weight_point(press_at_, event->modifiers() == Qt::ShiftModifier)) {
            // The click chose a point or a bone for it, so the selection stays.
        } else if (mode == input::GestureBinding::select && !keep_selection_) {
            const auto id = pressed_below_ ? *pressed_below_ : pressed_target_ ? pressed_target_ : pressed_object_;
            if (id && command_drag_) {
                auto selection = selected_;
                if (!std::erase(selection, id) && !subtract_drag_)
                    selection.push_back(id);
                change_selection(std::move(selection));
            } else if (id && !event->modifiers() && std::ranges::contains(scene_.items, id, &render::Item::id) && steps_images(press_at_))
                step_image(press_at_);
            else if (id)
                change_selection({id});
            else if (!command_drag_)
                change_selection({});
        }
    }
    if (box_) {
        BoundingBox2D region;
        region.expand(camera_.world(box_start_));
        region.expand(camera_.world(point(event->position())));
        auto selection = command_drag_ ? selected_ : std::vector<ObjectId>{};
        auto hits = render::select_bounds(scene_.items, region);
        for (const auto& bone : scene_.bones)
            if (region.contains(bone.origin) || region.contains(bone.tip))
                hits.push_back(bone.id);
        for (const auto id : hits) {
            if (subtract_drag_) std::erase(selection, id);
            else if (std::ranges::find(selection, id) == selection.end()) selection.push_back(id);
        }
        change_selection(std::move(selection));
    }
    box_ = false;
    scene_.finish(true);
    scene_.finish_target(true);
    pressed_button_ = Qt::NoButton;
    pointer_mode_ = input::GestureBinding::none;
    gesture_scope_.clear();
    schedule_draw();
}
void Viewport::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    if (drawing_outline() && !event->modifiers()) return mousePressEvent(event);
    // A mesh tool keeps its mesh. Quick clicks count as single ones, except on a point that was there before.
    if (mesh_tool_ != MeshTool::none && mesh_item()) {
        if (event->modifiers()) return;
        if (remove_clicked_point(point(event->position()))) schedule_draw();
        else mousePressEvent(event);
        return;
    }
    // A quick click followed by a drag is the usual way to move a part, and quick clicks step like slow ones.
    mousePressEvent(event);
}
#ifdef FOUNDATION_VIEWPORT_FORMAT
void Viewport::manage_selection_groups() {
    constexpr std::string_view prefix = "editor.named-selection-group.v1.";
    auto settings = document().settings();
    const EditContext context{document().id(), document().revision()};
    const auto session = project_session();
    const auto members = selected_;
    QDialog dialog(QApplication::activeWindow());
    dialog.setWindowTitle("Selection Groups");
    QFormLayout form(&dialog);
    QComboBox group;
    QLineEdit name;
    QLabel feedback;
    group.setObjectName("selection.group");
    name.setObjectName("selection.group.name");
    group.addItem("New Group");
    for (const auto& entry : settings)
        if (entry.first.starts_with(prefix))
            group.addItem(QString::fromStdString(entry.first.substr(prefix.size())), QString::fromStdString(entry.first));
    form.addRow("&Group", &group);
    form.addRow("&Name", &name);
    form.addRow(&feedback);
    QDialogButtonBox buttons(QDialogButtonBox::Close);
    auto* save = buttons.addButton("Store Selection", QDialogButtonBox::ActionRole);
    auto* rename = buttons.addButton("Rename", QDialogButtonBox::ActionRole);
    auto* remove = buttons.addButton("Delete Group", QDialogButtonBox::ActionRole);
    auto* select = buttons.addButton("Select Group", QDialogButtonBox::ActionRole);
    auto* append = buttons.addButton("Add to Selection", QDialogButtonBox::ActionRole);
    form.addRow(&buttons);
    const auto current = [&] { return group.currentData().toString().toStdString(); };
    const auto choose = [&] {
        const bool existing = !current().empty();
        name.setText(existing ? group.currentText() : QString{});
        for (auto* button : {rename, remove, select, append}) button->setEnabled(existing);
        save->setEnabled(!members.empty());
        feedback.clear();
    };
    const auto valid = [&] {
        if (project_session() == session && document().id() == context.document &&
            document().revision() == context.revision) return true;
        feedback.setText("The document changed. Reopen Selection Groups.");
        return false;
    };
    const auto key = [&]() -> std::string {
        const auto value = name.text().trimmed().toStdString();
        if (value.empty() || std::ranges::any_of(value, [](unsigned char c) { return c < 32 || c == 127; })) {
            feedback.setText("Enter a valid group name.");
            return {};
        }
        return std::string(prefix) + value;
    };
    const auto commit = [&](Properties next) {
        if (!valid()) return;
        const auto result = document().execute(UpdateSettings{std::move(next)}, context);
        if (!result) { feedback.setText(QString::fromStdString(result.error().detail)); return; }
        schedule_draw();
        dialog.accept();
    };
    const auto recall = [&](bool additive) {
        if (!valid()) return;
        auto result = additive ? selected_ : std::vector<ObjectId>{};
        auto ids = std::string_view(settings.at(current()));
        while (!ids.empty()) {
            const auto split = ids.find(',');
            const auto id = parse_object_id(ids.substr(0, split));
            if (id && document().object(id) && !std::ranges::contains(result, id)) result.push_back(id);
            if (split == std::string_view::npos) break;
            ids.remove_prefix(split + 1);
        }
        change_selection(std::move(result));
        dialog.accept();
    };
    QObject::connect(&group, &QComboBox::currentIndexChanged, &dialog, choose);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] {
        const auto destination = current().empty() ? key() : current();
        if (destination.empty()) return;
        if (current().empty() && settings.contains(destination)) {
            feedback.setText("A group already has this name.");
            return;
        }
        if (members != selected_) { feedback.setText("Selection changed. Reopen Selection Groups."); return; }
        std::string encoded;
        for (const auto id : members) {
            if (!encoded.empty()) encoded += ',';
            encoded += id_string(id);
        }
        auto next = settings;
        next.insert_or_assign(destination, std::move(encoded));
        commit(std::move(next));
    });
    QObject::connect(rename, &QPushButton::clicked, &dialog, [&] {
        const auto destination = key();
        if (destination.empty()) return;
        if (destination == current()) { if (valid()) dialog.accept(); return; }
        if (settings.contains(destination)) { feedback.setText("A group already has this name."); return; }
        auto next = settings;
        next.emplace(destination, next.at(current()));
        next.erase(current());
        commit(std::move(next));
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] {
        auto next = settings;
        next.erase(current());
        commit(std::move(next));
    });
    QObject::connect(select, &QPushButton::clicked, &dialog, [&] { recall(false); });
    QObject::connect(append, &QPushButton::clicked, &dialog, [&] { recall(true); });
    choose();
    dialog.exec();
}
#endif

void Viewport::store_selection_group(std::size_t index) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    auto settings = document().settings();
    const auto key = "editor.selection-group.v1." + std::to_string(index);
    if (selected_.empty()) {
        settings.erase(key);
    } else {
        std::string encoded;
        for (const auto id : selected_) {
            if (!encoded.empty()) encoded += ',';
            encoded += id_string(id);
        }
        settings.insert_or_assign(key, std::move(encoded));
    }
    const auto result = document().execute(UpdateSettings{std::move(settings)},
                                           {document().id(), document().revision()});
    if (!result) qWarning().noquote() << QString::fromStdString(result.error().detail);
    schedule_draw();
#else
    groups_[index] = selected_;
#endif
}

std::vector<ObjectId> Viewport::selection_group(std::size_t index) const {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto settings = scene_.document()->settings();
    const auto entry = settings.find("editor.selection-group.v1." + std::to_string(index));
    if (entry == settings.end()) return {};
    std::vector<ObjectId> group;
    auto remaining = std::string_view(entry->second);
    while (!remaining.empty()) {
        const auto separator = remaining.find(',');
        if (const auto id = parse_object_id(remaining.substr(0, separator))) group.push_back(id);
        if (separator == std::string_view::npos) break;
        remaining.remove_prefix(separator + 1);
    }
    return group;
#else
    return groups_[index];
#endif
}

void Viewport::register_input(input::ActionRegistry& registry, QMenu& view_menu) {
    view_menu.setObjectName("dynamo.view-menu");
    input_actions_ = &registry;
    using namespace input;
    // Panel-owned controls have their primary surface in the viewport tool strip or View menu. They stay on
    // the ActionRegistry (shortcuts, availability, Shortcut Settings), but do not repeat in the View menu.
    const auto panel_owned = [](const QString& id) {
        static const std::array ids{
            QStringLiteral("tool.translate"), QStringLiteral("tool.rotate"), QStringLiteral("tool.scale"),
            QStringLiteral("tool.shear"), QStringLiteral("tool.create"), QStringLiteral("tool.weights"),
            QStringLiteral("mesh.viewport_vertices"), QStringLiteral("mesh.viewport_edges"),
            QStringLiteral("mesh.viewport_warp"), QStringLiteral("mesh.trace_image"), QStringLiteral("mesh.fill"), QStringLiteral("mesh.retrace"),
            QStringLiteral("mesh.reset_shape"), QStringLiteral("mesh.draw_image"), QStringLiteral("mesh.redraw"),
            QStringLiteral("viewport.grid"), QStringLiteral("viewport.overlays"),
            QStringLiteral("editor.options.show_bones"), QStringLiteral("editor.options.bone_names"),
            QStringLiteral("viewport.wireframe"), QStringLiteral("viewport.filter"),
            QStringLiteral("viewport.background"), QStringLiteral("viewport.motion_path"), QStringLiteral("viewport.frame_all"),
            QStringLiteral("viewport.zoom_100"), QStringLiteral("viewport.frame_selection"),
            QStringLiteral("viewport.flip_horizontal"), QStringLiteral("viewport.reload_images")};
        return std::ranges::find(ids, id) != ids.end();
    };
    const auto add = [&](QString id, QString label, QString group, QString name, auto fn,
                         InputContext context = InputContext::viewport, std::optional<EditorMode> required_mode = {},
                         std::function<bool()> available = {}, std::function<bool()> checked = {}) -> QAction* {
        const bool owned = panel_owned(id);
        Action action{std::move(id), std::move(label), std::move(group), std::move(name), context, false, false,
                      [this, fn](Trigger) {
                          fn();
                          schedule_draw();
                      }, std::move(available), required_mode, std::move(checked)};
        if (owned) {
            registry.add(std::move(action));
            return nullptr;
        }
        return registry.menu(view_menu, std::move(action));
    };
    const auto history = [&](const char* id, const char* label, bool redo) {
        auto* action = registry.menu(view_menu, {id, label, "General", label, InputContext::global,
            false, false, [this, redo](Trigger) {
                cancel_input();
                // A drawing has its own steps, and the project below it waits.
                if (drawing_outline()) {
                    if (!step_outline(redo)) show_notice(redo ? QStringLiteral("Nothing to redo in the drawing") : QStringLiteral("Nothing to undo in the drawing"));
                    return;
                }
                if (scene_.step_test_pose(redo)) {
                    clear_notice();
                    availability_dirty_ = true;
                    schedule_draw();
                    return;
                }
                // An unkeyed pose is newer than the setup below it, so it goes first.
                // Points that the pose added to the mesh go and return with it.
                const bool with_points = !redo && deformation_animation_ && deformation_animation_->pose_added_points(false);
                if (deformation_animation_ && deformation_animation_->step_pose(redo) && !with_points) return;
                clear_notice();
                const auto usage = document().history_usage();
                if (!(redo ? usage.redo_entries : usage.undo_entries))
                    return show_notice(redo ? QStringLiteral("Nothing to redo") : QStringLiteral("Nothing to undo"));
                const auto revision = document().revision();
                scene_.history(redo);
                if (deformation_animation_ && document().revision() != revision)
                    deformation_animation_->follow_history(revision);
                if (redo && deformation_animation_ && deformation_animation_->pose_added_points(true))
                    deformation_animation_->step_pose(true);
                schedule_draw();
            }});
        if (action) QObject::connect(&view_menu, &QMenu::aboutToShow, action, [this, action, redo] {
            action->setText(history_label(redo));
        });
    };
    history("history.undo", "Undo", false);
    history("history.redo", "Redo", true);
    add("mesh.stack_viewport_controls", "Edit Selected Stage Controls in Viewport", {}, {},
        [this] { edit_stack_viewport_controls(); }, InputContext::global, {}, [this] {
            return stack_selection_.has_value();
        });
    add("mesh.stack_preview", "Toggle Selected Stage Result in Viewport", {}, {},
        [this] { toggle_stack_preview(); }, InputContext::global, {}, [this] {
            return stack_selection_.has_value();
        });
    const auto toggle_mesh_tool = [this](MeshTool tool) {
        const auto* target = mesh_tool_target(tool);
        if (!target) return;
        const auto warp = tool == MeshTool::warp ? warp_tool_target() : ObjectId{};
        const auto active = mesh_tool_ == tool && mesh_attachment_ == target->id && mesh_warp_ == warp;
        activate_mesh_tool(active ? MeshTool::none : tool, target->id, warp);
    };
    for (const auto& [id, label, tool] : std::array{
             std::tuple{"mesh.viewport_vertices", "Edit Mesh Vertices in Viewport", MeshTool::vertex},
             std::tuple{"mesh.viewport_edges", "Edit Mesh Edges in Viewport", MeshTool::edge},
             std::tuple{"mesh.viewport_faces", "Edit Mesh Faces in Viewport", MeshTool::face},
             std::tuple{"mesh.viewport_warp", "Edit Selected Warp in Viewport", MeshTool::warp}}) {
        add(id, label, {}, {}, [toggle_mesh_tool, tool] { toggle_mesh_tool(tool); },
            InputContext::viewport, {}, [this, tool] { return mesh_tool_target(tool) != nullptr; },
            [this, tool] { return mesh_tool_ == tool; });
    }
    for (const auto& [id, label, transform] : std::array{
             std::tuple{"ffd.translate", "FFD Translate", FfdTransform::translate},
             std::tuple{"ffd.rotate", "FFD Rotate", FfdTransform::rotate},
             std::tuple{"ffd.scale", "FFD Uniform Scale", FfdTransform::uniform},
             std::tuple{"ffd.scale_x", "FFD Scale World X", FfdTransform::world_x},
             std::tuple{"ffd.scale_y", "FFD Scale World Y", FfdTransform::world_y}}) {
        add(id, label, {}, {}, [this, transform] {
            cancel_input();
            ffd_transform_ = transform;
            schedule_draw();
        }, InputContext::viewport, {},
        [this, transform] { return transform == FfdTransform::translate ? ffd_tool_active() : ffd_transform_available(); });
    }
    // Setup drags move the rest geometry. This switch makes them move the FFD points instead.
    add("ffd.edit_offsets", "Edit FFD Offsets in Viewport", {}, {}, [this] {
        cancel_input();
        ffd_setup_ = !ffd_setup_;
        ffd_transform_ = FfdTransform::translate;
        mesh_edit_message_ = ffd_setup_ ? QStringLiteral("Dragging a vertex now moves its FFD point")
                                        : QStringLiteral("Dragging a vertex now moves the mesh");
        schedule_draw();
    }, InputContext::viewport, EditorMode::setup, [this] {
        return mesh_tool_ == MeshTool::vertex && deformation_animation_ && viewport_mesh_record().has_value();
    }, [this] { return ffd_setup_; });
    const auto warp_reset_context = [this] {
        return mesh_tool_ == MeshTool::warp && !mesh_gesture_ && mesh_item() && !warp_selection_.empty();
    };
    add("warp.clear_offsets", "Clear Selected Warp Offsets", {}, {}, [this] { reset_selected_warp(false); },
        InputContext::viewport, EditorMode::setup, warp_reset_context);
    add("warp.reset_to_setup", "Reset Selected Warp Points to Setup", {}, {}, [this] { reset_selected_warp(true); },
        InputContext::viewport, EditorMode::animate, warp_reset_context);
    const auto warp_context = [this] { return mesh_tool_ == MeshTool::warp && mesh_item(); };
    for (const auto& [id, label, transform] : std::array{
             std::tuple{"warp.translate", "Move Warp Points", FfdTransform::translate},
             std::tuple{"warp.rotate", "Rotate Warp Points", FfdTransform::rotate},
             std::tuple{"warp.scale", "Scale Warp Points", FfdTransform::uniform}}) {
        add(id, label, {}, {}, [this, transform] {
            cancel_input();
            warp_transform_ = transform;
            schedule_draw();
        }, InputContext::viewport, {}, warp_context, [this, transform] { return warp_transform_ == transform; });
    }
    const auto pose_clipboard_context = [this] {
        return mesh_tool_ == MeshTool::vertex && !mesh_gesture_ && viewport_mesh_record().has_value();
    };
    const auto pose_copy_context = [this, pose_clipboard_context] { return ffd_tool_active() && pose_clipboard_context(); };
    add("ffd.copy_pose", "Copy FFD Pose", {}, {}, [this] { copy_ffd_pose(); },
        InputContext::viewport, {}, pose_copy_context);
    add("ffd.paste_pose", "Paste FFD Pose", {}, {}, [this] { paste_ffd_pose(); },
        InputContext::viewport, {}, pose_copy_context);
    add("ffd.clear_offsets", "Clear Selected FFD Offsets", {}, {}, [this] { reset_selected_ffd(false); },
        InputContext::viewport, EditorMode::setup, pose_clipboard_context);
    add("ffd.reset_to_setup", "Reset Mesh Points to Setup", {}, {}, [this] { reset_selected_ffd(true); },
        InputContext::viewport, EditorMode::animate, pose_clipboard_context);
    const auto soft_context = [this] { return ffd_tool_active(); };
    add("ffd.soft.toggle", "Toggle FFD Soft Selection", {}, {}, [this] {
        cancel_input();
        ffd_soft_selection_ = !ffd_soft_selection_;
        mesh_edit_message_ = ffd_soft_selection_ ? QStringLiteral("FFD Soft Selection enabled")
                                                 : QStringLiteral("FFD Soft Selection disabled");
        schedule_draw();
    }, InputContext::viewport, {}, soft_context, [this] { return ffd_soft_selection_; });
    add("warp.soft.toggle", "Toggle Warp Soft Selection", {}, {}, [this] {
        cancel_input();
        warp_soft_selection_ = !warp_soft_selection_;
        mesh_edit_message_ = warp_soft_selection_ ? QStringLiteral("Warp Soft Selection enabled")
                                                  : QStringLiteral("Warp Soft Selection disabled");
    }, InputContext::viewport, {}, warp_context, [this] { return warp_soft_selection_; });
    for (const auto& [id, label, field, minimum, maximum, warp] : std::array{
             std::tuple{"ffd.soft.radius", "FFD Soft Selection Radius…", &Viewport::ffd_soft_radius_, 0., 1.e9, false},
             std::tuple{"ffd.soft.exponent", "FFD Soft Selection Falloff…", &Viewport::ffd_soft_exponent_, 0.1, 10., false},
             std::tuple{"warp.soft.radius", "Warp Soft Selection Radius (Lattice Units)…", &Viewport::warp_soft_radius_, 0., 1.e9, true},
             std::tuple{"warp.soft.exponent", "Warp Soft Selection Falloff…", &Viewport::warp_soft_exponent_, 0.1, 10., true}}) {
        add(id, label, {}, {}, [this, label, field, minimum, maximum] {
            cancel_input();
            bool accepted = false;
            const auto value = QInputDialog::getDouble(QApplication::activeWindow(), QString::fromUtf8(label),
                QString::fromUtf8(label), this->*field, minimum, maximum, 3, &accepted);
            if (accepted && std::isfinite(value) && value >= minimum && value <= maximum)
                this->*field = value;
            schedule_draw();
        }, InputContext::viewport, {},
        [warp, warp_context, soft_context] { return warp ? warp_context() : soft_context(); });
    }
    for (const auto& [id, label, operation] : std::array{
             std::tuple{"mesh.viewport_add_face", "Create Mesh Face", MeshEdit::face},
             std::tuple{"mesh.viewport_delete", "Delete Mesh Elements", MeshEdit::remove},
             std::tuple{"mesh.viewport_split", "Split Mesh Edge", MeshEdit::split},
             std::tuple{"mesh.viewport_flip", "Flip Mesh Edge", MeshEdit::flip},
             std::tuple{"mesh.viewport_triangulate", "Triangulate Mesh Boundary…", MeshEdit::triangulate},
             std::tuple{"mesh.viewport_triangulate_outline", "Triangulate Mesh Outline", MeshEdit::triangulate_outline},
             std::tuple{"mesh.viewport_uv", "Edit Mesh UV…", MeshEdit::uv}}) {
        add(id, label, {}, {}, [this, operation] { edit_viewport_mesh(operation); },
            InputContext::viewport, EditorMode::setup,
            [this, operation] { return can_edit_mesh(operation); });
    }
    add("mesh.viewport_select_boundary_loop", "Select Mesh Boundary Loop", {}, {},
        [this] { select_mesh_boundary_loop(); }, InputContext::viewport, EditorMode::setup,
        [this] { return can_edit_mesh(MeshEdit::split); });
    add("mesh.drag_attachment_uv", "Drag Attachment UV", {}, {}, [this] { drag_attachment_uv(); },
        InputContext::viewport, EditorMode::setup, [this] { return can_adjust_attachment_uv(); });
    add("mesh.drag_vertex_uv", "Drag Vertex UV", {}, {}, [this] { drag_vertex_uv(); },
        InputContext::viewport, EditorMode::setup, [this] { return can_drag_vertex_uv(); });
    add("mesh.attachment_uv", "Texture Mapping", {}, {}, [this] { if (edit_attachment_uv_) edit_attachment_uv_(); },
        InputContext::viewport, EditorMode::setup, [this] { return can_adjust_attachment_uv(); });
    add("mesh.trace_image", "Trace Image Alpha…", {}, {}, [this] { if (image_trace_opener_) image_trace_opener_(MeshShape::trace); },
        InputContext::viewport, EditorMode::setup, [this] { return can_generate_alpha_mesh(); });
    add("mesh.generate_hull", "Generate Image Hull…", {}, {}, [this] { if (image_trace_opener_) image_trace_opener_(MeshShape::hull); },
        InputContext::viewport, EditorMode::setup, [this] { return can_generate_alpha_mesh(); });
    add("mesh.draw_image", "Draw Mesh Outline on Image…", {}, {}, [this] { if (image_trace_opener_) image_trace_opener_(MeshShape::draw); },
        InputContext::viewport, EditorMode::setup, [this] { return can_generate_alpha_mesh(); });
    add("mesh.redraw", "Draw New Mesh Outline…", {}, {}, [this] { if (image_trace_opener_) image_trace_opener_(MeshShape::draw); },
        InputContext::viewport, EditorMode::setup, [this] { return mesh_tool_target(MeshTool::vertex) != nullptr; });
    add("mesh.finish_outline", "Close or Apply Drawn Outline", "Tools", "Finish Drawing", [this] {
        if (!close_outline() && outline_changed_) outline_changed_(true);
    }, InputContext::viewport, EditorMode::setup, [this] { return drawn_outline_points() > 2 && drawing_outline(); });
    add("mesh.retrace", "Trace Mesh Outline Again…", {}, {}, [this] { if (image_trace_opener_) image_trace_opener_(MeshShape::retrace); },
        InputContext::viewport, EditorMode::setup, [this] { return mesh_tool_target(MeshTool::vertex) != nullptr; });
    add("mesh.reset_shape", "Reset Mesh to Four Corners…", {}, {}, [this] { if (image_trace_opener_) image_trace_opener_(MeshShape::reset); },
        InputContext::viewport, EditorMode::setup, [this] { return mesh_tool_target(MeshTool::vertex) != nullptr; });
    add("mesh.fill", "Fill Mesh with Points…", {}, {}, [this] { if (image_trace_opener_) image_trace_opener_(MeshShape::fill); },
        InputContext::viewport, EditorMode::setup, [this] { return mesh_tool_target(MeshTool::vertex) != nullptr; });
    add("ffd.foldover_overlay", "Toggle FFD Foldover Diagnostics", {}, {}, [this] {
        ffd_foldover_overlay_ = !ffd_foldover_overlay_;
        schedule_draw();
    }, InputContext::viewport, {}, [this] {
        return mesh_tool_ == MeshTool::vertex && viewport_mesh_record().has_value();
    });
    add("mesh.viewport_bind_overlay", "Toggle Mesh Bind Geometry", {}, {},
        [this] { mesh_bind_overlay_ = !mesh_bind_overlay_; }, InputContext::viewport, {},
        [this] { return viewport_mesh_record().has_value(); }, [this] { return mesh_bind_overlay_; });
    add("tool.weights", "Paint Mesh Weights in Viewport", "Tools", "Weights Tool",
        [this, toggle_mesh_tool] {
            if (mesh_tool_target(MeshTool::weights)) toggle_mesh_tool(MeshTool::weights);
            // Painting goes on without a selected mesh or bone, and Paint still ends it.
            else activate_mesh_tool(MeshTool::none, mesh_attachment_, {});
        },
        InputContext::viewport, EditorMode::setup,
        [this] { return weight_tool_active() || mesh_tool_target(MeshTool::weights); },
        [this] { return mesh_tool_ == MeshTool::weights; });
    const auto bone_selected = [this] {
        const auto record = document().object(selected_object());
        return record && std::holds_alternative<BoneDefinition>(record->rig);
    };
    add("mesh.viewport_weight_bone", "Use Selected Bone for Weight Painting", {}, {},
        [this] { paint_bone_ = selected_object(); }, InputContext::viewport, EditorMode::setup, bone_selected);
    for (const auto& [id, label, mode] : std::array{
             std::tuple{"mesh.viewport_weight_add", "Weight Paint Add", WeightPaintMode::add},
             std::tuple{"mesh.viewport_weight_subtract", "Weight Paint Subtract", WeightPaintMode::subtract},
             std::tuple{"mesh.viewport_weight_replace", "Weight Paint Replace", WeightPaintMode::replace},
             std::tuple{"mesh.viewport_weight_smooth", "Weight Paint Smooth", WeightPaintMode::smooth}}) {
        // A kind also starts painting, only in the tab that shows it. Only Paint ends it.
        add(id, label, {}, {}, [this, mode, toggle_mesh_tool] {
                weight_brush_.mode = mode;
                if (!weight_tool_active()) toggle_mesh_tool(MeshTool::weights);
            }, InputContext::viewport, EditorMode::setup,
            [this] {
                return weight_tool_active() ||
                    (tab_ == input::EditorTab::weights && mesh_tool_target(MeshTool::weights));
            },
            [this, mode] { return weight_brush_.mode == mode; });
    }
    const auto transform_active = [this](char tool) {
        return [this, tool] { return mesh_tool_ == MeshTool::none && mode_ == tool && transforms_enabled(); };
    };
    add("tool.rotate", "Rotate", "Tools", "Rotate Tool", [this] { select_tool('r'); },
        InputContext::viewport, {}, {}, transform_active('r'));
    add("tool.translate", "Translate", "Tools", "Translate Tool", [this] { select_tool('g'); },
        InputContext::viewport, {}, {}, transform_active('g'));
    add("tool.scale", "Scale", "Tools", "Scale Tool", [this] { select_tool('s'); },
        InputContext::viewport, {}, {}, transform_active('s'));
    add("tool.shear", "Shear", "Tools", "Shear Tool", [this] { select_tool('h'); },
        InputContext::viewport, {}, {}, transform_active('h'));
    for (const auto& [id, label, offset] : std::array{
             std::tuple{"up", "Nudge Up", Vector2{0, 1}},
             std::tuple{"down", "Nudge Down", Vector2{0, -1}},
             std::tuple{"left", "Nudge Left", Vector2{-1, 0}},
             std::tuple{"right", "Nudge Right", Vector2{1, 0}}}) {
        for (const int distance : {1, 10}) {
            const auto suffix = distance == 10 ? QStringLiteral(" (10)") : QString{};
            auto action_id = QStringLiteral("editor.tools.nudge_") + QString::fromLatin1(id);
            if (distance == 10) action_id += "_10";
            const auto action_label = QString::fromLatin1(label) + suffix;
            registry.menu(view_menu, {action_id, action_label, "Tools", action_label, InputContext::viewport,
                                      true, false, [this, offset, distance](Trigger) {
                                          if (pressed_button_ != Qt::NoButton || mesh_tool_ != MeshTool::none || !transforms_enabled()) return;
                                          if (!scene_.nudge(moved_objects(), offset * distance) && !selected_.empty()) refuse_move();
                                          schedule_draw();
                                      }});
        }
    }
    add("tool.create", "Create Tool", "Tools", "Create Tool", [this] {
        select_tool('n');
    }, InputContext::viewport, EditorMode::setup, [this] { return can_create_bone(); }, transform_active('n'));
    add("tool.last", "Last Tool", "Tools", "Last Tool", [this] {
        // A right click runs this command. In Mesh and Weights it ends the mesh tool and leaves the bones alone.
        const bool enabled = transforms_enabled();
        if (!enabled && mesh_tool_ == MeshTool::none) return;
        select_tool(enabled ? last_tool_ : mode_);
        transform_chosen_ = enabled;
        input_actions_->refresh_availability();
    },
        InputContext::viewport, {}, [this] {
            return last_tool_ != 'n' || (input_actions_->mode() == EditorMode::setup && can_create_bone());
        });
    add("selection.clear", "Deselect", "Selection", "Deselect", [this] {
        const bool active_drag = bone_creation_.has_value() || (pressed_button_ != Qt::NoButton && moved_);
        cancel_input();
        if (active_drag) return;
        // The first Escape clears the points or edges, the next one ends the tool.
        if (tab_ == input::EditorTab::mesh && !mesh_selection_.empty() &&
            (mesh_tool_ == MeshTool::vertex || mesh_tool_ == MeshTool::edge || mesh_tool_ == MeshTool::face)) {
            mesh_selection_.clear();
            input_actions_->refresh_availability();
            schedule_draw();
            return;
        }
        // In the Mesh tab Escape leaves the tool and keeps the mesh, so no click beside a point opens another picture.
        if (tab_ == input::EditorTab::mesh && mesh_tool_ != MeshTool::none) {
            select_tool(mode_ == 'n' ? 'g' : mode_);
            transform_chosen_ = false;
            input_actions_->refresh_availability();
            return;
        }
        // In Animate Escape clears the points, then returns to the transform tool and keeps the image.
        if (input_actions_->mode() == EditorMode::animate && (mesh_tool_ == MeshTool::vertex || mesh_tool_ == MeshTool::warp)) {
            if (mesh_selection_.empty() && warp_selection_.empty()) return select_tool(mode_ == 'n' ? 'g' : mode_);
            mesh_selection_.clear();
            warp_selection_.clear();
            input_actions_->refresh_availability();
            schedule_draw();
            return;
        }
        mesh_selection_.clear();
        warp_selection_.clear();
        stack_selection_.reset();
        change_selection({});
    });
    add("selection.previous", "Previous Selection", "Selection", "Previous Selection",
        [this] { selection_history(false); });
    add("selection.next", "Next Selection", "Selection", "Next Selection",
        [this] { selection_history(true); });
    add("selection.all", "Select All", "Selection", "Select All", [this] {
        std::vector<ObjectId> selected;
        for (const auto& item : scene_.items)
            selected.push_back(item.id);
        for (const auto& bone : scene_.bones)
            selected.push_back(bone.id);
        change_selection(std::move(selected));
    });
    const auto frame = [this](bool selection_only) {
        // A selected constraint stands for its bones and its target, which are what it shows on the character.
        std::set<ObjectId> held;
        if (selection_only)
            for (const auto id : selected_)
                if (const auto record = document().object(id))
                    if (const auto* constraint = std::get_if<ConstraintDefinition>(&record->rig)) {
                        held.insert({constraint->bone, constraint->child, constraint->target});
                        held.insert(constraint->path_bones.begin(), constraint->path_bones.end());
                    }
        // The shown character stands for everything in view.
        const auto shown = scene_.previewed_character();
        const bool everything = !selection_only || (shown && std::ranges::contains(selected_, shown));
        const auto included = [&](ObjectId id) {
            if (everything || (id && held.contains(id))) return true;
            while (id) {
                if (std::ranges::find(selected_, id) != selected_.end()) return true;
                const auto record = document().object(id);
                if (!record) break;
                id = record->parent;
            }
            return false;
        };
        BoundingBox2D all;
        for (const auto& item : scene_.items) {
            if (!item.visible || !included(item.id)) continue;
            const auto b = render::bounds(item);
            if (!b.empty()) {
                all.expand(b.minimum);
                all.expand(b.maximum);
            }
        }
        for (const auto& bone : scene_.bones) {
            if (!included(bone.id)) continue;
            all.expand(bone.origin);
            all.expand(bone.tip);
        }
        for (const auto& hitbox : scene_.evaluated_hitboxes) {
            if (!included(hitbox.id)) continue;
            all.expand(hitbox.bounds.minimum); all.expand(hitbox.bounds.maximum);
        }
        for (const auto& path : scene_.evaluated_paths) {
            if (!included(path.id)) continue;
            for (const auto& knot : path.knots) {
                all.expand(knot.position.position);
                all.expand(knot.incoming.position);
                all.expand(knot.outgoing.position);
            }
        }
        // Single points, such as the path of a hidden bone, have hardly any size. They come into view without zooming in.
        const bool only_points = all.empty();
        if (selection_only) {
            for (const auto& target : scene_.targets)
                if (included(target.id)) all.expand(target.position);
            for (const auto& point : motion_path().points) all.expand(point.position);
        }
        // A layout change may precede the next draw, which normally refreshes these dimensions.
        if (!size().isEmpty()) update_camera_size();
        const auto zoom = camera_.zoom;
        camera_.frame(all);
        if (only_points) camera_.zoom = std::min(camera_.zoom, zoom);
        if (selection_only && all.empty()) show_notice(QStringLiteral("Nothing of the selection is in view"));
    };
    add("viewport.frame_all", "Zoom To Fit", "General", "Zoom To Fit", [frame] { frame(false); });
    add("viewport.frame_selection", "Frame Selection", "General", "Frame Selection", [frame] { frame(true); },
        InputContext::global, {}, [this] { return !selected_.empty(); });
    add("viewport.flip_horizontal", "Flip View Horizontally", {}, {}, [this] {
        cancel_input();
        camera_.flipped_x = !camera_.flipped_x;
    });
    add("viewport.zoom_100", "Zoom To 100%", "General", "Zoom To 100%", [this] { camera_.zoom = 1; });
    using PreferenceField = bool DisplayPreferences::*;
    const auto toggle = [this](PreferenceField field) {
        return [this, field] {
            auto preferences = display_preferences();
            preferences.*field = !(preferences.*field);
            set_display_preferences(preferences);
        };
    };
    const auto shown = [this](PreferenceField field) {
        return [this, field] { return display_preferences().*field; };
    };
    add("viewport.grid", "Toggle Grid", {}, {}, toggle(&DisplayPreferences::grid),
        InputContext::viewport, {}, {}, shown(&DisplayPreferences::grid));
    add("editor.options.show_bones", "Show Bones", "Options", "Show Bones", toggle(&DisplayPreferences::bones),
        InputContext::viewport, {}, {}, shown(&DisplayPreferences::bones));
    add("editor.options.bone_names", "Bone Names", "Options", "Bone Names", toggle(&DisplayPreferences::bone_names),
        InputContext::viewport, {}, {}, shown(&DisplayPreferences::bone_names));
    add("viewport.overlays", "Toggle Selection Overlays", {}, {}, toggle(&DisplayPreferences::overlays),
        InputContext::viewport, {}, {}, shown(&DisplayPreferences::overlays));
    add("viewport.wireframe", "Toggle Wireframe", {}, {}, toggle(&DisplayPreferences::wireframe),
        InputContext::viewport, {}, {}, shown(&DisplayPreferences::wireframe));
    add("viewport.filter", "Toggle Texture Filtering", {}, {}, toggle(&DisplayPreferences::nearest),
        InputContext::viewport, {}, {}, shown(&DisplayPreferences::nearest));
    add("viewport.background", "Toggle Background", {}, {}, toggle(&DisplayPreferences::light_background),
        InputContext::viewport, {}, {}, shown(&DisplayPreferences::light_background));
    add("viewport.motion_path", "Motion Path", "Options", "Motion Path", [this] {
            auto preferences = display_preferences();
            preferences.motion_path = !preferences.motion_path;
            set_display_preferences(preferences);
            if (preferences.motion_path && selected_.empty())
                show_notice(QStringLiteral("Select a bone, an image or a constraint to see its way through the clip."));
        }, InputContext::global, EditorMode::animate, {}, shown(&DisplayPreferences::motion_path));
    add("viewport.world_axes", "Toggle World Axes", {}, {}, [this] { world_axes_ = !world_axes_; },
        InputContext::viewport, {}, {}, [this] { return world_axes_; });
    add("editor.tools.local_axes", "Local Axes", "Tools", "Local Axes", [this] { world_axes_ = false; },
        InputContext::viewport, {}, {}, [this] { return !world_axes_; });
    add("editor.tools.world_axes", "World Axes", "Tools", "World Axes", [this] { world_axes_ = true; },
        InputContext::viewport, {}, {}, [this] { return world_axes_; });
    add("tool.keep_children", "Don't Move Children", {}, {}, [this] { scene_.keep_children(!scene_.keeps_children()); },
        InputContext::viewport, EditorMode::setup, {}, [this] { return scene_.keeps_children(); });
    add("viewport.reload_images", "Reload Images", {}, {}, [this] { scene_.reload_images(); });
    add("viewport.demo", "Toggle Demo Motion", {}, {}, [this] { animated_ = !animated_; });
    registry.add({"viewport.pan_drag", "Pan Drag", "General", "Pan Drag", InputContext::viewport, false, true,
                  [this](Trigger t) { pan_key_ = t == Trigger::press; }});
    registry.add({"viewport.zoom_drag", "Zoom Drag", "General", "Zoom Drag Vertical", InputContext::viewport,
                  false, true, [this](Trigger t) { zoom_key_ = t == Trigger::press; }});
#ifdef FOUNDATION_VIEWPORT_FORMAT
    add("selection.manage_groups", "Selection Groups…", {}, {}, [this] { manage_selection_groups(); },
        InputContext::global);
#endif
    for (std::size_t index = 0; index < groups_.size(); ++index) {
        const auto number = QString::number(index);
        const auto name = "Store Selection " + number;
        registry.add({"selection.store." + number, name, "Selection", name, InputContext::viewport, false,
                      false, [this, index](Trigger) { store_selection_group(index); }});
        for (const auto append : {false, true}) {
            const auto recall = (append ? "Add Selection " : "Set Selection ") + number;
            registry.add({(append ? "selection.add." : "selection.set.") + number, recall, "Selection",
                          recall, InputContext::viewport, false, false, [this, index, append](Trigger) {
                              auto result = append ? selected_ : std::vector<ObjectId>{};
                              for (const auto id : selection_group(index))
                                  if (scene_.document()->object(id) &&
                                      std::ranges::find(result, id) == result.end())
                                      result.push_back(id);
                              change_selection(std::move(result));
                          }});
        }
    }
    static constexpr const char* view_root[] = {"history.undo", "history.redo"};
    static constexpr const char* selection[] = {
        "selection.all", "selection.clear", nullptr,
        "selection.previous", "selection.next", nullptr,
        "selection.manage_groups"};
    static constexpr const char* tools[] = {
        "tool.last", nullptr,
        "editor.tools.nudge_up", "editor.tools.nudge_down", "editor.tools.nudge_left", "editor.tools.nudge_right",
        nullptr,
        "editor.tools.nudge_up_10", "editor.tools.nudge_down_10", "editor.tools.nudge_left_10",
        "editor.tools.nudge_right_10"};
    static constexpr const char* mesh[] = {
        "mesh.stack_viewport_controls", "mesh.stack_preview", nullptr,
        "mesh.viewport_faces", "mesh.viewport_add_face", "mesh.viewport_split", "mesh.viewport_delete", "mesh.viewport_flip",
        "mesh.viewport_triangulate", "mesh.viewport_triangulate_outline", "mesh.finish_outline", nullptr,
        "mesh.viewport_select_boundary_loop", "mesh.viewport_bind_overlay", nullptr,
        "mesh.viewport_uv", "mesh.drag_vertex_uv", "mesh.drag_attachment_uv", "mesh.attachment_uv", "mesh.generate_hull"};
    static constexpr const char* deformation[] = {
        "ffd.edit_offsets", "ffd.translate", "ffd.rotate", "ffd.scale", "ffd.scale_x", "ffd.scale_y", nullptr,
        "ffd.copy_pose", "ffd.paste_pose", "ffd.clear_offsets", "ffd.reset_to_setup", nullptr,
        "ffd.soft.toggle", "ffd.soft.radius", "ffd.soft.exponent", "ffd.foldover_overlay", nullptr,
        "warp.translate", "warp.rotate", "warp.scale", nullptr,
        "warp.clear_offsets", "warp.reset_to_setup", nullptr,
        "warp.soft.toggle", "warp.soft.radius", "warp.soft.exponent"};
    static constexpr const char* weights[] = {
        "mesh.viewport_weight_bone", nullptr,
        "mesh.viewport_weight_add", "mesh.viewport_weight_subtract", "mesh.viewport_weight_replace",
        "mesh.viewport_weight_smooth"};
    static constexpr const char* viewport[] = {
        "editor.tools.local_axes", "editor.tools.world_axes", "viewport.world_axes", nullptr,
        "tool.keep_children", nullptr,
        "viewport.demo"};
    const std::array sections{
        ui::MenuSection{"Selection", "dynamo.view-menu.selection", selection},
        ui::MenuSection{"Tools", "dynamo.view-menu.tools", tools},
        ui::MenuSection{"Mesh", "dynamo.view-menu.mesh", mesh},
        ui::MenuSection{"Deformation", "dynamo.view-menu.deformation", deformation},
        ui::MenuSection{"Weights", "dynamo.view-menu.weights", weights},
        ui::MenuSection{"Viewport", "dynamo.view-menu.viewport", viewport}};
    ui::organize_menu(view_menu, std::span{view_root}, std::span{sections});
}
} // namespace foundation
