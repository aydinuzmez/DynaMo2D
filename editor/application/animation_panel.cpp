#include <QEventLoop>
#include <QDir>
#include <QFileInfo>
#include <QFileDialog>
#include <QSaveFile>
#include "audio_output.hpp"
#include <foundation/audio.hpp>
#include <QFile>
#include "animation_panel.hpp"
#ifdef FOUNDATION_VIEWPORT_FORMAT
#include <foundation/project_format.hpp>
#endif
#include "../transform_components.hpp"
#include "renderer/png.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QSpinBox>
#include <QHBoxLayout>
#include <QImage>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <cmath>
#include <limits>
#include <numbers>
#include <ranges>
#include <set>

namespace foundation {
namespace {

constexpr int dopesheet_header_height = 22;
constexpr int dopesheet_row_height = 23;

struct DopesheetChannels final : QTreeWidget {
    using QTreeWidget::QTreeWidget;

    bool shared_scroll = true;

    void wheelEvent(QWheelEvent* event) override {
        if (shared_scroll) event->ignore();
        else QTreeWidget::wheelEvent(event);
    }
};

struct AnimationCanvas final : QWidget {
    bool graph{};
    const AnimationTrack* track{};
    struct Lane {
        const AnimationTrack* track;
        QString label;
        int channel;
        int row = -1;
    };
    std::vector<Lane> lanes;
    std::function<void(int)> choose_lane;
    AnimationTick duration = 1;
    unsigned ruler_fps = 0;
    double frame_number(AnimationTick tick) const {
        return static_cast<double>(tick) * ruler_fps / animation_ticks_per_second;
    }
    AnimationTick playhead{};
    std::span<const AnimationEvent> markers;
    std::vector<double> audio_peaks;
    AnimationTick audio_offset{}, audio_duration{};
    QString audio_name;
    int hierarchy_rows{};
    int audio_row() const { return dopesheet_header_height + hierarchy_rows * dopesheet_row_height + 12; }

    std::set<std::uint64_t>& selected;
    std::optional<AnimationKey> preview;
    std::optional<std::size_t> handle;
    double zoom = 1;
    double offset = 0;
    double low = -1, high = 1;
    std::optional<QPointF> pan;
    std::optional<QRectF> marquee;
    Qt::KeyboardModifiers marquee_modifiers{};
    AnimationTick drag_delta{};
    std::function<void(AnimationTick)> seek;
    std::function<void()> selection_changed;
    std::function<void(AnimationKey, const std::set<std::uint64_t>&, bool)> edit;
    AnimationCanvas(bool curve, QWidget* parent, std::set<std::uint64_t>& keys)
        : QWidget(parent), graph(curve), selected(keys) {
        setMinimumHeight(140);
    }
    int gutter() const { return graph ? 34 : 9; }
    int lane_center(std::size_t index) const {
        const auto row = lanes[index].row < 0 ? static_cast<int>(index) : lanes[index].row;
        return dopesheet_header_height + row * dopesheet_row_height + 11;
    }
    double track_center() const {
        const auto lane = std::ranges::find(lanes, track, &Lane::track);
        return lane == lanes.end() ? 34.0 : lane_center(static_cast<std::size_t>(lane - lanes.begin()));
    }
    double x(AnimationTick time) const {
        return gutter() + (static_cast<double>(time) / static_cast<double>(duration) * zoom - offset) *
                              std::max(1, width() - gutter() - 11);
    }
    AnimationTick time(double position) const {
        const auto fraction = ((position - gutter()) / std::max(1, width() - gutter() - 11) + offset) / zoom;
        return static_cast<AnimationTick>(
            std::llround(std::clamp(fraction, 0.0, 1.0) * static_cast<double>(duration)));
    }
    double y(double value) const {
        return graph ? height() - 19 - (value - low) / (high - low) * (height() - 34) : track_center();
    }
    double value(double position) const {
        return low + (height() - 19 - position) / (height() - 34) * (high - low);
    }
    struct HandlePair {
        const AnimationKey* key;
        const AnimationKey* next;
        std::array<QPointF, 2> handles;
    };
    [[nodiscard]] std::optional<HandlePair> bezier_handles() const {
        if (!graph || !track || selected.size() != 1)
            return {};
        const auto source = std::ranges::find(track->keys, *selected.begin(), &AnimationKey::id);
        if (source == track->keys.end() || std::next(source) == track->keys.end() ||
            source->interpolation != Interpolation::bezier)
            return {};
        const auto& key = preview && preview->id == source->id ? *preview : *source;
        const auto& next = *std::next(source);
        const auto v0 = std::get_if<double>(&key.value);
        const auto v1 = std::get_if<double>(&next.value);
        if (!v0 || !v1 || *v0 == *v1)
            return {};
        const auto position = [&](std::size_t index) {
            return QPointF(std::lerp(x(key.time), x(next.time), key.handles[index]),
                           y(std::lerp(*v0, *v1, key.handles[index + 1])));
        };
        return HandlePair{&key, &next, {position(0), position(2)}};
    }
    void paintEvent(QPaintEvent* event) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(28, 34, 42));
        const auto ruler_width = width() - gutter() - 11;
        if (ruler_fps && ruler_width > 0) {
            painter.save();
            painter.setClipRect(QRect(gutter(), 0, width() - gutter(), height()));
            painter.fillRect(QRect(gutter(), 0, width() - gutter(), 20), QColor(38, 49, 62));
            const auto first = frame_number(time(gutter()));
            const auto last = frame_number(time(gutter() + ruler_width));
            const auto label_width = std::max(48, painter.fontMetrics().horizontalAdvance(
                QString::number(last, 'f', 0)) + 12);
            const auto desired = std::max(1.0, (last - first) * label_width / ruler_width);
            const auto decade = std::pow(10.0, std::floor(std::log10(desired)));
            const auto ratio = desired / decade;
            const auto stride = decade * (ratio <= 1 ? 1 : ratio <= 2 ? 2 : ratio <= 5 ? 5 : 10);
            const auto start = std::floor(first / stride) * stride;
            const auto marks = static_cast<int>(std::ceil((last - first) / stride)) + 2;
            for (int i = 0; i < marks; ++i) {
                const auto frame = start + i * stride;
                const auto tick = animation_time(frame, ruler_fps);
                if (!tick || *tick > duration) break;
                const auto px = x(*tick);
                if (px < gutter()) continue;
                painter.setPen(QColor(61, 75, 91));
                painter.drawLine(QPointF(px, 17), QPointF(px, height()));
                painter.setPen(QColor(174, 191, 207));
                painter.drawText(QPointF(px + 4, 14), QString::number(frame, 'f', 0));
            }
            painter.restore();
        }
        if (graph) {
            const auto draw_curve = [&](const AnimationTrack& row, QColor color, int step) {
                painter.setPen(color);
                QPainterPath curve;
                bool started = false;
                for (int px = gutter(); px < width(); px += step) {
                    const auto sample = sample_animation_number(row, time(px));
                    if (!sample || !std::isfinite(*sample)) continue;
                    if (started) curve.lineTo(px, y(*sample));
                    else {
                        curve.moveTo(px, y(*sample));
                        started = true;
                    }
                }
                painter.drawPath(curve);
            };
            constexpr std::array colors{0x8ebafb, 0xeaa6db, 0xe4b98d, 0xc3adff};
            int label_x = gutter();
            for (std::size_t index = 0; index < lanes.size(); ++index) {
                const auto& row = lanes[index];
                if (row.track == track) continue;
                const auto color = QColor::fromRgb(static_cast<QRgb>(colors[index % colors.size()]));
                draw_curve(*row.track, color, 2);
                const auto label = painter.fontMetrics().elidedText(row.label, Qt::ElideRight, 150);
                if (label_x < width()) painter.drawText(QPointF(label_x, height() - 3), label);
                label_x += painter.fontMetrics().horizontalAdvance(label) + 14;
            }
            if (track) draw_curve(*track, QColor(122, 232, 196), 1);
        }
        if (const auto cursor = x(playhead); cursor >= gutter() && cursor < width()) {
            const QColor active(110, 228, 190);
            painter.save();
            painter.setClipRect(QRect(gutter(), 0, width() - gutter(), height()));
            painter.setPen(QPen(active, 1.5));
            painter.drawLine(QPointF(cursor, 20), QPointF(cursor, height()));
            painter.setPen(Qt::NoPen);
            painter.setBrush(active);
            painter.drawPolygon(QPolygonF{{cursor - 5, 15}, {cursor + 5, 15}, {cursor, 21}});
            painter.restore();
        }
        if (!graph) {
            painter.save();
            painter.setClipRect(QRect(gutter(), 16, width() - gutter(), 9));
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(201, 163, 255));
            for (const auto& marker : markers) {
                const auto position = x(marker.time);
                painter.drawPolygon(QPolygonF{{position - 4, 16}, {position + 4, 16}, {position, 24}});
            }
            painter.restore();
        }
        if (!graph) {
            const auto exposed = event->rect();
            painter.setPen(QColor(70, 83, 99));
            for (int row = 0; row < hierarchy_rows; ++row) {
                const auto bottom = dopesheet_header_height + (row + 1) * dopesheet_row_height - 1;
                if (bottom >= exposed.top() && bottom <= exposed.bottom())
                    painter.drawLine(0, bottom, width(), bottom);
            }
            for (std::size_t i = 0; i < lanes.size(); ++i) {
                const auto& row = lanes[i];
                const auto center = lane_center(i);
                if (!exposed.isEmpty() && (center < exposed.top() - 12 || center > exposed.bottom() + 12))
                    continue;
                if (row.track == track)
                    continue;
                const auto start =
                    std::ranges::lower_bound(row.track->keys, time(gutter()), {}, &AnimationKey::time);
                const auto end =
                    std::ranges::upper_bound(row.track->keys, time(width()), {}, &AnimationKey::time);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(103, 149, 186));
                for (auto key = start; key != end; ++key) {
                    const bool marked = selected.contains(key->id);
                    painter.setBrush(marked ? QColor(255, 206, 121) : QColor(103, 149, 186));
                    const auto px = x(key->time + (marked ? drag_delta : 0));
                    painter.drawRect(QRectF(px - 3, center - 3, 6, 6));
                }
            }
        }
        if (!graph && !audio_name.isEmpty()) {
            const auto center = audio_row();
            painter.setPen(QColor(151, 164, 183));
            painter.drawText(QPointF(gutter() + 4, center + 9), painter.fontMetrics().elidedText(audio_name, Qt::ElideRight, width() - gutter() - 8));
            painter.save();
            painter.setClipRect(QRect(gutter(), center - 10, width() - gutter(), 20));
            painter.setPen(QColor(107, 199, 168));
            for (std::size_t i = 0; i < audio_peaks.size(); ++i) {
                const auto tick = audio_offset + static_cast<AnimationTick>(
                    static_cast<double>(i) * static_cast<double>(audio_duration) / static_cast<double>(audio_peaks.size()));
                const auto px = x(tick);
                const auto amplitude = audio_peaks[i] * 9;
                painter.drawLine(QPointF(px, center - amplitude), QPointF(px, center + amplitude));
            }
            painter.restore();
        }
        if (marquee) {
            painter.setPen(QColor(124, 195, 250));
            painter.setBrush(QColor(124, 195, 250, 35));
            painter.drawRect(marquee->normalized());
        }
        if (!track || (!graph && std::ranges::find(lanes, track, &Lane::track) == lanes.end()))
            return;
        if (const auto segment = bezier_handles()) {
            painter.setPen(QColor(250, 186, 117));
            painter.setBrush(QColor(28, 34, 42));
            painter.drawLine(QPointF(x(segment->key->time), y(std::get<double>(segment->key->value))),
                             segment->handles[0]);
            painter.drawLine(QPointF(x(segment->next->time), y(std::get<double>(segment->next->value))),
                             segment->handles[1]);
            for (const auto& point : segment->handles)
                painter.drawEllipse(point, 4, 4);
        }
        const auto first = std::ranges::lower_bound(track->keys, time(gutter()), {}, &AnimationKey::time);
        const auto last = std::ranges::upper_bound(track->keys, time(width()), {}, &AnimationKey::time);
        for (auto it = first; it != last; ++it) {
            const auto& original = *it;
            const auto& key = preview && preview->id == original.id ? *preview : original;
            const auto numeric = std::get_if<double>(&key.value);
            if (graph && !numeric)
                continue;
            const QPointF center(
                x(key.time + (key.id != original.id || (&key == &original && selected.contains(key.id))
                                  ? drag_delta
                                  : 0)),
                y(numeric ? *numeric : 0));
            painter.setBrush(selected.contains(key.id) ? QColor(255, 206, 121) : QColor(134, 219, 220));
            painter.setPen(Qt::NoPen);
            painter.drawPolygon(QPolygonF{center + QPointF(0, -5), center + QPointF(5, 0),
                                          center + QPointF(0, 5), center + QPointF(-5, 0)});
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::MiddleButton) {
            pan = event->position();
            return;
        }
        if (event->button() != Qt::LeftButton)
            return;
        preview.reset();
        handle.reset();
        if (!graph && event->position().y() >= dopesheet_header_height) {
            const auto row = static_cast<int>((event->position().y() - dopesheet_header_height) /
                                              dopesheet_row_height);
            const auto lane = std::ranges::find(lanes, row, &Lane::row);
            if (lane != lanes.end() && lane->track != track)
                choose_lane(lane->channel);
        }
        if (const auto segment = bezier_handles()) {
            for (std::size_t i = 0; i < segment->handles.size(); ++i) {
                const auto delta = segment->handles[i] - event->position();
                if (std::hypot(delta.x(), delta.y()) < 9) {
                    preview = *segment->key;
                    handle = i * 2;
                    return;
                }
            }
        }
        if (track && event->position().y() > 20 && event->position().x() >= gutter() &&
            (graph || std::abs(event->position().y() - track_center()) <= 8)) {
            auto tolerance = 8.0;
            for (const auto& key : track->keys) {
                const auto horizontal = x(key.time) - event->position().x();
                const auto* value = std::get_if<double>(&key.value);
                const auto vertical = graph ? y(value ? *value : 0) - event->position().y() : 0.0;
                const auto distance = std::hypot(horizontal, vertical);
                if (distance < tolerance) {
                    preview = key;
                    tolerance = distance;
                }
            }
        }
        const auto toggle = event->modifiers().testFlag(input::primary_modifier());
        if (!preview && event->position().y() >= 22 && event->position().x() >= gutter()) {
            marquee = QRectF(event->position(), event->position());
            marquee_modifiers = event->modifiers();
            update();
            return;
        }
        if (preview && event->modifiers().testFlag(Qt::AltModifier)) {
            selected.erase(preview->id);
            preview.reset();
            selection_changed();
            return;
        }
        if (preview && event->modifiers().testFlag(Qt::ShiftModifier))
            selected.insert(preview->id);
        if (preview && toggle) {
            if (!selected.erase(preview->id))
                selected.insert(preview->id);
            preview.reset();
            selection_changed();
            update();
            return;
        }
        if (!preview || !selected.contains(preview->id))
            selected.clear();
        if (preview)
            selected.insert(preview->id);
        selection_changed();
        seek(preview ? preview->time : time(event->position().x()));
        update();
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (pan) {
            offset =
                std::clamp(offset + (pan->x() - event->position().x()) / std::max(1, width() - gutter() - 11),
                           0.0, zoom - 1);
            pan = event->position();
        } else if (marquee) {
            marquee->setBottomRight(event->position());
        } else if (handle && preview) {
            const auto segment = bezier_handles();
            if (!segment)
                return;
            const auto dx = x(segment->next->time) - x(segment->key->time);
            const auto start = std::get<double>(segment->key->value);
            const auto dy = std::get<double>(segment->next->value) - start;
            const auto relative_x = (event->position().x() - x(segment->key->time)) / dx;
            preview->handles[*handle] = *handle == 0 ? std::clamp(relative_x, 0.0, preview->handles[2])
                                                     : std::clamp(relative_x, preview->handles[0], 1.0);
            preview->handles[*handle + 1] = (value(event->position().y()) - start) / dy;
        } else if (preview) {
            preview->time = time(event->position().x());
            const auto source = std::ranges::find(track->keys, preview->id, &AnimationKey::id);
            if (source != track->keys.end())
                drag_delta = preview->time - source->time;
            if (graph && std::holds_alternative<double>(preview->value))
                preview->value = value(event->position().y());
        } else if (event->buttons().testFlag(Qt::LeftButton))
            seek(time(event->position().x()));
        update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::MiddleButton)
            pan.reset();
        if (event->button() != Qt::LeftButton)
            return;
        if (marquee) {
            marquee->setBottomRight(event->position());
            const auto area = marquee->normalized().adjusted(-3, -3, 3, 3);
            const auto remove = marquee_modifiers.testFlag(Qt::AltModifier);
            if (!remove && !marquee_modifiers.testFlag(Qt::ShiftModifier) &&
                !marquee_modifiers.testFlag(input::primary_modifier()))
                selected.clear();
            const auto select_track = [&](const AnimationTrack& row, double ordinate) {
                for (const auto& item : row.keys) {
                    const auto* value = std::get_if<double>(&item.value);
                    const auto vertical = graph ? y(value ? *value : 0) : ordinate;
                    if (area.contains(QPointF(x(item.time), vertical))) {
                        if (remove) selected.erase(item.id);
                        else selected.insert(item.id);
                    }
                }
            };
            if (graph && track) select_track(*track, 0);
            else if (!graph)
                for (std::size_t i = 0; i < lanes.size(); ++i)
                    select_track(*lanes[i].track, lane_center(i));
            marquee.reset();
            selection_changed();
            update();
            return;
        }
        if (!preview)
            return;
        drag_delta = 0;
        auto key = std::exchange(preview, {});
        handle.reset();
        if (track) {
            const auto original = std::ranges::find(track->keys, key->id, &AnimationKey::id);
            if (original != track->keys.end() && *original != *key)
                edit(std::move(*key), selected, graph);
        }
        update();
    }
    void cancel_gesture() {
        marquee.reset();
        drag_delta = 0;
        preview.reset();
        handle.reset();
        pan.reset();
        update();
    }
    void focusOutEvent(QFocusEvent*) override { cancel_gesture(); }
    void wheelEvent(QWheelEvent* event) override {
        const auto anchor = static_cast<double>(time(event->position().x())) / static_cast<double>(duration);
        const auto local = (event->position().x() - gutter()) / std::max(1, width() - gutter() - 11);
        zoom = std::clamp(zoom * std::exp(event->angleDelta().y() / 600.0), 1.0, 100.0);
        offset = std::clamp(anchor * zoom - local, 0.0, zoom - 1);
        update();
    }
};

} // namespace

struct AnimationPanel::State {
    AnimationPanel& panel;
    Viewport& viewport;
    input::ActionRegistry& actions;
    std::function<void()> mode_changing;
    std::function<void(bool)> mode_changed;
    QComboBox *clips{}, *channels{};
    QLineEdit* filter{};
    QTreeWidget* hierarchy{};
    QCheckBox *selected_only{}, *animated_only{};
    std::set<ObjectId> collapsed;
    // Both canvases reference this clip-scoped selection, independent of object selection.
    std::set<std::uint64_t> selected_keys;
    using TrackId = std::pair<ObjectId, AnimationChannel>;
    std::set<TrackId> selected_tracks;
    std::uint64_t viewport_session{};
    static TrackId track_id(const AnimationTrack& track) { return {track.target, track.channel}; }
    std::vector<ObjectId> inspected_selection;
    QLabel* status{};
    QPushButton* repeat_button{};
    AnimationCanvas *timeline{}, *curve{};
    QScrollArea* dope_scroll{};
    QWidget* graph_page{};
    std::vector<ObjectId> ids;
    std::optional<AnimationDefinition> data;
    std::shared_ptr<const CompiledAnimation> compiled;
    ObjectId id;
    DocumentId document;
    Revision revision = std::numeric_limits<Revision>::max();
    AnimationPlayback playback, incoming_clock;
    std::shared_ptr<const CompiledAnimation> incoming;
    AnimationTick transition_ticks{}, transition_progress{};
    QElapsedTimer clock;
    AnimationTick clock_ticks{};
    QTimer timer;
    bool looping = false, snap = true, auto_key = false, ghosting = false;
    std::optional<PcmWave> audio;
    editor::AudioOutput audio_output;
    QString audio_error;
    bool audio_reverse{}, audio_started{};
    AnimationTick last_audio_tick{};

    ViewportScene::GhostOptions ghost_options;
    std::map<std::pair<ObjectId, AnimationChannel>, std::variant<double, std::string>> pending;
    AnimationTick pending_time{};
    QString event_notice;
    std::vector<AnimationKeyEdit> clipboard;
    ObjectId clipboard_rig;
    struct FfdKeySource {
        ObjectId mesh;
        MeshVertexId vertex;
        Revision topology;
    };
    std::map<ObjectId, FfdKeySource> clipboard_ffd_sources;
    std::uint64_t clipboard_session{};
    std::optional<Revision> clipboard_rig_revision;
    bool clipboard_pose{};

    using BonePath = std::vector<std::string>;
    using BoneMap = std::map<BonePath, ObjectRecord>;

    std::optional<BoneMap> bind_bones(ObjectId rig) const {
        const auto& project = viewport.document();
        const auto root = project.object(rig);
        if (!root || !std::holds_alternative<SkeletonDefinition>(root->rig)) return {};
        BoneMap result;
        // Walk named parent paths without relying on ID allocation or hierarchy display order.
        std::vector<std::pair<ObjectId, BonePath>> work{{rig, {}}};
        while (!work.empty()) {
            auto [parent, path] = std::move(work.back());
            work.pop_back();
            for (auto child : project.children(parent)) {
                const auto record = project.object(child);
                if (!record || !std::holds_alternative<BoneDefinition>(record->rig)) continue;
                auto key = path;
                key.push_back(record->name);
                if (!result.emplace(key, *record).second) return {};
                work.emplace_back(child, std::move(key));
            }
        }
        return result;
    }

    bool master_clip_context() const {
        return animating() && data && compiled && !timer.isActive() && !incoming &&
            !viewport.previewed_character();
    }

    void copy_bone_pose() {
        if (!master_clip_context()) {
            status->setText("Pause on a master rig clip to copy a bone pose.");
            return;
        }
        std::vector<AnimationKeyEdit> pose;
        for (auto target : viewport.selected_objects()) {
            const auto record = viewport.document().object(target);
            if (!record || !std::holds_alternative<BoneDefinition>(record->rig) ||
                !panel.can_edit_inspector_channel(target, AnimationChannel::rotation)) continue;
            for (unsigned c = 0; c <= static_cast<unsigned>(AnimationChannel::shear_y); ++c) {
                const auto channel = static_cast<AnimationChannel>(c);
                const auto neutral = channel == AnimationChannel::scale_x || channel == AnimationChannel::scale_y
                    ? 1.0 : 0.0;
                AnimationKey key{0, playback.time(), panel.deformation_value(target, channel, neutral)};
                pose.push_back({target, channel, 0, key});
            }
        }
        if (pose.empty()) {
            status->setText("Select bones in the active rig to copy their channel pose.");
            return;
        }
        clipboard = std::move(pose);
        clipboard_pose = true;
        clipboard_ffd_sources.clear();
        clipboard_rig = data->rig;
        clipboard_session = viewport.project_session();
        clipboard_rig_revision = viewport.document().rig_revision(clipboard_rig);
        status->setText("Copied selected bone channel pose.");
    }

    std::optional<std::map<ObjectId, ObjectId>> confirm_bone_transfer() {
        const auto reject = [this] {
            status->setText("Transfer requires matching unique bone paths, bind transforms and bone channels.");
            return std::optional<std::map<ObjectId, ObjectId>>{};
        };
        const auto& project = viewport.document();
        if (!master_clip_context() || !pending.empty() ||
            clipboard_rig_revision != project.rig_revision(clipboard_rig)) return reject();
        const auto source = bind_bones(clipboard_rig), destination = bind_bones(data->rig);
        if (!source || !destination || source->size() != destination->size()) return reject();
        std::map<ObjectId, ObjectId> mapping;
        QStringList rows;
        const auto label_id = [](ObjectId object) {
            return QStringLiteral("%1:%2").arg(object.scope, 0, 16).arg(object.sequence, 0, 16);
        };
        for (const auto& [path, bone] : *source) {
            const auto found = destination->find(path);
            if (found == destination->end() || bone.local != found->second.local) return reject();
            const auto& a = std::get<BoneDefinition>(bone.rig);
            const auto& b = std::get<BoneDefinition>(found->second.rig);
            if (a.inheritance != b.inheritance || a.length != b.length) return reject();
            mapping.emplace(bone.id, found->second.id);
            QStringList names;
            for (const auto& component : path) names << QString::fromStdString(component);
            rows << QStringLiteral("%1 [%2]  →  %1 [%3]").arg(names.join(" / "), label_id(bone.id), label_id(found->second.id));
        }
        for (const auto& key : clipboard)
            if (key.channel > AnimationChannel::shear_y || !mapping.contains(key.target)) return reject();
        const auto session = viewport.project_session();
        const auto captured_revision = project.revision();
        const auto clip = id;
        const auto tick = playback.time();
        const auto source_rig = project.object(clipboard_rig);
        const auto destination_rig = project.object(data->rig);
        if (!source_rig || !destination_rig || source_rig->local != destination_rig->local) return reject();
        QDialog dialog(&panel);
        dialog.setObjectName("animation.bone-transfer");
        dialog.setWindowTitle("Transfer Bone Animation");
        QVBoxLayout layout(&dialog);
        const auto target_clip = project.object(clip);
        if (!target_clip) return reject();
        QLabel heading(QStringLiteral("%1 [%2] → %3 [%4]\nTarget clip: %5 [%6]\nConfirm matching bone paths.")
            .arg(QString::fromStdString(source_rig->name), label_id(source_rig->id),
                 QString::fromStdString(destination_rig->name), label_id(destination_rig->id),
                 QString::fromStdString(target_clip->name), label_id(clip)));
        heading.setWordWrap(true);
        layout.addWidget(&heading);
        QTreeWidget list;
        list.setHeaderLabel("Source → Target");
        for (const auto& row : rows) new QTreeWidgetItem(&list, {row});
        layout.addWidget(&list);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layout.addWidget(&buttons);
        QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return {};
        if (viewport.project_session() != session || viewport.document().revision() != captured_revision ||
            id != clip || playback.time() != tick || !master_clip_context() || !pending.empty()) return reject();
        return mapping;
    }

    std::optional<FfdKeySource> ffd_key_source(ObjectId target) const {
        const auto& project = viewport.document();
        const auto record = project.object(target);
        const auto* binding = record ? std::get_if<FfdVertexDefinition>(&record->rig) : nullptr;
        const auto owner = binding ? project.object(record->parent) : std::nullopt;
        const auto* mesh = owner ? std::get_if<MeshDefinition>(&owner->rig) : nullptr;
        if (!mesh || !panel.can_edit_inspector_channel(target, AnimationChannel::ffd_x))
            return {};
        return FfdKeySource{owner->id, binding->vertex, mesh->topology_revision};
    }

    State(AnimationPanel& owner, Viewport& target, input::ActionRegistry& registry)
        : panel(owner), viewport(target), actions(registry) {}
    bool animating() const { return actions.mode() == input::EditorMode::animate; }
    void edit(ProjectCommand command) {
        auto& project = viewport.document();
        const auto result = project.execute(command, {project.id(), project.revision()});
        if (!result)
            status->setText(QString::fromStdString(result.error().detail));
        else
            panel.refresh();
    }
    QString ffd_key_scope() const {
        if (!animating() || !data || clipboard_ffd_sources.empty() ||
            clipboard_session != viewport.project_session() || clipboard_rig != data->rig)
            return {};
        return QStringLiteral("Deform key target · %1").arg(viewport.ffd_rig_scope(data->rig));
    }
    void show_ffd_key_scope() {
        const auto scope = ffd_key_scope();
        status->setToolTip(scope);
        if (!scope.isEmpty())
            status->setText(status->text() + QStringLiteral("   FFD clipboard"));
    }
    std::optional<PcmWave> read_audio(const QString& file) {
        QFile source(file);
        if (!source.open(QIODevice::ReadOnly) || source.size() > 256LL * 1024 * 1024) return {};
        const auto bytes = source.readAll();
        const auto result = decode_pcm_wav(std::as_bytes(std::span(bytes.constData(), static_cast<std::size_t>(bytes.size()))));
        return result ? std::optional<PcmWave>{std::move(*result)} : std::nullopt;
    }
    void stop_audio() {
        audio_output.stop();
        audio_started = false;
    }
    void load_audio() {
        stop_audio();
        audio.reset();
        audio_error.clear();
        timeline->audio_name.clear();
        timeline->audio_peaks.clear();
        const auto record = viewport.document().object(id);
        if (!data || !record || !record->asset) return;
        const auto asset = viewport.document().asset(record->asset);
        if (!asset) return;
        const auto path = QDir(QFileInfo(viewport.project_path()).absolutePath()).absoluteFilePath(
            QString::fromStdString(asset->path));
        timeline->audio_name = QFileInfo(path).fileName();
        audio = read_audio(path);
        if (!audio) {
            audio_error = "Audio unavailable or unsupported";
            return;
        }
        timeline->audio_peaks = audio->waveform_peaks(2048);
        timeline->audio_offset = data->audio_offset;
        timeline->audio_duration = static_cast<AnimationTick>(
            static_cast<long double>(audio->samples.size() / audio->channels) * animation_ticks_per_second / audio->sample_rate);
    }
    bool emit_audio(AnimationTick tick, bool reverse, bool scrub) {
        if (!audio || !data) return false;
        const auto frames = audio->samples.size() / audio->channels;
        const auto frame = audio_timeline_frame(tick, audio->sample_rate) -
                           audio_offset_frame(data->audio_offset, audio->sample_rate);
        if (frame < 0 || frame >= static_cast<std::int64_t>(frames)) return false;
        auto count = reverse ? static_cast<std::size_t>(frame + 1) : frames - static_cast<std::size_t>(frame);
        const auto start = looping && data->loop ? data->loop->first : AnimationTick{0};
        const auto end = looping && data->loop ? data->loop->second : data->duration;
        const auto limit = scrub ? AnimationTick{3840} : reverse ? tick - start : end - tick;
        count = std::min(count, static_cast<std::size_t>(std::max(0.L,
            static_cast<long double>(limit) * audio->sample_rate / animation_ticks_per_second)));
        if (!count) return false;
        const auto channel_count = audio->channels;
        if (reverse) {
            std::vector<std::int16_t> samples;
            samples.reserve(count * channel_count);
            for (std::size_t i = 0; i < count; ++i) {
                const auto first = audio->samples.data() + (static_cast<std::size_t>(frame) - i) * channel_count;
                samples.insert(samples.end(), first, first + channel_count);
            }
            if (!audio_output.play(samples, audio->sample_rate, channel_count)) {
                audio_error = "Audio output unavailable";
                return false;
            }
        } else if (!audio_output.play(std::span<const std::int16_t>{audio->samples}.subspan(
                       static_cast<std::size_t>(frame) * channel_count, count * channel_count), audio->sample_rate, channel_count)) {
            audio_error = "Audio output unavailable";
            return false;
        }
        return true;
    }
    bool sync_audio(AnimationTick elapsed = 0) {
        if (!audio || !data || !animating() || !timer.isActive()) return false;
        const auto tick = playback.time();
        const auto start = data->loop ? data->loop->first : AnimationTick{0};
        const auto end = data->loop ? data->loop->second : data->duration;
        const auto to_boundary = audio_reverse ? last_audio_tick - start : end - last_audio_tick;
        const bool wrapped = looping && elapsed > 0 && elapsed >= std::max(AnimationTick{0}, to_boundary);
        if (wrapped || (audio_reverse && tick > last_audio_tick) || (!audio_reverse && tick < last_audio_tick))
            stop_audio();
        const bool queued = !audio_started && emit_audio(tick, audio_reverse, false);
        audio_started |= queued;
        last_audio_tick = tick;
        return queued;
    }
    bool set_audio_reference(const QString& path, AnimationTick offset) {
        if (!master_clip_context() || !data) return false;
        if (!path.isEmpty() && (viewport.project_path().isEmpty() || !read_audio(path))) return false;
        auto changed = *data;
        changed.audio_offset = path.isEmpty() ? 0 : offset;
        auto& project = viewport.document();
        std::vector<ProjectCommand> commands;
        if (path.isEmpty()) commands.emplace_back(AssignAsset{id, {}});
        else {
            const auto base = QFileInfo(viewport.project_path()).absoluteDir().canonicalPath();
            const auto canonical = QFileInfo(path).canonicalFilePath();
            if (base.isEmpty() || !canonical.startsWith(base + "/")) return false;
            const auto relative = QDir(base).relativeFilePath(canonical).toStdString();
            AssetId existing;
            for (const auto asset : project.asset_ids())
                if (project.asset(asset)->path == relative) { existing = asset; break; }
            if (existing) commands.emplace_back(AssignAsset{id, existing});
            else {
                commands.emplace_back(RegisterAsset{relative, {}});
                commands.emplace_back(AssignAsset{id, {}, 0});
            }
        }
        commands.emplace_back(UpdateRig{id, changed});
        const auto result = project.execute(commands, {project.id(), project.revision()});
        if (!result) {
            status->setText(QString::fromStdString(result.error().detail));
            return false;
        }
        panel.refresh();
        return true;
    }
    void import_audio() {
        if (!master_clip_context()) return;
        if (viewport.project_path().isEmpty()) {
            status->setText("Save the project before importing audio");
            return;
        }
        const auto session = viewport.project_session();
        const auto stamp = viewport.document().revision();
        const auto clip = id;
        QFileDialog chooser(&panel, "Import Audio Reference", QFileInfo(viewport.project_path()).absolutePath(),
                            "PCM WAV (*.wav)");
        chooser.setFileMode(QFileDialog::ExistingFile);
        const auto path = chooser.exec() == QDialog::Accepted ? chooser.selectedFiles().value(0) : QString{};
        if (session != viewport.project_session() || stamp != viewport.document().revision() || clip != id) return;
        if (path.isEmpty()) return;
        if (!set_audio_reference(path, 0)) status->setText("Audio import failed: choose a readable PCM WAV inside the project directory");
    }
    void offset_audio() {
        if (!master_clip_context() || !data) return;
        const auto record = viewport.document().object(id);
        if (!record || !record->asset) return;
        const auto session = viewport.project_session();
        const auto stamp = viewport.document().revision();
        const auto clip = id;
        bool accepted = false;
        const auto seconds = QInputDialog::getDouble(&panel, "Audio Timing", "Start time (seconds)",
            static_cast<double>(data->audio_offset) / animation_ticks_per_second, -86400, 86400, 6, &accepted);
        if (!accepted || session != viewport.project_session() || stamp != viewport.document().revision() || clip != id) return;
        auto changed = *data;
        changed.audio_offset = static_cast<AnimationTick>(std::llround(seconds * animation_ticks_per_second));
        edit(UpdateRig{id, changed});
    }
    void export_audio() {
        if (!audio || !data) return;
        const auto bytes = encode_timeline_wav(*audio, data->audio_offset, data->duration);
        if (!bytes) {
            status->setText(QString::fromStdString(bytes.error().detail));
            return;
        }
        const auto path = QFileDialog::getSaveFileName(&panel, "Export Timeline Audio", {}, "PCM WAV (*.wav)");
        if (path.isEmpty()) return;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(reinterpret_cast<const char*>(bytes->data()),
            static_cast<qint64>(bytes->size())) != static_cast<qint64>(bytes->size()) || !file.commit())
            status->setText("Audio export failed");
    }
    void draw() {
        if (pending_time != playback.time())
            pending.clear();
        std::vector<AnimationPreviewValue> deformation_preview;
        for (const auto& [target, value] : pending)
            if (target.second >= AnimationChannel::tint_r) {
                if (const auto* number = std::get_if<double>(&value))
                    deformation_preview.push_back({target.first, target.second, *number});
                else deformation_preview.push_back({target.first, target.second, 0, std::get<std::string>(value)});
            }
        viewport.animate_clip(animating() ? compiled : nullptr, playback.time(), deformation_preview);
        if (animating() && incoming && transition_ticks > 0)
            viewport.blend_clip(incoming, incoming_clock.time(),
                                static_cast<double>(transition_progress) /
                                    static_cast<double>(transition_ticks));
        status->setText(
            (animating() ? QStringLiteral("Animate") : QStringLiteral("Setup")) +
            QStringLiteral("   Frame %1   ·   %2 s")
                .arg(static_cast<double>(playback.time()) * (data ? data->frames_per_second : 0) /
                         animation_ticks_per_second, 0, 'f', 2)
                .arg(static_cast<double>(playback.time()) / animation_ticks_per_second, 0, 'f', 3) +
            (auto_key ? QStringLiteral("   Auto Key") : QString{}) +
            (pending.empty() ? QString{} : QStringLiteral("   Unkeyed edits")));
        if (animating() && !event_notice.isEmpty())
            status->setText(status->text() + QStringLiteral("   ") + event_notice);
        if (!audio_error.isEmpty()) status->setText(status->text() + "   " + audio_error);
        show_ffd_key_scope();
        timeline->markers = data ? std::span<const AnimationEvent>(data->events) : std::span<const AnimationEvent>{};
        const auto* track = active_track();
        for (auto* canvas : {timeline, curve}) {
            canvas->track = track;
            canvas->duration = data ? std::max<AnimationTick>(1, data->duration) : 1;
            canvas->playhead = playback.time();
            canvas->ruler_fps = data ? data->frames_per_second : 0;
            canvas->update();
        }
        curve->low = -1;
        curve->high = 1;
        curve->lanes.clear();
        const auto include_range = [&](const AnimationTrack& row) {
            for (const auto& key : row.keys)
                if (const auto numeric = std::get_if<double>(&key.value);
                    numeric && std::abs(*numeric) < 1e20) {
                    curve->low = std::min(curve->low, *numeric);
                    curve->high = std::max(curve->high, *numeric);
                }
        };
        if (track) include_range(*track);
        for (const auto& row : timeline->lanes) {
            if (row.track == track || !selected_tracks.contains(track_id(*row.track))) continue;
            if (std::ranges::none_of(row.track->keys, [](const auto& key) {
                    return std::holds_alternative<double>(key.value);
                })) continue;
            curve->lanes.push_back(row);
            include_range(*row.track);
        }
    }
    [[nodiscard]] int channel_index() const {
        return channels->currentIndex() < 0 ? -1 : channels->currentData().toInt();
    }
    void refresh_channels() {
        const auto selected = channel_index();
        const QSignalBlocker blocker(channels);
        const QSignalBlocker block_tree(hierarchy);
        channels->clear();
        timeline->lanes.clear();
        timeline->hierarchy_rows = 0;
        hierarchy->clear();
        if (!data) {
            timeline->setMinimumHeight(140);
            return;
        }
        std::map<ObjectId, QTreeWidgetItem*> groups;
        std::map<QTreeWidgetItem*, int> track_rows;
        for (std::size_t i = 0; i < data->tracks.size(); ++i) {
            const auto& track = data->tracks[i];
            if ((selected_only->isChecked() && std::ranges::find(viewport.selected_objects(), track.target) == viewport.selected_objects().end()) ||
                (animated_only->isChecked() && track.keys.empty()))
                continue;
            QString channel = QString::fromLatin1(animation_channel_info(track.channel).label);
            QString label = channel;
            std::vector<ObjectRecord> ancestors;
            for (auto object = viewport.document().object(track.target); object;
                 object = viewport.document().object(object->parent)) {
                label.prepend(QString::fromStdString(object->name) + QStringLiteral(" / "));
                ancestors.push_back(*object);
            }
            if (!label.contains(filter->text(), Qt::CaseInsensitive))
                continue;
            QTreeWidgetItem* parent = nullptr;
            for (const auto& object : std::views::reverse(ancestors)) {
                const auto [position, added] = groups.try_emplace(object.id, nullptr);
                if (added) {
                    auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(hierarchy);
                    item->setText(0, QString::fromStdString(object.name));
                    item->setSizeHint(0, QSize(0, dopesheet_row_height));
                    item->setData(0, Qt::UserRole, static_cast<qulonglong>(object.id.scope));
                    item->setData(0, Qt::UserRole + 1, static_cast<qulonglong>(object.id.sequence));
                    position->second = item;
                }
                parent = position->second;
            }
            auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(hierarchy);
            item->setText(0, channel);
            item->setSizeHint(0, QSize(0, dopesheet_row_height));
            item->setData(0, Qt::UserRole + 2, static_cast<int>(i));
            item->setSelected(selected_tracks.contains(track_id(track)));
            item->setToolTip(0, label);
            track_rows.emplace(item, static_cast<int>(i));
        }
        for (const auto& [group_id, item] : groups)
            item->setExpanded(!collapsed.contains(group_id));
        for (auto* item = hierarchy->topLevelItem(0); item; item = hierarchy->itemBelow(item)) {
            const auto row = timeline->hierarchy_rows++;
            const auto entry = track_rows.find(item);
            if (entry == track_rows.end()) continue;
            const auto& track = data->tracks[static_cast<std::size_t>(entry->second)];
            const auto label = item->toolTip(0);
            timeline->lanes.push_back({&track, label, channels->count(), row});
            channels->addItem(label, entry->second);
            if (entry->second == selected)
                hierarchy->setCurrentItem(item, 0, QItemSelectionModel::NoUpdate);
        }
        timeline->setMinimumHeight(std::max(140, dopesheet_header_height +
            (timeline->hierarchy_rows + (timeline->audio_name.isEmpty() ? 0 : 1)) * dopesheet_row_height));
        const auto index = channels->findData(selected);
        if (index >= 0)
            channels->setCurrentIndex(index);
    }
    void change_playhead(auto action) {
        const auto previous = playback.time();
        action();
        if (playback.time() != previous)
            viewport.cancel_animated_mesh_gesture();
    }
    void seek(AnimationTick target) {
        stop_audio();
        change_playhead([&] { playback.seek(target); });
        if (timer.isActive()) sync_audio();
        else if (animating()) static_cast<void>(emit_audio(playback.time(), false, true));
    }
    void choose(ObjectId next) {
        if (id != next) {
            viewport.cancel_animated_mesh_gesture();
            collapsed.clear();
            pending.clear();
            selected_keys.clear();
            selected_tracks.clear();
        }
        const auto previous = id == next ? playback.time() : 0;
        id = next;
        event_notice.clear();
        auto compiled_result = compile_animation(viewport.document(), id);
        compiled = compiled_result ? *compiled_result : nullptr;
        data = compiled ? std::optional{compiled->clip()} : std::nullopt;
        load_audio();
        if (data) {
            std::erase_if(selected_tracks, [&](const auto& target) {
                return std::ranges::none_of(data->tracks, [&](const auto& track) { return track_id(track) == target; });
            });
        } else {
            selected_tracks.clear();
            selected_keys.clear();
        }
        if (data && !selected_keys.empty()) {
            std::set<std::uint64_t> valid;
            for (const auto& row : data->tracks)
                for (const auto& key : row.keys)
                    if (selected_keys.contains(key.id))
                        valid.insert(key.id);
            selected_keys = std::move(valid);
        }
        refresh_channels();
        incoming.reset();
        playback.bind(compiled);
        playback.repeat(looping);
        playback.seek(previous);
        timer.stop();
        draw();
    }
    void mode() {
        if (mode_changing) mode_changing();
        else viewport.cancel_input();
        actions.set_mode(animating() ? input::EditorMode::setup : input::EditorMode::animate);
        if (animating()) {
            viewport.enter_animate_mode();
            if (!mode_changed) panel.show();
        } else {
            playback.pause();
            timer.stop();
            stop_audio();
        }
        if (mode_changed) mode_changed(animating());
        draw();
        actions.refresh_availability();
    }
    void play(bool reverse) {
        if (!animating())
            mode();
        if (!compiled)
            return;
        if (timer.isActive()) {
            playback.pause();
            timer.stop();
            stop_audio();
            return;
        }
        if (!reverse && playback.time() == compiled->clip().duration)
            seek(0);
        if (reverse && playback.time() == 0)
            seek(compiled->clip().duration);
        stop_audio();
        audio_reverse = reverse;
        playback.play(reverse);
        clock.restart();
        clock_ticks = 0;
        timer.start(16);
        sync_audio();
    }
    bool mix_preview_available() const {
        return animating() && compiled && !timer.isActive() && !incoming;
    }
    void preview_mix() {
        if (!mix_preview_available()) return;
        const auto session = viewport.project_session();
        const auto stamp = viewport.document().revision();
        const auto source = id;
        const auto tick = playback.time();
        QDialog dialog(&panel);
        dialog.setWindowTitle("Preview Animation Mix");
        dialog.setObjectName("animation.mix_preview");
        QFormLayout form(&dialog);
        QComboBox target(&dialog);
        target.setObjectName("animation.mix.target");
        target.setAccessibleName("Target animation");
        std::vector<std::shared_ptr<const CompiledAnimation>> choices;
        for (const auto candidate : ids) {
            if (candidate == source) continue;
            const auto record = viewport.document().object(candidate);
            const auto* animation = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr;
            if (!animation || animation->rig != compiled->clip().rig) continue;
            const auto result = compile_animation(viewport.document(), candidate);
            if (!result) continue;
            choices.push_back(*result);
            target.addItem(QString::fromStdString(record->name));
        }
        if (choices.empty()) {
            status->setText("No other compatible animation to preview.");
            return;
        }
        form.addRow("Target animation", &target);
        QSpinBox weight(&dialog);
        weight.setObjectName("animation.mix.weight");
        weight.setAccessibleName("Target weight");
        weight.setRange(0, 100);
        weight.setSuffix("%");
        weight.setValue(50);
        form.addRow("Layer 1 midpoint weight", &weight);
        QComboBox mode(&dialog), second_target(&dialog), second_mode(&dialog);
        mode.setObjectName("animation.mix.mode");
        second_target.setObjectName("animation.mix.second_target");
        second_mode.setObjectName("animation.mix.second_mode");
        mode.addItems({"Override", "Additive"});
        second_mode.addItems({"Override", "Additive"});
        second_target.addItem("None");
        for (int i = 0; i < target.count(); ++i) second_target.addItem(target.itemText(i));
        form.addRow("Layer 1 blend", &mode);
        form.addRow("Layer 2 animation", &second_target);
        form.addRow("Layer 2 blend", &second_mode);
        QSpinBox first_start(&dialog), first_end(&dialog), second_start(&dialog),
            second_mid(&dialog), second_end(&dialog), phase(&dialog);
        const auto percent = [](QSpinBox& field, const char* name, int initial) {
            field.setObjectName(QString::fromLatin1(name));
            field.setRange(0, 100);
            field.setSuffix("%");
            field.setValue(initial);
        };
        percent(first_start, "animation.mix.first_start", 0);
        percent(first_end, "animation.mix.first_end", 100);
        percent(second_start, "animation.mix.second_start", 0);
        percent(second_mid, "animation.mix.second_mid", 50);
        percent(second_end, "animation.mix.second_end", 100);
        percent(phase, "animation.mix.phase", 50);
        form.addRow("Layer 1 start weight", &first_start);
        form.addRow("Layer 1 end weight", &first_end);
        form.addRow("Layer 2 start weight", &second_start);
        form.addRow("Layer 2 midpoint weight", &second_mid);
        form.addRow("Layer 2 end weight", &second_end);
        form.addRow("Weight curve position", &phase);
        QLabel explanation("Layers evaluate in order at the current playhead. Weight curves interpolate between start, midpoint and end. Closing restores the active clip pose.", &dialog);
        explanation.setWordWrap(true);
        form.addRow(&explanation);
        QDialogButtonBox buttons(QDialogButtonBox::Close, &dialog);
        form.addRow(&buttons);
        QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        const auto update = [&] {
            if (!mix_preview_available() || viewport.project_session() != session ||
                viewport.document().revision() != stamp || id != source || playback.time() != tick) {
                dialog.reject();
                return;
            }
            const auto curve_weight = [&](int start, int middle, int end) {
                const double t = static_cast<double>(phase.value()) / 50;
                return (t <= 1 ? std::lerp(static_cast<double>(start), static_cast<double>(middle), t)
                               : std::lerp(static_cast<double>(middle), static_cast<double>(end), t - 1)) / 100;
            };
            std::vector<ViewportScene::PreviewLayer> layers;
            const auto append = [&](int index, int blend, double amount) {
                if (index < 0) return;
                const auto& selected = choices.at(static_cast<std::size_t>(index));
                layers.push_back({selected, std::clamp(tick, AnimationTick{}, selected->clip().duration), amount,
                    blend == 0 ? AnimationBlend::override_value : AnimationBlend::additive});
            };
            append(target.currentIndex(), mode.currentIndex(), curve_weight(first_start.value(), weight.value(), first_end.value()));
            append(second_target.currentIndex() - 1, second_mode.currentIndex(),
                   curve_weight(second_start.value(), second_mid.value(), second_end.value()));
            viewport.preview_layers(std::move(layers));
        };
        for (auto* choice : {&target, &mode, &second_target, &second_mode})
            QObject::connect(choice, &QComboBox::currentIndexChanged, &dialog, update);
        for (auto* field : {&weight, &first_start, &first_end, &second_start, &second_mid, &second_end, &phase})
            QObject::connect(field, &QSpinBox::valueChanged, &dialog, update);
        update();
        dialog.exec();
        draw();
    }
    void crossfade() {
        if (!animating() || !compiled)
            return;
        std::vector<std::shared_ptr<const CompiledAnimation>> choices;
        QStringList names;
        for (const auto candidate : ids) {
            if (candidate == id)
                continue;
            const auto result = compile_animation(viewport.document(), candidate);
            if (result && (*result)->clip().rig == compiled->clip().rig) {
                choices.push_back(*result);
                names.push_back(QString::fromStdString(viewport.document().object(candidate)->name));
            }
        }
        if (choices.empty())
            return;
        bool ok = false;
        const auto target =
            QInputDialog::getItem(&panel, "Transition", "Target Animation", names, 0, false, &ok);
        if (!ok)
            return;
        const auto seconds =
            QInputDialog::getDouble(&panel, "Transition", "Duration in seconds", 0.3, 0.01, 60, 3, &ok);
        if (!ok)
            return;
        incoming = choices[static_cast<std::size_t>(names.indexOf(target))];
        incoming_clock.bind(incoming);
        incoming_clock.repeat(looping);
        incoming_clock.play();
        transition_ticks = std::llround(seconds * 48000);
        transition_progress = 0;
        playback.play();
        clock.restart();
        clock_ticks = 0;
        timer.start(16);
    }
    void set_loop_marker(bool end) {
        if (!animating() || !data)
            return;
        auto changed = *data;
        auto range = changed.loop.value_or(std::pair{AnimationTick{}, changed.duration});
        if (end)
            range.second = playback.time();
        else
            range.first = playback.time();
        changed.loop = range;
        edit(UpdateRig{id, std::move(changed)});
    }
    void edit_events() {
        if (!animating() || !data) return;
        viewport.cancel_input();
        playback.pause();
        timer.stop();
        incoming.reset();
        const auto clip_id = id;
        const auto session = viewport.project_session();
        const auto& project = viewport.document();
        const EditContext context{project.id(), project.revision()};
        auto changed = *data;
        const auto playhead = playback.time();
        const auto watermark = project.animation_key_watermark(clip_id);
        QDialog dialog(&panel);
        dialog.setWindowTitle("Animation Events");
        QFormLayout form(&dialog);
        QComboBox event, type, boolean;
        QLineEdit name, tick, value;
        QLabel feedback;
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        auto* remove = buttons.addButton("Delete Event", QDialogButtonBox::DestructiveRole);
        event.setObjectName("events.event");
        name.setObjectName("events.name");
        tick.setObjectName("events.tick");
        type.setObjectName("events.type");
        value.setObjectName("events.value");
        boolean.setObjectName("events.boolean");
        event.addItem("New Event at Playhead");
        for (const auto& row : changed.events)
            event.addItem(QStringLiteral("%1 — %2 ticks").arg(QString::fromStdString(row.name)).arg(row.time));
        type.addItems({"None", "Boolean", "Number", "Text"});
        boolean.addItems({"False", "True"});
        form.addRow("&Event", &event);
        form.addRow("&Name", &name);
        form.addRow("&Time (ticks)", &tick);
        form.addRow("&Payload type", &type);
        form.addRow("&Value", &value);
        form.addRow("Boolean &value", &boolean);
        form.addRow(&feedback);
        form.addRow(&buttons);
        const auto update_payload = [&] {
            value.setEnabled(type.currentIndex() >= 2);
            boolean.setEnabled(type.currentIndex() == 1);
        };
        const auto display = [&] {
            const auto index = event.currentIndex();
            remove->setEnabled(index > 0);
            const auto row = index > 0 ? changed.events[static_cast<std::size_t>(index - 1)]
                                      : AnimationEvent{0, playhead, {}, {}};
            name.setText(QString::fromStdString(row.name));
            tick.setText(QString::number(row.time));
            type.setCurrentIndex(static_cast<int>(row.payload.index()));
            value.clear();
            if (const auto* text = std::get_if<std::string>(&row.payload)) value.setText(QString::fromStdString(*text));
            if (const auto* number = std::get_if<double>(&row.payload)) value.setText(QString::number(*number, 'g', 17));
            const auto* flag = std::get_if<bool>(&row.payload);
            boolean.setCurrentIndex(flag && *flag ? 1 : 0);
            feedback.clear();
            update_payload();
        };
        QObject::connect(&type, &QComboBox::currentIndexChanged, &dialog, update_payload);
        QObject::connect(&event, &QComboBox::currentIndexChanged, &dialog, display);
        QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QObject::connect(remove, &QPushButton::clicked, &dialog, [&] {
            if (const auto index = event.currentIndex(); index > 0) {
                changed.events.erase(changed.events.begin() + index - 1);
                dialog.accept();
            }
        });
        QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            const auto index = event.currentIndex();
            bool valid_tick = false;
            const auto time = tick.text().toLongLong(&valid_tick);
            if (name.text().trimmed().isEmpty() || !valid_tick || time < 0 || time > changed.duration) {
                feedback.setText("Enter a name and a time within the active clip.");
                return;
            }
            if (index == 0 && watermark == std::numeric_limits<std::uint64_t>::max()) {
                feedback.setText("The clip has no remaining event identities.");
                return;
            }
            AnimationEvent row{index > 0 ? changed.events[static_cast<std::size_t>(index - 1)].id : watermark + 1,
                               time, name.text().trimmed().toStdString(), {}};
            switch (type.currentIndex()) {
            case 1: row.payload = boolean.currentIndex() == 1; break;
            case 2: {
                bool valid_number = false;
                const auto number = value.text().toDouble(&valid_number);
                if (!valid_number || !std::isfinite(number)) {
                    feedback.setText("Enter a finite numeric payload.");
                    return;
                }
                row.payload = number;
                break;
            }
            case 3: row.payload = value.text().toStdString(); break;
            default: break;
            }
            if (index > 0) changed.events[static_cast<std::size_t>(index - 1)] = std::move(row);
            else changed.events.push_back(std::move(row));
            std::ranges::sort(changed.events, {}, [](const auto& entry) { return std::pair{entry.time, entry.id}; });
            dialog.accept();
        });
        display();
        if (dialog.exec() != QDialog::Accepted) return;
        const auto& current = viewport.document();
        if (!animating() || id != clip_id || viewport.project_session() != session ||
            current.id() != context.document || current.revision() != context.revision ||
            playback.time() != playhead || !data) {
            status->setText("Animation event edit discarded because the active clip context changed.");
            return;
        }
        if (changed.events != data->events) edit(UpdateRig{clip_id, std::move(changed)});
    }
    void key_edit(AnimationKey key) {
        const auto index = channel_index();
        if (!animating() || !data || index < 0)
            return;
        const auto& track = data->tracks[static_cast<std::size_t>(index)];
        edit(EditAnimationKeys{id, {{track.target, track.channel, key.id, std::move(key)}}});
    }
    void insert() {
        if (!animating() || !data || channel_index() < 0)
            return;
        const auto& track = data->tracks[static_cast<std::size_t>(channel_index())];
        if (track.channel == AnimationChannel::attachment)
            return;
        const auto next = viewport.document().animation_key_watermark(id);
        if (next == std::numeric_limits<std::uint64_t>::max())
            return;
        const auto existing = std::ranges::find(track.keys, playback.time(), &AnimationKey::time);
        const auto start = sample_animation_number(track, playback.time()).value_or(0);
        bool accepted = false;
        const auto value =
            QInputDialog::getDouble(&panel, "Animation Key", "Value", start, -1e10, 1e10, 5, &accepted);
        if (!accepted)
            return;
        const bool discrete =
            track.channel == AnimationChannel::draw_order || track.channel == AnimationChannel::ik_bend ||
            track.channel == AnimationChannel::physics_reset ||
            (track.channel >= AnimationChannel::sequence_index && track.channel <= AnimationChannel::sequence_mode);
        auto key = existing == track.keys.end()
                       ? AnimationKey{next + 1, playback.time(), value,
                                      discrete ? Interpolation::stepped : Interpolation::linear}
                       : *existing;
        key.value = value;
        key_edit(std::move(key));
    }
    bool key_pending(std::span<const AnimationPreviewValue> only = {}) {
        if (!animating() || !data || pending.empty())
            return false;
        EditAnimationKeys edits{id, {}};
        auto watermark = viewport.document().animation_key_watermark(id);
        if (pending.size() > std::numeric_limits<std::uint64_t>::max() - watermark)
            return false;
        for (const auto& [target, value] : pending) {
            const auto [bone, channel] = target;
            if (!only.empty() && !std::ranges::any_of(only, [&](const auto& entry) {
                    return entry.target == bone && entry.channel == channel;
                })) continue;
            const auto track = std::ranges::find_if(
                data->tracks, [&](const auto& row) { return row.target == bone && row.channel == channel; });
            const auto existing = track == data->tracks.end() ? nullptr : [&]() -> const AnimationKey* {
                const auto key = std::ranges::find(track->keys, playback.time(), &AnimationKey::time);
                return key == track->keys.end() ? nullptr : &*key;
            }();
            auto key = existing ? *existing : AnimationKey{++watermark, playback.time(), value};
            key.value = value;
            if (channel == AnimationChannel::ik_bend || channel == AnimationChannel::draw_order ||
                channel == AnimationChannel::attachment || channel == AnimationChannel::physics_reset ||
                (channel >= AnimationChannel::sequence_index && channel <= AnimationChannel::sequence_mode))
                key.interpolation = Interpolation::stepped;
            if (channel == AnimationChannel::control_value) {
                const auto record = viewport.document().object(bone);
                if (const auto control = record ? std::get_if<ControlDefinition>(&record->rig) : nullptr;
                    control && control->kind != ControlValueKind::scalar)
                    key.interpolation = Interpolation::stepped;
            }
            edits.edits.push_back({bone, channel, key.id, std::move(key)});
        }
        auto& project = viewport.document();
        const auto result = project.execute(edits, {project.id(), project.revision()});
        if (!result) {
            status->setText(QString::fromStdString(result.error().detail));
            return false;
        }
        if (only.empty()) pending.clear();
        else for (const auto& value : only) pending.erase({value.target, value.channel});
        viewport.clear_animation_edits();
        panel.refresh();
        return true;
    }
    bool bone_edit(std::span<const ViewportScene::BoneTransformEdit> edits) {
        if (!animating() || !data) return false;
        std::map<std::pair<ObjectId, AnimationChannel>, double> staged;
        for (const auto& [bone, setup, original, value] : edits) {
            if (value.translation != original.translation) {
                staged[{bone, AnimationChannel::translation_x}] = value.translation.x - setup.translation.x;
                staged[{bone, AnimationChannel::translation_y}] = value.translation.y - setup.translation.y;
            }
            if (value.linear == original.linear) continue;
            const auto inverse = setup.linear.inverse();
            const auto components = inverse ? editable_linear_transform(*inverse * value.linear) : std::nullopt;
            if (!components) {
                status->setText("Cannot key a singular bone transform");
                return false;
            }
            auto angle = components->rotation;
            const auto rotation = std::ranges::find_if(data->tracks, [&](const auto& track) {
                return track.target == bone && track.channel == AnimationChannel::rotation;
            });
            if (rotation != data->tracks.end()) {
                const auto previous = sample_animation_number(*rotation, playback.time()).value_or(0);
                const auto turn = 2 * std::numbers::pi;
                angle += std::round((previous - angle) / turn) * turn;
            }
            staged[{bone, AnimationChannel::rotation}] = angle;
            staged[{bone, AnimationChannel::scale_x}] = components->scale.x;
            staged[{bone, AnimationChannel::scale_y}] = components->scale.y;
            staged[{bone, AnimationChannel::shear_x}] = components->shear;
            staged[{bone, AnimationChannel::shear_y}] = 0;
        }
        if (pending_time != playback.time()) pending.clear();
        pending_time = playback.time();
        for (const auto& [key, value] : staged) pending.insert_or_assign(key, value);
        if (auto_key) key_pending();
        else draw();
        return true;
    }
    void key_scope(int scope) {
        if (!animating() || !data)
            return;
        auto watermark = viewport.document().animation_key_watermark(id);
        EditAnimationKeys batch{id, {}};
        for (int shown = 0; shown < channels->count(); ++shown) {
            if (scope == 0 && shown != channels->currentIndex())
                continue;
            const auto index = static_cast<std::size_t>(channels->itemData(shown).toInt());
            const auto& track = data->tracks[index];
            if (track.channel == AnimationChannel::physics_reset) continue;
            if (scope == 1 && std::ranges::find(viewport.selected_objects(), track.target) == viewport.selected_objects().end())
                continue;
            const auto existing = std::ranges::find(track.keys, playback.time(), &AnimationKey::time);
            if (existing != track.keys.end())
                continue;
            if (watermark == std::numeric_limits<std::uint64_t>::max())
                return;
            const auto channel = static_cast<unsigned>(track.channel);
            const auto record = viewport.document().object(track.target);
            if (!record)
                continue;
            AnimationKey key{++watermark, playback.time()};
            if (track.channel == AnimationChannel::attachment) {
                const auto next =
                    std::ranges::upper_bound(track.keys, playback.time(), {}, &AnimationKey::time);
                key.interpolation = Interpolation::stepped;
                key.value =
                    next != track.keys.begin()
                        ? std::prev(next)->value
                        : std::variant<double, std::string>{std::get<SlotDefinition>(record->rig).key};
            } else {
                double neutral = channel == 3 || channel == 4 ? 1.0 : 0.0;
                if (const auto slot = std::get_if<SlotDefinition>(&record->rig)) {
                    neutral = channel <= 10 ? slot->tint[channel - 7] : slot->order;
                    if (track.channel == AnimationChannel::draw_order)
                        key.interpolation = Interpolation::stepped;
                }
                if (const auto constraint = std::get_if<ConstraintDefinition>(&record->rig)) {
                    if (track.channel == AnimationChannel::constraint_mix)
                        neutral = constraint->mix;
                    else if (track.channel == AnimationChannel::ik_bend) {
                        neutral = constraint->bend;
                        key.interpolation = Interpolation::stepped;
                    } else if (track.channel == AnimationChannel::constraint_x)
                        neutral = constraint->position.x;
                    else if (track.channel == AnimationChannel::constraint_y)
                        neutral = constraint->position.y;
                    else if (track.channel == AnimationChannel::path_position)
                        neutral = constraint->path_position;
                    else if (track.channel == AnimationChannel::path_spacing)
                        neutral = constraint->path_spacing;
                    else if (track.channel == AnimationChannel::path_rotation_mix)
                        neutral = constraint->path_rotation_mix;
                    else if (track.channel == AnimationChannel::physics_inertia)
                        neutral = constraint->physics_inertia;
                    else if (track.channel == AnimationChannel::physics_damping)
                        neutral = constraint->physics_damping;
                    else if (track.channel == AnimationChannel::physics_strength)
                        neutral = constraint->physics_strength;
                    else if (track.channel == AnimationChannel::physics_force_x)
                        neutral = constraint->physics_force.x;
                    else if (track.channel == AnimationChannel::physics_force_y)
                        neutral = constraint->physics_force.y;
                    else
                        neutral =
                            constraint->influences[channel - static_cast<unsigned>(
                                                                 AnimationChannel::constraint_translation)];
                }
                if (const auto ffd = std::get_if<FfdVertexDefinition>(&record->rig))
                    neutral = track.channel == AnimationChannel::ffd_x ? ffd->offset.x : ffd->offset.y;
                if (const auto warp = std::get_if<WarpDefinition>(&record->rig))
                    neutral = warp->strength;
                if (const auto point = std::get_if<WarpPointDefinition>(&record->rig))
                    neutral = track.channel == AnimationChannel::warp_point_x ? point->offset.x : point->offset.y;
                if (const auto binding = std::get_if<StackStrengthDefinition>(&record->rig)) {
                    const auto parent = viewport.document().object(record->parent);
                    if (const auto mesh = parent ? std::get_if<MeshDefinition>(&parent->rig) : nullptr) {
                        const auto operation = std::ranges::find(mesh->stack, binding->operation, &DeformerOperation::id);
                        if (operation != mesh->stack.end())
                            neutral = operation->strength;
                    }
                }
                if (const auto control = std::get_if<ControlDefinition>(&record->rig)) {
                    neutral = control->value;
                    if (control->kind != ControlValueKind::scalar)
                        key.interpolation = Interpolation::stepped;
                }
                if (const auto sequence = image_sequence(record->rig);
                    sequence && track.channel >= AnimationChannel::sequence_index && track.channel <= AnimationChannel::sequence_mode) {
                    neutral = track.channel == AnimationChannel::sequence_index ? sequence->index :
                        track.channel == AnimationChannel::sequence_rate ? sequence->rate :
                        static_cast<double>(sequence->mode);
                    key.interpolation = Interpolation::stepped;
                }
                const auto changed = pending.find({track.target, track.channel});
                key.value = changed == pending.end()
                                ? sample_animation_number(track, playback.time()).value_or(neutral)
                                : std::get<double>(changed->second);
            }
            batch.edits.push_back({track.target, track.channel, key.id, std::move(key)});
        }
        if (!batch.edits.empty())
            edit(std::move(batch));
    }
    void create() {
        auto selected = viewport.document().object(viewport.selected_object());
        while (selected && !std::holds_alternative<SkeletonDefinition>(selected->rig))
            selected = viewport.document().object(selected->parent);
        if (!selected)
            return;
        bool ok = false;
        const auto name =
            QInputDialog::getText(&panel, "Animation", "Name", QLineEdit::Normal, "Animation", &ok);
        if (!ok || name.isEmpty())
            return;
        const auto result = viewport.document().execute(
            CreateObject{name.toStdString(), {}, {}, {}, AnimationDefinition{selected->id, 48000, 24}});
        if (!result) {
            status->setText(QString::fromStdString(result.error().detail));
            return;
        }
        id = result->created_objects.front();
        panel.refresh();
        if (!animating())
            mode();
    }
    void track() {
        const auto node = viewport.document().object(viewport.selected_object());
        if (!animating() || !data || !node)
            return;
        auto changed = *data;
        QStringList names;
        std::vector<AnimationChannel> properties;
        for (unsigned i = 0; i < static_cast<unsigned>(AnimationChannel::physics_reset); ++i) {
            const auto property = static_cast<AnimationChannel>(i);
            if (animation_target_matches(property, node->rig)) {
                names.push_back(QString::fromLatin1(animation_channel_info(property).label));
                properties.push_back(property);
            }
        }
        if (properties.empty())
            return;
        bool ok = false;
        const auto label = QInputDialog::getItem(&panel, "Animation Track", "Property", names, 0, false, &ok);
        if (!ok)
            return;
        changed.tracks.push_back({node->id, properties[static_cast<std::size_t>(names.indexOf(label))], {}});
        edit(UpdateRig{id, std::move(changed)});
    }
    const AnimationTrack* active_track() const {
        const int current = channel_index();
        return data && current >= 0 ? &data->tracks[static_cast<std::size_t>(current)] : nullptr;
    }
    const std::set<std::uint64_t>& selection() const {
        return selected_keys;
    }
    void drag(AnimationKey key, const std::set<std::uint64_t>& selected, bool graph) {
        const auto* track = active_track();
        if (!animating() || !track)
            return;
        const auto original = std::ranges::find(track->keys, key.id, &AnimationKey::id);
        if (original == track->keys.end())
            return;
        if (snap && key.time != original->time) {
            const auto frame = static_cast<double>(key.time) * data->frames_per_second / 48000;
            key.time = animation_time(std::round(frame), data->frames_per_second).value_or(key.time);
        }
        const auto delta = key.time - original->time;
        EditAnimationKeys edits{id, {}};
        const bool curve_only = graph && delta == 0;
        for (const auto& row : data->tracks)
            for (const auto& source : row.keys) {
                if (!selected.contains(source.id) || (curve_only && source.id != key.id))
                    continue;
                auto updated = source;
                updated.time += delta;
                if (graph && source.id == key.id) {
                    updated.value = key.value;
                    updated.handles = key.handles;
                }
                edits.edits.push_back({row.target, row.channel, source.id, std::move(updated)});
            }
        if (!edits.edits.empty())
            edit(std::move(edits));
    }
    void copy_keys() {
        if (!animating() || !data)
            return;
        const bool had_ffd = !clipboard_ffd_sources.empty();
        clipboard.clear();
        clipboard_pose = false;
        clipboard_ffd_sources.clear();
        clipboard_rig = data->rig;
        clipboard_session = viewport.project_session();
        clipboard_rig_revision = viewport.document().rig_revision(clipboard_rig);
        for (const auto& row : data->tracks)
            for (const auto& key : row.keys)
                if (selection().contains(key.id)) {
                    clipboard.push_back({row.target, row.channel, key.id, key});
                    if (row.channel == AnimationChannel::ffd_x || row.channel == AnimationChannel::ffd_y)
                        if (const auto source = ffd_key_source(row.target))
                            clipboard_ffd_sources.try_emplace(row.target, *source);
                }
        std::ranges::stable_sort(clipboard, {}, [](const auto& item) { return item.value->time; });
        if (had_ffd || !clipboard_ffd_sources.empty()) draw();
    }
    void paste_keys(bool hold = false) {
        if (!animating() || !data || clipboard.empty())
            return;
        const auto reject = [this] { status->setText(QStringLiteral("The copied keys do not fit the current animation or FFD bindings.")); };
        if (clipboard_session != viewport.project_session()) return reject();
        if (clipboard_pose && clipboard_rig == data->rig && (!master_clip_context() || !pending.empty() ||
            clipboard_rig_revision != viewport.document().rig_revision(clipboard_rig))) return reject();
        const bool cross_rig = clipboard_rig != data->rig;
        std::optional<std::map<ObjectId, ObjectId>> mapping;
        if (cross_rig) {
            mapping = confirm_bone_transfer();
            if (!mapping) return;
        }
        const auto actor = viewport.document().object(viewport.previewed_character());
        const auto* character = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
        const auto start = playback.time();
        const auto origin = clipboard.front().value->time;
        if (start < 0 || start > data->duration || origin < 0)
            return reject();
        for (const auto& item : clipboard) {
            const auto relative = item.value->time - origin;
            if (relative < 0 || relative > data->duration - start)
                return reject();
            if (item.channel == AnimationChannel::ffd_x || item.channel == AnimationChannel::ffd_y) {
                const auto captured = clipboard_ffd_sources.find(item.target);
                const auto current = ffd_key_source(item.target);
                if (clipboard_session != viewport.project_session() ||
                    (character && (character->external || character->skeleton != data->rig)) ||
                    captured == clipboard_ffd_sources.end() || !current || current->mesh != captured->second.mesh ||
                    current->vertex != captured->second.vertex || current->topology != captured->second.topology)
                    return reject();
            }
        }
        auto watermark = viewport.document().animation_key_watermark(id);
        if (clipboard.size() > std::numeric_limits<std::uint64_t>::max() - watermark)
            return;
        EditAnimationKeys edits{id, {}};
        for (auto item : clipboard) {
            if (mapping) item.target = mapping->at(item.target);
            item.id = ++watermark;
            item.value->id = item.id;
            item.value->time = start + (item.value->time - origin);
            if (hold) item.value->interpolation = Interpolation::stepped;
            edits.edits.push_back(std::move(item));
        }
        const auto write_revision = viewport.document().revision();
        const auto scope = clipboard_ffd_sources.empty() ? QString{} :
            QStringLiteral("Deform key target · %1").arg(viewport.ffd_rig_scope(data->rig));
        if (!scope.isEmpty()) status->setText(scope);
        edit(std::move(edits));
        if (!scope.isEmpty() && viewport.document().revision() != write_revision)
            status->setText(scope);
    }
    void delete_keys() {
        if (!animating() || !data)
            return;
        EditAnimationKeys edits{id, {}};
        for (const auto& row : data->tracks)
            for (const auto& key : row.keys)
                if (selection().contains(key.id))
                    edits.edits.push_back({row.target, row.channel, key.id, {}});
        if (!edits.edits.empty())
            edit(std::move(edits));
    }
    EditAnimationKeys selected_timing_edits() const {
        EditAnimationKeys edits{id, {}};
        if (!animating() || !data) return edits;
        for (const auto& track : data->tracks)
            for (const auto& key : track.keys)
                if (selected_keys.contains(key.id)) edits.edits.push_back({track.target, track.channel, key.id, key});
        return edits;
    }
    void offset_key_times() {
        auto edits = selected_timing_edits();
        if (edits.edits.empty()) return;
        const auto session = viewport.project_session();
        const auto stamp = viewport.document().revision();
        const auto keys = selected_keys;
        bool ok = false;
        const int frames = QInputDialog::getInt(&panel, "Offset Selected Key Times", "Frames", 0, -1000000, 1000000, 1, &ok);
        if (!ok || frames == 0) return;
        if (!animating() || !data || viewport.project_session() != session || viewport.document().revision() != stamp ||
            id != edits.clip || selected_keys != keys) {
            status->setText("The selection or animation changed. No keys were moved.");
            return;
        }
        const auto magnitude = animation_time(std::abs(frames), data->frames_per_second);
        if (!magnitude) return;
        for (auto& entry : edits.edits) {
            auto& time = entry.value->time;
            if (*magnitude > (frames < 0 ? time : data->duration - time)) {
                status->setText("Offset keys would move outside the animation. No keys were moved.");
                return;
            }
            time += frames < 0 ? -*magnitude : *magnitude;
        }
        edit(std::move(edits));
    }
    void reverse_key_times() {
        auto edits = selected_timing_edits();
        if (edits.edits.size() < 2) return;
        const auto bounds = std::ranges::minmax_element(edits.edits, {}, [](const auto& entry) {
            return entry.value->time;
        });
        const auto first = bounds.min->value->time;
        const auto last = bounds.max->value->time;
        for (auto& entry : edits.edits)
            entry.value->time = first + (last - entry.value->time);
        edit(std::move(edits));
    }
    void scale_key_times() {
        if (!animating() || !data || selection().empty()) return;
        const auto session = viewport.project_session();
        const auto captured_revision = viewport.document().revision();
        const auto clip = id;
        const auto keys = selection();
        auto edits = selected_timing_edits();
        if (edits.edits.size() < 2) return;
        const auto anchor = std::ranges::min_element(edits.edits, {}, [](const auto& entry) {
            return entry.value->time;
        })->value->time;

        bool ok = false;
        const auto factor = QInputDialog::getDouble(&panel, "Scale Selected Key Times",
            "Factor from the earliest selected key", 1, 0.01, 10, 3, &ok);
        if (!ok) return;
        if (!animating() || !data || viewport.project_session() != session || viewport.document().revision() != captured_revision ||
            id != clip || selection() != keys) {
            status->setText("The selection or animation changed. No keys were moved.");
            return;
        }
        // The dialog uses thousandths. Split the product to avoid overflowing a signed tick.
        constexpr AnimationTick precision = 1000;
        const auto units = static_cast<AnimationTick>(std::llround(factor * precision));
        const auto limit = data->duration - anchor;
        for (auto& entry : edits.edits) {
            const auto delta = entry.value->time - anchor;
            const auto whole = delta / precision;
            const auto fraction = ((delta % precision) * units + precision / 2) / precision;
            if (fraction > limit || whole > (limit - fraction) / units) {
                status->setText("Scaled keys would move outside the animation. No keys were moved.");
                return;
            }
            entry.value->time = anchor + whole * units + fraction;
        }
        edit(std::move(edits));
    }
    void duration() {
        if (!animating() || !data)
            return;
        bool ok = false;
        const auto seconds =
            QInputDialog::getDouble(&panel, "Clip Duration", "Seconds",
                                    static_cast<double>(data->duration) / 48000, 0, 360000, 4, &ok);
        if (!ok)
            return;
        auto changed = *data;
        changed.duration = std::llround(seconds * 48000);
        if (changed.loop && changed.loop->second > changed.duration)
            changed.loop.reset();
        edit(UpdateRig{id, std::move(changed)});
    }
    void remove_track() {
        if (!animating() || !active_track())
            return;
        auto changed = *data;
        changed.tracks.erase(changed.tracks.begin() + channel_index());
        edit(UpdateRig{id, std::move(changed)});
    }
    void change_curve() {
        if (!animating() || !data || selected_keys.empty()) return;
        const auto session = viewport.project_session();
        const auto stamp = viewport.document().revision();
        const auto clip = id;
        const auto selected = selected_keys;
        EditAnimationKeys edits{clip, {}};
        bool stepped_only = false;
        for (const auto& track : data->tracks) {
            for (const auto& key : track.keys) {
                if (!selected.contains(key.id)) continue;
                edits.edits.push_back({track.target, track.channel, key.id, key});
                const auto record = viewport.document().object(track.target);
                const auto* control = record ? std::get_if<ControlDefinition>(&record->rig) : nullptr;
                stepped_only |= track.channel == AnimationChannel::attachment ||
                    track.channel == AnimationChannel::draw_order || track.channel == AnimationChannel::ik_bend ||
                    (track.channel == AnimationChannel::control_value && control &&
                     control->kind != ControlValueKind::scalar);
            }
        }
        if (edits.edits.empty()) return;
        const auto initial = *edits.edits.front().value;
        QDialog dialog(&panel);
        dialog.setWindowTitle("Edit Selected Key Interpolation");
        dialog.setObjectName("animation.interpolation.dialog");
        QFormLayout form(&dialog);
        QLabel count(QStringLiteral("%1 selected keys").arg(edits.edits.size()), &dialog);
        form.addRow(&count);
        QComboBox mode(&dialog);
        mode.setObjectName("animation.interpolation.mode");
        mode.setAccessibleName("Interpolation");
        mode.addItem("Stepped");
        if (!stepped_only) mode.addItems({"Linear", "Bézier"});
        mode.setCurrentIndex(stepped_only ? 0 : static_cast<int>(initial.interpolation));
        form.addRow("Interpolation", &mode);
        constexpr std::array labels{"First time", "First value", "Second time", "Second value"};
        std::array<QDoubleSpinBox*, 4> handles{};
        for (std::size_t index = 0; index < handles.size(); ++index) {
            auto* field = new QDoubleSpinBox(&dialog);
            handles[index] = field;
            field->setObjectName(QStringLiteral("animation.interpolation.handle.%1").arg(index));
            field->setAccessibleName(QString::fromLatin1(labels[index]));
            field->setDecimals(6);
            field->setRange(index % 2 ? -16.0 : 0.0, index % 2 ? 16.0 : 1.0);
            field->setValue(initial.handles[index]);
            form.addRow(QString::fromLatin1(labels[index]), field);
        }
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        QLabel error(&dialog);
        error.setWordWrap(true);
        form.addRow(&error);
        form.addRow(&buttons);
        const auto refresh_fields = [&] {
            const bool bezier = mode.currentIndex() == static_cast<int>(Interpolation::bezier);
            for (auto* field : handles) field->setEnabled(bezier);
            const bool valid = !bezier || handles[0]->value() <= handles[2]->value();
            buttons.button(QDialogButtonBox::Ok)->setEnabled(valid);
            error.setText(valid ? QString{} : QStringLiteral("First handle time must not exceed second handle time."));
        };
        QObject::connect(&mode, &QComboBox::currentIndexChanged, &dialog, refresh_fields);
        for (auto* field : handles) QObject::connect(field, &QDoubleSpinBox::valueChanged, &dialog, refresh_fields);
        QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        refresh_fields();
        if (dialog.exec() != QDialog::Accepted) return;
        if (!animating() || viewport.project_session() != session || viewport.document().revision() != stamp ||
            id != clip || selected_keys != selected) {
            status->setText("The selection or animation changed. No keys were edited.");
            return;
        }
        for (auto& entry : edits.edits) {
            entry.value->interpolation = static_cast<Interpolation>(mode.currentIndex());
            if (entry.value->interpolation == Interpolation::bezier)
                for (std::size_t index = 0; index < handles.size(); ++index)
                    entry.value->handles[index] = handles[index]->value();
        }
        edit(std::move(edits));
    }
};

AnimationPanel::AnimationPanel(QMainWindow& owner, Viewport& viewport, input::ActionRegistry& registry)
    : QDockWidget("Animation", &owner), state_(std::make_unique<State>(*this, viewport, registry)) {
    auto& s = *state_;
    viewport.set_animation_edit([&s](std::span<const ViewportScene::BoneTransformEdit> edits) {
        return s.bone_edit(edits);
    });
    auto* panel = new QWidget(this);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(5);
    auto* tracks = new QHBoxLayout;
    auto* transport = new QHBoxLayout;
    layout->addLayout(tracks);
    layout->addLayout(transport);
    s.clips = new QComboBox(panel);
    s.channels = new QComboBox(panel);
    s.filter = new QLineEdit(panel);
    s.filter->setPlaceholderText(QStringLiteral("Filter tracks"));
    s.selected_only = new QCheckBox("Selected", panel);
    s.animated_only = new QCheckBox("Animated", panel);
    auto* channel_tree = new DopesheetChannels(panel);
    s.hierarchy = channel_tree;
    s.hierarchy->setAccessibleName("Animation channels");
    s.hierarchy->setHeaderHidden(true);
    s.hierarchy->setFrameShape(QFrame::NoFrame);
    s.hierarchy->setUniformRowHeights(true);
    s.hierarchy->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    s.hierarchy->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    s.hierarchy->setSelectionMode(QAbstractItemView::ExtendedSelection);
    s.status = new QLabel(panel);
    s.status->setTextFormat(Qt::PlainText);
    s.clips->setAccessibleName("Animation clip");
    s.channels->setAccessibleName("Animation track");
    s.filter->setAccessibleName("Filter animation tracks");
    s.filter->setMinimumWidth(s.filter->fontMetrics().horizontalAdvance("Filter tracks") + 24);
    s.status->setWordWrap(true);
    auto* clip_label = new QLabel("Clip", panel);
    clip_label->setBuddy(s.clips);
    auto* track_label = new QLabel("Track", panel);
    track_label->setBuddy(s.channels);
    tracks->addWidget(clip_label);
    tracks->addWidget(s.clips, 1);
    tracks->addWidget(track_label);
    tracks->addWidget(s.channels, 2);
    tracks->addWidget(s.filter, 1);
    tracks->addWidget(s.selected_only);
    tracks->addWidget(s.animated_only);
    auto* tabs = new QTabWidget(panel);
    s.dope_scroll = new QScrollArea(tabs);
    s.dope_scroll->setWidgetResizable(true);
    s.timeline = new AnimationCanvas(false, s.dope_scroll, s.selected_keys);
    s.timeline->choose_lane = [&s](int channel) {
        if (!s.data || channel < 0) return;
        const auto index = s.channels->itemData(channel).toInt();
        s.selected_tracks = {State::track_id(s.data->tracks[static_cast<std::size_t>(index)])};
        s.channels->setCurrentIndex(channel);
        s.refresh_channels();
        s.draw();
    };
    auto* sheet = new QWidget(s.dope_scroll);
    auto* sheet_layout = new QHBoxLayout(sheet);
    sheet_layout->setContentsMargins(0, 0, 0, 0);
    sheet_layout->setSpacing(1);
    auto* channel_pane = new QWidget(sheet);
    auto* channel_column = new QVBoxLayout(channel_pane);
    channel_column->setContentsMargins(0, 0, 0, 0);
    channel_column->setSpacing(0);
    auto* channel_header = new QLabel("Channels", channel_pane);
    channel_header->setMargin(4);
    channel_header->setFixedHeight(dopesheet_header_height);
    channel_header->setBuddy(s.hierarchy);
    channel_column->addWidget(channel_header);
    s.hierarchy->setMinimumWidth(162);
    s.hierarchy->setMaximumWidth(220);
    channel_column->addWidget(s.hierarchy, 1);
    sheet_layout->addWidget(channel_pane);
    sheet_layout->addWidget(s.timeline, 1);
    s.dope_scroll->setWidget(sheet);
    connect(s.hierarchy, &QTreeWidget::currentItemChanged, this, [&s, sheet](auto* item) {
        if (!item || !s.hierarchy->hasFocus() || !s.dope_scroll->isVisible()) return;
        const auto rect = s.hierarchy->visualItemRect(item);
        if (rect.isEmpty()) return;
        const auto point = s.hierarchy->viewport()->mapTo(sheet, rect.center());
        s.dope_scroll->ensureVisible(point.x(), point.y(), 0, dopesheet_row_height);
    });
    s.graph_page = new QWidget(tabs);
    auto* graph_layout = new QHBoxLayout(s.graph_page);
    graph_layout->setContentsMargins(0, 0, 0, 0);
    graph_layout->setSpacing(1);
    s.curve = new AnimationCanvas(true, s.graph_page, s.selected_keys);
    graph_layout->addWidget(s.curve, 1);
    tabs->addTab(s.dope_scroll, "Dopesheet");
    tabs->addTab(s.graph_page, "Graph");
    connect(tabs, &QTabWidget::currentChanged, this,
            [=, &s] {
        const bool graph = tabs->currentWidget() == s.graph_page;
        auto* destination = graph ? graph_layout : sheet_layout;
        destination->insertWidget(0, channel_pane);
        channel_pane->show();
        channel_tree->shared_scroll = !graph;
        channel_tree->setVerticalScrollBarPolicy(graph ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
        if (!graph) channel_tree->verticalScrollBar()->setValue(0);
        track_label->setVisible(graph);
        s.channels->setVisible(graph);
    });
    track_label->hide();
    s.channels->hide();
    layout->addWidget(tabs, 1);
    setWidget(panel);
    setObjectName("animation");
    owner.addDockWidget(Qt::BottomDockWidgetArea, this);
    hide();
    auto* menu = owner.menuBar()->addMenu("Animation");
    const auto add = [&](QString id, QString label, QString category, QString reference, auto fn,
                         std::optional<input::EditorMode> required_mode = {}) {
        registry.menu(*menu, {std::move(id), std::move(label), std::move(category), std::move(reference),
                              input::InputContext::global, false, false, [fn](input::Trigger) { fn(); }, {}, required_mode});
    };
    add("animation.mode", "Setup / Animate", "General", "Setup/Animate Mode", [&s] { s.mode(); });
    add("animation.auto_key", "Auto Key", "Animate Mode", "Auto Key", [&s] {
        if (s.animating()) {
            s.auto_key = !s.auto_key;
            s.draw();
        }
    }, input::EditorMode::animate);
    add("animation.key_edited", "Key Edited", "Keying", "Key Edited", [&s] { s.key_pending(); }, input::EditorMode::animate);
    registry.menu(*menu, {"animation.physics_reset", "Key Physics Reset", "Keying", "Key Physics Reset",
        input::InputContext::global, false, false, [&s](input::Trigger) {
            const AnimationPreviewValue value{s.viewport.selected_object(), AnimationChannel::physics_reset, 1};
            s.panel.stage_authoring_values(std::span{&value, 1}, true);
        }, [&s] {
            return s.panel.can_edit_inspector_channel(s.viewport.selected_object(), AnimationChannel::physics_reset);
        }, input::EditorMode::animate});
    add("animation.key_active", "Key Active", "Keying", "Key Active", [&s] { s.key_scope(0); });
    add("animation.key_selected", "Key Selected", "Keying", "Key Selected", [&s] { s.key_scope(1); });
    add("animation.key_shown", "Key Shown", "Keying", "Key Shown", [&s] { s.key_scope(2); });
    add("animation.create", "New Animation…", "New", "New Animation", [&s] { s.create(); });
    registry.menu(*menu, {"animation.events", "Animation Events…", {}, {}, input::InputContext::global,
        false, false, [&s](input::Trigger) { s.edit_events(); }, [&s] { return s.data.has_value(); },
        input::EditorMode::animate});
    add("animation.audio_import", "Import Audio Reference…", {}, {}, [&s] { s.import_audio(); });
    add("animation.audio_offset", "Audio Timing…", {}, {}, [&s] { s.offset_audio(); });
    add("animation.audio_remove", "Remove Audio Reference", {}, {}, [&s] { s.set_audio_reference({}, 0); });
    add("animation.audio_export", "Export Timeline Audio…", {}, {}, [&s] { s.export_audio(); });
    add("animation.track", "New Bone Track…", {}, {}, [&s] { s.track(); });
    add("animation.key", "Insert or Update Key…", {}, {}, [&s] { s.insert(); });
    add("animation.curve", "Edit Interpolation…", {}, {}, [&s] { s.change_curve(); });
    add("animation.duplicate_keys", "Duplicate Keys at Playhead", {}, {}, [&s] {
        s.copy_keys();
        s.paste_keys();
    });
    add("animation.copy_bone_pose", "Copy Selected Bone Pose", {}, {}, [&s] { s.copy_bone_pose(); }, input::EditorMode::animate);
    add("animation.copy_keys", "Copy Keys", {}, {}, [&s] { s.copy_keys(); });
    add("animation.paste_keys", "Paste Keys at Playhead", {}, {}, [&s] { s.paste_keys(); });
    add("animation.delete_keys", "Delete Selected Keys", {}, {}, [&s] { s.delete_keys(); });
    add("animation.offset_time", "Offset Selected Key Times…", {}, {}, [&s] { s.offset_key_times(); }, input::EditorMode::animate);
    add("animation.reverse_time", "Reverse Selected Key Times", {}, {}, [&s] { s.reverse_key_times(); }, input::EditorMode::animate);
    add("animation.paste_hold", "Paste Keys at Playhead as Stepped", {}, {}, [&s] { s.paste_keys(true); }, input::EditorMode::animate);
    add("animation.scale_time", "Scale Selected Key Times…", {}, {}, [&s] { s.scale_key_times(); });
    add("animation.snap", "Toggle Frame Snapping", {}, {}, [&s] { s.snap = !s.snap; });
    add("animation.duration", "Set Duration…", {}, {}, [&s] { s.duration(); });
    add("animation.remove_track", "Remove Track", {}, {}, [&s] { s.remove_track(); });
    add("animation.play_forward", "Play Forward", "Playback", "Play Forward", [&s] {
        if (s.animating())
            s.play(false);
    });
    add("animation.play_reverse", "Play Backward", "Playback", "Play Backward", [&s] {
        if (s.animating())
            s.play(true);
    });
    registry.menu(*menu, {"animation.ghosting", "Ghost Skeleton Poses", "Ghosting", "Ghosting",
        input::InputContext::global, false, false, [&s](input::Trigger) {
            s.ghosting = !s.ghosting;
            s.viewport.ghosting(s.ghosting);
        }, {}, input::EditorMode::animate});
    add("animation.ghost_options", "Ghost Skeleton Options…", {}, {}, [&s] {
        QDialog dialog(&s.panel);
        dialog.setWindowTitle("Ghost Skeleton Options");
        QFormLayout form(&dialog);
        const auto spin = [&](const char* name, const char* label, int minimum, int maximum, int value) {
            auto* field = new QSpinBox(&dialog);
            field->setObjectName(QString::fromLatin1(name));
            field->setAccessibleName(QString::fromLatin1(label));
            field->setRange(minimum, maximum);
            field->setValue(value);
            form.addRow(QString::fromLatin1(label), field);
            return field;
        };
        auto* previous = spin("ghost.previous", "Previous poses", 0, 4, s.ghost_options.previous);
        auto* next = spin("ghost.next", "Next poses", 0, 4, s.ghost_options.next);
        auto* spacing = spin("ghost.spacing", "Spacing (frames)", 1, 24, s.ghost_options.spacing);
        auto* opacity = spin("ghost.opacity", "Opacity (%)", 10, 100, s.ghost_options.opacity);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form.addRow(&buttons);
        QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        s.ghost_options = {previous->value(), next->value(), spacing->value(), opacity->value()};
        s.viewport.configure_ghosts(s.ghost_options);
    }, input::EditorMode::animate);
    add("animation.mix_preview", "Preview Animation Mix…", {}, {}, [&s] { s.preview_mix(); }, input::EditorMode::animate);
    add("animation.transition", "Crossfade to Clip…", {}, {}, [&s] { s.crossfade(); });
    add("animation.loop_start", "Set Loop Start", "Dopesheet", "Set Loop Start",
        [&s] { s.set_loop_marker(false); });
    add("animation.loop_end", "Set Loop End", "Dopesheet", "Set Loop End", [&s] { s.set_loop_marker(true); });
    add("animation.repeat", "Repeat", "Playback", "Repeat", [&s] {
        if (s.animating()) {
            s.looping = !s.looping;
            s.playback.repeat(s.looping);
            if (s.repeat_button) s.repeat_button->setChecked(s.looping);
        }
    });
    add("animation.stop", "Stop", "Playback", "Stop", [&s] {
        s.timer.stop();
        s.stop_audio();
        s.change_playhead([&] { s.playback.stop(); });
        s.incoming.reset();
        s.draw();
    });
    add("animation.next_clip", "Next Animation", "Animate Mode", "Next Animation", [&s] {
        if (s.animating() && s.clips->count())
            s.clips->setCurrentIndex((s.clips->currentIndex() + 1) % s.clips->count());
    });
    add("animation.previous_clip", "Previous Animation", "Animate Mode", "Previous Animation", [&s] {
        if (s.animating() && s.clips->count())
            s.clips->setCurrentIndex((s.clips->currentIndex() + s.clips->count() - 1) % s.clips->count());
    });
    add("animation.first_key", "First Key", "Playback", "First Key", [&s] {
        if (s.animating() && s.compiled && !s.compiled->key_times().empty()) {
            s.seek(s.compiled->key_times().front());
            s.draw();
        }
    });
    add("animation.last_key", "Last Key", "Playback", "Last Key", [&s] {
        if (s.animating() && s.compiled && !s.compiled->key_times().empty()) {
            s.seek(s.compiled->key_times().back());
            s.draw();
        }
    });
    add("animation.next_key", "Next Key", "Playback", "Next Key", [&s] {
        if (s.animating()) {
            s.change_playhead([&] { s.playback.step_key(true); });
            s.draw();
        }
    });
    add("animation.previous_key", "Previous Key", "Playback", "Previous Key", [&s] {
        if (s.animating()) {
            s.change_playhead([&] { s.playback.step_key(false); });
            s.draw();
        }
    });
    add("animation.next_frame", "Next Frame", "Playback", "Next Frame", [&s] {
        if (s.animating()) {
            s.change_playhead([&] { s.playback.step_frames(1); });
            s.draw();
        }
    });
    add("animation.previous_frame", "Previous Frame", "Playback", "Previous Frame", [&s] {
        if (s.animating()) {
            s.change_playhead([&] { s.playback.step_frames(-1); });
            s.draw();
        }
    });
    add("animation.forward_10", "Next Frame (10)", "Playback", "Next Frame (10)", [&s] {
        if (s.animating()) {
            s.change_playhead([&] { s.playback.step_frames(10); });
            s.draw();
        }
    });
    add("animation.back_10", "Previous Frame (10)", "Playback", "Previous Frame (10)", [&s] {
        if (s.animating()) {
            s.change_playhead([&] { s.playback.step_frames(-10); });
            s.draw();
        }
    });
    add("animation.show_dopesheet", "Dopesheet", "Views", "Dopesheet View", [this, tabs] {
        show();
        tabs->setCurrentIndex(0);
    });
    add("animation.show_graph", "Graph", "Views", "Graph View", [this, tabs] {
        show();
        tabs->setCurrentIndex(1);
    });
    add("animation.show_timeline", "Timeline", "Views", "Timeline View", [this, tabs] {
        show();
        tabs->setCurrentIndex(0);
    });
    for (const auto context : {input::InputContext::dopesheet, input::InputContext::graph}) {
        const auto group =
            context == input::InputContext::graph ? QStringLiteral("graph") : QStringLiteral("dopesheet");
        registry.add({"animation.cancel." + group, "Cancel Animation Edit", "Selection", "Deselect", context,
                      false, false, [&s](input::Trigger) {
                          const auto interacting = [](const AnimationCanvas& canvas) {
                              return canvas.preview || canvas.marquee || canvas.pan;
                          };
                          const bool active = interacting(*s.timeline) || interacting(*s.curve);
                          s.timeline->cancel_gesture();
                          s.curve->cancel_gesture();
                          if (!active) {
                              s.selected_tracks.clear();
                              s.selected_keys.clear();
                              const QSignalBlocker block(s.hierarchy);
                              s.hierarchy->clearSelection();
                              s.timeline->update();
                              s.curve->update();
                          }
                      }});
        registry.add({"animation.copy." + group, "Copy Animation Keys", "Selection", "Copy", context, false,
                      false, [&s](input::Trigger) { s.copy_keys(); }});
        registry.add({"animation.paste." + group, "Paste Animation Keys", "Selection", "Paste", context,
                      false, false, [&s](input::Trigger) { s.paste_keys(); }});
        registry.add({"animation.delete." + group, "Delete Animation Keys", "Selection", "Delete", context,
                      false, false, [&s](input::Trigger) { s.delete_keys(); }});
    }
    s.timeline->setObjectName("dynamo.dopesheet");
    s.curve->setObjectName("dynamo.graph");
    add("animation.expand_all", "Expand All Tracks", {}, {}, [&s] {
        s.collapsed.clear();
        s.refresh_channels();
        s.draw();
    });
    add("animation.collapse_all", "Collapse All Tracks", {}, {}, [&s] {
        if (s.data)
            s.collapsed.insert(s.data->rig);
        s.refresh_channels();
        s.draw();
    });
    const auto expansion = [&s](QTreeWidgetItem* item, bool expanded) {
        const ObjectId group{item->data(0, Qt::UserRole).toULongLong(),
                             item->data(0, Qt::UserRole + 1).toULongLong()};
        if (!group)
            return;
        if (expanded)
            s.collapsed.erase(group);
        else
            s.collapsed.insert(group);
        QTimer::singleShot(0, &s.panel, [&s] {
            s.refresh_channels();
            s.draw();
        });
    };
    connect(s.hierarchy, &QTreeWidget::itemExpanded, this,
            [expansion](auto* item) { expansion(item, true); });
    connect(s.hierarchy, &QTreeWidget::itemCollapsed, this,
            [expansion](auto* item) { expansion(item, false); });
    connect(s.hierarchy, &QTreeWidget::itemSelectionChanged, this, [&s] {
        if (!s.data) return;
        s.selected_tracks.clear();
        for (const auto* item : s.hierarchy->selectedItems()) {
            const auto index = item->data(0, Qt::UserRole + 2);
            if (index.isValid()) s.selected_tracks.insert(State::track_id(s.data->tracks[static_cast<std::size_t>(index.toInt())]));
        }
        if (const auto* primary = s.hierarchy->currentItem()) {
            const auto index = primary->data(0, Qt::UserRole + 2);
            if (index.isValid() && s.channels->findData(index) >= 0)
                s.channels->setCurrentIndex(s.channels->findData(index));
        }
    });
    for (auto* filter : {s.selected_only, s.animated_only})
        connect(filter, &QCheckBox::toggled, this, [&s] {
            s.refresh_channels();
            s.draw();
        });
    const auto button = [&](QString title, QString action) {
        auto* item = new QPushButton(title, panel);
        if (action == "animation.play_forward") item->setObjectName("dynamo.play");
        else item->setObjectName(action);
        transport->addWidget(item);
        connect(item, &QPushButton::clicked, this,
                [&registry, action, &s] {
                    static_cast<void>(registry.invoke(action));
                    if (s.repeat_button) s.repeat_button->setChecked(s.looping);
                });
        return item;
    };
    button("Prev Frame", "animation.previous_frame");
    button("Play", "animation.play_forward");
    button("Reverse", "animation.play_reverse");
    button("Stop", "animation.stop");
    button("Next Frame", "animation.next_frame");
    s.repeat_button = button("Loop", "animation.repeat");
    s.repeat_button->setCheckable(true);
    s.repeat_button->setChecked(s.looping);
    transport->addSpacing(8);
    transport->addWidget(s.status, 1);
    for (auto* canvas : {s.timeline, s.curve}) {
        canvas->seek = [&s](AnimationTick at) {
            s.seek(at);
            s.draw();
        };
        canvas->setFocusPolicy(Qt::ClickFocus);
        canvas->selection_changed = [&s] {
            s.timeline->update();
            s.curve->update();
        };
        canvas->edit = [&s](AnimationKey key, const std::set<std::uint64_t>& selected, bool graph) {
            s.drag(std::move(key), selected, graph);
        };
    }
    connect(s.filter, &QLineEdit::textChanged, this, [&s] {
        s.refresh_channels();
        s.draw();
    });
    connect(s.channels, &QComboBox::currentIndexChanged, this, [&s] { s.draw(); });
    connect(s.channels, &QComboBox::activated, this, [&s](int row) {
        if (!s.data || row < 0) return;
        const auto index = static_cast<std::size_t>(s.channels->itemData(row).toInt());
        s.selected_tracks = {State::track_id(s.data->tracks[index])};
        s.refresh_channels();
        s.draw();
    });
    connect(s.clips, &QComboBox::currentIndexChanged, this, [&s](int index) {
        if (index >= 0)
            s.choose(s.ids[static_cast<std::size_t>(index)]);
    });
    connect(&s.timer, &QTimer::timeout, this, [&s] {
        const auto ticks =
            static_cast<AnimationTick>(static_cast<long double>(s.clock.nsecsElapsed()) * 48000 / 1e9L);
        const auto delta = ticks - s.clock_ticks;
        s.clock_ticks = ticks;
        const auto before = s.playback.time();
        if (!s.playback.advance_events(delta, [&](const AnimationEvent& event) {
                s.event_notice = QStringLiteral("Event: %1").arg(QString::fromStdString(event.name));
            }))
            s.event_notice = "Animation event delivery limit reached";
        if (s.playback.time() != before)
            s.viewport.cancel_animated_mesh_gesture();
        if (s.incoming) {
            std::vector<AnimationEvent> transition_events;
            static_cast<void>(s.incoming_clock.advance(delta, transition_events));
            s.transition_progress = std::min(s.transition_ticks, s.transition_progress + delta);
            if (s.transition_progress == s.transition_ticks) {
                const auto destination = s.incoming->id();
                const auto target_time = s.incoming_clock.time();
                const auto found = std::ranges::find(s.ids, destination);
                if (found != s.ids.end())
                    s.clips->setCurrentIndex(static_cast<int>(found - s.ids.begin()));
                s.seek(target_time);
                s.playback.play();
                s.clock.restart();
                s.clock_ticks = 0;
                s.timer.start(16);
            }
        } else if (!s.looping && delta > 0 && s.playback.time() == before) {
            s.timer.stop();
        }
        if (s.timer.isActive()) s.sync_audio(delta);
        else s.stop_audio();
        s.draw();
    });
    refresh();
}
void AnimationPanel::register_views(QMenu& menu, input::ActionRegistry& registry) {
    using namespace input;
    auto& s = *state_;
    auto* tabs = findChild<QTabWidget*>();
    auto* animations = registry.menu(menu, {"view.animations", "Animations", "Views", {},
        InputContext::global, false, false, [this, &s](Trigger) {
            setVisible(isHidden());
            if (!isHidden()) s.clips->setFocus();
        }, {}, EditorMode::animate});
    const auto bind = [&](const char* id, const char* label) {
        auto* item = menu.addAction(QString::fromLatin1(label));
        registry.bind(*item, QString::fromLatin1(id));
        return item;
    };
    auto* dopesheet = bind("animation.show_dopesheet", "Dopesheet");
    auto* timeline = bind("animation.show_timeline", "Timeline");
    auto* graph = bind("animation.show_graph", "Graph and Curves");
    auto* playback = registry.menu(menu, {"view.playback", "Playback Controls", "Views", {},
        InputContext::global, false, false, [this](Trigger) {
            show();
            widget()->findChild<QPushButton*>("dynamo.play")->setFocus();
        }, {}, EditorMode::animate});
    auto* ghost = bind("animation.ghosting", "Ghosting");
    for (auto* item : {animations, dopesheet, timeline, graph, ghost}) item->setCheckable(true);
    const auto sync = [this, &s, tabs, animations, dopesheet, timeline, graph, ghost, playback] {
        animations->setVisible(s.animating());
        playback->setVisible(s.animating());
        ghost->setVisible(s.animating());
        animations->setChecked(!isHidden());
        dopesheet->setChecked(!isHidden() && tabs->currentIndex() == 0);
        timeline->setChecked(dopesheet->isChecked());
        graph->setChecked(!isHidden() && tabs->currentIndex() == 1);
        ghost->setChecked(s.ghosting);
    };
    connect(&menu, &QMenu::aboutToShow, this, sync);
    connect(this, &QDockWidget::visibilityChanged, &menu, sync);
    connect(tabs, &QTabWidget::currentChanged, &menu, sync);
    for (auto* item : {animations, dopesheet, timeline, graph, ghost}) connect(item, &QAction::triggered, &menu, sync);
    sync();
}

AnimationPanel::~AnimationPanel() = default;
double AnimationPanel::deformation_value(ObjectId target, AnimationChannel channel, double setup) const {
    const auto& s = *state_;
    if (s.pending_time == s.playback.time())
        if (const auto pending = s.pending.find({target, channel}); pending != s.pending.end())
            if (const auto* value = std::get_if<double>(&pending->second)) return *value;
    if (s.data)
        if (const auto found = std::ranges::find_if(s.data->tracks, [&](const AnimationTrack& track) {
            return track.target == target && track.channel == channel;
        }); found != s.data->tracks.end())
            return sample_animation_number(*found, s.playback.time()).value_or(setup);
    return setup;
}

bool AnimationPanel::can_edit_inspector_channel(ObjectId target, AnimationChannel channel) const {
    const auto& s = *state_;
    if (!s.animating() || !s.data || !s.compiled) return false;
    const auto& project = s.viewport.document();
    auto record = project.object(target);
    if (!record || !animation_target_matches(channel, record->rig)) return false;
    while (record && record->parent) record = project.object(record->parent);
    return record && record->id == s.data->rig;
}

std::string AnimationPanel::inspector_attachment(ObjectId target, std::string setup) const {
    const auto& s = *state_;
    if (s.pending_time == s.playback.time()) {
        const auto pending = s.pending.find({target, AnimationChannel::attachment});
        if (pending != s.pending.end()) return std::get<std::string>(pending->second);
    }
    if (s.data) {
        const auto track = std::ranges::find_if(s.data->tracks, [target](const auto& value) {
            return value.target == target && value.channel == AnimationChannel::attachment;
        });
        if (track != s.data->tracks.end()) {
            const auto next = std::ranges::upper_bound(track->keys, s.playback.time(), {}, &AnimationKey::time);
            if (next != track->keys.begin()) return std::get<std::string>(std::prev(next)->value);
        }
    }
    return setup;
}

bool AnimationPanel::keyed_here(ObjectId target, AnimationChannel channel) const {
    const auto& s = *state_;
    if (!s.animating() || !s.data) return false;
    const auto track = std::ranges::find_if(s.data->tracks, [&](const auto& value) {
        return value.target == target && value.channel == channel;
    });
    return track != s.data->tracks.end() &&
           std::ranges::binary_search(track->keys, s.playback.time(), {}, &AnimationKey::time);
}

bool AnimationPanel::transition_active() const noexcept { return bool(state_->incoming); }

void AnimationPanel::pause_deformation_playback() {
    state_->playback.pause();
    state_->timer.stop();
    state_->stop_audio();
}

void AnimationPanel::stage_deformation(std::span<const AnimationPreviewValue> values, bool isolate_auto_key) {
    if (std::ranges::any_of(values, [](const auto& value) { return value.channel < AnimationChannel::ffd_x; }))
        return;
    stage_authoring_values(values, isolate_auto_key);
}

void AnimationPanel::stage_inspector_values(std::span<const AnimationPreviewValue> values, bool isolate_auto_key) {
    stage_authoring_values(values, isolate_auto_key);
}

bool AnimationPanel::exercise_ffd_pending(ObjectId target, AnimationChannel channel, double value) const {
    const auto found = state_->pending.find({target, channel});
    if (found == state_->pending.end() || state_->pending_time != state_->playback.time()) return false;
    const auto* number = std::get_if<double>(&found->second);
    return number && std::abs(*number - value) <= 0.002;
}

std::pair<AnimationTick, std::map<std::pair<ObjectId, AnimationChannel>, std::variant<double, std::string>>>
AnimationPanel::exercise_pending_snapshot() const {
    return {state_->pending_time, state_->pending};
}

void AnimationPanel::stage_authoring_values(std::span<const AnimationPreviewValue> values, bool isolate_auto_key) {
    auto& s = *state_;
    if (!s.animating() || !s.data)
        return;
    for (const auto& value : values) {
        if (!can_edit_inspector_channel(value.target, value.channel) || !std::isfinite(value.value) ||
            (value.channel == AnimationChannel::attachment) != value.attachment.has_value())
            return;
    }
    auto prior_pending = isolate_auto_key && s.auto_key ? s.pending : decltype(s.pending){};
    const auto prior_tick = s.pending_time;
    if (s.pending_time != s.playback.time())
        s.pending.clear();
    s.pending_time = s.playback.time();
    for (const auto& value : values) {
        auto& pending = s.pending[{value.target, value.channel}];
        if (value.attachment) pending = *value.attachment;
        else pending = value.value;
    }
    if (s.auto_key && (!isolate_auto_key || !values.empty())) {
        if (!s.key_pending(isolate_auto_key ? values : std::span<const AnimationPreviewValue>{}) && isolate_auto_key) {
            s.pending = std::move(prior_pending);
            s.pending_time = prior_tick;
        }
    } else {
        s.draw();
    }
}

void AnimationPanel::on_mode_change(std::function<void()> before, std::function<void(bool)> after) {
    state_->mode_changing = std::move(before);
    state_->mode_changed = std::move(after);
}

bool AnimationPanel::is_animating() const noexcept {
    return state_->animating();
}

std::shared_ptr<const CompiledAnimation> AnimationPanel::hierarchy_clip() const {
    return state_->animating() ? state_->compiled : nullptr;
}

const AnimationTrack* AnimationPanel::current_channel(ObjectId clip) const {
    return state_->animating() && state_->id == clip ? state_->active_track() : nullptr;
}

void AnimationPanel::refresh() {
    auto& s = *state_;
    const auto& project = s.viewport.document();
    const auto selected_nodes = s.viewport.selected_objects();
    const bool selection_changed = !std::ranges::equal(selected_nodes, s.inspected_selection);
    if (selection_changed)
        s.inspected_selection.assign(selected_nodes.begin(), selected_nodes.end());
    const auto session = s.viewport.project_session();
    const bool source_changed = s.viewport_session != session || s.document != project.id();
    if (source_changed) {
        s.id = {};
        s.viewport_session = session;
        s.selected_tracks.clear();
        s.selected_keys.clear();
        s.pending.clear();
    }
    if (!source_changed && s.revision == project.revision()) {
        if (selection_changed && s.selected_only->isChecked()) {
            s.refresh_channels();
            s.draw();
        }
        return;
    }
    s.document = project.id();
    s.revision = project.revision();
    const QSignalBlocker blocker(s.clips);
    s.ids.clear();
    s.clips->clear();
    int selected = 0;
    for (const auto id : project.children()) {
        const auto record = project.object(id);
        if (!record || !std::holds_alternative<AnimationDefinition>(record->rig))
            continue;
        if (id == s.id)
            selected = static_cast<int>(s.ids.size());
        s.ids.push_back(id);
        s.clips->addItem(QString::fromStdString(record->name));
    }
    s.clips->setCurrentIndex(s.ids.empty() ? -1 : selected);
    s.choose(s.ids.empty() ? ObjectId{} : s.ids[static_cast<std::size_t>(selected)]);
}

void AnimationPanel::trace_ffd_cold_state(const char* phase) const {
    const auto& s = *state_;
    const auto describe = [](ObjectId id) {
        return QStringLiteral("%1:%2").arg(id.scope).arg(id.sequence);
    };
    qInfo() << "FFD cold panel" << phase << "clip" << describe(s.id)
            << "tick" << s.playback.time() << "auto key" << s.auto_key
            << "auto key available" << s.actions.available("animation.auto_key")
            << "panel revision" << s.revision << "document revision" << s.viewport.document().revision()
            << "pending tick" << s.pending_time << "pending count" << s.pending.size();
    for (const auto& [binding, value] : s.pending) {
        const auto* numeric = std::get_if<double>(&value);
        qInfo() << "FFD cold pending" << describe(binding.first) << static_cast<int>(binding.second)
                << "numeric" << bool(numeric) << "value" << (numeric ? *numeric : 0.0);
    }
}

bool AnimationPanel::exercise_wait_for_document_revision() {
    const auto& s = *state_;
    const auto& project = s.viewport.document();
    QEventLoop loop;
    QTimer poll;
    connect(&poll, &QTimer::timeout, &loop, [&] {
        if (s.revision == project.revision()) loop.quit();
    });
    if (s.revision != project.revision()) {
        poll.start(10);
        QTimer::singleShot(1000, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return s.revision == project.revision();
}

bool AnimationPanel::exercise_ffd_key_transfer(ObjectId clip, ObjectId binding) {
    const auto diagnostic = [](int line) { qWarning() << "FFD key transfer assertion failed" << line; return false; };
    auto& s = *state_;
    auto& project = s.viewport.document();
    if (!exercise_ffd_reopened_clip(clip) || !s.data) return diagnostic(__LINE__);
    const auto source_record = project.object(clip);
    const auto track = std::ranges::find_if(s.data->tracks, [binding](const AnimationTrack& row) {
        return row.target == binding && row.channel == AnimationChannel::ffd_x;
    });
    if (track == s.data->tracks.end() || track->keys.size() < 2) return diagnostic(__LINE__);
    auto expected = track->keys;
    const auto origin = expected.front().time;
    s.selected_keys.clear();
    for (const auto& key : expected)
        s.selected_keys.insert(key.id);
    if (!s.actions.invoke("animation.copy_keys")) return diagnostic(__LINE__);
    AnimationDefinition destination = *s.data;
    destination.tracks.clear();
    // An empty track list can still carry previously issued key identities.
    constexpr std::uint64_t prior_key_id = 40;
    destination.last_identity = prior_key_id;
    const auto created = project.execute(CreateObject{"FFD Transfer Target", {}, {}, {}, destination});
    if (!created) return diagnostic(__LINE__);
    const auto target = created->created_objects.front();
    if (!exercise_ffd_reopened_clip(target, 0) ||
        !s.status->toolTip().contains(QStringLiteral("Master rig: FFD Rig")) ||
        !s.status->toolTip().contains(QStringLiteral("FFD Actor")) ||
        !s.status->toolTip().contains(QStringLiteral("FFD Peer"))) return diagnostic(__LINE__);
    const auto revision = project.revision();
    const auto undo = project.history_usage().undo_entries;
    if (!s.actions.invoke("animation.paste_keys") || project.revision() != revision + 1 ||
        project.history_usage().undo_entries != undo + 1 || project.object(clip) != source_record)
        return diagnostic(__LINE__);
    const auto committed = project.object(target);
    if (!committed) return diagnostic(__LINE__);
    const auto& result = std::get<AnimationDefinition>(committed->rig);
    if (result.tracks.size() != 1 || result.tracks.front().target != binding ||
        result.tracks.front().channel != AnimationChannel::ffd_x ||
        result.tracks.front().keys.size() != expected.size()) return diagnostic(__LINE__);
    for (std::size_t index = 0; index < expected.size(); ++index) {
        expected[index].id = prior_key_id + index + 1;
        expected[index].time -= origin;
        const auto& actual = result.tracks.front().keys[index];
        if (actual != expected[index]) {
            qWarning() << "FFD key transfer mismatch" << index << "expected" << expected[index].id
                       << expected[index].time << std::get<double>(expected[index].value)
                       << int(expected[index].interpolation) << "actual" << actual.id << actual.time
                       << std::get<double>(actual.value) << int(actual.interpolation)
                       << "same handles" << (actual.handles == expected[index].handles);
            return diagnostic(__LINE__);
        }
    }
    if (!exercise_ffd_key_paste_rejected(target, false)) return diagnostic(__LINE__);
    // The first copied key fits exactly at the clip end, but the next would
    // extend past it. Reject the whole group before writing the first key.
    if (!exercise_ffd_key_paste_rejected(target, true, destination.duration)) return diagnostic(__LINE__);
    // Valid clips cap ticks at max_animation_tick. Exercise defensive
    // validation using a malformed clipboard tick that would overflow if
    // added to a positive playhead before the bounds check.
    auto& last_tick = s.clipboard.back().value->time;
    const auto original_tick = std::exchange(last_tick, std::numeric_limits<AnimationTick>::max());
    const bool overflow_rejected = exercise_ffd_key_paste_rejected(target, true, origin + 1);
    last_tick = original_tick;
    if (!overflow_rejected) return diagnostic(__LINE__);
    return s.actions.invoke("history.undo") && project.object(target) &&
        std::get<AnimationDefinition>(project.object(target)->rig) == destination &&
        s.actions.invoke("history.redo") && project.object(target) == committed && project.object(clip) == source_record;
}

bool AnimationPanel::exercise_ffd_key_paste_rejected(ObjectId clip, bool incompatible, AnimationTick time) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    auto& s = *state_;
    auto& project = s.viewport.document();
    if (!exercise_ffd_reopened_clip(clip, time)) return false;
    const auto before = ProjectFormat::encode(project);
    const auto history = project.history_usage();
    const auto revision = project.revision();
    const auto dirty = project.dirty();
    const auto pending = exercise_pending_snapshot();
    if (!s.actions.invoke("animation.paste_keys")) return false;
    const auto after = ProjectFormat::encode(project);
    return before && after && *before == *after && history.undo_entries == project.history_usage().undo_entries &&
        history.redo_entries == project.history_usage().redo_entries &&
        revision == project.revision() && dirty == project.dirty() && pending == exercise_pending_snapshot() &&
        (!incompatible || s.status->text() ==
            QStringLiteral("The copied keys do not fit the current animation or FFD bindings."));
#else
    static_cast<void>(clip);
    static_cast<void>(incompatible);
    static_cast<void>(time);
    return false;
#endif
}

bool AnimationPanel::exercise_audio() {
    auto& s = *state_;
    const auto fail = [](int line) { qWarning() << "Native audio reference failed" << line; return false; };
    s.viewport.new_project();
    QTemporaryDir directory;
    const auto project_path = directory.filePath("Audio.dynamo");
    const auto wave_path = directory.filePath("Reference.wav");
    if (!directory.isValid() || !s.viewport.save_project(project_path)) return fail(__LINE__);
    PcmWave wave{48000, 1, std::vector<std::int16_t>(48000)};
    for (std::size_t i = 0; i < wave.samples.size(); ++i)
        wave.samples[i] = i % 120 < 60 ? 8192 : -8192;
    const auto bytes = encode_timeline_wav(wave, 0, 48000);
    QSaveFile file(wave_path);
    if (!bytes || !file.open(QIODevice::WriteOnly) ||
        file.write(reinterpret_cast<const char*>(bytes->data()), static_cast<qint64>(bytes->size())) !=
            static_cast<qint64>(bytes->size()) || !file.commit()) return fail(__LINE__);
    const auto fixture = s.viewport.document().execute(std::vector<ProjectCommand>{
        CreateObject{"Audio rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{10}},
        CreateObject{"Audio clip", {}, {}, {}, AnimationDefinition{rig_transaction_ref(0), 96000}}});
    if (!fixture) return fail(__LINE__);
    const auto clip = fixture->created_objects.back();
    if (!exercise_ffd_reopened_clip(clip, 0)) return fail(__LINE__);
    const auto before = s.viewport.document().history_usage().undo_entries;
    bool delivered = false;
    QObject lifetime;
    QTimer::singleShot(0, &lifetime, [&] {
        if (auto* chooser = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
            chooser->setDirectory(QFileInfo(wave_path).absolutePath());
            if (auto* filename = chooser->findChild<QLineEdit*>("fileNameEdit"))
                filename->setText(QFileInfo(wave_path).fileName());
            else { chooser->reject(); return; }
            QMetaObject::invokeMethod(chooser, "accept", Qt::DirectConnection);
            if (chooser->isVisible()) chooser->reject();
            delivered = true;
        }
    });
    if (!s.actions.invoke("animation.audio_import") || !delivered || !s.audio ||
        s.audio->samples != wave.samples || s.timeline->audio_peaks.empty() ||
        !std::ranges::all_of(s.timeline->audio_peaks, [](double peak) { return peak == 0.25; }) ||
        s.viewport.document().history_usage().undo_entries != before + 1) return fail(__LINE__);
    const auto attached = s.viewport.document().object(clip);
    if (!attached || !attached->asset || !s.actions.invoke("history.undo") ||
        s.viewport.document().object(clip)->asset || !s.actions.invoke("history.redo") ||
        s.viewport.document().object(clip) != attached) return fail(__LINE__);
    refresh();
    if (!s.audio || !s.emit_audio(0, false, true) || !s.emit_audio(24000, true, true)) return fail(__LINE__);
    QTimer::singleShot(0, &lifetime, [] {
        if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
            dialog->setDoubleValue(0.25);
            dialog->accept();
        }
    });
    if (!s.actions.invoke("animation.audio_offset") || !s.data || s.data->audio_offset != 12000 ||
        s.timeline->audio_offset != 12000 || s.emit_audio(0, false, true) ||
        !s.emit_audio(12000, false, true)) return fail(__LINE__);
    const auto timed = s.viewport.document().object(clip);
    const auto export_path = directory.filePath("Export.wav");
    QTimer::singleShot(0, &lifetime, [&] {
        if (auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
            dialog->setDirectory(QFileInfo(export_path).absolutePath());
            if (auto* filename = dialog->findChild<QLineEdit*>("fileNameEdit"))
                filename->setText(QFileInfo(export_path).fileName());
            else { dialog->reject(); return; }
            QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            if (dialog->isVisible()) dialog->reject();
        }
    });
    if (!s.actions.invoke("animation.audio_export")) return fail(__LINE__);
    const auto exported = s.read_audio(export_path);
    if (!exported || exported->samples.size() != 96000 ||
        !std::ranges::all_of(std::span(exported->samples).first(12000), [](auto sample) { return sample == 0; }) ||
        !std::ranges::equal(std::span(exported->samples).subspan(12000, 48000), wave.samples)) return fail(__LINE__);
    s.stop_audio();
    s.seek(24000);
    if (!s.actions.invoke("animation.play_forward") || !s.audio_started) return fail(__LINE__);
    if (!s.actions.invoke("animation.stop") || s.audio_started) return fail(__LINE__);
    auto short_loop = *s.data;
    short_loop.loop = std::pair<AnimationTick, AnimationTick>{12000, 12480};
    s.edit(UpdateRig{clip, short_loop});
    if (!s.actions.invoke("animation.repeat") || !s.looping) return fail(__LINE__);
    s.seek(12000);
    if (!s.actions.invoke("animation.play_forward") || !s.audio_started) return fail(__LINE__);
    std::vector<AnimationEvent> events;
    if (!s.playback.advance(768, events) || s.playback.time() != 12288 ||
        !s.sync_audio(768) || !s.audio_started ||
        !s.playback.advance(480, events) || s.playback.time() != 12288 ||
        !s.sync_audio(480) || !s.actions.invoke("animation.stop") ||
        !s.actions.invoke("animation.repeat") || !s.actions.invoke("history.undo") ||
        s.viewport.document().object(clip) != timed) return fail(__LINE__);
    if (!s.viewport.save_project(project_path) || !s.viewport.open_project(project_path) ||
        !exercise_ffd_reopened_clip(clip, 0) || !s.audio || s.audio->samples != wave.samples ||
        s.viewport.document().object(clip) != timed) return fail(__LINE__);
    qInfo("Native audio reference import, waveform, forward/reverse output, history and reopen verified");
    return true;
}

bool AnimationPanel::exercise_ffd_reopened_clip(ObjectId clip, std::int64_t time) {
    auto& s = *state_;
    const auto fail = [](int line) {
        qWarning() << "FFD Stage 1 animation assertion failed at line" << line;
        return false;
    };
    refresh();
    const auto found = std::ranges::find(s.ids, clip);
    if (found == s.ids.end()) return fail(__LINE__);
    s.clips->setCurrentIndex(static_cast<int>(found - s.ids.begin()));
    if (s.id != clip || !s.data) return fail(__LINE__);
    if (!s.animating() && !s.actions.invoke("animation.mode")) return fail(__LINE__);
    s.playback.seek(time);
    s.draw();
    return s.playback.time() == time;
}

bool AnimationPanel::exercise_ffd_keys(ObjectId clip, const std::array<ObjectId, 2>& bindings,
        const std::function<bool(Vector2, bool)>& drag,
        const std::function<bool(const std::function<bool()>&)>& interrupt_drag,
        const std::function<bool(const std::array<Vector2, 2>&)>& evaluate) {
    auto& s = *state_;
    const auto fail = [](int line) {
        qWarning() << "FFD Stage 1 animation assertion failed at line" << line;
        return false;
    };
    auto& project = s.viewport.document();
    s.choose(clip);
    refresh();
    if (!s.data || s.id != clip) return fail(__LINE__);
    if (!s.animating()) s.mode();
    s.playback.seek(24000);
    s.draw();
    const auto original = project.object(clip);
    if (!original) return fail(__LINE__);
    const auto same_pending = [&](const std::array<Vector2, 2>& expected) {
        if (s.pending.size() != 4 || s.pending_time != 24000) return fail(__LINE__);
        for (std::size_t i = 0; i < bindings.size(); ++i) {
            for (const auto& [channel, value] : {std::pair{AnimationChannel::ffd_x, expected[i].x},
                                                std::pair{AnimationChannel::ffd_y, expected[i].y}}) {
                const auto found = s.pending.find({bindings[i], channel});
                if (found == s.pending.end() || !std::holds_alternative<double>(found->second) ||
                    std::abs(std::get<double>(found->second) - value) > 0.001) return fail(__LINE__);
            }
        }
        return true;
    };
    const auto canvas_matches = [&](const AnimationDefinition& expected) {
        if (!exercise_wait_for_document_revision()) return fail(__LINE__);
        for (const auto binding : bindings)
          for (const auto channel : {AnimationChannel::ffd_x, AnimationChannel::ffd_y}) {
            const auto track = std::ranges::find_if(expected.tracks, [&](const auto& row) {
                return row.target == binding && row.channel == channel;
            });
            const auto lane = std::ranges::find_if(s.timeline->lanes, [&](const auto& row) {
                return row.track && row.track->target == binding && row.track->channel == channel;
            });
            if (track == expected.tracks.end()) {
                if (lane != s.timeline->lanes.end()) return fail(__LINE__);
                continue;
            }
            if (lane == s.timeline->lanes.end() || *lane->track != *track) return fail(__LINE__);
            const auto index = std::ranges::find_if(s.data->tracks, [&](const auto& row) {
                return row.target == binding && row.channel == channel;
            });
            if (index == s.data->tracks.end()) return fail(__LINE__);
            const auto combo = s.channels->findData(static_cast<int>(index - s.data->tracks.begin()));
            if (combo < 0) return fail(__LINE__);
            s.channels->setCurrentIndex(combo);
            if (!s.curve->track || *s.curve->track != *track) return fail(__LINE__);
        }
        return true;
    };
    const auto check_commit = [&](const ObjectRecord& before, const std::array<Vector2, 2>& expected,
                                  std::uint64_t revision, std::size_t depth) {
        const auto current = project.object(clip);
        if (!current || !s.pending.empty() || project.revision() != revision + 1 ||
            project.history_usage().undo_entries != depth + 1) return fail(__LINE__);
        auto other_tracks = std::get<AnimationDefinition>(current->rig);
        const auto& previous = std::get<AnimationDefinition>(before.rig);
        for (std::size_t i = 0; i < bindings.size(); ++i) {
            for (const auto& [channel, value] : {std::pair{AnimationChannel::ffd_x, expected[i].x},
                                                std::pair{AnimationChannel::ffd_y, expected[i].y}}) {
                const auto match = [&](const AnimationTrack& track) {
                    return track.target == bindings[i] && track.channel == channel;
                };
                const auto track = std::ranges::find_if(other_tracks.tracks, match);
                if (track == other_tracks.tracks.end() ||
                    std::ranges::count(track->keys, s.playback.time(), &AnimationKey::time) != 1) return fail(__LINE__);
                const auto key = std::ranges::find(track->keys, s.playback.time(), &AnimationKey::time);
                const auto prior = std::ranges::find_if(previous.tracks, match);
                if (std::abs(std::get<double>(key->value) - value) > 0.001) return fail(__LINE__);
                auto other_keys = track->keys;
                const auto at_playhead = [&](const AnimationKey& entry) { return entry.time == s.playback.time(); };
                std::erase_if(other_keys, at_playhead);
                if (prior == previous.tracks.end()) {
                    if (!other_keys.empty()) return fail(__LINE__);
                } else {
                    const auto old_key = std::ranges::find(prior->keys, s.playback.time(), &AnimationKey::time);
                    if (old_key != prior->keys.end()) {
                        auto unchanged = *key;
                        unchanged.value = old_key->value;
                        if (unchanged != *old_key) return fail(__LINE__);
                    }
                    auto prior_other_keys = prior->keys;
                    std::erase_if(prior_other_keys, at_playhead);
                    if (prior_other_keys != other_keys) return fail(__LINE__);
                }
            }
        }
        const auto affected = [&](const AnimationTrack& track) {
            return std::ranges::find(bindings, track.target) != bindings.end() &&
                (track.channel == AnimationChannel::ffd_x || track.channel == AnimationChannel::ffd_y);
        };
        auto previous_other = previous;
        std::erase_if(other_tracks.tracks, affected);
        std::erase_if(previous_other.tracks, affected);
        other_tracks.last_identity = previous_other.last_identity;
        const auto& authored = std::get<AnimationDefinition>(current->rig);
        if (other_tracks != previous_other) {
            qWarning() << "FFD key diagnostic: unrelated animation data changed";
            return false;
        }
        if (!canvas_matches(authored)) {
            qWarning() << "FFD key diagnostic: canvas failed after commit";
            return false;
        }
        if (!s.actions.invoke("history.undo") || project.object(clip) != before || !canvas_matches(previous)) {
            qWarning() << "FFD key diagnostic: undo record or canvas mismatch";
            return false;
        }
        if (!s.actions.invoke("history.redo") || project.object(clip) != current || !canvas_matches(authored)) {
            qWarning() << "FFD key diagnostic: redo record or canvas mismatch";
            return false;
        }
        return true;
    };
    s.auto_key = false;
    auto revision = project.revision();
    auto history = project.history_usage();
    const auto dirty = project.dirty();
    if (!drag({-4, -3}, true) || project.object(clip) != original || project.revision() != revision ||
        project.dirty() != dirty || project.history_usage().undo_entries != history.undo_entries ||
        project.history_usage().redo_entries != history.redo_entries || !s.pending.empty()) return fail(__LINE__);
    const auto verify_interrupt = [&](const std::function<bool()>& change, const char* label) {
        if (!interrupt_drag(change) || !s.pending.empty() || project.object(clip) != original ||
            project.revision() != revision || project.dirty() != dirty ||
            project.history_usage().undo_entries != history.undo_entries ||
            project.history_usage().redo_entries != history.redo_entries) {
            qWarning() << "FFD gesture survived change of" << label;
            return fail(__LINE__);
        }
        return true;
    };
    const int active = s.clips->currentIndex();
    const int other = active == 0 ? 1 : 0;
    if (s.clips->count() < 2) return fail(__LINE__);
    const bool clip_safe = verify_interrupt([&] {
            s.clips->setCurrentIndex(other);
            return s.id != clip;
        }, "active clip");
    s.clips->setCurrentIndex(active);
    s.playback.seek(24000);
    s.draw();
    const bool playhead_safe = verify_interrupt([&] {
            const QPointF point{static_cast<double>(s.timeline->x(0)), 8};
            for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, point, point, Qt::LeftButton,
                                  type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, {});
                QCoreApplication::sendEvent(s.timeline, &event);
            }
            return s.playback.time() == 0;
        }, "playhead");
    if (!clip_safe || !playhead_safe) return fail(__LINE__);
    for (const auto* action : {"animation.next_key", "animation.previous_key", "animation.next_frame",
                               "animation.previous_frame", "animation.forward_10", "animation.back_10",
                               "animation.stop"}) {
        s.playback.seek(24000);
        s.draw();
        if (!verify_interrupt([&] {
                return s.actions.invoke(action) && s.playback.time() != 24000;
            }, action)) return fail(__LINE__);
    }
    s.playback.seek(24000);
    s.draw();
    const std::array manual{Vector2{3, 1}, Vector2{1, 0}};
    if (!drag({-4, -3}, false)) {
        qWarning() << "FFD manual key diagnostic: drag failed";
        return fail(__LINE__);
    }
    if (project.object(clip) != original || project.revision() != revision) {
        qWarning() << "FFD manual key diagnostic: drag authored before keying";
        return fail(__LINE__);
    }
    if (!same_pending(manual)) {
        qWarning() << "FFD manual key diagnostic: pending rows/time" << s.pending.size() << s.pending_time
                   << "active playhead" << s.playback.time();
        for (const auto& [target, value] : s.pending)
            qWarning() << "FFD manual key diagnostic: pending target/channel/value"
                       << target.first.scope << target.first.sequence << static_cast<int>(target.second)
                       << (std::holds_alternative<double>(value) ? std::get<double>(value) : 0.0);
        return fail(__LINE__);
    }
    const bool invoked = s.actions.invoke("animation.key_edited");
    qInfo() << "FFD manual key diagnostic: Key Edited invoked" << invoked << "pending" << s.pending.size()
            << "revision delta" << (project.revision() - revision)
            << "undo before/after" << history.undo_entries << project.history_usage().undo_entries
            << "redo before/after" << history.redo_entries << project.history_usage().redo_entries
            << "status" << s.status->text();
    if (!invoked || !check_commit(*original, manual, revision, history.undo_entries)) return fail(__LINE__);
    refresh();
    const auto keyed = project.object(clip);
    if (!keyed) return fail(__LINE__);
    s.auto_key = true;
    revision = project.revision();
    history = project.history_usage();
    const std::array updated{Vector2{5, 0}, Vector2{3, -1}};
    if (!drag({-4, -3}, false) || !check_commit(*keyed, updated, revision, history.undo_entries)) return fail(__LINE__);
    refresh();
    s.playback.seek(48000);
    s.draw();
    const auto before_create = project.object(clip);
    revision = project.revision();
    history = project.history_usage();
    const std::array created{Vector2{7, -1}, Vector2{5, -2}};
    if (!before_create || !drag({-4, -3}, false) ||
        !check_commit(*before_create, created, revision, history.undo_entries)) return fail(__LINE__);

    const auto final = project.object(clip);
    const auto final_revision = project.revision();
    const auto sample = [&] {
        const double ratio = std::clamp((static_cast<double>(s.playback.time()) - 24000) / 24000, 0.0, 1.0);
        return evaluate({Vector2{5 + 2 * ratio, -ratio}, Vector2{3 + 2 * ratio, -1 - ratio}});
    };
    if (!sample()) return fail(__LINE__);
    const bool original_snap = s.snap;
    s.snap = false;
    const QPointF middle{s.timeline->x(36000), 8};
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, middle, middle, Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, {});
        QCoreApplication::sendEvent(s.timeline, &event);
    }
    s.snap = original_snap;
    if (s.playback.time() <= 24000 || s.playback.time() >= 48000 || !sample()) return fail(__LINE__);
    QEventLoop loop;
    bool delivered = false;
    const auto start = s.playback.time();
    s.viewport.observe_outline_frames([&] {
        if (s.playback.time() != start) {
            delivered = sample();
            loop.quit();
        }
    });
    const bool playing = s.actions.invoke("animation.play_forward");
    QTimer::singleShot(1500, &loop, &QEventLoop::quit);
    if (playing) loop.exec();
    s.viewport.observe_outline_frames({});
    pause_deformation_playback();
    return playing && delivered && project.object(clip) == final && project.revision() == final_revision;
}

bool AnimationPanel::exercise_deformation(const std::function<bool(ObjectId)>& direct_edit) {
    auto& s = *state_;
    auto& project = s.viewport.document();
    for (const auto candidate : project.children()) {
        const auto record = project.object(candidate);
        if (record && record->name == "Torso Bend") {
            s.choose(candidate);
            break;
        }
    }
    refresh();
    if (!s.data || !s.compiled)
        return false;
    if (!s.animating())
        s.mode();
    s.playback.seek(2000);
    std::vector<AnimationPreviewValue> values;
    for (const auto& track : s.data->tracks) {
        if (track.channel == AnimationChannel::ffd_x) {
            values.push_back({track.target, AnimationChannel::ffd_x, 7});
            values.push_back({track.target, AnimationChannel::ffd_y, 4});
            break;
        }
    }
    if (values.size() != 2)
        return false;
    const auto before = project.revision();
    s.auto_key = false;
    stage_deformation(values);
    if (project.revision() != before || s.pending.size() != 2)
        return false;
    s.auto_key = true;
    stage_deformation(values);
    const auto edited = project.object(s.id);
    if (project.revision() != before + 1 || !edited || !s.pending.empty())
        return false;
    const auto& edited_clip = std::get<AnimationDefinition>(edited->rig);
    for (const auto& value : values) {
        const auto track = std::ranges::find_if(edited_clip.tracks, [&](const auto& row) {
            return row.target == value.target && row.channel == value.channel;
        });
        if (track == edited_clip.tracks.end() || sample_animation_number(*track, 2000) != value.value)
            return false;
    }
    if (!project.undo() || !project.redo() || project.object(s.id) != edited)
        return false;
    if (!direct_edit || !direct_edit(s.id)) return false;
    refresh();
    if (!s.compiled) return false;
    const auto revision = project.revision();
    const auto history = project.history_usage();
    const auto dirty = project.dirty();
    if (!s.actions.invoke("mesh.viewport_bind_overlay")) return false;
    const auto observe = [&](bool reverse, const QString& framebuffer = {}) {
        QEventLoop loop;
        auto previous = s.playback.time();
        int frames = 0;
        bool valid = true;
        const auto captured = std::make_shared<bool>(framebuffer.isEmpty());
        const bool trace = qEnvironmentVariableIsSet("DYNAMO_TRACE_FIRST_FRAME");
        const auto start_tick = previous;
        const bool probe = !reverse && framebuffer.isEmpty() &&
            qEnvironmentVariableIsSet("DYNAMO_TEST_PLAYBACK_EXPOSURE");
        enum class ExposureProbe { initial, hide_queued, hidden, show_queued, restored };
        auto probe_state = ExposureProbe::initial;
        int ticks = 0, exposures = 0, samples_at_hide = 0;
        auto tick_at_hide = start_tick;
        bool exposed = s.viewport.isExposed();
        bool hidden_sample_check = false;
        if (trace || probe) {
            QObject::connect(&s.timer, &QTimer::timeout, &loop, [&] {
                ++ticks;
                const auto observed = s.viewport.isExposed();
                if (probe_state == ExposureProbe::hidden && !observed && s.playback.time() != tick_at_hide) {
                    hidden_sample_check = frames == samples_at_hide && s.timer.isActive();
                    probe_state = ExposureProbe::show_queued;
                    qInfo() << "Mesh playback exposure probe clock advanced without presentation"
                            << s.playback.time() << frames << hidden_sample_check;
                    QTimer::singleShot(0, &loop, [&] {
                        probe_state = ExposureProbe::restored;
                        s.viewport.show();
                    });
                }
                if (observed == exposed) return;
                exposed = observed;
                if (++exposures <= 4)
                    qInfo() << "Mesh playback trace exposure" << exposed << "viewport"
                            << static_cast<const void*>(&s.viewport) << "session" << s.viewport.project_session()
                            << "tick" << s.playback.time() << "presented samples" << frames;
            });
        }
        s.viewport.observe_outline_frames([&] {
            if (frames == 5) {
                if (*captured) loop.quit();
                return;
            }
            const auto now = s.playback.time();
            if (now == previous) return;
            valid &= (reverse ? now < previous : now > previous) &&
                s.viewport.exercise_bind_overlay_frame(true) && s.viewport.exercise_outline_frame();
            previous = now;
            if (probe && probe_state == ExposureProbe::initial) {
                probe_state = ExposureProbe::hide_queued;
                QTimer::singleShot(0, &loop, [&] {
                    tick_at_hide = s.playback.time();
                    samples_at_hide = frames;
                    probe_state = ExposureProbe::hidden;
                    s.viewport.hide();
                });
            }
            const auto evidence = qEnvironmentVariable("DYNAMO_OUTLINE_PLAYBACK_EVIDENCE");
            if (frames == 1 && !framebuffer.isEmpty())
                s.viewport.capture(framebuffer, [captured](bool ok) { *captured = ok; });
            else if (frames == 1 && !evidence.isEmpty())
                s.viewport.capture(evidence + (reverse ? "/reverse.png" : "/forward.png"), {});
            if (!valid || (++frames == 5 && *captured)) loop.quit();
        });
        s.play(reverse);
        QTimer::singleShot(2000, &loop, &QEventLoop::quit);
        loop.exec();
        s.viewport.observe_outline_frames({});
        s.timer.stop();
        s.playback.pause();
        qInfo() << "Outline playback samples" << reverse << frames << valid;
        if (trace)
            qInfo() << "Mesh playback trace result" << "viewport" << static_cast<const void*>(&s.viewport)
                    << "session" << s.viewport.project_session() << "reverse" << reverse
                    << "start tick" << start_tick << "end tick" << s.playback.time()
                    << "timer ticks" << ticks << "presented samples" << frames
                    << "capture complete" << *captured << "exposed" << s.viewport.isExposed();
        const bool probe_passed = !probe || (probe_state == ExposureProbe::restored && hidden_sample_check &&
                                            s.viewport.isExposed() && frames > samples_at_hide);
        if (probe) qInfo() << "Mesh playback exposure probe result" << probe_passed << frames;
        return valid && frames == 5 && *captured && probe_passed;
    };
    s.playback.seek(s.compiled->clip().duration / 2);
    if (!observe(false) || !observe(true)) return false;

    QEventLoop scrub;
    bool valid = false;
    const auto before_scrub = s.playback.time();
    s.viewport.observe_outline_frames([&] {
        valid = s.playback.time() != before_scrub && s.viewport.exercise_outline_frame();
        scrub.quit();
    });
    const QPointF from{s.timeline->x(s.compiled->clip().duration / 4), 8};
    const QPointF to{s.timeline->x(s.compiled->clip().duration / 3), 8};
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseMove, QEvent::MouseButtonRelease}) {
        const auto at = type == QEvent::MouseButtonPress ? from : to;
        QMouseEvent event(type, at, at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
        QCoreApplication::sendEvent(s.timeline, &event);
    }
    QTimer::singleShot(2000, &scrub, &QEventLoop::quit);
    scrub.exec();
    s.viewport.observe_outline_frames({});
    const auto selected = s.viewport.selected_object();
    const auto selection_clears_overlay = [&] {
        QEventLoop loop;
        bool cleared = false;
        s.viewport.observe_outline_frames([&] {
            cleared = s.viewport.exercise_bind_overlay_frame(false);
            loop.quit();
        });
        s.viewport.select_object({});
        QTimer::singleShot(2000, &loop, &QEventLoop::quit);
        loop.exec();
        s.viewport.observe_outline_frames({});
        s.viewport.select_object(selected);
        return cleared;
    };
    valid &= selection_clears_overlay();
    const auto after = project.history_usage();
    valid &= revision == project.revision() && dirty == project.dirty() &&
        history.undo_entries == after.undo_entries && history.redo_entries == after.redo_entries;
    qInfo() << "Outline playback and timeline scrub" << valid;
    if (!valid) return false;

    const auto owner = s.viewport.previewed_character();
    const auto owner_record = project.object(owner);
    const auto* character = owner_record ? std::get_if<CharacterDefinition>(&owner_record->rig) : nullptr;
    const auto attachment = project.object(selected);
    if (!character || !attachment || !std::holds_alternative<MeshAttachmentDefinition>(attachment->rig))
        return false;
    ObjectId peer{};
    for (const auto id : project.traversal()) {
        const auto record = project.object(id);
        const auto* candidate = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
        if (id != owner && candidate && !candidate->external && candidate->skeleton == character->skeleton &&
            candidate->skin != character->skin) {
            peer = id;
            break;
        }
    }
    if (!peer) return false;
    const auto peer_record = project.object(peer);
    const auto skin_record = [&](const CharacterDefinition& definition) -> std::optional<ObjectRecord> {
        if (definition.skin) return project.object(definition.skin);
        for (const auto id : project.children(definition.skeleton)) {
            const auto record = project.object(id);
            const auto* skin = record ? std::get_if<SkinDefinition>(&record->rig) : nullptr;
            if (skin && skin->fallback) return record;
        }
        return std::nullopt;
    };
    const auto source_skin = skin_record(*character);
    const auto peer_skin = peer_record
        ? skin_record(std::get<CharacterDefinition>(peer_record->rig)) : std::nullopt;
    if (!source_skin || !peer_skin) return false;
    const auto& source_entries = std::get<SkinDefinition>(source_skin->rig).entries;
    const auto source_entry = std::ranges::find(source_entries, selected, &SkinEntry::region);
    if (source_entry == source_entries.end()) return false;
    const auto& peer_entries = std::get<SkinDefinition>(peer_skin->rig).entries;
    const auto peer_entry = std::ranges::find_if(peer_entries, [&](const auto& entry) {
        return entry.slot == source_entry->slot && entry.key == source_entry->key;
    });
    if (peer_entry == peer_entries.end() || peer_entry->region == selected) return false;
    const auto peer_attachment = peer_entry->region;
    // An explicit affine map reflecting X and shearing X by Y.
    constexpr Transform2D affine{{-1, 0.35, 0, 1}, {}};
    if (!project.execute(UpdateTransform{selected, affine})) return false;
    refresh();
    if (!s.compiled || !s.actions.invoke("mesh.viewport_vertices")) return false;
    const auto affine_revision = project.revision();
    const auto affine_history = project.history_usage();
    const auto affine_attachment = project.object(selected);
    if (!affine_attachment || affine_attachment->local != affine) return false;

    QTemporaryDir captures;
    if (!captures.isValid()) return false;
    const auto evidence = qEnvironmentVariable("DYNAMO_OUTLINE_PLAYBACK_EVIDENCE");
    const auto forward = evidence.isEmpty() ? captures.filePath("forward.png") : evidence + "/affine-forward.png";
    const auto reverse = evidence.isEmpty() ? captures.filePath("reverse.png") : evidence + "/affine-reverse.png";
    s.playback.seek(s.compiled->clip().duration / 2);
    if (!observe(false, forward) || !observe(true, reverse)) return false;
    const auto read_frame = [](const QString& file) -> std::shared_ptr<const render::Image> {
        QFile capture(file);
        if (!capture.open(QIODevice::ReadOnly)) return {};
        const auto bytes = capture.readAll();
        return render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                   static_cast<std::size_t>(bytes.size())});
    };
    const auto purple = [](const std::uint8_t* pixel) {
        return pixel[2] > pixel[0] + 12 && pixel[0] > pixel[1] + 12;
    };
    const auto purple_pixels = [&](const QString& file) {
        const auto image = read_frame(file);
        std::size_t count = 0;
        if (image)
            for (std::size_t i = 0; i < image->rgba.size(); i += 4)
                count += purple(image->rgba.data() + i);
        return count;
    };
    const auto forward_pixels = purple_pixels(forward), reverse_pixels = purple_pixels(reverse);
    qInfo() << "Reflected shear framebuffer purple pixels" << forward_pixels << reverse_pixels;
    if (forward_pixels < 50 || reverse_pixels < 50) return false;

    // Hold the clock, artwork and camera fixed so unrelated pixels cannot satisfy
    // the overlay check. Capture through the same Metal framebuffer readback.
    const auto capture_frame = [&](const QString& path) {
        QEventLoop loop;
        const auto saved = std::make_shared<bool>(false);
        s.viewport.capture(path, [saved, guard = QPointer(&loop)](bool ok) {
            *saved = ok;
            if (guard) guard->quit();
        });
        QTimer::singleShot(2000, &loop, &QEventLoop::quit);
        loop.exec();
        return *saved ? read_frame(path) : nullptr;
    };
    const auto on = capture_frame(captures.filePath("bind-on.png"));
    if (!s.actions.invoke("mesh.viewport_bind_overlay")) return false;
    const auto off = capture_frame(captures.filePath("bind-off.png"));
    if (!s.actions.invoke("mesh.viewport_bind_overlay") || !on || !off ||
        on->width != off->width || on->height != off->height || on->rgba.size() != off->rgba.size())
        return false;
    std::size_t added = 0;
    for (std::size_t i = 0; i < on->rgba.size(); i += 4)
        added += purple(on->rgba.data() + i) && !purple(off->rgba.data() + i);
    qInfo() << "Reflected shear bind-only framebuffer pixels" << added;
    if (added < 500) return false;

    QEventLoop owner_loop;
    const auto owner_start = s.playback.time();
    auto owner_tick = owner_start;
    int owner_stage = 0;
    bool owner_valid = true;
    s.viewport.observe_outline_frames([&] {
        const auto tick = s.playback.time();
        if (tick == owner_tick) return;
        owner_tick = tick;
        if (owner_stage == 0) {
            owner_valid = s.timer.isActive() && s.viewport.previewed_character() == owner &&
                s.viewport.exercise_bind_overlay_frame(true);
            s.viewport.preview_character(peer);
        } else if (owner_stage == 1) {
            const auto cleaned = s.viewport.exercise_bind_overlay_frame(false);
            const auto correct_mesh = s.viewport.exercise_visible_mesh(peer_attachment) &&
                !s.viewport.exercise_visible_mesh(selected);
            qInfo() << "Peer playback context" << s.timer.isActive()
                    << (s.viewport.previewed_character() == peer) << (s.viewport.selected_object() == peer)
                    << cleaned << correct_mesh;
            owner_valid &= s.timer.isActive() && s.viewport.previewed_character() == peer &&
                s.viewport.selected_object() == peer && cleaned && correct_mesh;
            s.viewport.preview_character(owner);
            s.viewport.select_object(selected);
        } else if (owner_stage == 2) {
            owner_valid &= s.timer.isActive() && s.viewport.previewed_character() == owner &&
                s.viewport.selected_object() == selected && s.viewport.exercise_bind_overlay_frame(false) &&
                s.viewport.exercise_visible_mesh(selected) && !s.viewport.exercise_visible_mesh(peer_attachment) &&
                s.actions.invoke("mesh.viewport_vertices");
        } else {
            owner_valid &= s.timer.isActive() && s.viewport.previewed_character() == owner &&
                s.viewport.selected_object() == selected &&
                s.viewport.exercise_bind_overlay_frame(true) && s.viewport.exercise_outline_frame();
        }
        if (!owner_valid || ++owner_stage == 4) owner_loop.quit();
    });
    s.play(false);
    QTimer::singleShot(2000, &owner_loop, &QEventLoop::quit);
    owner_loop.exec();
    s.viewport.observe_outline_frames({});
    s.timer.stop();
    s.playback.pause();
    const auto final_history = project.history_usage();
    owner_valid &= owner_stage == 4 && project.revision() == affine_revision &&
        project.object(selected) == affine_attachment && project.object(owner) == owner_record &&
        project.object(peer) == peer_record && final_history.undo_entries == affine_history.undo_entries &&
        final_history.redo_entries == affine_history.redo_entries;
    qInfo() << "Reflected shear playback owner round trip" << owner_stage << owner_valid;
    return owner_valid && project.undo() && project.object(selected) == attachment;
}

bool AnimationPanel::exercise_ghosting() {
    auto& s = *state_;
    auto& project = s.viewport.document();
    const auto fail = [](const char* step) {
        qWarning() << "Native ghosting failed at" << step;
        return false;
    };
    if (!s.compiled || !s.active_track()) return fail("animation fixture");
    if (!s.animating()) s.mode();
    const auto revision = project.revision();
    const auto history = project.history_usage();
    const auto clip = project.object(s.id);
    const auto tick = [&](int frame) { return animation_time(frame, s.data->frames_per_second).value(); };
    s.seek(tick(4));
    s.draw();
    const auto bone = s.active_track()->target;
    const auto pose = s.viewport.inspector_bone_tip(bone);
    if (!pose || !s.actions.invoke("animation.ghosting")) return fail("enable");
    bool options_set = false;
    QTimer::singleShot(0, this, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        const std::array fields{std::pair{"ghost.previous", 2}, std::pair{"ghost.next", 1},
                                std::pair{"ghost.spacing", 1}, std::pair{"ghost.opacity", 64}};
        for (const auto& [name, value] : fields) {
            auto* field = dialog->findChild<QSpinBox*>(QString::fromLatin1(name));
            if (!field) { dialog->reject(); return; }
            field->setValue(value);
        }
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        if (!buttons) { dialog->reject(); return; }
        options_set = true;
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    if (!s.actions.invoke("animation.ghost_options") || !options_set || s.viewport.ghost_opacity() != 64)
        return fail("options");
    const auto samples = [&](AnimationTick at) {
        std::set<std::pair<AnimationTick, bool>> actual;
        for (const auto& ghost : s.viewport.ghost_bones()) actual.emplace(ghost.time, ghost.future);
        return actual == std::set<std::pair<AnimationTick, bool>>{
            {at - tick(2), false}, {at - tick(1), false}, {at + tick(1), true}};
    };
    if (!samples(tick(4))) return fail("sample times");
    if (s.viewport.inspector_bone_tip(bone) != pose) return fail("active pose changed");
    const auto initial = s.playback.time();
    if (!s.actions.invoke("animation.play_forward")) return fail("play action");
    QEventLoop loop;
    bool advanced = false;
    s.viewport.observe_outline_frames([&] {
        if (s.playback.time() <= initial) return;
        advanced = samples(s.playback.time());
        QTimer::singleShot(0, &loop, &QEventLoop::quit);
    });
    QTimer::singleShot(1000, &loop, &QEventLoop::quit);
    loop.exec();
    s.viewport.observe_outline_frames({});
    if (!s.actions.invoke("animation.play_forward") || !advanced) return fail("live playback samples");
    s.seek(tick(4));
    s.draw();
    const auto ghosts = s.viewport.ghost_bones();
    const std::vector baseline(ghosts.begin(), ghosts.end());
    const std::array edit{ViewportScene::BoneTransformEdit{bone, {}, {}, {{}, {3, 5}}}};
    if (!s.bone_edit(edit) || !samples(tick(4)) ||
        !std::ranges::equal(s.viewport.ghost_bones(), baseline) || s.pending.empty() ||
        project.object(s.id) != clip || project.revision() != revision ||
        project.history_usage().undo_entries != history.undo_entries ||
        project.history_usage().redo_entries != history.redo_entries)
        return fail("pending edit isolation");
    s.mode();
    if (!s.viewport.ghost_bones().empty()) return fail("Setup clears ghosts");
    qInfo("Native configurable skeleton ghost sampling verified during playback and pending edits");
    return true;
}

bool AnimationPanel::exercise_mix_preview() {
    auto& s = *state_;
    auto& project = s.viewport.document();
    const auto fail = [&](const char* reason) {
        qWarning() << "Native animation mix preview failed at" << reason << s.status->text();
        return false;
    };
    if (!s.data) return fail("fixture clip");
    if (!s.animating()) s.mode();
    const auto root = std::ranges::find_if(s.data->tracks, [](const auto& track) {
        return track.channel == AnimationChannel::translation_x;
    });
    if (root == s.data->tracks.end()) return fail("fixture root");
    const auto root_id = root->target;
    const auto clip = s.id;
    constexpr AnimationTick tick = 12000;
    s.seek(tick);
    s.draw();
    const auto before = s.viewport.inspector_bone_tip(root_id);
    if (!before) return fail("active pose");
    const auto records = project.traversal();
    std::vector<ObjectRecord> authored;
    for (const auto id : records) authored.push_back(*project.object(id));
    const auto revision = project.revision();
    const auto history = project.history_usage();
    const auto dirty = project.dirty();
    const auto close_to = [](Vector2 actual, Vector2 expected) {
        return std::hypot(actual.x - expected.x, actual.y - expected.y) < 1e-6;
    };
    bool observed = false;
    QTimer::singleShot(0, this, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* target = dialog->findChild<QComboBox*>("animation.mix.target");
        auto* weight = dialog->findChild<QSpinBox*>("animation.mix.weight");
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        if (!target || !weight || !buttons || target->findText("Locomotion") < 0) {
            dialog->reject();
            return;
        }
        target->setCurrentIndex(target->findText("Locomotion"));
        const auto check_weight = [&](int percent, double y) {
            weight->setValue(percent);
            const auto tip = s.viewport.inspector_bone_tip(root_id);
            if (tip && close_to(*tip, *before + Vector2{0, y})) return true;
            qWarning() << "Mix weight" << percent << "expected Y delta" << y
                       << "actual" << (tip ? tip->y - before->y : 0);
            return false;
        };
        // The fixture keys Locomotion root Y to +20 at tick 12000. Idle has no root Y track.
        observed = check_weight(0, 0) && check_weight(25, 5) && check_weight(75, 15) && check_weight(100, 20);
        auto* mode = dialog->findChild<QComboBox*>("animation.mix.mode");
        auto* second = dialog->findChild<QComboBox*>("animation.mix.second_target");
        auto* second_mode = dialog->findChild<QComboBox*>("animation.mix.second_mode");
        auto* phase = dialog->findChild<QSpinBox*>("animation.mix.phase");
        auto* first_start = dialog->findChild<QSpinBox*>("animation.mix.first_start");
        auto* first_end = dialog->findChild<QSpinBox*>("animation.mix.first_end");
        auto* second_mid = dialog->findChild<QSpinBox*>("animation.mix.second_mid");
        if (!mode || !second || !second_mode || !phase || !first_start || !first_end || !second_mid) {
            observed = false;
            dialog->reject();
            return;
        }
        const auto delta_matches = [&](double y) {
            const auto tip = s.viewport.inspector_bone_tip(root_id);
            if (tip && close_to(*tip, *before + Vector2{0, y})) return true;
            qWarning() << "Layered mix expected Y delta" << y << "actual" << (tip ? tip->y - before->y : 0);
            return false;
        };
        weight->setValue(50);
        second->setCurrentIndex(second->findText("Locomotion"));
        second_mid->setValue(50);
        mode->setCurrentIndex(1);
        second_mode->setCurrentIndex(0);
        observed = observed && delta_matches(15);
        mode->setCurrentIndex(0);
        second_mode->setCurrentIndex(1);
        observed = observed && delta_matches(20);
        second->setCurrentIndex(0);
        first_start->setValue(20);
        first_end->setValue(80);
        phase->setValue(25);
        observed = observed && delta_matches(7);
        phase->setValue(75);
        observed = observed && delta_matches(13);
        buttons->button(QDialogButtonBox::Close)->click();
    });
    if (!s.actions.invoke("animation.mix_preview") || !observed) return fail("numeric blend weights");
    const auto restored = s.viewport.inspector_bone_tip(root_id);
    if (!restored || !close_to(*restored, *before) || s.id != clip || s.playback.time() != tick)
        return fail("restored clip and pose");
    if (project.revision() != revision || project.dirty() != dirty || project.traversal() != records ||
        project.history_usage().undo_entries != history.undo_entries ||
        project.history_usage().redo_entries != history.redo_entries)
        return fail("revision or history");
    for (const auto& record : authored)
        if (project.object(record.id) != record) return fail("authored records");
    qInfo("Native ordered additive and override layers and editable weight curves verified");
    qInfo("Native animation mix weights and read-only pose restoration verified");
    return true;
}

bool AnimationPanel::exercise_bone_transfer() {
    auto& s = *state_;
    const auto fail = [](int line) { qWarning() << "Native bone transfer failed" << line; return false; };
    s.viewport.new_project();
    auto& project = s.viewport.document();
    const auto ref = rig_transaction_ref;
    const Transform2D child_bind{{}, {10, 0}};
    const auto fixture = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Source rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Root", ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"Child", ref(1), child_bind, {}, BoneDefinition{}},
        CreateObject{"Destination rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Root", ref(3), {}, {}, BoneDefinition{}},
        CreateObject{"Child", ref(4), child_bind, {}, BoneDefinition{}},
        CreateObject{"Source clip", {}, {}, {}, AnimationDefinition{ref(0), 48000, 24, {},
            {{ref(1), AnimationChannel::translation_x, {{1, 0, 4., Interpolation::bezier, {0.25, 0.25, 0.75, 0.75}}, {2, 24000, 12.}}},
             {ref(2), AnimationChannel::translation_y, {{3, 0, 2.}, {4, 24000, 6.}}}}}},
        CreateObject{"Destination clip", {}, {}, {}, AnimationDefinition{ref(3), 96000}},
        CreateObject{"Incompatible rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Root", ref(8), {}, {}, BoneDefinition{}},
        CreateObject{"Child", ref(9), {{}, {11, 0}}, {}, BoneDefinition{}},
        CreateObject{"Incompatible clip", {}, {}, {}, AnimationDefinition{ref(8), 96000}},
        CreateObject{"Source slot", ref(1), {}, {}, SlotDefinition{}},
        CreateObject{"Unsupported clip", {}, {}, {}, AnimationDefinition{ref(0), 48000, 24, {},
            {{ref(12), AnimationChannel::tint_r, {{1, 0, 0.5}}}}}}});
    if (!fixture) { qWarning().noquote() << QString::fromStdString(fixture.error().detail); return fail(__LINE__); }
    const auto ids = fixture->created_objects;
    const auto source_clip = project.object(ids[6]);
    const auto destination_clip = project.object(ids[7]);
    const auto source_root = project.object(ids[1]);
    const auto target_root = project.object(ids[4]);
    const auto source_child = project.object(ids[2]);
    const auto target_child = project.object(ids[5]);
    const auto rejected = [&](ObjectId target) {
        const auto before = project.object(target);
        const auto rev = project.revision();
        const auto depth = project.history_usage();
        const auto was_dirty = project.dirty();
        return s.actions.invoke("animation.paste_keys") && project.object(target) == before &&
            project.revision() == rev && project.dirty() == was_dirty &&
            project.history_usage().undo_entries == depth.undo_entries &&
            project.history_usage().redo_entries == depth.redo_entries &&
            s.status->text().contains("matching unique bone paths");
    };
    if (!exercise_ffd_reopened_clip(ids[13], 0)) return fail(__LINE__);
    s.selected_keys = {1};
    if (!s.actions.invoke("animation.copy_keys") || !exercise_ffd_reopened_clip(ids[7], 0) ||
        !rejected(ids[7])) return fail(__LINE__);
    if (!exercise_ffd_reopened_clip(ids[6], 12000)) return fail(__LINE__);
    s.selected_keys = {1, 2, 3, 4};
    if (!s.actions.invoke("animation.copy_keys") || s.clipboard.size() != 4) return fail(__LINE__);
    if (!exercise_ffd_reopened_clip(ids[11], 0)) return fail(__LINE__);
    if (!rejected(ids[11])) return fail(__LINE__);
    if (!exercise_ffd_reopened_clip(ids[7], 0)) return fail(__LINE__);
    if (!project.execute(CreateObject{"Child", ids[4], child_bind, {}, BoneDefinition{}}) ||
        !rejected(ids[7]) || !project.undo()) return fail(__LINE__);
    if (!project.execute(ReparentObject{ids[5], ids[3], ReparentMode::preserve_local}) ||
        !rejected(ids[7]) || !project.undo()) return fail(__LINE__);
    refresh();
    if (!exercise_ffd_reopened_clip(ids[7], 12000)) return fail(__LINE__);
    const auto transfer = [&](bool accept) {
        bool reviewed = false;
        QTimer::singleShot(0, this, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog || dialog->objectName() != "animation.bone-transfer") return;
            auto* tree = dialog->findChild<QTreeWidget*>();
            reviewed = tree && tree->topLevelItemCount() == 2 &&
                tree->topLevelItem(0)->text(0).contains("Root") &&
                tree->topLevelItem(1)->text(0).contains("Child");
            if (reviewed && accept) dialog->accept(); else dialog->reject();
        });
        return s.actions.invoke("animation.paste_keys") && reviewed;
    };
    const auto revision = project.revision();
    const auto history = project.history_usage();
    const auto dirty = project.dirty();
    const auto unchanged = [&] {
        return project.object(ids[7]) == destination_clip && project.revision() == revision &&
            project.dirty() == dirty && project.history_usage().undo_entries == history.undo_entries &&
            project.history_usage().redo_entries == history.redo_entries;
    };
    if (!transfer(false) || !unchanged() || !transfer(true) ||
        project.revision() != revision + 1 || project.history_usage().undo_entries != history.undo_entries + 1)
        return fail(__LINE__);
    const auto transferred = project.object(ids[7]);
    if (!transferred) return fail(__LINE__);
    const auto& tracks = std::get<AnimationDefinition>(transferred->rig).tracks;
    if (tracks.size() != 2) return fail(__LINE__);
    for (const auto& [target, channel, first, second] : std::array{
            std::tuple{ids[4], AnimationChannel::translation_x, 4., 12.},
            std::tuple{ids[5], AnimationChannel::translation_y, 2., 6.}}) {
        const auto track = std::ranges::find(tracks, target, &AnimationTrack::target);
        if (track == tracks.end() || track->channel != channel || track->keys.size() != 2 ||
            track->keys[0].time != 12000 || track->keys[1].time != 36000 ||
            track->keys[0].value != std::variant<double, std::string>{first} ||
            track->keys[1].value != std::variant<double, std::string>{second}) return fail(__LINE__);
    }
    std::set<std::uint64_t> identities;
    for (const auto& track : tracks) {
        const auto& source_tracks = std::get<AnimationDefinition>(source_clip->rig).tracks;
        const auto original = std::ranges::find(source_tracks, track.channel, &AnimationTrack::channel);
        if (original == source_tracks.end()) return fail(__LINE__);
        for (std::size_t k = 0; k < track.keys.size(); ++k)
            if (!track.keys[k].id || !identities.insert(track.keys[k].id).second ||
                track.keys[k].interpolation != original->keys[k].interpolation ||
                track.keys[k].handles != original->keys[k].handles) return fail(__LINE__);
    }
    if (!exercise_ffd_reopened_clip(ids[7], 24000)) return fail(__LINE__);
    s.viewport.prepare_authoring_frame();
    const auto root_tip = s.viewport.inspector_bone_tip(ids[4]);
    const auto child_tip = s.viewport.inspector_bone_tip(ids[5]);
    if (!root_tip || !child_tip || std::abs(root_tip->x - 48.) > 1e-6 ||
        std::abs(root_tip->y) > 1e-6 || std::abs(child_tip->x - 58.) > 1e-6 ||
        std::abs(child_tip->y - 4.) > 1e-6) {
        if (root_tip && child_tip) qWarning() << "Expected tips (48,0),(58,4), observed"
            << root_tip->x << root_tip->y << child_tip->x << child_tip->y;
        return fail(__LINE__);
    }
    if (!exercise_ffd_reopened_clip(ids[7], 12000)) return fail(__LINE__);
    const auto collision_revision = project.revision();
    const auto collision_history = project.history_usage();
    if (!transfer(true) || project.revision() != collision_revision ||
        project.history_usage().undo_entries != collision_history.undo_entries ||
        project.history_usage().redo_entries != collision_history.redo_entries ||
        project.object(ids[7]) != transferred) return fail(__LINE__);
    if (!s.actions.invoke("history.undo") || project.object(ids[7]) != destination_clip ||
        !s.actions.invoke("history.redo") || project.object(ids[7]) != transferred) return fail(__LINE__);

    if (!exercise_ffd_reopened_clip(ids[6], 12000)) return fail(__LINE__);
    s.viewport.select_objects({ids[1], ids[2]});
    if (!s.actions.invoke("animation.copy_bone_pose") || s.clipboard.size() != 14) return fail(__LINE__);
    const auto copied_pose = s.clipboard;
    if (!exercise_ffd_reopened_clip(ids[7], 48000) || !transfer(true)) return fail(__LINE__);
    const auto posed = project.object(ids[7]);
    if (!posed || posed == transferred) return fail(__LINE__);
    const auto& pose_tracks = std::get<AnimationDefinition>(posed->rig).tracks;
    if (pose_tracks.size() != 14) return fail(__LINE__);
    for (const auto& track : pose_tracks) {
        const auto key = std::ranges::find(track.keys, 48000, &AnimationKey::time);
        const double expected = track.target == ids[4] && track.channel == AnimationChannel::translation_x ? 8. :
            track.target == ids[5] && track.channel == AnimationChannel::translation_y ? 4. :
            track.channel == AnimationChannel::scale_x || track.channel == AnimationChannel::scale_y ? 1. : 0.;
        const auto source = track.target == ids[4] ? ids[1] : ids[2];
        const auto copied = std::ranges::find_if(copied_pose, [&](const auto& item) {
            return item.target == source && item.channel == track.channel;
        });
        if ((track.target != ids[4] && track.target != ids[5]) || key == track.keys.end() ||
            copied == copied_pose.end() || !copied->value || key->value != copied->value->value)
            return fail(__LINE__);
        const auto actual = std::get<double>(key->value);
        // Bézier inversion uses 48 binary64 bisections, so the independent midpoint
        // may differ by a few ULPs even though the copied value must remain exact.
        if (std::abs(actual - expected) > 1e-12) {
            qWarning() << "Pose channel" << static_cast<unsigned>(track.channel)
                       << "expected" << expected << "actual" << actual;
            return fail(__LINE__);
        }
    }
    if (project.object(ids[6]) != source_clip || project.object(ids[1]) != source_root ||
        project.object(ids[2]) != source_child || project.object(ids[4]) != target_root ||
        project.object(ids[5]) != target_child || !s.actions.invoke("history.undo") ||
        project.object(ids[7]) != transferred || !s.actions.invoke("history.redo") ||
        project.object(ids[7]) != posed) return fail(__LINE__);
    if (!exercise_ffd_reopened_clip(ids[7], 48000)) return fail(__LINE__);
    s.viewport.prepare_authoring_frame();
    const auto pose_tip = s.viewport.inspector_bone_tip(ids[5]);
    if (!pose_tip || std::abs(pose_tip->x - 58.) > 1e-6 || std::abs(pose_tip->y - 4.) > 1e-6)
        return fail(__LINE__);
    if (!project.execute(UpdateTransform{ids[2], {{}, {12, 0}}}) ||
        !exercise_ffd_reopened_clip(ids[7], 0) || !rejected(ids[7]) || !project.undo())
        return fail(__LINE__);
    QTemporaryDir directory;
    const auto path = directory.filePath("Transfer.dynamo");
    if (!directory.isValid() || !s.viewport.save_project(path) || !s.viewport.open_project(path) ||
        s.viewport.document().object(ids[7]) != posed || s.viewport.document().object(ids[6]) != source_clip ||
        !exercise_ffd_reopened_clip(ids[7], 48000)) return fail(__LINE__);
    const auto reopened_revision = s.viewport.document().revision();
    if (!s.actions.invoke("animation.paste_keys") || s.viewport.document().revision() != reopened_revision)
        return fail(__LINE__);
    qInfo("Native compatible bone rig key and pose transfer, rejection, exact history and reopen verified");
    return true;
}

bool AnimationPanel::exercise_dopesheet_scale() {
    auto& s = *state_;
    auto& project = s.viewport.document();
    const auto fail = [&](const char* step) {
        qWarning() << "Native Dopesheet scaling failed at" << step << s.status->text();
        return false;
    };
    if (!s.animating()) s.mode();
    if (!s.data || s.data->tracks.size() != 2 || s.data->duration != 96000) return fail("fixture clip");
    for (const auto& track : s.data->tracks)
        if (track.keys.size() != 3 || track.keys[0].time != 0 ||
            track.keys[1].time != 48000 || track.keys[2].time != 96000)
            return fail("fixture key times");
    const auto before = project.object(s.id);
    if (!before) return fail("fixture clip record");
    const auto select_keys = [&] {
        s.selected_keys.clear();
        for (const auto& track : s.data->tracks) {
            s.selected_keys.insert(track.keys[0].id);
            s.selected_keys.insert(track.keys[1].id);
        }
    };
    const auto scale = [&](double factor, bool accept) {
        bool delivered = false;
        QTimer::singleShot(0, this, [&] {
            auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* spin = dialog->findChild<QDoubleSpinBox*>();
            if (!spin) { dialog->reject(); return; }
            spin->setValue(factor);
            delivered = true;
            if (accept) dialog->accept();
            else dialog->reject();
        });
        return s.actions.invoke("animation.scale_time") && delivered;
    };
    const auto revision = project.revision();
    const auto history = project.history_usage();
    const auto dirty = project.dirty();
    const auto unchanged = [&] {
        return project.object(s.id) == before && project.revision() == revision && project.dirty() == dirty &&
            project.history_usage().undo_entries == history.undo_entries &&
            project.history_usage().redo_entries == history.redo_entries;
    };
    select_keys();
    if (!scale(0.5, false) || !unchanged()) return fail("Cancel");
    if (!scale(3, true) || !unchanged() || !s.status->text().contains("outside the animation"))
        return fail("range rejection");
    if (!scale(2, true) || !unchanged()) return fail("collision rejection");
    auto expected = *before;
    for (auto& track : std::get<AnimationDefinition>(expected.rig).tracks) track.keys[1].time = 24000;
    const auto selected = s.selected_keys;
    s.filter->setText("No matching animation channel");
    if (s.channels->count() != 0 || s.selected_keys != selected || !scale(0.5, true) ||
        project.object(s.id) != expected || project.revision() != revision + 1 ||
        project.history_usage().undo_entries != history.undo_entries + 1)
        return fail("cross-channel scale while filtered");
    s.filter->clear();
    if (!s.actions.invoke("history.undo") || project.object(s.id) != before ||
        !s.actions.invoke("history.redo") || project.object(s.id) != expected)
        return fail("exact Undo and Redo");
    const auto clean_roundtrip = [&](const auto& previous, const auto& next, auto&& action) {
        const auto prior = project.revision();
        const auto depth = project.history_usage().undo_entries;
        return action() && project.object(s.id) == next && project.revision() == prior + 1 &&
            project.history_usage().undo_entries == depth + 1 &&
            s.actions.invoke("history.undo") && project.object(s.id) == previous &&
            s.actions.invoke("history.redo") && project.object(s.id) == next;
    };
    const auto offset = [&](int frames) {
        bool delivered = false;
        QTimer::singleShot(0, this, [&] {
            auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* field = dialog->findChild<QSpinBox*>();
            if (!field) { dialog->reject(); return; }
            field->setValue(frames);
            delivered = field->value() == frames;
            dialog->accept();
        });
        return s.actions.invoke("animation.offset_time") && delivered;
    };
    s.selected_keys = selected;
    const auto before_rejection = project.revision();
    if (!offset(-1) || project.revision() != before_rejection || project.object(s.id) != expected)
        return fail("negative offset before clip start");
    auto shifted = expected;
    for (auto& row : std::get<AnimationDefinition>(shifted.rig).tracks) {
        row.keys[0].time = 2000;
        row.keys[1].time = 26000;
    }
    if (!clean_roundtrip(expected, shifted, [&] { return offset(1); })) return fail("offset and history");
    s.selected_keys = selected;
    auto reversed = shifted;
    for (auto& row : std::get<AnimationDefinition>(reversed.rig).tracks) {
        std::swap(row.keys[0], row.keys[1]);
        row.keys[0].time = 2000;
        row.keys[1].time = 26000;
    }
    if (!clean_roundtrip(shifted, reversed, [&] { return s.actions.invoke("animation.reverse_time"); }))
        return fail("reverse times and history");
    s.selected_keys = selected;
    if (!s.actions.invoke("animation.copy_keys")) return fail("copy timing pattern");
    const auto source_id = s.id;
    const auto destination = std::ranges::find_if(s.ids, [&](const auto candidate) {
        const auto record = project.object(candidate);
        return record && record->name == "Signal";
    });
    if (destination == s.ids.end()) return fail("compatible destination clip");
    s.choose(*destination);
    s.seek(30000);
    const auto destination_before = project.object(s.id);
    if (!destination_before) return fail("destination record");
    const auto paste_revision = project.revision();
    const auto paste_history = project.history_usage().undo_entries;
    if (!s.actions.invoke("animation.paste_hold") || project.revision() != paste_revision + 1 ||
        project.history_usage().undo_entries != paste_history + 1 || project.object(source_id) != reversed)
        return fail("hold paste transaction and source");
    const auto pasted = project.object(s.id);
    const auto& source = std::get<AnimationDefinition>(reversed.rig);
    const auto& target = std::get<AnimationDefinition>(pasted->rig);
    for (const auto& row : source.tracks) {
        const auto track = std::ranges::find_if(target.tracks, [&](const auto& item) {
            return item.target == row.target && item.channel == row.channel;
        });
        if (track == target.tracks.end() || track->keys.size() != 2) return fail("held channels");
        for (std::size_t index = 0; index < 2; ++index) {
            const auto& key = track->keys[index];
            if (key.time != (index == 0 ? 30000 : 54000) || key.value != row.keys[index].value ||
                key.interpolation != Interpolation::stepped)
                return fail("held relative ticks, values and interpolation");
        }
    }
    const auto collision_revision = project.revision();
    if (!s.actions.invoke("animation.paste_hold") || project.revision() != collision_revision ||
        project.object(s.id) != pasted || !s.actions.invoke("history.undo") ||
        project.object(s.id) != destination_before || !s.actions.invoke("history.redo") ||
        project.object(s.id) != pasted || project.object(source_id) != reversed)
        return fail("hold collision and exact history");
    qInfo("Native key offset, reversal, stepped cross-clip paste and exact history verified");
    qInfo("Native Dopesheet multi-channel scale, filtering, atomic rejection and history verified");
    return true;
}

bool AnimationPanel::exercise() {
    const auto failed = [](int line) { qWarning("Animation workflow failed at line %d", line); return false; };
    auto& s = *state_;
    if (!s.compiled || !s.active_track() || s.active_track()->keys.size() < 2)
        return failed(__LINE__);
    if (!s.animating())
        s.mode();
    const auto first = s.active_track()->keys.front();
    const auto target = s.active_track()->target;
    const auto property = s.active_track()->channel;
    const auto revision = s.viewport.document().revision();
    const auto pixel = [&](AnimationTick at) {
        return QPointF(s.timeline->x(at), s.timeline->track_center());
    };
    const auto synthesize = [&](QEvent::Type type, QPointF at, Qt::MouseButton button,
                                Qt::MouseButtons buttons) {
        QMouseEvent event(type, at, at, button, buttons, {});
        QCoreApplication::sendEvent(s.timeline, &event);
    };
    const auto destination = animation_time(2, s.data->frames_per_second).value();
    synthesize(QEvent::MouseButtonPress, pixel(first.time), Qt::LeftButton, Qt::LeftButton);
    synthesize(QEvent::MouseMove, pixel(destination), Qt::NoButton, Qt::LeftButton);
    if (s.viewport.document().revision() != revision)
        return failed(__LINE__);
    synthesize(QEvent::MouseButtonRelease, pixel(destination), Qt::LeftButton, {});
    if (s.viewport.document().revision() != revision + 1)
        return failed(__LINE__);
    auto current = s.viewport.document().object(s.id);
    const auto& edited_clip = std::get<AnimationDefinition>(current->rig);
    const auto track = std::ranges::find_if(
        edited_clip.tracks, [&](const auto& row) { return row.target == target && row.channel == property; });
    if (track == edited_clip.tracks.end() || track->keys.front().id != first.id ||
        track->keys.front().time != destination)
        return failed(__LINE__);
    if (!s.viewport.document().undo())
        return failed(__LINE__);
    refresh();
    if (s.active_track()->keys.front().time != first.time)
        return failed(__LINE__);
    const auto batch_before = s.viewport.document().object(s.id);
    const auto batch_revision = s.viewport.document().revision();
    const auto batch_history = s.viewport.document().history_usage();
    auto expected = *batch_before;
    constexpr std::array values{0.125, -0.25, 0.875, 1.25};
    const auto selection_before_batch = s.selected_keys;
    s.selected_keys.clear();
    for (auto& row : std::get<AnimationDefinition>(expected.rig).tracks) {
        auto& key = row.keys.front();
        s.selected_keys.insert(key.id);
        key.interpolation = Interpolation::bezier;
        key.handles = values;
    }
    bool invalid_blocked = false;
    QTimer::singleShot(0, this, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog || dialog->objectName() != "animation.interpolation.dialog") return;
        auto* mode = dialog->findChild<QComboBox*>("animation.interpolation.mode");
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        std::array<QDoubleSpinBox*, 4> fields{};
        for (std::size_t index = 0; index < fields.size(); ++index)
            fields[index] = dialog->findChild<QDoubleSpinBox*>(QStringLiteral("animation.interpolation.handle.%1").arg(index));
        if (!mode || !buttons || std::ranges::find(fields, nullptr) != fields.end()) { dialog->reject(); return; }
        mode->setCurrentIndex(static_cast<int>(Interpolation::bezier));
        fields[0]->setValue(1);
        fields[2]->setValue(0);
        invalid_blocked = !buttons->button(QDialogButtonBox::Ok)->isEnabled();
        for (std::size_t index = 0; index < fields.size(); ++index) fields[index]->setValue(values[index]);
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    if (!s.actions.invoke("animation.curve") || !invalid_blocked ||
        s.viewport.document().object(s.id) != expected || s.viewport.document().revision() != batch_revision + 1 ||
        s.viewport.document().history_usage().undo_entries != batch_history.undo_entries + 1 ||
        !s.actions.invoke("history.undo") || s.viewport.document().object(s.id) != batch_before ||
        !s.actions.invoke("history.redo") || s.viewport.document().object(s.id) != expected ||
        !s.actions.invoke("history.undo") || s.viewport.document().object(s.id) != batch_before)
        return failed(__LINE__);
    s.selected_keys = selection_before_batch;
    if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
    qInfo("Native Graph multi-channel numeric interpolation, invalid handles and exact history verified");
    auto* tabs = findChild<QTabWidget*>();
    if (!tabs)
        return failed(__LINE__);
    tabs->setCurrentWidget(s.graph_page);
    s.curve->selected = {first.id};
    const auto controls = s.curve->bezier_handles();
    if (!controls)
        return failed(__LINE__);
    const auto handle_position = controls->handles.front();
    const auto curve_event = [&](QEvent::Type type, QPointF at, Qt::MouseButton button,
                                 Qt::MouseButtons buttons) {
        QMouseEvent event(type, at, at, button, buttons, {});
        QCoreApplication::sendEvent(s.curve, &event);
    };
    const auto graph_revision = s.viewport.document().revision();
    curve_event(QEvent::MouseButtonPress, handle_position, Qt::LeftButton, Qt::LeftButton);
    curve_event(QEvent::MouseMove, handle_position + QPointF(8, -8), Qt::NoButton, Qt::LeftButton);
    if (s.viewport.document().revision() != graph_revision)
        return failed(__LINE__);
    curve_event(QEvent::MouseButtonRelease, handle_position + QPointF(8, -8), Qt::LeftButton, {});
    if (s.viewport.document().revision() != graph_revision + 1 ||
        s.active_track()->keys.front().handles == first.handles)
        return failed(__LINE__);
    if (!s.viewport.document().undo())
        return failed(__LINE__);
    refresh();
    s.playback.seek(0);
    const auto* loop_button = s.repeat_button;
    auto* next_button = findChild<QPushButton*>("animation.next_frame");
    auto* previous_button = findChild<QPushButton*>("animation.previous_frame");
    const auto transport_revision = s.viewport.document().revision();
    const auto transport_history = s.viewport.document().history_usage();
    if (!next_button || !previous_button || !loop_button) return failed(__LINE__);
    next_button->click();
    if (s.timeline->playhead != animation_time(1, s.data->frames_per_second) ||
        s.curve->playhead != s.timeline->playhead ||
        s.timeline->ruler_fps != s.data->frames_per_second) return failed(__LINE__);
    previous_button->click();
    if (s.playback.time() != 0) return failed(__LINE__);
    const bool was_looping = s.looping;
    s.repeat_button->click();
    if (s.looping == was_looping || loop_button->isChecked() != s.looping) return failed(__LINE__);
    s.repeat_button->click();
    const auto after_transport = s.viewport.document().history_usage();
    if (s.looping != was_looping || loop_button->isChecked() != was_looping ||
        s.viewport.document().revision() != transport_revision ||
        after_transport.undo_entries != transport_history.undo_entries ||
        after_transport.redo_entries != transport_history.redo_entries) return failed(__LINE__);
    qInfo("Native Timeline transport, frame ruler and exact history verified");
    const auto send = [&](Qt::KeyboardModifiers modifiers, QString text) {
        QKeyEvent event(QEvent::KeyPress, Qt::Key_R, modifiers, std::move(text));
        QCoreApplication::sendEvent(&s.viewport, &event);
    };
    send({}, "r");
    if (s.playback.time() != animation_time(1, s.data->frames_per_second))
        return failed(__LINE__);
    send(Qt::ShiftModifier, "R");
    if (s.playback.time() != animation_time(11, s.data->frames_per_second))
        return failed(__LINE__);
    s.filter->setText("No matching animation channel");
    if (s.channels->count() != 0)
        return failed(__LINE__);
    s.filter->clear();
    if (s.channels->count() < 2)
        return failed(__LINE__);
    const auto before_key = s.viewport.document().revision();
    const std::array fixture_edit{ViewportScene::BoneTransformEdit{target, {}, {}, {{}, {3, 5}}}};
    if (!s.bone_edit(fixture_edit)) return failed(__LINE__);
    if (s.viewport.document().revision() != before_key)
        return failed(__LINE__);
    QKeyEvent key(QEvent::KeyPress, Qt::Key_K, {}, "k");
    QCoreApplication::sendEvent(&s.viewport, &key);
    if (s.viewport.document().revision() != before_key + 1 || !s.viewport.document().undo())
        return failed(__LINE__);
    refresh();
    tabs->setCurrentWidget(s.dope_scroll);
    if (s.timeline->lanes.size() < 2)
        return failed(__LINE__);
    const auto aligned_rows = [&] {
        std::size_t index = 0;
        for (auto* item = s.hierarchy->topLevelItem(0); item; item = s.hierarchy->itemBelow(item)) {
            if (!item->data(0, Qt::UserRole + 2).isValid()) continue;
            if (index >= s.timeline->lanes.size()) return false;
            const auto& lane = s.timeline->lanes[index];
            const auto bounds = s.hierarchy->visualItemRect(item);
            const auto center = s.hierarchy->viewport()->mapToGlobal(bounds.center()).y();
            if (bounds.height() != dopesheet_row_height ||
                lane.track != &s.data->tracks[static_cast<std::size_t>(item->data(0, Qt::UserRole + 2).toInt())] ||
                center != s.timeline->mapToGlobal(QPoint(0, s.timeline->lane_center(index))).y())
                return false;
            ++index;
        }
        return index == s.timeline->lanes.size();
    };
    const auto original_height = s.timeline->minimumHeight();
    s.timeline->setMinimumHeight(std::max(original_height, s.dope_scroll->viewport()->height() + 69));
    QCoreApplication::processEvents();
    auto* scroll = s.dope_scroll->verticalScrollBar();
    const auto scroll_end = scroll->maximum();
    const auto origin = s.timeline->mapToGlobal(QPoint()).y();
    if (scroll_end < dopesheet_row_height || !aligned_rows())
        return failed(__LINE__);
    scroll->setValue(dopesheet_row_height);
    if (s.timeline->mapToGlobal(QPoint()).y() != origin - dopesheet_row_height || !aligned_rows())
        return failed(__LINE__);
    scroll->setValue(0);
    s.timeline->setMinimumHeight(original_height);
    const auto left = s.timeline->x(0);
    const auto top = s.timeline->lane_center(0) - 11.0;
    const auto bottom = s.timeline->lane_center(1) + 8.0;
    synthesize(QEvent::MouseButtonPress, {left + 2, top}, Qt::LeftButton, Qt::LeftButton);
    synthesize(QEvent::MouseMove, {left + 6, bottom}, Qt::NoButton, Qt::LeftButton);
    synthesize(QEvent::MouseButtonRelease, {left + 6, bottom}, Qt::LeftButton, {});
    if (s.selection().size() != 2 || s.timeline->selected != s.curve->selected)
        return failed(__LINE__);
    const auto group = s.selection();
    s.collapsed.insert(s.data->rig);
    s.refresh_channels();
    s.draw();
    if (!s.timeline->lanes.empty() || s.selection() != group)
        return failed(__LINE__);
    s.collapsed.clear();
    s.refresh_channels();
    s.draw();
    const auto phase = s.viewport.document().revision();
    const auto start = s.active_track()->keys.front();
    synthesize(QEvent::MouseButtonPress, pixel(start.time), Qt::LeftButton, Qt::LeftButton);
    synthesize(QEvent::MouseMove, pixel(destination), Qt::NoButton, Qt::LeftButton);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
    QCoreApplication::sendEvent(s.timeline, &escape);
    synthesize(QEvent::MouseButtonRelease, pixel(destination), Qt::LeftButton, {});
    if (s.viewport.document().revision() != phase)
        return failed(__LINE__);
    synthesize(QEvent::MouseButtonPress, pixel(start.time), Qt::LeftButton, Qt::LeftButton);
    synthesize(QEvent::MouseMove, pixel(destination), Qt::NoButton, Qt::LeftButton);
    synthesize(QEvent::MouseButtonRelease, pixel(destination), Qt::LeftButton, {});
    if (s.viewport.document().revision() != phase + 1 || s.data->tracks[0].keys.front().time != destination ||
        s.data->tracks[1].keys.front().time != destination)
        return failed(__LINE__);
    s.copy_keys();
    s.playback.seek(destination);
    s.paste_keys(); // Occupied destination must reject the entire group.
    if (s.viewport.document().revision() != phase + 1)
        return failed(__LINE__);
    s.playback.seek(destination * 3);
    s.paste_keys();
    if (s.viewport.document().revision() != phase + 2)
        return failed(__LINE__);
    s.delete_keys();
    if (s.viewport.document().revision() != phase + 3 || !s.viewport.document().undo())
        return failed(__LINE__);
    refresh();
    if (s.data->tracks[0].keys.front().id != start.id ||
        s.data->tracks[1].keys.front().time != destination) return failed(__LINE__);
    const auto track_rows = s.hierarchy->findItems("*", Qt::MatchWildcard | Qt::MatchRecursive);
    std::vector<QTreeWidgetItem*> leaves;
    for (auto* row : track_rows)
        if (row->data(0, Qt::UserRole + 2).isValid()) leaves.push_back(row);
    if (leaves.size() < 2) return failed(__LINE__);
    s.hierarchy->setCurrentItem(leaves[0], 0, QItemSelectionModel::ClearAndSelect);
    leaves[1]->setSelected(true);
    const auto kept_keys = s.selected_keys;
    if (s.selected_tracks.size() != 2) return failed(__LINE__);
    s.filter->setText("Nothing matches");
    s.filter->clear();
    if (s.selected_tracks.size() != 2 || s.hierarchy->selectedItems().size() != 2 ||
        s.selected_keys != kept_keys || s.curve->track != s.timeline->track || s.curve->lanes.size() != 1)
        return failed(__LINE__);
    auto& project = s.viewport.document();
    std::vector<ObjectId> siblings;
    std::vector<ObjectId> parents{s.data->rig};
    for (std::size_t index = 0; index < parents.size(); ++index) {
        siblings.clear();
        for (const auto child : project.children(parents[index]))
            if (std::holds_alternative<BoneDefinition>(project.object(child)->rig)) siblings.push_back(child);
        if (siblings.size() >= 2) break;
        parents.insert(parents.end(), siblings.begin(), siblings.end());
    }
    if (siblings.size() < 2) return failed(__LINE__);
    siblings.resize(2);
    s.auto_key = true;
    s.viewport.requestActivate();
    QCoreApplication::processEvents();
    s.viewport.select_objects(siblings);
    const auto tick = s.playback.time();
    const auto before_group = project.object(s.id);
    const auto original = project.object(siblings.front())->local;
    const auto prior_revision = project.revision();
    if (!s.viewport.exercise_group_drag()) return failed(__LINE__);
    const auto result = project.object(s.id);
    if (!result || project.revision() != prior_revision + 1 || result == before_group ||
        project.object(siblings.front())->local != original) {
        qWarning() << "Animate group key revision" << project.revision() << prior_revision
                   << "pending" << s.pending.size() << "focused" << QApplication::focusWidget();
        return failed(__LINE__);
    }
    const auto& clip = std::get<AnimationDefinition>(result->rig);
    for (const auto bone : siblings)
        if (std::ranges::none_of(clip.tracks, [&](const auto& track) {
                return track.target == bone && track.channel == AnimationChannel::translation_x &&
                       std::ranges::any_of(track.keys, [&](const auto& key) { return key.time == tick; });
            })) return failed(__LINE__);
    if (!project.undo() || project.object(s.id) != before_group || !project.redo() || project.object(s.id) != result)
        return failed(__LINE__);
    s.auto_key = false;
    refresh();
    const auto manual_revision = project.revision();
    if (!s.viewport.exercise_group_drag() || s.pending.empty() || project.revision() != manual_revision ||
        !s.actions.invoke("animation.key_edited") || !s.pending.empty() ||
        project.revision() != manual_revision + 1 || project.object(siblings.front())->local != original)
        return failed(__LINE__);
    const auto manual = project.object(s.id);
    if (manual == result || !project.undo() || project.object(s.id) != result ||
        !project.redo() || project.object(s.id) != manual)
        return failed(__LINE__);
    s.auto_key = true;
    qInfo("Animate viewport drag verified atomic Auto Key and Key Edited, preserved Setup and verified undo/redo");
    return exercise_events();
}

bool AnimationPanel::exercise_events() {
    const auto fail = [](int line) { qWarning("Animation event authoring failed at line %d", line); return false; };
    auto& s = *state_;
    auto& project = s.viewport.document();
    const auto previous_id = s.id;
    const auto previous_time = s.playback.time();
    const auto created = project.execute(CreateObject{"Event Fixture", {}, {}, {},
        AnimationDefinition{s.data->rig, 48000, 24, std::pair<AnimationTick, AnimationTick>{0, 48000}}});
    if (!created || created->created_objects.size() != 1) return fail(__LINE__);
    const auto clip_id = created->created_objects.front();
    if (!exercise_ffd_reopened_clip(clip_id, 24000)) return fail(__LINE__);
    const auto read = [&] { return std::get<AnimationDefinition>(project.object(clip_id)->rig); };
    const auto submit = [&](int index, const char* name, AnimationTick tick, int type, const char* payload,
                            bool cancel = false, bool erase = false) {
        bool delivered = false;
        QObject callbacks;
        QTimer::singleShot(0, &callbacks, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* events = dialog->findChild<QComboBox*>("events.event");
            auto* name_field = dialog->findChild<QLineEdit*>("events.name");
            auto* tick_field = dialog->findChild<QLineEdit*>("events.tick");
            auto* type_field = dialog->findChild<QComboBox*>("events.type");
            auto* value = dialog->findChild<QLineEdit*>("events.value");
            auto* boolean = dialog->findChild<QComboBox*>("events.boolean");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            if (!events || index >= events->count() || !name_field || !tick_field || !type_field ||
                !value || !boolean || !buttons) { dialog->reject(); return; }
            events->setCurrentIndex(index);
            name_field->setText(QString::fromLatin1(name));
            tick_field->setText(QString::number(tick));
            type_field->setCurrentIndex(type);
            value->setText(QString::fromLatin1(payload));
            boolean->setCurrentIndex(1);
            auto* button = buttons->button(cancel ? QDialogButtonBox::Cancel : QDialogButtonBox::Ok);
            if (erase) {
                const auto items = buttons->buttons();
                const auto found = std::ranges::find_if(items, [&](auto* candidate) {
                    return buttons->buttonRole(candidate) == QDialogButtonBox::DestructiveRole;
                });
                if (found == items.end()) { dialog->reject(); return; }
                button = qobject_cast<QPushButton*>(*found);
            }
            if (!button || !button->isEnabled()) { dialog->reject(); return; }
            delivered = true;
            button->click();
        });
        return s.actions.invoke("animation.events") && delivered;
    };

    auto expected = read();
    if (!expected.events.empty()) return fail(__LINE__);
    const auto revision = project.revision();
    const auto history = project.history_usage();
    if (!submit(0, "Cancelled", 24000, 0, "", true) || read() != expected ||
        project.revision() != revision || project.history_usage().undo_entries != history.undo_entries ||
        project.history_usage().redo_entries != history.redo_entries) return fail(__LINE__);
    if (!submit(0, "Start", 0, 0, "") || !submit(0, "Flag", 24000, 1, "") ||
        !submit(0, "Amount", 24000, 2, "2.5") || !submit(0, "End", 48000, 3, "done"))
        return fail(__LINE__);
    expected.events = {{1, 0, "Start", {}}, {2, 24000, "Flag", true},
                       {3, 24000, "Amount", 2.5}, {4, 48000, "End", std::string("done")}};
    expected.last_identity = 4;
    if (read() != expected || project.revision() != revision + 4 ||
        project.history_usage().undo_entries != history.undo_entries + 4) return fail(__LINE__);
    const auto events_revision = project.revision();
    if (!submit(3, "Amount", 24000, 2, "2.5") || project.revision() != events_revision ||
        !submit(3, "Amount edited", 12000, 2, "-3.25")) return fail(__LINE__);
    auto edited = expected;
    edited.events[2] = {3, 12000, "Amount edited", -3.25};
    std::swap(edited.events[1], edited.events[2]);
    if (read() != edited || project.revision() != events_revision + 1 ||
        !s.actions.invoke("history.undo") || read() != expected ||
        !s.actions.invoke("history.redo") || read() != edited ||
        !s.actions.invoke("history.undo") || read() != expected ||
        !submit(3, "", 0, 0, "", false, true)) return fail(__LINE__);
    auto removed = expected;
    removed.events.erase(removed.events.begin() + 2);
    if (read() != removed || !s.actions.invoke("history.undo") || read() != expected)
        return fail(__LINE__);

    s.timeline->zoom = 1;
    s.timeline->offset = 0;
    s.draw();
    QImage timeline(s.timeline->size(), QImage::Format_ARGB32_Premultiplied);
    if (timeline.isNull()) return fail(__LINE__);
    s.timeline->render(&timeline);
    const auto marker_x = static_cast<int>(std::lround(s.timeline->x(24000)));
    if (timeline.pixelColor(marker_x, 18) != QColor(201, 163, 255)) return fail(__LINE__);

    auto compiled_events = compile_animation(project, clip_id);
#ifdef FOUNDATION_VIEWPORT_FORMAT
    QTemporaryDir saved;
    if (!saved.isValid()) return fail(__LINE__);
    const std::filesystem::path path(saved.filePath("events.dynamo").toStdU16String());
    if (!ProjectFormat::save(project, path)) return fail(__LINE__);
    const auto reopened = ProjectFormat::load(path);
    if (!reopened || (*reopened)->object(clip_id) != project.object(clip_id)) return fail(__LINE__);
    const auto before = ProjectFormat::encode(project);
    const auto after = ProjectFormat::encode(**reopened);
    if (!before || !after || *before != *after) return fail(__LINE__);
    compiled_events = compile_animation(**reopened, clip_id);
#endif
    if (!compiled_events) return fail(__LINE__);
    AnimationPlayback clock;
    clock.bind(*compiled_events);
    clock.repeat(true);
    std::vector<AnimationEvent> delivered;
    const auto dispatch = [&](AnimationTick elapsed, std::size_t limit = 1024) {
        delivered.clear();
        return clock.advance_events(elapsed, [&](const AnimationEvent& event) { delivered.push_back(event); }, limit);
    };
    clock.play();
    if (!dispatch(24000) || delivered != std::vector{expected.events[1], expected.events[2]} ||
        !dispatch(24001) || delivered != std::vector{expected.events[3], expected.events[0]})
        return fail(__LINE__);
    clock.seek(48000);
    clock.play(true);
    if (!dispatch(24000) || delivered != std::vector{expected.events[2], expected.events[1]} ||
        !dispatch(24001) || delivered != std::vector{expected.events[0], expected.events[3]})
        return fail(__LINE__);
    clock.seek(0);
    clock.play();
    if (dispatch(24000, 1) || delivered != std::vector{expected.events[1]} ||
        clock.time() != 24000) return fail(__LINE__);
    if (!exercise_ffd_reopened_clip(previous_id, previous_time)) return fail(__LINE__);
    qInfo("Native typed animation events, timeline markers, exact history and directional repeat delivery verified");
    return true;
}

bool AnimationPanel::measure_timeline() {
    const auto report = [](const char* label, int keys, std::array<qint64, 100> samples) {
        std::ranges::sort(samples);
        qInfo() << label << keys << (samples[49] + samples[50]) / 2 << samples[94] << samples[98];
    };
    for (const int keys : {120, 1200}) {
        std::set<std::uint64_t> key_selection;
        AnimationCanvas canvas(false, nullptr, key_selection);
        canvas.resize(900, 300);
        canvas.duration = static_cast<AnimationTick>(keys - 1) * 2000;
        canvas.ruler_fps = 24;
        std::array<AnimationTrack, 32> rows;
        std::uint64_t identity = 0;
        for (std::size_t index = 0; index < rows.size(); ++index) {
            auto& track = rows[index];
            for (int i = 0; i < keys; ++i)
                track.keys.push_back({++identity, static_cast<AnimationTick>(i) * 2000, 0.0});
            canvas.lanes.push_back({&track, QStringLiteral("Rig / Bone %1 / Translate X").arg(index + 1),
                                    static_cast<int>(index)});
        }
        canvas.track = &rows.front();
        QImage image(canvas.size(), QImage::Format_ARGB32_Premultiplied);
        canvas.render(&image);
        std::array<qint64, 100> samples;
        QElapsedTimer clock;
        for (auto& sample : samples) {
            clock.start();
            canvas.render(&image);
            sample = clock.nsecsElapsed();
        }
        report("timeline_paint_ns", keys, samples);

        // Keep the production scroll area and canvas, with a deterministic viewport size.
        QScrollArea scroll;
        scroll.resize(900, 300);
        auto* sheet = new AnimationCanvas(false, &scroll, key_selection);
        sheet->lanes = canvas.lanes;
        sheet->track = canvas.track;
        sheet->duration = canvas.duration;
        sheet->ruler_fps = canvas.ruler_fps;
        sheet->resize(870, 25 + static_cast<int>(rows.size()) * 23);
        scroll.setWidget(sheet);
        scroll.render(&image);
        auto* scrollbar = scroll.verticalScrollBar();
        if (scrollbar->maximum() < 230) {
            qWarning("Timeline benchmark did not create a scrollable range");
            return false;
        }
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const auto next = i % 2 == 0 ? 230 : 0;
            clock.start();
            scrollbar->setValue(next);
            scroll.viewport()->render(&image);
            samples[i] = clock.nsecsElapsed();
            if (scrollbar->value() != next || sheet->pos().y() != -next) {
                qWarning("Timeline benchmark failed to scroll the canvas");
                return false;
            }
        }
        report("timeline_scroll_paint_ns", keys, samples);

        for (int i = 0; i < keys; ++i)
            rows.front().keys[static_cast<std::size_t>(i)].value = i % 2 == 0 ? -0.5 : 0.5;
        AnimationCanvas graph(true, nullptr, key_selection);
        graph.resize(900, 300);
        graph.track = &rows.front();
        graph.duration = canvas.duration;
        graph.ruler_fps = canvas.ruler_fps;
        graph.render(&image);
        const QPointF anchor(450, 120);
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const auto before = graph.zoom;
            const auto direction = i % 2 == 0 ? 1 : -1;
            QWheelEvent wheel(anchor, graph.mapToGlobal(anchor.toPoint()), {}, {0, direction * 120},
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            clock.start();
            QApplication::sendEvent(&graph, &wheel);
            graph.render(&image);
            samples[i] = clock.nsecsElapsed();
            if ((graph.zoom - before) * direction <= 0) {
                qWarning("Graph benchmark did not change zoom");
                return false;
            }
        }
        report("graph_zoom_paint_ns", keys, samples);
    }
    if (qEnvironmentVariableIsSet("DYNAMO_MEASURE_LIVE_TIMELINE")) {
        auto& s = *state_;
        auto& project = s.viewport.document();
        const auto clips = project.children();
        const auto clip = std::ranges::find_if(clips, [&](ObjectId id) {
            const auto object = project.object(id);
            return object && object->name == "Torso Bend" && std::holds_alternative<AnimationDefinition>(object->rig);
        });
        if (clip == clips.end()) return false;
        s.choose(*clip);
        if (!s.animating()) s.mode();
        refresh();
        if (!s.compiled || !s.timeline->isVisible()) return false;
        s.playback.seek(0);
        const auto revision = project.revision();
        const auto history = project.history_usage();
        QEventLoop loop;
        unsigned samples = 0;
        bool valid = true;
        std::array<qint64, 20> timings{};
        auto previous = s.playback.time();
        s.viewport.observe_outline_frames([&] {
            const auto tick = s.playback.time();
            if (tick <= previous || samples == timings.size()) return;
            previous = tick;
            const QPointF anchor(s.timeline->width() / 2.0, 20);
            const int direction = samples % 2 == 0 ? 1 : -1;
            const auto zoom = s.timeline->zoom;
            QWheelEvent wheel(anchor, s.timeline->mapToGlobal(anchor.toPoint()), {}, {0, direction * 120},
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QElapsedTimer elapsed;
            elapsed.start();
            QApplication::sendEvent(s.timeline, &wheel);
            timings[samples++] = elapsed.nsecsElapsed();
            valid = (s.timeline->zoom - zoom) * direction > 0 && project.revision() == revision;
            if (!valid || samples == timings.size()) loop.quit();
        });
        QTimer::singleShot(2000, &loop, &QEventLoop::quit);
        const bool playing = s.actions.invoke("animation.play_forward");
        if (playing) loop.exec();
        s.viewport.observe_outline_frames({});
        pause_deformation_playback();
        if (!playing || !valid || samples != timings.size() || project.revision() != revision ||
            project.history_usage().undo_entries != history.undo_entries ||
            project.history_usage().redo_entries != history.redo_entries) {
            qWarning() << "Live timeline probe failed" << playing << valid << samples << previous;
            return false;
        }
        std::ranges::sort(timings);
        qInfo() << "live_timeline_zoom_ns" << samples << (timings[9] + timings[10]) / 2
                << timings[18] << timings[19];
    }
    qInfo("Timeline scroll and Graph zoom measurements completed");
    return true;
}

} // namespace foundation
