#include "viewport.hpp"
#include "renderer/scene_renderer.hpp"
#include <QApplication>
#include <QCursor>
#include <QDebug>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScopeGuard>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <utility>

namespace foundation {
namespace {
constexpr double row_height = 24, field_height = 20, border = 7, percent_per_pixel = 0.5;
constexpr std::size_t listed_bones = 8;
Vector2 point_world(const render::Item& item, std::size_t index) {
    const auto& vertex = item.mesh->vertices[index];
    return item.transform.local_to_world({vertex.x, vertex.y});
}
double weight_sum(const std::vector<MeshInfluence>& row) {
    return std::accumulate(row.begin(), row.end(), 0.0, [](double sum, const auto& influence) { return sum + influence.weight; });
}
double weight_of(const std::vector<MeshInfluence>& row, ObjectId bone) {
    const auto found = std::ranges::find(row, bone, &MeshInfluence::bone);
    return found == row.end() ? 0 : found->weight;
}
/// What the bone could take from or give to: the shares of the other bones that are not locked.
double free_share(const std::vector<MeshInfluence>& row, ObjectId bone, std::span<const ObjectId> locked) {
    double sum = 0;
    for (const auto& influence : row)
        if (influence.bone != bone && !std::ranges::contains(locked, influence.bone)) sum += influence.weight;
    return sum;
}
bool can_share(const std::vector<MeshInfluence>& row, ObjectId bone, std::span<const ObjectId> locked) {
    return !std::ranges::contains(locked, bone) && (!(weight_sum(row) > 0) || free_share(row, bone, locked) > 1e-12);
}
/// The row with this share for the bone. Locked bones keep theirs, and the others keep their proportions. A point without
/// another bone that could take the rest stays as it is.
std::vector<MeshInfluence> with_share(const std::vector<MeshInfluence>& row, ObjectId bone, double share,
                                      std::span<const ObjectId> locked) {
    if (!can_share(row, bone, locked)) return row;
    const auto total = weight_sum(row), others = free_share(row, bone, locked);
    if (!(total > 0)) return share > 0 ? std::vector<MeshInfluence>{{bone, 1}} : row;
    const auto budget = (weight_of(row, bone) + others) / total;
    share = std::clamp(share, 0.0, budget);
    std::map<ObjectId, double> weights;
    for (const auto& influence : row)
        if (influence.bone != bone)
            weights[influence.bone] = std::ranges::contains(locked, influence.bone) ? influence.weight / total
                                                                                 : influence.weight / others * (budget - share);
    weights[bone] = share;
    std::vector<MeshInfluence> result;
    for (const auto& [id, weight] : weights)
        if (weight > 0) result.push_back({id, weight});
    return result;
}
} // namespace

std::vector<int> Viewport::whole_percents(std::span<const MeshInfluence> row) {
    double total = 0;
    for (const auto& influence : row) total += influence.weight;
    std::vector<int> percent(row.size());
    if (!(total > 0)) return percent;
    // The parts that rounding cuts go to the largest rests, so that the numbers add up to 100.
    std::vector<std::pair<double, std::size_t>> rests;
    int left = 100;
    for (std::size_t i = 0; i < row.size(); ++i) {
        const auto exact = 100 * row[i].weight / total;
        percent[i] = static_cast<int>(std::floor(exact + 1e-9));
        rests.emplace_back(exact - percent[i], i);
        left -= percent[i];
    }
    std::ranges::stable_sort(rests, std::greater{}, &std::pair<double, std::size_t>::first);
    for (std::size_t i = 0; left > 0 && i < rests.size(); ++i, --left) ++percent[rests[i].second];
    return percent;
}

const render::Item* Viewport::point_item() const {
    if (!point_weights_) return nullptr;
    const auto item = std::ranges::find(scene_.items, point_weights_->attachment, &render::Item::id);
    return item == scene_.items.end() || !item->visible || !item->mesh ? nullptr : &*item;
}

std::optional<Viewport::WeightTarget> Viewport::point_target() const {
    return point_weights_ ? weight_target(point_weights_->attachment) : std::nullopt;
}


void Viewport::sync_point_weights() {
    if (!point_weights_) return;
    const auto& chosen = *point_weights_;
    const auto target = tab_ == input::EditorTab::weights && mesh_tool_ == MeshTool::none && editing_setup() && !bone_picked_ &&
        overlays_ && project_session() == chosen.session && point_item() ? point_target() : std::nullopt;
    // Posing any bone keeps the points. Another mesh, and outside Test pose any other selection, leaves them.
    const auto current = weight_target();
    const bool same = current && current->attachment == chosen.attachment;
    const auto selected = document().object(selected_object());
    const bool posing = scene_.posed() && (!selected || std::holds_alternative<BoneDefinition>(selected->rig));
    if (!target || (!same && !posing) || target->geometry.topology_revision != chosen.topology ||
        !std::ranges::all_of(chosen.points, [&](const auto id) {
            return std::ranges::contains(target->geometry.vertices, id, &MeshVertex::id);
        })) return release_point_weights();
    point_weights_->target = *target;
    if (chosen.edit != PointEdit::none && chosen.edit != PointEdit::held && chosen.context != document().revision()) cancel_point_edit();
}

bool Viewport::weight_point_chosen(std::uint32_t index) const {
    const auto* target = point_weights_ ? &point_weights_->target : nullptr;
    return target && index < target->geometry.vertices.size() &&
        std::ranges::contains(point_weights_->points, target->geometry.vertices[index].id);
}

ViewportScene::BrushWeights Viewport::point_rows() const {
    ViewportScene::BrushWeights rows;
    if (const auto* target = point_weights_ ? &point_weights_->target : nullptr)
        for (const auto& vertex : target->geometry.vertices)
            if (std::ranges::contains(point_weights_->points, vertex.id)) rows.emplace(vertex.id, vertex.influences);
    if (point_weights_)
        for (const auto& [id, row] : point_weights_->staged) rows.insert_or_assign(id, row);
    return rows;
}

void Viewport::choose_weight_point(std::uint32_t index, bool adds) {
    const auto target = weight_target();
    if (!target || index >= target->geometry.vertices.size()) return;
    const auto id = target->geometry.vertices[index].id;
    if (point_weights_ && adds) {
        auto& points = point_weights_->points;
        if (const auto at = std::ranges::find(points, id); at != points.end()) {
            points.erase(at);
            if (points.empty()) return release_point_weights();
        } else points.push_back(id);
    } else {
        if (point_weights_ && point_weights_->points == std::vector{id}) return;
        point_weights_.reset();
        point_weights_ = PointWeights{};
        point_weights_->attachment = target->attachment;
        point_weights_->mesh = target->mesh;
        point_weights_->topology = target->geometry.topology_revision;
        point_weights_->session = project_session();
        point_weights_->points = {id};
        point_weights_->target = *target;
    }
    point_weights_->wide = false;
    // The rows keep their places while the weights change. New bones come after them, the largest first.
    std::map<ObjectId, double> sums;
    for (const auto& [point, row] : point_rows())
        for (const auto& influence : row) sums[influence.bone] += influence.weight;
    auto& bones = point_weights_->bones;
    if (colored_bone_ && bones.empty()) bones.push_back(colored_bone_);
    std::vector<std::pair<double, ObjectId>> found;
    for (const auto& [bone, weight] : sums)
        if (weight > 0 && !std::ranges::contains(bones, bone)) found.emplace_back(weight, bone);
    std::ranges::stable_sort(found, std::greater{}, &std::pair<double, ObjectId>::first);
    for (const auto& [weight, bone] : found)
        if (bones.size() < listed_bones) bones.push_back(bone);
    schedule_draw();
}

void Viewport::release_point_weights() {
    if (!point_weights_) return;
    cancel_point_edit();
    point_weights_.reset();
    show_point_cursor();
    schedule_draw();
}

void Viewport::cancel_point_edit() {
    if (!point_weights_ || point_weights_->edit == PointEdit::none) return;
    point_weights_->edit = PointEdit::none;
    if (!std::exchange(point_weights_->staged, {}).empty()) scene_.clear_weight_preview();
    setProperty("dynamo.localInput", false);
    schedule_draw();
}

void Viewport::commit_point_share(bool typed) {
    if (!point_weights_) return;
    auto& chosen = *point_weights_;
    const auto entry = chosen.typed;
    if (typed) {
        chosen.staged.clear();
        if (!chosen.fresh && !entry.isEmpty())
            for (const auto& [id, row] : chosen.start)
                chosen.staged.emplace(id, with_share(row, chosen.bone, entry.toInt() / 100.0, weight_brush_.locked));
    }
    auto rows = chosen.staged;
    std::erase_if(rows, [&](const auto& row) {
        const auto before = chosen.start.find(row.first);
        return before == chosen.start.end() || before->second == row.second;
    });
    const auto revision = chosen.context;
    if (typed && !chosen.fresh && !entry.isEmpty()) {
        const auto share = entry.toInt() / 100.0;
        long long kept = 0;
        bool limited = false, empty = false;
        for (const auto& [id, row] : chosen.start) {
            const auto total = weight_sum(row);
            const auto now = total > 0 ? weight_of(row, chosen.bone) / total : 0;
            if (!(total > 0)) empty |= share > 0 && share < 1;
            else if (!can_share(row, chosen.bone, weight_brush_.locked)) kept += std::abs(now - share) > 0.005;
            else limited |= weight_of(with_share(row, chosen.bone, share, weight_brush_.locked), chosen.bone) < share - 1e-9;
        }
        if (kept)
            show_notice(kept == 1
                            ? QStringLiteral("1 point has no other bone to share with and stays as it is. Raise or unlock one first.")
                            : QStringLiteral("%1 points have no other bone to share with and stay as they are. Raise or unlock one first.")
                                  .arg(kept));
        else if (limited) show_notice(QStringLiteral("Locked bones keep their weights, so this bone gets the rest."));
        else if (empty) show_notice(QStringLiteral("A point without weights takes all of its first bone."));
    }
    cancel_point_edit();
    const auto target = point_target();
    if (rows.empty() || !target || document().revision() != revision) return;
    const auto error = commit_weight_rows(*target, std::move(rows), {document().id(), document().revision()});
    if (!error.isEmpty()) show_notice(error);
    schedule_draw();
}

void Viewport::finish_point_entry() {
    if (point_weights_ && point_weights_->edit == PointEdit::typing && !point_leave_pending_) commit_point_share(true);
}

bool Viewport::leave_point_weights_later() {
    if (!point_weights_ || scene_.dragging() || scene_.dragging_target()) return false;
    if (std::exchange(point_leave_pending_, true)) return true;
    // Escape first ends the drag or the typing, and only the next one leaves the point.
    const bool editing = point_weights_->edit != PointEdit::none;
    QTimer::singleShot(0, this, [this, editing] {
        point_leave_pending_ = false;
        if (editing) cancel_point_edit();
        else release_point_weights();
    });
    return true;
}

ObjectId Viewport::point_field_at(Vector2 at) const {
    if (point_weights_)
        for (const auto& field : point_weights_->fields)
            if (field.bounds.contains(QPointF(at.x, at.y))) return field.bone;
    return {};
}

bool Viewport::over_point_list(Vector2 at) const {
    return point_weights_ && point_weights_->list.contains(QPointF(at.x, at.y));
}

bool Viewport::press_point_list(Vector2 at) {
    // A press right after Undo comes before the next frame.
    sync_point_weights();
    if (!point_weights_) return false;
    const auto bone = point_field_at(at);
    auto& chosen = *point_weights_;
    if (chosen.edit == PointEdit::typing) {
        // A press in the same field keeps the text.
        if (bone && bone == chosen.bone) return point_list_pressed_ = true;
        commit_point_share(true);
        // The next edit starts from the weights with this number, not from those of the last frame.
        sync_point_weights();
        if (!point_weights_) return false;
    }
    if (!over_point_list(at)) return false;
    chosen.edit = bone ? PointEdit::pressed : PointEdit::held;
    chosen.bone = bone;
    chosen.from = at.x;
    chosen.context = document().revision();
    chosen.start = point_rows();
    schedule_draw();
    return point_list_pressed_ = true;
}

void Viewport::drag_point_share(Vector2 at) {
    if (!point_weights_ || (point_weights_->edit != PointEdit::pressed && point_weights_->edit != PointEdit::dragging)) return;
    auto& chosen = *point_weights_;
    const auto away = at.x - chosen.from;
    if (chosen.edit == PointEdit::pressed) {
        if (std::abs(away) < 3) return;
        chosen.edit = PointEdit::dragging;
    }
    const auto steps = static_cast<int>(std::lround(away * percent_per_pixel));
    chosen.staged.clear();
    if (steps)
        for (const auto& [id, row] : chosen.start) {
            const auto percents = whole_percents(row);
            const auto place = std::ranges::find(row, chosen.bone, &MeshInfluence::bone);
            const auto before = place == row.end() ? 0 : percents[static_cast<std::size_t>(place - row.begin())];
            chosen.staged.emplace(id, with_share(row, chosen.bone, (before + steps) / 100.0, weight_brush_.locked));
        }
    if (chosen.staged.empty()) scene_.clear_weight_preview();
    else scene_.preview_weights(chosen.mesh, chosen.topology, chosen.bone, chosen.staged);
    schedule_draw();
}

void Viewport::release_point_list() {
    point_list_pressed_ = false;
    if (!point_weights_ || point_weights_->edit == PointEdit::typing) return;
    auto& chosen = *point_weights_;
    if (chosen.edit == PointEdit::dragging) return commit_point_share(false);
    if (chosen.edit == PointEdit::pressed) {
        chosen.edit = PointEdit::typing;
        chosen.typed.clear();
        chosen.fresh = true;
        // The keys go to the number instead of the shortcuts.
        setProperty("dynamo.localInput", true);
    } else chosen.edit = PointEdit::none;
    show_point_cursor();
    schedule_draw();
}

bool Viewport::type_point_share(const QKeyEvent& event) {
    if (!point_weights_ || point_weights_->edit != PointEdit::typing) return false;
    auto& chosen = *point_weights_;
    switch (event.key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Tab:
        commit_point_share(true);
        return true;
    case Qt::Key_Escape:
        cancel_point_edit();
        return true;
    case Qt::Key_Backspace:
    case Qt::Key_Delete:
        if (std::exchange(chosen.fresh, false)) chosen.typed.clear();
        else chosen.typed.chop(1);
        break;
    default: {
        const auto text = event.text();
        if (text.size() != 1 || text[0] < u'0' || text[0] > u'9' ||
            event.modifiers().testAnyFlags(Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return true;
        const auto next = (std::exchange(chosen.fresh, false) ? QString{} : chosen.typed) + text;
        chosen.typed = QString::number(std::min(next.left(4).toInt(), 100));
    }
    }
    schedule_draw();
    return true;
}

bool Viewport::click_weight_point(Vector2 at, bool adds) {
    sync_point_weights();
    if (const auto point = weight_point_at(at)) {
        choose_weight_point(*point, adds);
        return true;
    }
    if (!point_weights_) return false;
    if (adds) return true;
    const auto* target = point_weights_ ? &point_weights_->target : nullptr;
    if (target && show_bones_) {
        std::vector<ObjectId> bound;
        for (const auto& bone : target->geometry.bones) bound.push_back(bone.id);
        const auto world = camera_.world(at);
        const auto reach = 8 / camera_.zoom;
        if (const auto bone = scene_.pick_bone(world, reach, {}, bound)) {
            auto& bones = point_weights_->bones;
            if (!std::ranges::contains(bones, bone)) bones.insert(bones.begin(), bone);
            schedule_draw();
            return true;
        }
        if (const auto bone = scene_.pick_bone(world, reach, scene_.rig_of(point_weights_->attachment))) {
            show_notice(QStringLiteral("%1 is not bound to this mesh. Bind bones adds it.").arg(weight_influence_name(bone)));
            return true;
        }
    }
    release_point_weights();
    return true;
}

void Viewport::show_point_cursor() {
    const bool typing = point_weights_ && point_weights_->edit == PointEdit::typing;
    const auto field = outline_pointer_ ? point_field_at(*outline_pointer_) : ObjectId{};
    const bool dragging = point_weights_ && (point_weights_->edit == PointEdit::pressed || point_weights_->edit == PointEdit::dragging);
    const auto shape = dragging ? Qt::SizeHorCursor : !field ? Qt::ArrowCursor
        : typing && field == point_weights_->bone ? Qt::IBeamCursor : Qt::SizeHorCursor;
    if (std::exchange(point_cursor_, shape) == shape) return;
    if (shape == Qt::ArrowCursor) unsetCursor();
    else setCursor(shape);
}

void Viewport::place_point_list(QSizeF size) {
    auto& chosen = *point_weights_;
    const auto* item = point_item();
    const auto* target = point_weights_ ? &point_weights_->target : nullptr;
    if (!item || !target || target->geometry.vertices.size() != item->mesh->vertices.size()) return;
    const std::array view{camera_.screen({}), camera_.screen({1, 1}), Vector2{double(width()), double(height())}};
    BoundingBox2D mesh;
    std::vector<Vector2> places;
    std::vector<Vector2> points;
    for (std::size_t i = 0; i < item->mesh->vertices.size(); ++i) {
        places.push_back(camera_.screen(point_world(*item, i)));
        mesh.expand(places.back());
        if (std::ranges::contains(chosen.points, target->geometry.vertices[i].id)) points.push_back(places.back());
    }
    if (points.empty()) return;
    const auto covers = [](const QRectF& there, std::span<const Vector2> all) {
        return std::ranges::count_if(all, [&](Vector2 at) { return there.adjusted(-8, -8, 8, 8).contains(QPointF(at.x, at.y)); });
    };
    // It stays where it is until the view changes or it would hide a chosen point.
    const QRectF window(4, 4, std::max(1.0, width() - 8.0), std::max(1.0, height() - 8.0));
    // A wider list grows away from the mesh.
    const auto corner = chosen.list.right() <= mesh.minimum.x ? QPointF(chosen.list.right() - size.width(), chosen.list.top())
                                                              : chosen.list.topLeft();
    if (const QRectF there(corner, size); !chosen.list.isEmpty() && chosen.view == view &&
        (chosen.edit != PointEdit::none || scene_.dragging() || scene_.dragging_target() ||
         (chosen.posed == selected_object() && chosen.posing == scene_.posed() && window.contains(there) && !covers(there, points)))) {
        chosen.list = there;
        return;
    }
    chosen.view = view;
    chosen.posed = selected_object();
    chosen.posing = scene_.posed();
    const auto at = points.back();
    std::vector<ObjectId> bound;
    for (const auto& bone : target->geometry.bones) bound.push_back(bone.id);
    const auto hides = [&](const QRectF& there) {
        // Bones that a click could add stay free, sampled along their length.
        std::vector<Vector2> samples;
        for (const auto& bone : scene_.bones)
            if (chosen.posing || std::ranges::contains(bound, bone.id) || std::ranges::contains(selected_, bone.id))
                for (int step = 0; step <= 8; ++step)
                    samples.push_back(camera_.screen(bone.origin + (bone.tip - bone.origin) * (step / 8.0)));
        // The handles of a posed bone need their room too.
        if (const auto gizmo = transform_gizmo())
            for (int step = 0; step < 24; ++step) {
                const auto angle = step * std::numbers::pi / 12;
                samples.push_back(camera_.screen(gizmo->center) + Vector2{std::cos(angle), std::sin(angle)} * handle_length);
            }
        return covers(there, points) * 1000 + covers(there, places) * 4 + covers(there, samples);
    };
    std::optional<QRectF> best;
    long long least = 0;
    const auto offer = [&](QPointF corner, double cost) {
        const QRectF there(corner, size);
        if (!window.contains(there)) return;
        const auto hidden = static_cast<long long>(hides(there)) * 100 + static_cast<long long>(cost);
        if (!best || hidden < least) best = there, least = hidden;
    };
    // Beside the mesh the colors stay visible.
    const auto left = at.x - (mesh.minimum.x - 12), right = mesh.maximum.x + 12 - at.x;
    for (const auto shift : {0, -24, 24, -48, 48, -72, 72}) {
        const auto top = std::clamp(at.y - size.height() / 2 + shift, window.top(), std::max(window.top(), window.bottom() - size.height()));
        if (left <= 200) offer({mesh.minimum.x - 12 - size.width(), top}, left + std::abs(shift));
        if (right <= 200) offer({mesh.maximum.x + 12, top}, right + std::abs(shift));
    }
    if (!best)
        for (const auto shift : {0, -24, 24, -48, 48}) {
            offer({at.x + 22, at.y - size.height() / 2 + shift}, std::abs(shift));
            offer({at.x - 22 - size.width(), at.y - size.height() / 2 + shift}, std::abs(shift) + 1);
            offer({at.x - size.width() / 2 + shift, at.y + 22}, std::abs(shift) + 2);
            offer({at.x - size.width() / 2 + shift, at.y - 22 - size.height()}, std::abs(shift) + 3);
        }
    chosen.list = best.value_or(QRectF(std::clamp(at.x + 22, window.left(), std::max(window.left(), window.right() - size.width())),
                                       std::clamp(at.y + 22, window.top(), std::max(window.top(), window.bottom() - size.height())),
                                       size.width(), size.height()));
}

void Viewport::draw_chosen_points(double unit) {
    const auto* item = point_item();
    const auto* target = item ? &point_weights_->target : nullptr;
    if (!target || target->geometry.vertices.size() != item->mesh->vertices.size()) return;
    const auto fringe = unit * 0.7 / devicePixelRatio();
    const auto rows = point_rows();
    const auto colors = point_colors(*target);
    // In Test pose the other points appear near the pointer only, so that a forgotten one can be added.
    if (!colored_attachment_ && outline_pointer_ && pressed_button_ == Qt::NoButton && !over_point_list(*outline_pointer_)) {
        const auto pointed = hovered_weight_point();
        for (std::uint32_t i = 0; i < target->geometry.vertices.size(); ++i) {
            const auto at = point_world(*item, i);
            const auto away = camera_.screen(at) - *outline_pointer_;
            if (std::hypot(away.x, away.y) > 40) continue;
            if (pointed == i) {
                geometry_.disc(at, 10 * unit, fringe, {0.004f, 0.006f, 0.01f, 0.9f});
                geometry_.disc(at, 9 * unit, fringe, {0.88f, 0.91f, 0.94f, 1});
            }
            draw_weight_pie(at, target->geometry.vertices[i].influences, colors, pointed == i ? 6.5 : 4, unit);
        }
    }
    for (std::size_t i = 0; i < target->geometry.vertices.size(); ++i) {
        const auto row = rows.find(target->geometry.vertices[i].id);
        if (row == rows.end()) continue;
        const auto at = point_world(*item, i);
        geometry_.disc(at, 11.5 * unit, fringe, {0.004f, 0.006f, 0.01f, 1});
        geometry_.disc(at, 10.5 * unit, fringe, {0.88f, 0.91f, 0.94f, 1});
        if (!colored_bone_) {
            draw_weight_pie(at, row->second, colors, 6, unit);
            continue;
        }
        const auto total = weight_sum(row->second);
        geometry_.disc(at, 7 * unit, fringe, {0.004f, 0.006f, 0.01f, 1});
        geometry_.disc(at, 6 * unit, fringe,
                       ViewportScene::weight_color(static_cast<float>(total > 0 ? weight_of(row->second, colored_bone_) / total : 0)));
    }
}

std::map<ObjectId, render::Color> Viewport::point_colors(const WeightTarget& target) const {
    if (colored_bone_) return {};
    std::vector<ObjectId> bones;
    for (const auto& bone : target.geometry.bones) bones.push_back(bone.id);
    return scene_.mesh_bone_colors(target.attachment, bones);
}

std::vector<Viewport::PointRow> Viewport::point_list_rows() const {
    const auto* target = point_weights_ ? &point_weights_->target : nullptr;
    if (!target) return {};
    const auto rows = point_rows();
    const auto colors = point_colors(*target);
    std::vector<ObjectId> bones;
    for (const auto& bone : target->geometry.bones) bones.push_back(bone.id);
    const auto names = weight_bone_names(bones);
    const auto range = [](int low, int high) {
        return low == high ? QStringLiteral("%1%").arg(low) : QStringLiteral("%1 to %2%").arg(low).arg(high);
    };
    std::vector<PointRow> result;
    std::map<MeshVertexId, int> rest;
    for (const auto bone : point_weights_->bones) {
        int low = 100, high = 0;
        bool changes = false, traces = false;
        for (const auto& [id, row] : rows) {
            const auto percents = whole_percents(row);
            const auto found = std::ranges::find(row, bone, &MeshInfluence::bone);
            const auto percent = found == row.end() ? 0 : percents[static_cast<std::size_t>(found - row.begin())];
            low = std::min(low, percent), high = std::max(high, percent);
            rest.try_emplace(id, weight_sum(row) > 0 ? 100 : 0).first->second -= percent;
            traces |= percent == 0 && found != row.end() && found->weight > 0;
            changes |= can_share(row, bone, weight_brush_.locked);
        }
        const auto name = std::ranges::find(bones, bone);
        const auto color = colors.find(bone);
        result.push_back({bone, color == colors.end() ? std::nullopt : std::optional{color->second},
                          (name == bones.end() ? weight_influence_name(bone) : names[name - bones.begin()]) +
                              (std::ranges::contains(weight_brush_.locked, bone) ? QStringLiteral(" (locked)") : QString{}),
                          high == 0 && traces ? QStringLiteral("<1%") : range(low, high), changes});
    }
    std::set<ObjectId> more;
    for (const auto& [id, row] : rows)
        for (const auto& influence : row)
            if (influence.weight > 0 && !std::ranges::contains(point_weights_->bones, influence.bone)) more.insert(influence.bone);
    if (!more.empty()) {
        const auto [low, high] = std::ranges::minmax(rest | std::views::values);
        result.push_back({{}, {}, more.size() == 1 ? QStringLiteral("1 more bone") : QStringLiteral("%1 more bones").arg(more.size()),
                          range(low, high), false});
    }
    if (result.empty()) result.push_back({{}, {}, QStringLiteral("No weights"), {}, false});
    return result;
}

void Viewport::draw_point_list(double unit, render::TextureKey texture) {
    if (!point_weights_ || !point_item()) return;
    auto& chosen = *point_weights_;
    const auto rows = point_list_rows();
    if (rows.empty()) return;
    const double dpr = devicePixelRatio();
    auto font = QApplication::font();
    font.setPixelSize(12);
    const QFontMetricsF metrics(font);
    const bool swatches = std::ranges::any_of(rows, [](const auto& row) { return row.color.has_value(); });
    double names_width = 0, field_width = 56;
    QStringList names;
    for (const auto& row : rows) {
        names.append(metrics.elidedText(row.name, Qt::ElideRight, 150));
        names_width = std::max(names_width, std::ceil(metrics.horizontalAdvance(names.back())));
        if (row.value.size() > 4) chosen.wide = true;
    }
    if (chosen.wide) field_width = 98;
    const double left = border + (swatches ? 16 : 0);
    const QSizeF size(left + names_width + 14 + field_width + border, row_height * static_cast<double>(rows.size()) + 8);
    place_point_list(size);
    const auto field_left = size.width() - border - field_width;
    const auto hovered = outline_pointer_ && pressed_button_ == Qt::NoButton
        ? QPointF(outline_pointer_->x, outline_pointer_->y) - chosen.list.topLeft() : QPointF(-1, -1);
    chosen.fields.clear();
    enum class Look { plain, idle, hover, drag, type };
    std::vector<Look> looks;
    QString key;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const QRectF bounds(field_left, 4 + row_height * static_cast<double>(i), field_width, row_height);
        const bool active = rows[i].bone && rows[i].bone == chosen.bone && chosen.edit != PointEdit::none;
        auto look = !rows[i].changes ? Look::plain : active && chosen.edit == PointEdit::typing ? Look::type
            : active && chosen.edit != PointEdit::held ? Look::drag
            : bounds.contains(hovered) && chosen.edit != PointEdit::dragging ? Look::hover : Look::idle;
        // At 100% the running drag still owns its field.
        if (active && chosen.edit == PointEdit::dragging) look = Look::drag;
        looks.push_back(look);
        if (look != Look::plain) chosen.fields.push_back({bounds.translated(chosen.list.topLeft()), rows[i].bone});
        key += (rows[i].color ? QString::number(qHashRange(rows[i].color->begin(), rows[i].color->end())) : QString{}) + QChar(0x1f) +
            rows[i].name + QChar(0x1f) + rows[i].value + QChar(0x1f) + QString::number(static_cast<int>(look)) + QChar(0x1e);
    }
    key += chosen.typed + (chosen.fresh ? u'f' : u't');
    if (!point_list_label_ || point_list_text_ != key || point_list_dpr_ != dpr) {
        QImage raster(qRound(size.width() * dpr), qRound(size.height() * dpr), QImage::Format_RGBA8888);
        if (raster.isNull()) return;
        raster.fill(Qt::transparent);
        QPainter painter(&raster);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(dpr, dpr);
        painter.setPen(QColor(0x34, 0x3d, 0x49));
        painter.setBrush(QColor(0x10, 0x13, 0x18, 245));
        painter.drawRoundedRect(QRectF(0.5, 0.5, size.width() - 1, size.height() - 1), 4, 4);
        const auto write = [&](double x, double middle, const QString& text, QColor color) {
            QPainterPath path;
            path.addText(x, middle + (metrics.ascent() - metrics.descent()) / 2, font, text);
            painter.fillPath(path, color);
        };
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto middle = 4 + row_height * (static_cast<double>(i) + 0.5);
            if (rows[i].color) {
                const auto encoded = [](float value) {
                    return qRound(255 * (value <= 0.0031308f ? 12.92f * value : 1.055f * std::pow(value, 1 / 2.4f) - 0.055f));
                };
                const auto& color = *rows[i].color;
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(encoded(color[0]), encoded(color[1]), encoded(color[2])));
                painter.drawRoundedRect(QRectF(border, middle - 5, 10, 10), 2, 2);
            }
            const QColor text = rows[i].bone ? QColor(225, 231, 239) : QColor(0x94, 0xa0, 0xaf);
            write(left, middle, names[static_cast<qsizetype>(i)], text);
            const QRectF field(field_left + 0.5, middle - field_height / 2 + 0.5, field_width - 1, field_height - 1);
            const auto look = looks[i];
            if (look != Look::plain) {
                painter.setBrush(look == Look::type ? QColor(0x16, 0x19, 0x1f) : look == Look::drag ? QColor(0x2b, 0x45, 0x60)
                                 : look == Look::hover ? QColor(0x2e, 0x36, 0x42) : QColor(0x26, 0x2c, 0x36));
                painter.setPen(look == Look::type ? QColor(0x9a, 0xcb, 0xff) : look == Look::drag ? QColor(0x38, 0x62, 0x90)
                               : look == Look::hover ? QColor(0x46, 0x52, 0x63) : QColor(0x34, 0x3d, 0x49));
                painter.drawRoundedRect(field, 3, 3);
            }
            const auto shown = look != Look::type || chosen.fresh ? rows[i].value : chosen.typed;
            const auto width = metrics.horizontalAdvance(shown);
            const auto at = field.right() - 6 - width;
            if (look == Look::type) {
                if (chosen.fresh) painter.fillRect(QRectF(at - 1, middle - 7, width + 2, 14), QColor(0x38, 0x62, 0x90));
                painter.fillRect(QRectF(field.right() - 5, middle - 7, 1, 14), Qt::white);
            } else if (look != Look::plain) {
                painter.setPen(QPen(look == Look::drag ? QColor(Qt::white) : look == Look::hover ? QColor(0xe1, 0xe7, 0xef)
                                                                                                : QColor(0x94, 0xa0, 0xaf), 1.2));
                const auto x = field.left() + 6;
                painter.drawLine(QPointF(x, middle), QPointF(x + 9, middle));
                for (const auto& [tip, side] : {std::pair{x, 2.5}, std::pair{x + 9, -2.5}})
                    for (const auto up : {-2.5, 2.5}) painter.drawLine(QPointF(tip, middle), QPointF(tip + side, middle + up));
            }
            write(at, middle, shown, text);
        }
        painter.end();
        point_list_label_ = std::make_shared<render::Image>(render::Image{
            static_cast<std::uint32_t>(raster.width()), static_cast<std::uint32_t>(raster.height()),
            {raster.constBits(), raster.constBits() + static_cast<std::size_t>(raster.sizeInBytes())}});
        point_list_text_ = key;
        point_list_dpr_ = dpr;
    }
    auto mesh = render::quad(static_cast<float>(size.width() * unit), static_cast<float>(size.height() * unit));
    if (camera_.flipped_x)
        for (auto& vertex : mesh.vertices) vertex.u = 1 - vertex.u;
    const auto middle = chosen.list.center();
    const render::Item item{{}, {{}, camera_.world({middle.x(), middle.y()})}, &mesh, texture};
    geometry_.append(std::span{&item, 1});
    scene_.images.emplace(texture, point_list_label_);
}

bool Viewport::exercise_point_weights(ObjectId attachment) {
    const auto fail = [](int line) { qWarning() << "Point weights failed" << line; return false; };
    const auto kept_camera = camera_;
    const auto restore = qScopeGuard([&] {
        release_point_weights();
        camera_ = kept_camera;
        outline_pointer_.reset();
    });
    const auto look = [&] {
        scene_.prepare();
        show_weights();
        geometry_.rebuild({});
        draw_chosen_points(1 / camera_.zoom);
        draw_point_list(1 / camera_.zoom, std::numeric_limits<render::TextureKey>::max() - 3);
        scene_.images.erase(std::numeric_limits<render::TextureKey>::max() - 3);
    };
    const auto mouse = [&](QEvent::Type type, Vector2 at, bool down, Qt::KeyboardModifiers held = {}) {
        const QPointF place(at.x, at.y);
        QMouseEvent event(type, place, place, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          down ? Qt::LeftButton : Qt::NoButton, held);
        QApplication::sendEvent(this, &event);
    };
    const auto click = [&](Vector2 at, Qt::KeyboardModifiers held = {}) {
        mouse(QEvent::MouseMove, at, false, held);
        mouse(QEvent::MouseButtonPress, at, true, held);
        mouse(QEvent::MouseButtonRelease, at, false, held);
        look();
    };
    const auto key = [&](int code, const QString& text = {}) {
        QKeyEvent event(QEvent::KeyPress, code, Qt::NoModifier, text);
        QApplication::sendEvent(this, &event);
        QApplication::processEvents();
        look();
    };
    const auto type = [&](const char* digits) {
        for (const char* digit = digits; *digit; ++digit) key(*digit, QString(QLatin1Char(*digit)));
    };
    select_object(attachment);
    if (weight_tool_active() && !input_actions_->invoke("tool.weights")) return fail(__LINE__);
    look();
    const auto target = weight_target();
    if (!target || target->attachment != attachment) return fail(__LINE__);
    const auto row_of = [&](std::uint32_t index) { return weight_target(attachment)->geometry.vertices[index].influences; };
    const auto place_of = [&](std::uint32_t index) {
        const auto item = std::ranges::find(scene_.items, attachment, &render::Item::id);
        return camera_.screen(point_world(*item, index));
    };
    const auto share = [&](std::uint32_t index, ObjectId bone) { return weight_of(row_of(index), bone) / weight_sum(row_of(index)); };
    const auto field = [&](ObjectId bone) {
        for (const auto& found : point_weights_->fields)
            if (found.bone == bone) return Vector2{found.bounds.center().x(), found.bounds.center().y()};
        return Vector2{-1, -1};
    };
    const auto selection = selected_;
    const auto revision = document().revision();
    const auto undo = document().history_usage().undo_entries;
    // A click on a point chooses it, keeps the selection and writes nothing.
    click(place_of(0));
    if (!point_weights_ || point_weights_->points.size() != 1 || selected_ != selection || document().revision() != revision ||
        point_weights_->list.isEmpty() || point_weights_->list.contains(QPointF(place_of(0).x, place_of(0).y))) return fail(__LINE__);
    // The bones of the mesh that this point does not have yet come with a click on the character.
    std::vector<ObjectId> bones;
    for (const auto& bone : target->geometry.bones) bones.push_back(bone.id);
    if (bones.size() < 2) return fail(__LINE__);
    for (const auto bone : bones) {
        if (std::ranges::contains(point_weights_->bones, bone)) continue;
        const auto shown = std::ranges::find(scene_.bones, bone, &ViewportScene::BoneOverlay::id);
        std::optional<Vector2> spot;
        for (int step = 1; step < 20 && shown != scene_.bones.end() && !spot; ++step) {
            const auto world = shown->origin + (shown->tip - shown->origin) * (step / 20.0);
            const auto at = camera_.screen(world);
            if (scene_.pick_bone(world, 8 / camera_.zoom, {}, bones) == bone && !weight_point_at(at) && !over_point_list(at)) spot = at;
        }
        if (!spot) return fail(__LINE__);
        click(*spot);
        if (!point_weights_ || point_weights_->bones.front() != bone || selected_ != selection || document().revision() != revision)
            return fail(__LINE__);
    }
    // A bone that alone holds the point has no field, because nothing could take the rest.
    const auto sole = row_of(0);
    const auto rows = point_list_rows();
    if (rows.size() != bones.size() ||
        std::ranges::count_if(rows, [](const auto& row) { return !row.changes; }) != (sole.size() == 1 ? 1 : 0)) return fail(__LINE__);
    const auto order = point_weights_->bones;
    const auto raised = std::ranges::find_if(bones, [&](const auto bone) { return share(0, bone) < 0.5; });
    if (raised == bones.end()) return fail(__LINE__);
    const auto bone = *raised;
    // Typing: digits replace the number, Return applies it as one step and the numbers add up to 100.
    click(field(bone));
    if (point_weights_->edit != PointEdit::typing || !property("dynamo.localInput").toBool()) return fail(__LINE__);
    type("40");
    if (document().revision() != revision) return fail(__LINE__);
    key(Qt::Key_Return);
    if (document().history_usage().undo_entries != undo + 1 || std::abs(share(0, bone) - 0.4) > 1e-9 ||
        std::abs(weight_sum(row_of(0)) - 1) > 1e-9 || point_weights_->bones != order || property("dynamo.localInput").toBool())
        return fail(__LINE__);
    // Escape takes the typed number back and keeps the point. Another Escape leaves it.
    click(field(bone));
    type("75");
    if (!leave_point_weights_later() || !leave_point_weights_later()) return fail(__LINE__);
    QApplication::processEvents();
    look();
    if (!point_weights_ || point_weights_->edit != PointEdit::none || std::abs(share(0, bone) - 0.4) > 1e-9) return fail(__LINE__);
    // A drag shows the weights before they are written, a pixel counts half a percent, and the list stays in its place.
    const auto start = field(bone);
    const auto list = point_weights_->list;
    mouse(QEvent::MouseMove, start, false);
    mouse(QEvent::MouseButtonPress, start, true);
    mouse(QEvent::MouseMove, {start.x + 30, start.y}, true);
    look();
    const auto shown = point_list_rows();
    const auto dragged = std::ranges::find(shown, bone, &PointRow::bone);
    if (point_weights_->edit != PointEdit::dragging || dragged->value != "55%" || point_weights_->list != list ||
        std::abs(share(0, bone) - 0.4) > 1e-9 || scene_.previewed_weight_vertices() == 0) return fail(__LINE__);
    mouse(QEvent::MouseButtonRelease, {start.x + 30, start.y}, false);
    look();
    if (std::abs(share(0, bone) - 0.55) > 1e-9 || document().history_usage().undo_entries != undo + 2 || point_weights_->bones != order ||
        scene_.previewed_weight_vertices() != 0) return fail(__LINE__);
    // A cancelled drag writes nothing.
    mouse(QEvent::MouseButtonPress, start, true);
    mouse(QEvent::MouseMove, {start.x - 60, start.y}, true);
    cancel_input();
    mouse(QEvent::MouseButtonRelease, {start.x - 60, start.y}, false);
    look();
    if (!point_weights_ || std::abs(share(0, bone) - 0.55) > 1e-9 || document().history_usage().undo_entries != undo + 2)
        return fail(__LINE__);
    // A press in the field of another bone applies the typed number first, and the drag starts from the weights with it.
    const auto partner = std::ranges::find_if(order, [&](const auto id) { return id != bone && point_field_at(field(id)) == id; });
    if (partner == order.end()) return fail(__LINE__);
    const auto next = field(*partner);
    click(field(bone));
    type("20");
    mouse(QEvent::MouseButtonPress, next, true);
    mouse(QEvent::MouseMove, {next.x - 20, next.y}, true);
    mouse(QEvent::MouseButtonRelease, {next.x - 20, next.y}, false);
    look();
    const auto both_changes = row_of(0);
    if (document().history_usage().undo_entries != undo + 4 || !document().undo()) return fail(__LINE__);
    look();
    const auto typed_only = row_of(0);
    const auto typed_percents = whole_percents(typed_only);
    const auto at_partner = std::ranges::find(typed_only, *partner, &MeshInfluence::bone);
    const auto partner_percent = at_partner == typed_only.end()
        ? 0 : typed_percents[static_cast<std::size_t>(at_partner - typed_only.begin())];
    if (std::abs(share(0, bone) - 0.2) > 1e-9 ||
        both_changes != with_share(typed_only, *partner, (partner_percent - 10) / 100.0, weight_brush_.locked) ||
        !document().undo()) return fail(__LINE__);
    look();
    if (!point_weights_ || std::abs(share(0, bone) - 0.55) > 1e-9 || document().history_usage().undo_entries != undo + 2)
        return fail(__LINE__);
    // Shift adds a point. The list shows the range, a drag changes each by the same amount and a number sets both.
    click(place_of(1), Qt::ShiftModifier);
    if (point_weights_->points.size() != 2) return fail(__LINE__);
    const auto second = share(1, bone);
    const auto both = point_list_rows();
    if (std::ranges::find(both, bone, &PointRow::bone)->value.contains(" to ") == (std::abs(second - 0.55) < 0.005)) return fail(__LINE__);
    const auto from = field(bone);
    mouse(QEvent::MouseMove, from, false);
    mouse(QEvent::MouseButtonPress, from, true);
    mouse(QEvent::MouseMove, {from.x + 20, from.y}, true);
    mouse(QEvent::MouseButtonRelease, {from.x + 20, from.y}, false);
    look();
    if (std::abs(share(0, bone) - 0.65) > 1e-9 || document().history_usage().undo_entries != undo + 3) return fail(__LINE__);
    if (const auto sum = std::round(second * 100) + 10; sum <= 100 && row_of(1).size() > 1 && std::abs(share(1, bone) * 100 - sum) > 1.001)
        return fail(__LINE__);
    click(field(bone));
    type("30");
    // A press beside the list applies the number like Return.
    click(place_of(0), Qt::ShiftModifier);
    if (std::abs(share(0, bone) - 0.3) > 1e-9 || document().history_usage().undo_entries != undo + 4 || point_weights_->points.size() != 1)
        return fail(__LINE__);
    if (row_of(1).size() > 1 && std::abs(share(1, bone) - 0.3) > 1e-9) return fail(__LINE__);
    // A locked bone keeps its weight and has no field.
    const auto brush = std::exchange(weight_brush_.locked, {bone});
    look();
    const auto locked_rows = point_list_rows();
    weight_brush_.locked = brush;
    const auto lock = std::ranges::find(locked_rows, bone, &PointRow::bone);
    if (lock->changes || !lock->name.endsWith(QStringLiteral(" (locked)"))) return fail(__LINE__);
    const std::vector<MeshInfluence> three{{bones[0], 0.5}, {bones[1], 0.25}, {attachment, 0.25}};
    const std::array held{bones[1]};
    const auto shared = with_share(three, bones[0], 0.9, held), lowered = with_share(three, bones[0], 0.3, held);
    if (weight_of(shared, bones[1]) != 0.25 || std::abs(weight_of(shared, bones[0]) - 0.75) > 1e-12 ||
        weight_of(lowered, bones[1]) != 0.25 || std::abs(weight_of(lowered, attachment) - 0.45) > 1e-12) return fail(__LINE__);
    look();
    // Test pose keeps the chosen point and shows nothing else.
    set_pose_mode(true);
    look();
    if (!point_weights_ || colored_attachment_ || point_weights_->fields.empty()) return fail(__LINE__);
    // Another point can join there.
    const auto kept_points = point_weights_->points;
    click(place_of(0), Qt::ShiftModifier);
    if (!point_weights_ || point_weights_->points.size() != 2) return fail(__LINE__);
    click(place_of(0), Qt::ShiftModifier);
    if (point_weights_->points != kept_points) return fail(__LINE__);
    set_pose_mode(false);
    look();
    if (!point_weights_) return fail(__LINE__);
    // Alone at 100%, the bone has no field any more.
    click(place_of(0));
    const auto last = row_of(0);
    if (point_field_at(field(bone)) != bone) return fail(__LINE__);
    click(field(bone));
    type("100");
    key(Qt::Key_Return);
    if (row_of(0).size() != 1 || point_field_at(field(bone)) || !document().undo()) return fail(__LINE__);
    look();
    if (row_of(0) != last) return fail(__LINE__);
    // A click beside the points leaves them and keeps the selection.
    click({3, 3});
    if (point_weights_ || selected_ != selection) return fail(__LINE__);
    // Paint and other tabs leave them too.
    click(place_of(0));
    if (!point_weights_ || !input_actions_->invoke("tool.weights")) return fail(__LINE__);
    look();
    if (point_weights_ || !input_actions_->invoke("tool.weights")) return fail(__LINE__);
    look();
    for (int step = 0; step < 4; ++step)
        if (!document().undo()) return fail(__LINE__);
    look();
    if (row_of(0) != target->geometry.vertices[0].influences || row_of(1) != target->geometry.vertices[1].influences) return fail(__LINE__);
    qInfo("Point weights verified choosing, a typed and a dragged share, an added bone, two points, Escape and Test pose");
    return true;
}
} // namespace foundation
