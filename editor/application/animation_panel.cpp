#include <QEventLoop>
#include <QDir>
#include <QFileInfo>
#include <QFileDialog>
#include <QSaveFile>
#include "audio_output.hpp"
#include <foundation/audio.hpp>
#include <QFile>
#include "animation_panel.hpp"
#include "dock_tab_header.hpp"
#include "menu_organizer.hpp"
#ifdef FOUNDATION_PYTHON
#include "python_console.hpp"
#endif
#ifdef FOUNDATION_VIEWPORT_FORMAT
#include <foundation/project_format.hpp>
#endif
#include "../transform_components.hpp"
#include "renderer/png.hpp"

#include <QApplication>
#include <QActionGroup>
#include <QToolButton>
#include <QWidgetAction>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QSpinBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPersistentModelIndex>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QScopeGuard>
#include <QSettings>
#include <QStatusBar>
#include <QSplitter>
#include <QSlider>
#include <QStyleOptionSlider>
#include <QStylePainter>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <ranges>
#include <set>

namespace foundation {
namespace {

struct TimelineLayoutProfile {
    struct Preset {
        const char* id;
        int channel_min;
        double channel_fraction;
        int header_rows;
        bool top_views;
        bool tools;
        bool bottom_views;
        bool zoom_controls;
        bool grouped_channels;
    };
    static constexpr Preset spine{"spine", 120, 0.0, 1, true, true, false, true, true};
    static constexpr Preset unity{"unity", 220, 0.30, 2, false, false, true, false, false};
    static constexpr auto exclusive_timing_setting = "timeline/exclusiveTimingModes";
    static constexpr auto profile_setting = "timeline/layoutProfile";
    static constexpr auto unity_width_setting = "timeline/unityChannelWidth";
    static constexpr int unity_clip_max_width = 220;
    static constexpr int unity_clip_min_width = 42;
    static constexpr int unity_left_inset = 8;
    static constexpr int unity_header_row_height = 24;
    static constexpr int channel_default_width = 200;
    static constexpr int channel_min_width = 120;
    static constexpr int timeline_min_width = 180;
    static constexpr auto channel_width_setting = "timeline/channelWidth";
    static constexpr int divider_width = 4;
    static constexpr int tree_indentation = 9;
    static constexpr int zoom_control_width = 24;
    static constexpr int zoom_slider_width = 84;
    static constexpr int zoom_steps = 200;
    static constexpr double maximum_zoom = 100;
    static constexpr int time_scroll_units = 100000;
    static constexpr int narrow_smoke_width = 480;
    static constexpr int normal_smoke_width = 850;
    static constexpr int wide_smoke_width = 1200;
    static constexpr int max_smoke_width = 1600;
    static constexpr int toolbar_height = 26;
    static constexpr int toolbar_spacing = 2;
    static constexpr int toolbar_padding = 7;
    static constexpr int tool_icon_width = 22;
    static constexpr int time_field_width = 44;
    static constexpr const char* views_order[]{"Graph", "Dopesheet"};
    static constexpr int ruler_height = 25;
    static constexpr int row_height = 23;
    static constexpr int summary_center = ruler_height + row_height / 2;
    static constexpr int summary_key_radius = 4;
    static constexpr int header_height = ruler_height + row_height;
    static constexpr int initial_rows = 5;
    static constexpr int transport_button_width = 16;
    static constexpr int transport_spacing = 2;
    static constexpr int compact_transport_spacing = 1;
    struct TransportControl { const char* label; const char* action; const char* symbol; };
    static constexpr TransportControl transport[] {
        {"Clip Start", "animation.seek_start", "«"},
        {"Previous Key", "animation.previous_key", "‹"},
        {"Reverse", "animation.play_reverse", "◀"},
        {"Play", "animation.play_forward", "▶"},
        {"Pause", "animation.pause", "⏸"},
        {"Restart", "animation.restart", "⏮"},
        {"Next Key", "animation.next_key", "›"},
        {"Clip End", "animation.seek_end", "»"},
        {"Repeat", "animation.repeat", "↻"},
    };
    static constexpr int transport_width = static_cast<int>(std::size(transport)) *
        (transport_button_width + compact_transport_spacing) - compact_transport_spacing;
    struct Control {
        const char* label;
        const char* action;
        bool needs_keys;
        const char* symbol;
    };
    static constexpr Control sync[]{{"Sync", "animation.sync_time_views", false, nullptr}};
    static constexpr Control views[]{{"Expand", "animation.expand_all", false, "⌄"}, {"Key visibility", "animation.key_visibility", false, "◇"},
                                     {"Key display options", "animation.key_display_options", false, "▤"}, {"Key Shown", "animation.key_shown", false, "◆"}};
    static constexpr Control filters[]{{"Filter", nullptr, false, nullptr}, {"Lock", "animation.lock_channels", false, "▣"}, {"Refresh", "animation.refresh_tracks", false, "↻"},
                                       {"Select", "animation.select_channel_target", false, "⌖"}};
    static constexpr Control clipboard[]{{"Copy", "animation.copy_keys", true, "▤"}, {"Cut", "animation.cut_keys", true, "✂"},
                                         {"Delete", "animation.delete_keys", true, "×"}};
    static constexpr Control curves[]{{"Stepped", "animation.interpolation.stepped", true, "⌟"}, {"Linear", "animation.interpolation.linear", true, "╱"},
                                      {"Bezier", "animation.interpolation.bezier", true, "∿"}, {"Preset", "animation.curve", true, "⋯"}};
    static constexpr Control modes[]{{"Shift", "animation.timing_shift", false, nullptr}, {"Offset", "animation.timing_offset", false, nullptr}, {"Adjust", "animation.timing_adjust", false, nullptr}};
    static constexpr Control time[]{{"Current", nullptr, false, nullptr}, {"Frame", nullptr, false, nullptr},
                                    {"Loop Start", nullptr, false, nullptr}, {"End", nullptr, false, nullptr}};
    static constexpr std::span<const Control> groups[]{sync, views, filters, clipboard, curves, modes, time};
    static constexpr std::size_t overflow_order[]{4, 3, 0, 1, 2, 5, 6};
};

QIcon timeline_icon(const QWidget& widget, const QString& symbol) {
    constexpr int size = 14;
    const auto scale = widget.devicePixelRatioF();
    QPixmap pixmap(QSize(size, size) * scale);
    pixmap.setDevicePixelRatio(scale);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    auto font = widget.font();
    font.setPixelSize(size);
    painter.setFont(font);
    painter.setPen(widget.palette().color(QPalette::ButtonText));
    painter.drawText(QRect(0, 0, size, size), Qt::AlignCenter, symbol);
    painter.end();
    return QIcon(pixmap);
}

struct TimelineNumber final : QLineEdit {
    using QLineEdit::QLineEdit;
    std::function<void()> reset;

    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (reset && event->button() == Qt::LeftButton) {
            reset();
            event->accept();
        } else {
            QLineEdit::mouseDoubleClickEvent(event);
        }
    }
};

bool write_timeline_capture(const QString& path, const QImage& screenshot) {
    if (screenshot.isNull()) return false;
    const auto rgba = screenshot.convertToFormat(QImage::Format_RGBA8888);
    render::Image image{static_cast<std::uint32_t>(rgba.width()), static_cast<std::uint32_t>(rgba.height()), {}};
    image.rgba.assign(rgba.constBits(), rgba.constBits() + rgba.sizeInBytes());
    const auto png = render::encode_png(image);
    QSaveFile file(path);
    const auto size = static_cast<qint64>(png.size());
    return !png.empty() && file.open(QIODevice::WriteOnly) &&
        file.write(reinterpret_cast<const char*>(png.data()), size) == size && file.commit();
}

class TimelineTools final : public QWidget {
public:
    explicit TimelineTools(QWidget* parent) : QWidget(parent), row(new QHBoxLayout(this)),
        more(new QToolButton(this)), overflow(new QMenu(more)) {
        setFixedHeight(TimelineLayoutProfile::toolbar_height);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(TimelineLayoutProfile::toolbar_spacing);
        row->addStretch();
        more->setText("»");
        more->setObjectName("dynamo.timeline.overflow");
        more->setAccessibleName("More Timeline tools");
        more->setPopupMode(QToolButton::InstantPopup);
        more->setMenu(overflow);
        overflow->setToolTipsVisible(true);
        more->setFixedWidth(TimelineLayoutProfile::zoom_control_width);
        row->addWidget(more);
        more->hide();
    }

    QAction* append(std::size_t group, const QString& label) {
        if (group != 0 && controls[group].empty()) {
            auto* divider = new QFrame(this);
            divider->setFrameShape(QFrame::VLine);
            divider->setFixedWidth(1);
            dividers[group] = divider;
            row->insertWidget(row->count() - 2, divider);
        }
        auto* action = new QAction(label, this);
        auto* button = new QToolButton(this);
        button->setDefaultAction(action);
        button->setFixedHeight(TimelineLayoutProfile::toolbar_height);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        controls[group].push_back({action, button});
        row->insertWidget(row->count() - 2, button);
        return action;
    }

    QToolButton* button_for(const QAction* action) const {
        for (const auto& group : controls)
            for (const auto& entry : group)
                if (entry.action == action) return qobject_cast<QToolButton*>(entry.widget);
        return nullptr;
    }

    bool group_visible(std::size_t group) const {
        return !controls[group].empty() && !controls[group].front().widget->isHidden();
    }

    void replace_control(QAction* action, QWidget* replacement) {
        for (auto& group : controls)
            for (auto& entry : group)
                if (entry.action == action) {
                    delete row->replaceWidget(entry.widget, replacement);
                    entry.widget->hide();
                    entry.widget->deleteLater();
                    entry.widget = replacement;
                    return;
                }
    }

    void fit() {
        std::array<int, std::size(TimelineLayoutProfile::groups)> widths{};
        std::array<bool, widths.size()> visible{};
        visible.fill(true);
        int total = 0;
        for (std::size_t group = 0; group < controls.size(); ++group) {
            for (const auto& [action, button] : controls[group]) {
                if (!qobject_cast<QToolButton*>(button)) {
                    widths[group] += button->sizeHint().width() + row->spacing();
                    continue;
                }
                const auto text_width = button->fontMetrics().horizontalAdvance(action->text());
                const auto target_width = action->icon().isNull()
                    ? text_width + TimelineLayoutProfile::toolbar_padding +
                          (action->menu() ? TimelineLayoutProfile::toolbar_padding : 0)
                    : TimelineLayoutProfile::tool_icon_width;
                button->setFixedWidth(target_width);
                widths[group] += target_width + row->spacing();
            }
            widths[group] += dividers[group] ? 1 + row->spacing() : 0;
            total += widths[group];
        }
        const bool needs_overflow = total > width();
        if (needs_overflow) {
            total += more->width() + row->spacing();
            for (const auto group : TimelineLayoutProfile::overflow_order) {
                if (total <= width()) break;
                visible[group] = false;
                total -= widths[group];
            }
        }
        overflow->clear();
        bool has_visible = false;
        for (std::size_t group = 0; group < controls.size(); ++group) {
            if (!visible[group] && !overflow->actions().empty()) overflow->addSeparator();
            if (dividers[group]) dividers[group]->setVisible(visible[group] && has_visible);
            for (const auto& [action, button] : controls[group]) {
                button->setVisible(visible[group]);
                if (!visible[group]) overflow->addAction(action);
            }
            has_visible |= visible[group];
        }
        more->setVisible(needs_overflow);
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        fit();
    }

private:
    struct Entry { QAction* action; QWidget* widget; };
    QHBoxLayout* row;
    QToolButton* more;
    QMenu* overflow;
    std::array<std::vector<Entry>, std::size(TimelineLayoutProfile::groups)> controls;
    std::array<QFrame*, std::size(TimelineLayoutProfile::groups)> dividers{};
};

struct TimelineSplit final : QSplitter {
    explicit TimelineSplit(QWidget* parent) : QSplitter(Qt::Horizontal, parent) {
        setHandleWidth(TimelineLayoutProfile::divider_width);
        setChildrenCollapsible(false);
        connect(this, &QSplitter::splitterMoved, this, [this](int position) {
            channel_width = std::max(profile->channel_min, position);
            QSettings("DynaMo", "DynaMo").setValue(width_setting(), *channel_width);
            if (channel_resized) channel_resized(position);
        });
    }

    void set_profile(const TimelineLayoutProfile::Preset& next) {
        profile = &next;
        const auto saved = QSettings("DynaMo", "DynaMo").value(width_setting());
        channel_width = saved.isValid() ? std::optional(saved.toInt()) : std::nullopt;
        apply_channel_width();
    }

    std::function<void(int)> channel_resized;
    std::function<int()> shared_channel_limit;

    void apply_channel_width() {
        if (count() != 2) return;
        const auto available = width() - handleWidth();
        auto max_channel = std::max(profile->channel_min, available - TimelineLayoutProfile::timeline_min_width);
        if (shared_channel_limit && profile == &TimelineLayoutProfile::unity) {
            max_channel = std::min(max_channel, shared_channel_limit());
            widget(0)->setMaximumWidth(max_channel);
        }
        const auto default_width = profile->channel_fraction > 0
            ? static_cast<int>(std::lround(available * profile->channel_fraction))
            : TimelineLayoutProfile::channel_default_width;
        const auto left = std::clamp(channel_width.value_or(default_width), profile->channel_min, max_channel);
        setSizes({left, std::max(TimelineLayoutProfile::timeline_min_width, available - left)});
        if (channel_resized) channel_resized(sizes().front());
    }

    void resizeEvent(QResizeEvent* event) override {
        QSplitter::resizeEvent(event);
        apply_channel_width();
    }

private:
    const char* width_setting() const {
        return profile->top_views ? TimelineLayoutProfile::channel_width_setting : TimelineLayoutProfile::unity_width_setting;
    }
    const TimelineLayoutProfile::Preset* profile = &TimelineLayoutProfile::spine;
    std::optional<int> channel_width;
};

struct DopesheetChannels final : QTreeWidget {
    using QTreeWidget::QTreeWidget;

    bool shared_scroll = true;
    std::function<void(QString, QString, bool)> move_channel;
    std::function<bool()> open_keyboard_menu;

    void keyPressEvent(QKeyEvent* event) override {
        const bool menu_key = (event->key() == Qt::Key_Menu && event->modifiers() == Qt::NoModifier) ||
            (event->key() == Qt::Key_F10 && event->modifiers() == Qt::ShiftModifier);
        if (menu_key && open_keyboard_menu && open_keyboard_menu()) {
            event->accept();
            return;
        }
        QTreeWidget::keyPressEvent(event);
    }
    static constexpr int order_role = Qt::UserRole + 4;

    void mousePressEvent(QMouseEvent* event) override {
        drag_origin = event->position().toPoint();
        const auto* row = itemAt(drag_origin);
        drag_source = event->button() == Qt::LeftButton && row && !row->parent() &&
            drag_origin.x() >= indentation() && drag_origin.x() < columnWidth(0)
            ? row->data(0, order_role).toString() : QString{};
        QTreeWidget::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (drag_source.isEmpty() || !event->buttons().testFlag(Qt::LeftButton))
            QTreeWidget::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        const auto source = std::exchange(drag_source, {});
        if (move_channel && !source.isEmpty() &&
            (event->position().toPoint() - drag_origin).manhattanLength() >= QApplication::startDragDistance()) {
            auto* row = itemAt(event->position().toPoint());
            while (row && row->parent()) row = row->parent();
            if (row) {
                const auto target = row->data(0, order_role).toString();
                if (!target.isEmpty() && target != source)
                    move_channel(source, target, event->position().y() > visualItemRect(row).center().y());
            }
        }
        QTreeWidget::mouseReleaseEvent(event);
    }
    void paintEvent(QPaintEvent* event) override {
        QTreeWidget::paintEvent(event);
        if (!alternatingRowColors() || !topLevelItemCount()) return;
        const auto bottom = visualItemRect(topLevelItem(topLevelItemCount() - 1)).bottom() + 1;
        if (bottom <= 0 || bottom >= viewport()->height()) return;
        QPainter painter(viewport());
        painter.fillRect(0, bottom, viewport()->width(), viewport()->height() - bottom, palette().base());
    }

private:
    QPoint drag_origin;
    QString drag_source;

public:

    void wheelEvent(QWheelEvent* event) override {
        if (shared_scroll) event->ignore();
        else QTreeWidget::wheelEvent(event);
    }
};

class TimelineClipPicker final : public QComboBox {
public:
    using QComboBox::QComboBox;
    bool unity_layout{};

    QSize sizeHint() const override {
        auto hint = QComboBox::sizeHint();
        if (unity_layout) {
            QStyleOptionComboBox option;
            initStyleOption(&option);
            const QSize text_size(fontMetrics().horizontalAdvance(option.currentText), fontMetrics().height());
            hint.setWidth(std::min(TimelineLayoutProfile::unity_clip_max_width,
                style()->sizeFromContents(QStyle::CT_ComboBox, &option, text_size, this).width()));
        }
        return hint;
    }

    QSize minimumSizeHint() const override {
        auto hint = QComboBox::minimumSizeHint();
        if (unity_layout) hint.setWidth(TimelineLayoutProfile::unity_clip_min_width);
        return hint;
    }

    QString visible_label() const {
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const auto field = style()->subControlRect(QStyle::CC_ComboBox, &option,
                                                   QStyle::SC_ComboBoxEditField, this);
        return fontMetrics().elidedText(option.currentText, Qt::ElideRight, std::max(0, field.width() - 2));
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        if (!unity_layout) {
            QComboBox::paintEvent(event);
            return;
        }
        QStylePainter painter(this);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        option.currentText = visible_label();
        painter.drawComplexControl(QStyle::CC_ComboBox, option);
        painter.drawControl(QStyle::CE_ComboBoxLabel, option);
    }
};

class TimelineRange final : public QScrollBar {
public:
    using QScrollBar::QScrollBar;
    bool zoom_handles{};
    std::function<std::pair<double, double>()> visible_interval;
    std::function<void(double, double)> set_interval;

protected:
    QRect thumb() const {
        QStyleOptionSlider option;
        initStyleOption(&option);
        return style()->subControlRect(QStyle::CC_ScrollBar, &option, QStyle::SC_ScrollBarSlider, this);
    }

    void paintEvent(QPaintEvent* event) override {
        QScrollBar::paintEvent(event);
        if (!zoom_handles) return;
        const auto slider = thumb();
        if (slider.width() < 10) return;
        QPainter painter(this);
        painter.setPen(palette().color(QPalette::Midlight));
        for (const auto x : {slider.left() + 3, slider.right() - 3})
            painter.drawLine(x, slider.top() + 3, x, slider.bottom() - 3);
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (zoom_handles && event->button() == Qt::LeftButton) {
            const auto slider = thumb();
            const auto x = event->position().x();
            if (slider.width() >= 10 && slider.contains(event->position().toPoint()) &&
                (x - slider.left() < 7 || slider.right() - x < 7)) {
                anchor = x;
                left_edge = x - slider.left() < 7;
                interval = visible_interval();
                event->accept();
                return;
            }
        }
        QScrollBar::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (!anchor) {
            QScrollBar::mouseMoveEvent(event);
            return;
        }
        const auto delta = (event->position().x() - *anchor) / std::max(1, width());
        const auto [first, last] = interval;
        constexpr auto minimum = 1.0 / TimelineLayoutProfile::maximum_zoom;
        if (left_edge) set_interval(std::clamp(first + delta, 0.0, std::max(0.0, last - minimum)), last);
        else set_interval(first, std::clamp(last + delta, std::min(1.0, first + minimum), 1.0));
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (anchor) {
            anchor.reset();
            event->accept();
        } else QScrollBar::mouseReleaseEvent(event);
    }

private:
    std::optional<double> anchor;
    bool left_edge{};
    std::pair<double, double> interval{};
};

// Convert both subcurves into the animation format's endpoint-normalized handles.
bool split_offset_curve(AnimationKey& left, AnimationKey& seam, const AnimationKey& right) {
    if (left.interpolation == Interpolation::stepped) {
        seam.value = left.value;
        return true;
    }
    const auto* start = std::get_if<double>(&left.value);
    const auto* end = std::get_if<double>(&right.value);
    if (!start || !end) return false;
    const auto fraction = static_cast<double>(seam.time - left.time) /
        static_cast<double>(right.time - left.time);
    if (left.interpolation == Interpolation::linear) {
        seam.value = std::lerp(*start, *end, fraction);
        return true;
    }
    const auto [x1, y1, x2, y2] = left.handles;
    const auto blend = [](QPointF a, QPointF b, double t) { return a + (b - a) * t; };
    const auto split = [&](double t) {
        const auto a = blend({0, 0}, {x1, y1}, t);
        const auto b = blend({x1, y1}, {x2, y2}, t);
        const auto c = blend({x2, y2}, {1, 1}, t);
        const auto d = blend(a, b, t);
        const auto e = blend(b, c, t);
        return std::array{a, d, blend(d, e, t), e, c};
    };
    double low = 0, high = 1;
    for (int step = 0; step != 48; ++step) {
        const auto middle = (low + high) * 0.5;
        if (split(middle)[2].x() < fraction) low = middle;
        else high = middle;
    }
    const auto [a, d, midpoint, e, c] = split((low + high) * 0.5);
    seam.value = std::lerp(*start, *end, midpoint.y());
    if (*start == *end) {
        left.handles = seam.handles = AnimationKey{}.handles;
        return true;
    }
    if (midpoint.y() == 0 || midpoint.y() == 1) return false;
    left.handles = {a.x() / fraction, a.y() / midpoint.y(),
                    d.x() / fraction, d.y() / midpoint.y()};
    seam.handles = {(e.x() - fraction) / (1 - fraction), (e.y() - midpoint.y()) / (1 - midpoint.y()),
                    (c.x() - fraction) / (1 - fraction), (c.y() - midpoint.y()) / (1 - midpoint.y())};
    return true;
}

struct AnimationCanvas final : QWidget {
    bool graph{};
    const TimelineLayoutProfile::Preset* profile = &TimelineLayoutProfile::spine;
    bool seconds_ruler{};
    QToolButton* ruler_options{};
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        if (ruler_options) ruler_options->move(width() - ruler_options->width(), 0);
    }
    int ruler_height() const { return profile->top_views ? TimelineLayoutProfile::ruler_height
        : profile->header_rows * TimelineLayoutProfile::unity_header_row_height; }
    int header_height() const { return ruler_height() + TimelineLayoutProfile::row_height; }
    int time_right() const { return width() - (profile->top_views ? 0 : 24); }
    int time_width() const { return std::max(1, time_right() - gutter() - 11); }
    int summary_center() const { return ruler_height() + TimelineLayoutProfile::row_height / 2; }
    QString ruler_label(double frame) const {
        if (!seconds_ruler || profile->top_views || !ruler_fps) return QString::number(frame, 'f', 0);
        const auto index = std::llround(frame);
        return QStringLiteral("%1:%2").arg(index / ruler_fps).arg(index % ruler_fps, 2, 10, QLatin1Char('0'));
    }
    QColor key_color(bool marked, QColor spine_color) const {
        if (profile->top_views) return marked ? QColor(255, 206, 121) : spine_color;
        return palette().color(marked ? QPalette::Highlight : QPalette::Text);
    }
    const AnimationTrack* track{};
    std::map<std::uint64_t, AnimationKey> adjust_preview;
    struct Lane {
        const AnimationTrack* track;
        QString label;
        int channel;
        int row = -1;
    };
    std::vector<Lane> lanes;
    std::set<std::pair<ObjectId, AnimationChannel>> hidden_tracks;
    enum KeyDisplayMode { all_keys = 0, keyed_only = 1 };
    KeyDisplayMode key_display_mode = all_keys;
    bool key_visible(const Lane& lane, AnimationTick tick) const {
        if (hidden_tracks.contains({lane.track->target, lane.track->channel})) return false;
        if (key_display_mode == keyed_only && !graph)
            return std::ranges::any_of(lane.track->keys, [tick](const auto& key) { return key.time == tick; });
        return true;
    }
    struct BoneKeys {
        ObjectId bone;
        int row;
        std::vector<AnimationTick> times;
    };
    std::vector<BoneKeys> bone_keys;
    std::function<void(int)> choose_lane;
    AnimationTick duration = 1;
    unsigned ruler_fps = 0;
    double frame_number(AnimationTick tick) const {
        return static_cast<double>(tick) * ruler_fps / animation_ticks_per_second;
    }
    AnimationTick playhead{};
    std::span<const AnimationEvent> markers;
    int event_row = -1;
    std::optional<std::uint64_t> selected_event;
    std::optional<AnimationTick> event_drag;
    bool event_pressed{};
    std::function<void(std::uint64_t, std::optional<AnimationTick>)> edit_event;
    std::vector<double> audio_peaks;
    AnimationTick audio_offset{}, audio_duration{};
    QString audio_name;
    int hierarchy_rows{};
    int audio_row() const { return header_height() + hierarchy_rows * TimelineLayoutProfile::row_height + 12; }

    std::set<std::uint64_t>& selected;
    std::optional<AnimationKey> preview;
    std::optional<std::size_t> handle;
    double zoom = 1;
    double offset = 0;
    double low = -1, high = 1;
    std::optional<QPointF> pan;
    std::optional<QRectF> marquee;
    Qt::KeyboardModifiers marquee_modifiers{};
    std::optional<QRectF> scale_box;
    std::optional<bool> scale_left;
    std::set<std::uint64_t> scale_selection;
    bool scale_overview{};
    std::function<void(AnimationTick, AnimationTick, AnimationTick, bool, bool)> scale_range;
    std::function<void(std::optional<std::uint64_t>, AnimationTick, bool, bool)> reject_outside_clip;
    AnimationTick drag_delta{};
    std::function<void(AnimationTick)> seek;
    std::function<void()> time_view_changed;
    bool scrubbing{};
    bool duplicate_drag{};
    struct Ripple { AnimationTick anchor; std::optional<std::uint64_t> key; bool overview; };
    std::optional<Ripple> ripple;
    std::function<bool()> ripple_mode;
    std::function<bool()> offset_mode;
    bool cyclic_drag{};
    double ripple_press_x{};
    std::function<void(Ripple, AnimationTick, bool, bool, const std::set<std::uint64_t>&)> move_ripple;
    bool unsnapped_drag{};
    std::function<void()> selection_changed;
    std::function<void(AnimationKey, const std::set<std::uint64_t>&, bool, bool, bool)> edit;
    std::function<void()> delete_selected;
    AnimationCanvas(bool curve, QWidget* parent, std::set<std::uint64_t>& keys)
        : QWidget(parent), graph(curve), selected(keys) {
        setMinimumHeight(140);
    }
    int gutter() const { return graph ? 34 : 9; }
    int lane_center(std::size_t index) const {
        const auto row = lanes[index].row < 0 ? static_cast<int>(index) : lanes[index].row;
        return header_height() + row * TimelineLayoutProfile::row_height + 11;
    }
    double track_center() const {
        const auto lane = std::ranges::find(lanes, track, &Lane::track);
        return lane == lanes.end() ? 34.0 : lane_center(static_cast<std::size_t>(lane - lanes.begin()));
    }
    double x(AnimationTick time) const {
        return gutter() + (static_cast<double>(time) / static_cast<double>(duration) * zoom - offset) *
                              time_width();
    }
    bool outside_clip(double position) const { return position < x(0) || position > x(duration); }
    AnimationTick time(double position) const {
        const auto fraction = ((position - gutter()) / time_width() + offset) / zoom;
        return static_cast<AnimationTick>(
            std::llround(std::clamp(fraction, 0.0, 1.0) * static_cast<double>(duration)));
    }
    double y(double value) const {
        return graph ? height() - 19 - (value - low) / (high - low) * (height() - 34) : track_center();
    }
    double value(double position) const {
        return low + (height() - 19 - position) / (height() - 34) * (high - low);
    }
    const AnimationKey* graph_key_at(QPointF point) const {
        if (!graph || !track || !rect().contains(point.toPoint())) return nullptr;
        const AnimationKey* nearest = nullptr;
        double tolerance = 8;
        const auto first = std::ranges::lower_bound(track->keys, time(gutter()), {}, &AnimationKey::time);
        const auto last = std::ranges::upper_bound(track->keys, time(width()), {}, &AnimationKey::time);
        for (auto it = first; it != last; ++it) {
            const auto* number = std::get_if<double>(&it->value);
            if (!number) continue;
            const auto distance = std::hypot(x(it->time) - point.x(), y(*number) - point.y());
            if (distance < tolerance) {
                nearest = &*it;
                tolerance = distance;
            }
        }
        return nearest;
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
    std::set<AnimationTick> summary_keys() const {
        std::set<AnimationTick> ticks;
        for (const auto& lane : lanes) {
            if (hidden_tracks.contains({lane.track->target, lane.track->channel})) continue;
            const auto first = std::ranges::lower_bound(lane.track->keys, time(gutter()), {}, &AnimationKey::time);
            const auto last = std::ranges::upper_bound(lane.track->keys, time(width()), {}, &AnimationKey::time);
            for (auto key = first; key != last; ++key)
                if (key_visible(lane, key->time)) ticks.insert(key->time);
        }
        return ticks;
    }
    void paint_key_interpolation(QPainter& painter, QPointF center, Interpolation kind) const {
        if (profile->top_views || graph) return;
        painter.save();
        painter.setPen(palette().color(QPalette::Base));
        const auto point = [center](double x, double y) { return center + QPointF(x, y); };
        switch (kind) {
        case Interpolation::stepped:
            painter.drawPolyline(QPolygonF{point(-2, 1), point(0, 1), point(0, -1), point(2, -1)});
            break;
        case Interpolation::linear:
            painter.drawLine(point(-2, 1), point(2, -1));
            break;
        case Interpolation::bezier: {
            QPainterPath curve(point(-2, 1));
            curve.cubicTo(point(0, 1), point(0, -1), point(2, -1));
            painter.drawPath(curve);
            break;
        }
        }
        painter.restore();
    }
    void paintEvent(QPaintEvent* event) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(28, 34, 42));
        if (hasFocus() && show_keyboard_focus) {
            painter.setPen(palette().highlight().color());
            painter.drawRect(rect().adjusted(0, 0, -1, -1));
        }
        if (!profile->top_views && !graph) {
            for (int row = 1; row < hierarchy_rows; row += 2) {
                const auto y = header_height() + row * TimelineLayoutProfile::row_height;
                if (y > event->rect().bottom()) break;
                if (y + TimelineLayoutProfile::row_height >= event->rect().top())
                    painter.fillRect(0, y, width(), TimelineLayoutProfile::row_height, palette().alternateBase());
            }
        }
        const auto ruler_width = time_right() - gutter() - 11;
        if (ruler_fps && ruler_width > 0) {
            painter.save();
            painter.setClipRect(QRect(gutter(), 0, time_right() - gutter(), height()));
            painter.fillRect(QRect(gutter(), 0, width() - gutter(), 20), QColor(38, 49, 62));
            const auto first = frame_number(time(gutter()));
            const auto last = frame_number(time(gutter() + ruler_width));
            const auto label_width = std::max(48, painter.fontMetrics().horizontalAdvance(
                ruler_label(last)) + 12);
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
                const auto label = ruler_label(frame);
                const auto text_x = px + (profile->top_views ? 4 : 8);
                if (profile->top_views || text_x + painter.fontMetrics().horizontalAdvance(label) <= time_right())
                    painter.drawText(QPointF(text_x, 14), label);
            }
            painter.restore();
        }
        if (graph) {
            const auto draw_curve = [&](const AnimationTrack& row, QColor color, int step) {
                painter.setPen(color);
                auto adjusted = row;
                if (!adjust_preview.empty())
                    for (auto& key : adjusted.keys)
                        if (const auto found = adjust_preview.find(key.id); found != adjust_preview.end())
                            key = found->second;
                const auto& source = adjust_preview.empty() ? row : adjusted;
                QPainterPath curve;
                bool started = false;
                for (int px = gutter(); px < width(); px += step) {
                    const auto sample = sample_animation_number(source, time(px));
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
        if (!graph && hierarchy_rows != 0 && event->rect().top() < header_height()) {
            painter.save();
            const auto radius = profile->top_views ? TimelineLayoutProfile::summary_key_radius : 5;
            const auto left = gutter() - radius;
            const QRect strip(left, ruler_height(), width() - left,
                              TimelineLayoutProfile::row_height);
            painter.setClipRect(strip);
            painter.fillRect(strip, QColor(38, 49, 62));
            painter.setPen(Qt::NoPen);
            painter.setBrush(key_color(false, QColor(134, 219, 220)));
            for (const auto tick : summary_keys()) {
                const auto px = x(tick);
                const QPointF center(px, summary_center());
                painter.drawPolygon(QPolygonF{center + QPointF(-radius, 0), center + QPointF(0, -radius),
                                              center + QPointF(radius, 0), center + QPointF(0, radius)});
            }
            painter.restore();
        }
        if (const auto cursor = x(playhead); cursor >= gutter() && cursor < time_right()) {
            const QColor active(110, 228, 190);
            painter.save();
            const bool large_handle = !profile->top_views;
            const int left = large_handle ? gutter() - 6 : gutter();
            painter.setClipRect(QRect(left, 0, time_right() - left, height()));
            painter.setPen(QPen(active, 1.5));
            if (large_handle && !graph) {
                painter.drawLine(QPointF(cursor, 24), QPointF(cursor, ruler_height()));
                painter.drawLine(QPointF(cursor, header_height()), QPointF(cursor, height()));
            } else {
                painter.drawLine(QPointF(cursor, 20), QPointF(cursor, height()));
            }
            painter.setPen(Qt::NoPen);
            painter.setBrush(active);
            if (large_handle)
                painter.drawPolygon(QPolygonF{{cursor - 6, 0}, {cursor + 6, 0}, {cursor + 6, 17},
                                              {cursor, 24}, {cursor - 6, 17}});
            else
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
                const auto bottom = header_height() + (row + 1) * TimelineLayoutProfile::row_height - 1;
                if (bottom >= exposed.top() && bottom <= exposed.bottom())
                    painter.drawLine(0, bottom, width(), bottom);
            }
            painter.setPen(Qt::NoPen);
            painter.setBrush(key_color(false, QColor(103, 149, 186)));
            const auto first_tick = time(gutter());
            const auto last_tick = time(width());
            for (const auto& bone : bone_keys) {
                const auto center = header_height() +
                    bone.row * TimelineLayoutProfile::row_height + TimelineLayoutProfile::row_height / 2;
                if (center < exposed.top() - 5 || center > exposed.bottom() + 5) continue;
                for (const auto tick : bone.times) {
                    if (tick < first_tick || tick > last_tick) continue;
                    const auto px = x(tick);
                    painter.drawPolygon(QPolygonF{{px - 3, center + 0.0}, {px, center - 3.0},
                                                  {px + 3, center + 0.0}, {px, center + 3.0}});
                }
            }
            if (event_row >= 0) {
                const auto center = header_height() +
                    event_row * TimelineLayoutProfile::row_height + TimelineLayoutProfile::row_height / 2;
                painter.save();
                painter.setClipRect(QRect(gutter() - 5, center - 7, width() - gutter() + 5, 15));
                painter.setPen(Qt::NoPen);
                for (const auto& marker : markers) {
                    const bool marked = selected_event == marker.id;
                    const auto px = x(marked && event_drag ? *event_drag : marker.time);
                    painter.setBrush(marked ? QColor(255, 206, 121) : QColor(201, 163, 255));
                    painter.drawPolygon(QPolygonF{{px - 4, center - 4.0}, {px + 4, center - 4.0}, {px, center + 5.0}});
                }
                painter.restore();
            }
            for (std::size_t i = 0; i < lanes.size(); ++i) {
                const auto& row = lanes[i];
                const auto center = lane_center(i);
                if (!exposed.isEmpty() && (center < exposed.top() - 12 || center > exposed.bottom() + 12))
                    continue;
                if (row.track == track || hidden_tracks.contains({row.track->target, row.track->channel}))
                    continue;
                const auto start =
                    std::ranges::lower_bound(row.track->keys, time(gutter()), {}, &AnimationKey::time);
                const auto end =
                    std::ranges::upper_bound(row.track->keys, time(width()), {}, &AnimationKey::time);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(103, 149, 186));
                for (auto key = start; key != end; ++key) {
                    if (!key_visible(row, key->time)) continue;
                    const bool marked = selected.contains(key->id);
                    painter.setBrush(key_color(marked, QColor(103, 149, 186)));
                    const auto px = x(key->time + (marked ? drag_delta : 0));
                    if (profile->top_views) painter.drawRect(QRectF(px - 3, center - 3, 6, 6));
                    else painter.drawPolygon(QPolygonF{{px - 5, center + 0.0}, {px, center - 5.0},
                                                      {px + 5, center + 0.0}, {px, center + 5.0}});
                    paint_key_interpolation(painter, {px, center + 0.0}, key->interpolation);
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
        if (scale_box && scale_selection == selected) {
            painter.setPen(QPen(palette().highlight().color(), 2));
            for (const auto side : {scale_box->left(), scale_box->right()})
                painter.drawLine(QPointF(side, scale_box->top()), QPointF(side, scale_box->bottom()));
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
            const auto adjusted_key = adjust_preview.find(original.id);
            const auto& key = preview && preview->id == original.id ? *preview :
                adjusted_key != adjust_preview.end() ? adjusted_key->second : original;
            const auto numeric = std::get_if<double>(&key.value);
            if (graph && !numeric)
                continue;
            const QPointF center(
                x(key.time + (key.id != original.id || (&key == &original && selected.contains(key.id))
                                  ? drag_delta
                                  : 0)),
                y(numeric ? *numeric : 0));
            painter.setBrush(key_color(selected.contains(key.id), QColor(134, 219, 220)));
            painter.setPen(Qt::NoPen);
            painter.drawPolygon(QPolygonF{center + QPointF(0, -5), center + QPointF(5, 0),
                                          center + QPointF(0, 5), center + QPointF(-5, 0)});
            paint_key_interpolation(painter, center, key.interpolation);
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::MiddleButton) {
            pan = event->position();
            return;
        }
        if (event->button() != Qt::LeftButton)
            return;
        if (scale_box && scale_selection == selected &&
            event->position().y() >= scale_box->top() && event->position().y() <= scale_box->bottom()) {
            const auto left = std::abs(event->position().x() - scale_box->left());
            const auto right = std::abs(event->position().x() - scale_box->right());
            if (std::min(left, right) <= 5) {
                scale_left = left <= right;
                return;
            }
        }
        scale_box.reset();
        preview.reset();
        handle.reset();
        ripple.reset();
        cyclic_drag = offset_mode && offset_mode() && !event->modifiers().testFlag(Qt::AltModifier);
        const bool wants_ripple = cyclic_drag || event->modifiers().testFlag(Qt::AltModifier) ||
            (ripple_mode && ripple_mode());
        if (wants_ripple) ripple_press_x = event->position().x();
        if (wants_ripple && !graph && event->position().y() >= ruler_height() &&
            event->position().y() < header_height() && event->position().x() >= gutter() - 5) {
            auto distance = 7.0;
            for (const auto tick : summary_keys()) {
                const auto next = std::abs(x(tick) - event->position().x());
                if (next < distance) {
                    ripple = Ripple{tick, {}, true};
                    distance = next;
                }
            }
            if (ripple) return;
        }
        if (!profile->top_views && event->position().y() < TimelineLayoutProfile::ruler_height &&
            std::abs(event->position().x() - x(playhead)) <= 6) {
            scrubbing = true;
            return;
        }
        const auto event_top = header_height() + event_row * TimelineLayoutProfile::row_height;
        if (!graph && event_row >= 0 && event->position().y() >= event_top &&
            event->position().y() < event_top + TimelineLayoutProfile::row_height) {
            selected_event.reset();
            event_drag.reset();
            auto distance = 8.0;
            for (const auto& marker : markers) {
                if (marker.time < time(gutter()) || marker.time > time(width())) continue;
                const auto next = std::abs(x(marker.time) - event->position().x());
                if (next >= distance) continue;
                distance = next;
                selected_event = marker.id;
            }
            event_pressed = selected_event.has_value();
            if (selected_event) selected.clear();
            selection_changed();
            return;
        }
        selected_event.reset();
        if (!graph && event->position().x() >= gutter() && event->position().y() >= ruler_height() &&
            event->position().y() < header_height()) {
            marquee = QRectF(event->position(), event->position());
            marquee_modifiers = event->modifiers();
            return;
        }
        if (!graph && event->position().x() >= gutter() && event->position().y() < header_height()) {
            scrubbing = true;
            seek(time(event->position().x()));
            return;
        }
        if (!graph && event->position().y() >= header_height()) {
            const auto row = static_cast<int>((event->position().y() - header_height()) /
                                              TimelineLayoutProfile::row_height);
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
        if (graph) {
            if (const auto* key = graph_key_at(event->position())) preview = *key;
        } else if (track && event->position().y() > 20 && event->position().x() >= gutter() &&
                   std::abs(event->position().y() - track_center()) <= 8) {
            auto tolerance = 8.0;
            for (const auto& key : track->keys) {
                const auto horizontal = x(key.time) - event->position().x();
                const auto distance = std::abs(horizontal);
                if (distance < tolerance) {
                    preview = key;
                    tolerance = distance;
                }
            }
        }
        const auto toggle = event->modifiers().testFlag(input::primary_modifier());
        duplicate_drag = !graph && preview && toggle && event->modifiers().testFlag(Qt::ShiftModifier);
        unsnapped_drag = false;
        if (!preview && event->position().y() >= 22 && event->position().x() >= gutter()) {
            marquee = QRectF(event->position(), event->position());
            marquee_modifiers = event->modifiers();
            update();
            return;
        }
        if (preview && wants_ripple) {
            ripple = Ripple{preview->time, preview->id, false};
            preview.reset();
            return;
        }
        if (preview && event->modifiers().testFlag(Qt::ShiftModifier))
            selected.insert(preview->id);
        if (preview && toggle && !duplicate_drag) {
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
                std::clamp(offset + (pan->x() - event->position().x()) / time_width(),
                           0.0, zoom - 1);
            pan = event->position();
            if (time_view_changed) time_view_changed();
        } else if (scale_left.has_value()) {
            return;
        } else if (ripple) {
            drag_delta = time(event->position().x()) - ripple->anchor;
        } else if (event_pressed) {
            event_drag = time(event->position().x());
        } else if (scrubbing) {
            seek(time(event->position().x()));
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
            unsnapped_drag = !graph && event->modifiers().testFlag(Qt::ShiftModifier) && !duplicate_drag;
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
        if (const auto left = std::exchange(scale_left, std::nullopt); left && scale_box) {
            const auto bounds = *std::exchange(scale_box, std::nullopt);
            const auto anchor = time(*left ? bounds.right() : bounds.left());
            const auto edge = time(*left ? bounds.left() : bounds.right());
            const auto destination = time(event->position().x());
            if (outside_clip(event->position().x())) reject_outside_clip({}, edge, scale_overview, false);
            else if (scale_range && scale_selection == selected && destination != edge)
                scale_range(anchor, edge, destination, event->modifiers().testFlag(Qt::ShiftModifier), scale_overview);
            update();
            return;
        }
        if (const auto move = std::exchange(ripple, std::nullopt)) {
            drag_delta = 0;
            const auto position = event->position().x();
            const auto target = time(position);
            if (position == ripple_press_x) { update(); return; }
            if (outside_clip(position)) reject_outside_clip(move->key, move->anchor, move->overview, false);
            else if (target != move->anchor && move_ripple)
                move_ripple(*move, target, event->modifiers().testFlag(Qt::ShiftModifier), cyclic_drag, selected);
            update();
            return;
        }
        if (std::exchange(event_pressed, false)) {
            const auto target = std::exchange(event_drag, std::nullopt);
            if (target && outside_clip(event->position().x())) reject_outside_clip(selected_event, *target, false, true);
            else if (target && selected_event && edit_event) edit_event(*selected_event, time(event->position().x()));
            return;
        }
        if (std::exchange(scrubbing, false)) return;
        if (marquee) {
            marquee->setBottomRight(event->position());
            const auto bounds = marquee->normalized();
            scale_overview = !graph && marquee->top() >= ruler_height() && marquee->top() < header_height();
            if (scale_overview && bounds.width() < QApplication::startDragDistance()) {
                marquee.reset();
                seek(time(event->position().x()));
                return;
            }
            const auto area = bounds.adjusted(-3, -3, 3, 3);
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
            if (bounds.width() >= 12 && (scale_overview || (!selected.empty() && !remove))) {
                scale_box = bounds.adjusted(0, -4, 0, 4);
                scale_selection = selected;
            }
            marquee.reset();
            selection_changed();
            update();
            return;
        }
        if (!preview)
            return;
        const bool outside_key_drag = !handle && outside_clip(event->position().x());
        if (!handle && drag_delta && !outside_key_drag) preview->time = time(event->position().x());
        drag_delta = 0;
        auto key = std::exchange(preview, {});
        handle.reset();
        if (track) {
            const auto original = std::ranges::find(track->keys, key->id, &AnimationKey::id);
            if (original != track->keys.end() && *original != *key) {
                if (outside_key_drag) reject_outside_clip(key->id, original->time, false, false);
                else edit(std::move(*key), selected, graph, duplicate_drag, unsnapped_drag);
            }
        }
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (graph || event->button() != Qt::LeftButton || event->modifiers() != Qt::NoModifier) return;
        mousePressEvent(event);
        if (!preview || !delete_selected) return;
        const auto id = preview->id;
        cancel_gesture();
        selected = {id};
        delete_selected();
        selection_changed();
    }
    void cancel_gesture() {
        ripple.reset();
        event_pressed = false;
        event_drag.reset();
        scrubbing = false;
        marquee.reset();
        scale_box.reset();
        scale_left.reset();
        drag_delta = 0;
        preview.reset();
        handle.reset();
        pan.reset();
        update();
    }
    bool show_keyboard_focus{};
    void focusInEvent(QFocusEvent* event) override {
        show_keyboard_focus = event->reason() == Qt::TabFocusReason ||
            event->reason() == Qt::BacktabFocusReason || event->reason() == Qt::ShortcutFocusReason;
        QWidget::focusInEvent(event);
        update();
    }
    void focusOutEvent(QFocusEvent* event) override {
        QWidget::focusOutEvent(event);
        cancel_gesture();
    }
    void wheelEvent(QWheelEvent* event) override {
        if (!profile->top_views && !graph && !event->modifiers().testFlag(input::primary_modifier())) {
            event->ignore();
            return;
        }
        const auto anchor = static_cast<double>(time(event->position().x())) / static_cast<double>(duration);
        const auto local = (event->position().x() - gutter()) / time_width();
        zoom = std::clamp(zoom * std::exp(event->angleDelta().y() / 600.0), 1.0, TimelineLayoutProfile::maximum_zoom);
        offset = std::clamp(anchor * zoom - local, 0.0, zoom - 1);
        if (time_view_changed) time_view_changed();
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
    QComboBox* property_type{};
    QTreeWidget* hierarchy{};
    QCheckBox *selected_only{}, *animated_only{};
    std::set<ObjectId> collapsed;
    // Both canvases reference this clip-scoped selection, independent of object selection.
    std::set<std::uint64_t> selected_keys;
    using TrackId = std::pair<ObjectId, AnimationChannel>;
    std::set<TrackId> selected_tracks;
    std::set<TrackId> revealed_properties;
    std::set<TrackId> hidden_tracks;
    std::set<TrackId> visible_curves;
    double playback_speed = 1.0;
    bool playback_reverse = false;
    std::uint64_t viewport_session{};
    static TrackId track_id(const AnimationTrack& track) { return {track.target, track.channel}; }
    std::vector<ObjectId> inspected_selection;
    QLabel* status{};
    std::array<TimelineNumber*, 3> time_fields{};
    TimelineNumber* unity_frame{};
    QToolButton* unity_record{};
    bool recording_key{};
    void refresh_record() {
        if (!unity_record) return;
        const auto state = recording_key && auto_key ? QStringLiteral("Recording key")
            : auto_key ? QStringLiteral("Auto Key armed") : QStringLiteral("Auto Key off");
        unity_record->setChecked(auto_key);
        unity_record->setToolTip(state);
        unity_record->setAccessibleName(state);
        unity_record->setIcon(timeline_icon(*unity_record,
            recording_key && auto_key ? QStringLiteral("◆") : auto_key ? QStringLiteral("●") : QStringLiteral("○")));
    }
    QSpinBox* unity_samples{};
    bool unity_layout{};
    bool group_by_bone{};
    bool timing_shift{};
    bool sync_time_views{};
    std::optional<std::vector<ObjectId>> locked_channels;
    QAction* lock_channels_action{};
    QAction* sync_time_action{};
    bool timing_adjust{};
    bool timing_offset{};
    struct OffsetGesture {
        ObjectId clip;
        Revision revision;
        std::set<std::uint64_t> selection;
        AnimationDefinition source;
        TrackId track;
        AnimationTick phase = 0;
        std::optional<std::uint64_t> seam_id;
    };
    std::optional<OffsetGesture> offset_gesture;
    struct AdjustGesture {
        ObjectId clip;
        Revision revision;
        std::uint64_t session;
        AnimationTick playhead;
        std::set<std::uint64_t> keys;
        ObjectId character;
    };
    std::optional<AdjustGesture> adjust_gesture;
    QActionGroup* timing_modes{};
    bool show_expanded_group_keys{};
    QString channel_order_setting() const {
        const auto project = viewport.document().id();
        return QStringLiteral("timeline/channelOrder/%1-%2/%3-%4")
            .arg(project.scope).arg(project.sequence).arg(id.scope).arg(id.sequence);
    }
    std::set<QString> collapsed_components;
    QIcon channel_icon;
    std::function<void(bool)> select_layout;
    QPushButton* overview{};
    QPushButton* add_property_button{};
    QLabel* add_property_scope{};
    QAction* add_property_menu{};
    QMenu* key_visibility_menu{};
    QMenu* key_display_menu{};
    QMenu* curve_visibility_menu{};
    QAction* key_display_group{};
    QAction* speed_action{};
    QDockWidget* animations_panel{};
    std::vector<QAction*> key_toolbar_actions;
    QToolButton* repeat_button{};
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
    void reject_timing(const QString& message) {
        status->setText(message);
        if (auto* window = qobject_cast<QMainWindow*>(panel.window()))
            window->statusBar()->showMessage(message, 4500);
    }
    void reject_at(const QString& message, const QString& channel, AnimationTick tick, bool source_frame = false) {
        const auto frame = static_cast<double>(tick) * data->frames_per_second / animation_ticks_per_second;
        reject_timing(QStringLiteral("%1 · %2 · %3 %4").arg(message, channel,
            source_frame ? QStringLiteral("Source frame") : QStringLiteral("Frame"), QString::number(frame, 'g', 15)));
    }
    void reject_at(const QString& message, TrackId track, AnimationTick tick, bool source_frame = false) {
        const auto object = viewport.document().object(track.first);
        const auto channel = QString::fromLatin1(animation_channel_info(track.second).label);
        reject_at(message, object ? QString::fromStdString(object->name) + " : " + channel : channel, tick, source_frame);
    }
    void retime(EditAnimationKeys edits) {
        auto& project = viewport.document();
        const auto result = project.execute(edits, {project.id(), project.revision()});
        if (result) {
            panel.refresh();
            return;
        }
        const auto message = QString::fromStdString(result.error().detail);
        // Compare final positions, allowing selected keys to vacate their original frames.
        std::map<TrackId, std::set<std::uint64_t>> moving;
        std::map<TrackId, std::set<AnimationTick>> occupied;
        for (const auto& entry : edits.edits)
            moving[{entry.target, entry.channel}].insert(entry.id);
        for (const auto& track : data->tracks)
            if (const auto moved = moving.find(track_id(track)); moved != moving.end())
                for (const auto& key : track.keys)
                    if (!moved->second.contains(key.id)) occupied[moved->first].insert(key.time);
        for (const auto& entry : edits.edits) {
            const TrackId track{entry.target, entry.channel};
            if (!occupied[track].insert(entry.value->time).second)
                return reject_at("Keys would collide. No keys were moved.", track, entry.value->time);
        }
        reject_timing(message);
    }
    void shift_keys(AnimationCanvas::Ripple gesture, AnimationTick destination, bool unsnapped,
                    const std::set<std::uint64_t>& selected) {
        if (!animating() || !data) return;
        if (snap && !unsnapped) {
            const auto frame = static_cast<double>(destination) * data->frames_per_second / animation_ticks_per_second;
            destination = animation_time(std::round(frame), data->frames_per_second).value_or(destination);
        }
        const auto delta = destination - gesture.anchor;
        if (!delta) return;
        auto changed = *data;
        const auto shift = [&](AnimationTick& tick) {
            if ((delta < 0 && tick < -delta) || (delta > 0 && delta > changed.duration - tick)) return false;
            tick += delta;
            return true;
        };
        for (auto& row : changed.tracks) {
            const auto anchor = std::ranges::find(row.keys, gesture.anchor, &AnimationKey::time);
            if (anchor == row.keys.end()) continue;
            const bool chosen = gesture.overview || anchor->id == gesture.key ||
                std::ranges::any_of(row.keys, [&](const auto& key) { return selected.contains(key.id); });
            if (!chosen) continue;
            for (auto key = anchor; key != row.keys.end(); ++key) {
                if (!shift(key->time)) return reject_at("Shift rejected: a key would move outside the clip.", track_id(row), key->time, true);
            }
            if (anchor != row.keys.begin() && std::prev(anchor)->time >= anchor->time)
                return reject_at("Shift rejected: keys would collide or cross.", track_id(row), anchor->time);
        }
        if (gesture.overview && std::ranges::any_of(changed.events, [&](const auto& event) {
                return event.time == gesture.anchor;
            })) {
            for (auto& event : changed.events)
                if (event.time >= gesture.anchor && !shift(event.time))
                    return reject_at("Shift rejected: an event would move outside the clip.", QStringLiteral("Events"), event.time, true);
            std::ranges::sort(changed.events, {}, [](const auto& event) { return std::pair{event.time, event.id}; });
        }
        if (changed != *data) edit(UpdateRig{id, std::move(changed)});
    }
    void offset_loop(AnimationCanvas::Ripple gesture, AnimationTick destination, bool unsnapped,
                     const std::set<std::uint64_t>& selection) {
        if (!animating() || !data) return;
        const auto actor = viewport.document().object(viewport.previewed_character());
        const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
        if (link && (link->external || link->skeleton != data->rig))
            return reject_timing("Offset rejected: the animation source is pinned or incompatible.");
        std::vector<const AnimationTrack*> targets;
        for (const auto& row : data->tracks)
            if (std::ranges::any_of(row.keys, [&](const auto& key) {
                    return gesture.overview ? key.time == gesture.anchor : key.id == gesture.key;
                })) targets.push_back(&row);
        if (targets.size() != 1)
            return reject_timing("Offset rejected: drag a key on a specific property row.");
        const auto target = track_id(*targets.front());
        if (snap && !unsnapped) {
            const auto frame = static_cast<double>(destination) * data->frames_per_second / animation_ticks_per_second;
            destination = animation_time(std::round(frame), data->frames_per_second).value_or(destination);
        }
        const auto stamp = viewport.document().revision();
        auto saved = offset_gesture && offset_gesture->clip == id && offset_gesture->revision == stamp &&
                offset_gesture->selection == selection && offset_gesture->track == target
            ? *offset_gesture : OffsetGesture{id, stamp, selection, *data, target, 0, {}};
        const auto source = std::ranges::find_if(saved.source.tracks, [&](const auto& row) { return track_id(row) == target; });
        const auto [start, finish] = saved.source.loop.value_or([&] {
            AnimationTick last = 0;
            for (const auto& row : saved.source.tracks)
                if (!row.keys.empty()) last = std::max(last, row.keys.back().time);
            return std::pair{AnimationTick{}, last};
        }());
        if (source == saved.source.tracks.end() || finish <= start || gesture.anchor < start || gesture.anchor > finish)
            return reject_at("Offset rejected: the key is outside the loop range.", target, gesture.anchor);
        const auto first = std::ranges::find(source->keys, start, &AnimationKey::time);
        const auto last = std::ranges::find(source->keys, finish, &AnimationKey::time);
        if (first == source->keys.end() || last == source->keys.end() || first->value != last->value)
            return reject_at("Offset rejected: the loop requires matching keys at both endpoints.", target, first == source->keys.end() ? start : finish);
        const auto period = finish - start;
        const auto wrap = [period](AnimationTick value) {
            const auto remainder = value % period;
            return remainder < 0 ? remainder + period : remainder;
        };
        saved.phase = wrap(saved.phase + wrap(destination - gesture.anchor));
        auto changed = saved.source;
        auto row = std::ranges::find_if(changed.tracks, [&](const auto& entry) { return track_id(entry) == target; });
        if (saved.phase != 0) {
            std::vector<AnimationKey> rotated;
            auto seam = *last;
            const auto cut = finish - saved.phase;
            const auto successor = std::ranges::lower_bound(source->keys, cut, {}, &AnimationKey::time);
            auto predecessor = *std::prev(successor);
            const bool split = successor->time != cut;
            if (split) {
                seam.time = cut;
                seam.interpolation = predecessor.interpolation;
                seam.handles = predecessor.handles;
                if (!split_offset_curve(predecessor, seam, *successor))
                    return reject_at("Offset rejected: the seam curve cannot be represented exactly.", target, cut);
                if (!saved.seam_id || std::ranges::find(targets.front()->keys, *saved.seam_id, &AnimationKey::id) == targets.front()->keys.end()) {
                    const auto watermark = viewport.document().animation_key_watermark(id);
                    if (watermark == std::numeric_limits<std::uint64_t>::max())
                        return reject_at("Offset rejected: no key identity is available.", target, start);
                    saved.seam_id = watermark + 1;
                }
                auto seam_start = seam;
                seam_start.id = *saved.seam_id;
                seam_start.time = start;
                rotated.push_back(seam_start);
            } else {
                seam.value = successor->value;
            }
            seam.time = finish;
            for (auto key = first; key != last; ++key) {
                auto moved = split && key->id == predecessor.id ? predecessor : *key;
                moved.time = start + wrap(key->time - start + saved.phase);
                rotated.push_back(std::move(moved));
            }
            rotated.push_back(std::move(seam));
            row->keys.erase(std::ranges::find(row->keys, start, &AnimationKey::time),
                            std::next(std::ranges::find(row->keys, finish, &AnimationKey::time)));
            row->keys.insert(row->keys.end(), rotated.begin(), rotated.end());
            std::ranges::sort(row->keys, {}, &AnimationKey::time);
        }
        if (changed == *data) return;
        if (!validate_animation(changed))
            return reject_at("Offset rejected: the wrapped keys or seam are invalid.", target, start);
        edit(UpdateRig{id, std::move(changed)});
        if (viewport.document().revision() != stamp) {
            saved.revision = viewport.document().revision();
            offset_gesture = std::move(saved);
        }
    }
    void edit(ProjectCommand command) {
        auto& project = viewport.document();
        const auto result = project.execute(command, {project.id(), project.revision()});
        if (!result)
            reject_timing(QString::fromStdString(result.error().detail));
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
    static QString track_identity(const TrackId& value) {
        return QStringLiteral("%1-%2/%3").arg(value.first.scope).arg(value.first.sequence)
            .arg(static_cast<unsigned>(value.second));
    }
    static std::optional<TrackId> parse_track_identity(const QString& value) {
        const auto slash = value.lastIndexOf(QLatin1Char('/'));
        if (slash < 0) return std::nullopt;
        const auto dash = value.lastIndexOf(QLatin1Char('-'), slash);
        if (dash < 0) return std::nullopt;
        bool ok1 = false, ok2 = false, ok3 = false;
        const auto scope = value.left(dash).toULongLong(&ok1);
        const auto sequence = value.mid(dash + 1, slash - dash - 1).toULongLong(&ok2);
        const auto channel = value.mid(slash + 1).toUInt(&ok3);
        if (!ok1 || !ok2 || !ok3) return std::nullopt;
        return TrackId{ObjectId{scope, sequence}, static_cast<AnimationChannel>(channel)};
    }
    static int setting_rgb(QSettings& settings, const QString& key, int fallback) {
        bool ok = false;
        const auto value = settings.value(key).toString().toUInt(&ok, 16);
        return ok && value <= 0xffffffu ? static_cast<int>(value) : fallback;
    }
    void set_key_display(AnimationCanvas::KeyDisplayMode mode) {
        timeline->key_display_mode = mode;
        curve->key_display_mode = mode;
        QSettings("DynaMo", "DynaMo").setValue("timeline/keyDisplay", static_cast<int>(mode));
        timeline->update();
        curve->update();
        draw();
    }
    void set_track_hidden(const TrackId& track_key, bool hidden) {
        if (hidden) hidden_tracks.insert(track_key);
        else hidden_tracks.erase(track_key);
        write_track_visibility();
    }
    void write_track_visibility() {
        QStringList values;
        for (const auto& track_key : hidden_tracks) values.push_back(track_identity(track_key));
        QSettings("DynaMo", "DynaMo").setValue("timeline/hiddenTracks", values);
        timeline->hidden_tracks = hidden_tracks;
        curve->hidden_tracks = hidden_tracks;
        timeline->update();
        curve->update();
        refresh_channels();
        draw();
    }
    void update_visibility_actions() {
        if (!data) return;
        const auto hidden = [&](TrackId key) { return hidden_tracks.contains(key); };
        if (key_visibility_menu) {
            key_visibility_menu->clear();
            for (const auto& track : data->tracks) {
                const auto record = viewport.document().object(track.target);
                const auto name = record ? QString::fromStdString(record->name) : QStringLiteral("Object");
                auto* action = key_visibility_menu->addAction(name + QStringLiteral(" · ") +
                    QString::fromLatin1(animation_channel_info(track.channel).label));
                action->setCheckable(true);
                action->setChecked(!hidden(track_id(track)));
                action->setData(track_identity(track_id(track)));
                connect(action, &QAction::toggled, &panel, [this, track](bool shown) {
                    set_track_hidden(track_id(track), !shown);
                });
            }
            key_visibility_menu->addSeparator();
            auto* all = key_visibility_menu->addAction("Show All Channels");
            all->setEnabled(!hidden_tracks.empty());
            connect(all, &QAction::triggered, &panel, [this] {
                hidden_tracks.clear();
                visible_curves.clear();
                QSettings("DynaMo", "DynaMo").remove("graph/v1/visibleCurves");
                write_track_visibility();
            });
        }
        if (curve_visibility_menu) {
            curve_visibility_menu->clear();
            for (const auto& track : data->tracks) {
                if (std::ranges::none_of(track.keys, [](const auto& key) {
                        return std::holds_alternative<double>(key.value);
                    })) continue;
                const auto key = track_id(track);
                const auto record = viewport.document().object(track.target);
                const auto name = record ? QString::fromStdString(record->name) : QStringLiteral("Object");
                auto* action = curve_visibility_menu->addAction(name + QStringLiteral(" · ") +
                    QString::fromLatin1(animation_channel_info(track.channel).label));
                action->setCheckable(true);
                action->setChecked(visible_curves.contains(key));
                connect(action, &QAction::toggled, &panel, [this, key](bool shown) { set_curve_visible(key, shown); });
            }
            curve_visibility_menu->addSeparator();
            auto* show = curve_visibility_menu->addAction("Show All Curves");
            connect(show, &QAction::triggered, &panel, [this] {
                for (const auto& track : data ? data->tracks : std::vector<AnimationTrack>{}) {
                    if (std::ranges::none_of(track.keys, [](const auto& key) {
                            return std::holds_alternative<double>(key.value);
                        })) continue;
                    if (!hidden_tracks.contains(track_id(track))) visible_curves.insert(track_id(track));
                }
                QStringList values;
                for (const auto& item : visible_curves) values.push_back(track_identity(item));
                QSettings("DynaMo", "DynaMo").setValue("graph/v1/visibleCurves", values);
                refresh_curve_visibility();
                draw();
            });
        }
    }
    void refresh_curve_visibility() {
        curve->hidden_tracks.clear();
        for (const auto& row : timeline->lanes) {
            if (!row.track) continue;
            const auto track_key = track_id(*row.track);
            if (hidden_tracks.contains(track_key) || !visible_curves.contains(track_key))
                curve->hidden_tracks.insert(track_key);
        }
        curve->update();
    }
    void set_curve_visible(const TrackId& track_key, bool shown) {
        if (shown) visible_curves.insert(track_key);
        else visible_curves.erase(track_key);
        QStringList values;
        for (const auto& item : visible_curves) values.push_back(track_identity(item));
        QSettings("DynaMo", "DynaMo").setValue("graph/v1/visibleCurves", values);
        refresh_curve_visibility();
        draw();
    }
    void remember_curve_visibility() {
        for (const auto& row : timeline->lanes) {
            if (!row.track || hidden_tracks.contains(track_id(*row.track))) continue;
            visible_curves.insert(track_id(*row.track));
        }
        QStringList values;
        for (const auto& item : visible_curves) values.push_back(track_identity(item));
        QSettings("DynaMo", "DynaMo").setValue("graph/v1/visibleCurves", values);
    }
    void save_playback_speed(double speed) {
        const auto bounded = std::clamp(speed, 0.05, 8.0);
        if (!playback.speed(bounded) || !incoming_clock.speed(bounded)) return;
        playback_speed = bounded;
        QSettings("DynaMo", "DynaMo").setValue("playback/v1/speed", bounded);
        if (speed_action) speed_action->setText(QStringLiteral("Playback Speed… (%1×)").arg(bounded, 0, 'g', 3));
        status->setText(QStringLiteral("Playback speed %1×").arg(bounded, 0, 'g', 3));
    }
    void load_preferences() {
        QSettings settings("DynaMo", "DynaMo");
        playback_speed = std::clamp(settings.value("playback/v1/speed", 1.0).toDouble(), 0.05, 8.0);
        playback.repeat(looping);
        if (!playback.speed(playback_speed)) static_cast<void>(playback.speed(1.0));
        incoming_clock.repeat(looping);
        if (!incoming_clock.speed(playback_speed)) static_cast<void>(incoming_clock.speed(1.0));
        ghost_options.previous = std::clamp(settings.value("ghost/v1/previous", ghost_options.previous).toInt(), 0, 4);
        ghost_options.next = std::clamp(settings.value("ghost/v1/next", ghost_options.next).toInt(), 0, 4);
        ghost_options.spacing = std::clamp(settings.value("ghost/v1/spacing", ghost_options.spacing).toInt(), 1, 24);
        ghost_options.opacity = std::clamp(settings.value("ghost/v1/opacity", ghost_options.opacity).toInt(), 10, 100);
        ghost_options.past_rgb = static_cast<std::uint32_t>(setting_rgb(settings, "ghost/v1/past_rgb", static_cast<int>(ghost_options.past_rgb)));
        ghost_options.future_rgb = static_cast<std::uint32_t>(setting_rgb(settings, "ghost/v1/future_rgb", static_cast<int>(ghost_options.future_rgb)));
        ghost_options.textured = settings.value("ghost/v1/textured", ghost_options.textured).toBool();
        const auto key_mode = settings.value("timeline/keyDisplay", 0).toInt();
        const auto mode = key_mode == AnimationCanvas::keyed_only ? AnimationCanvas::keyed_only : AnimationCanvas::all_keys;
        timeline->key_display_mode = mode;
        curve->key_display_mode = mode;
        if (key_display_menu)
            for (auto* action : key_display_menu->actions())
                action->setChecked(action->data().toInt() == static_cast<int>(mode));
        const auto hidden = settings.value("timeline/hiddenTracks").toStringList();
        hidden_tracks.clear();
        for (const auto& value : hidden)
            if (const auto track_key = parse_track_identity(value)) hidden_tracks.insert(*track_key);
        timeline->hidden_tracks = hidden_tracks;
        curve->hidden_tracks = hidden_tracks;
        const auto curves = settings.value("graph/v1/visibleCurves").toStringList();
        visible_curves.clear();
        for (const auto& value : curves)
            if (const auto track_key = parse_track_identity(value)) visible_curves.insert(*track_key);
        viewport.configure_ghosts(ghost_options);
    }
    void write_ghost_preferences() {
        QSettings settings("DynaMo", "DynaMo");
        settings.setValue("ghost/v1/previous", ghost_options.previous);
        settings.setValue("ghost/v1/next", ghost_options.next);
        settings.setValue("ghost/v1/spacing", ghost_options.spacing);
        settings.setValue("ghost/v1/opacity", ghost_options.opacity);
        settings.setValue("ghost/v1/past_rgb", QStringLiteral("%1").arg(ghost_options.past_rgb, 6, 16, QLatin1Char('0')));
        settings.setValue("ghost/v1/future_rgb", QStringLiteral("%1").arg(ghost_options.future_rgb, 6, 16, QLatin1Char('0')));
        settings.setValue("ghost/v1/textured", ghost_options.textured);
    }
    void draw() {
        refresh_add_property();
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
        refresh_time_fields();
        if (overview) {
            const auto clip = viewport.document().object(id);
            const auto name = clip ? QString::fromStdString(clip->name) : QString{};
            overview->setText(unity_layout ? QString{} : name);
            overview->setToolTip(name);
            overview->setEnabled(data.has_value());
        }
        if (offset_gesture && (offset_gesture->selection != selected_keys || offset_gesture->clip != id ||
                               offset_gesture->revision != viewport.document().revision()))
            offset_gesture.reset();
        for (auto* item : key_toolbar_actions)
            item->setEnabled(animating() && (!selected_keys.empty() ||
                (item->text() == "Delete" && timeline->isVisible() && timeline->selected_event)));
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
        const auto updates_enabled = hierarchy->updatesEnabled();
        hierarchy->setUpdatesEnabled(false);
        const auto restore_updates = qScopeGuard([&] { hierarchy->setUpdatesEnabled(updates_enabled); });
        channels->clear();
        timeline->lanes.clear();
        timeline->bone_keys.clear();
        timeline->hierarchy_rows = 0;
        timeline->event_row = -1;
        // Retire indices while the old rows still exist for accessibility clients.
        hierarchy->selectionModel()->clear();
        const QSignalBlocker block_selection(hierarchy->selectionModel());
        hierarchy->clear();
        if (!data) {
            timeline->setMinimumHeight(140);
            return;
        }
        std::map<ObjectId, QTreeWidgetItem*> groups;
        std::map<QTreeWidgetItem*, int> track_rows;
        std::map<QTreeWidgetItem*, int> direct_tracks;
        std::map<QString, QTreeWidgetItem*> component_groups;
        std::map<QTreeWidgetItem*, std::map<AnimationTick, unsigned>> bone_counts;
        std::vector<std::size_t> track_order(data->tracks.size());
        std::ranges::iota(track_order, std::size_t{0});
        if (unity_layout) {
            std::map<ObjectId, std::size_t> hierarchy_order;
            std::vector<ObjectId> pending_objects{data->rig};
            while (!pending_objects.empty()) {
                const auto object = pending_objects.back();
                pending_objects.pop_back();
                hierarchy_order.emplace(object, hierarchy_order.size());
                const auto children = viewport.document().ordered_children(object);
                pending_objects.insert(pending_objects.end(), children.rbegin(), children.rend());
            }
            const auto rank = [&](std::size_t index) {
                const auto found = hierarchy_order.find(data->tracks[index].target);
                return found == hierarchy_order.end() ? hierarchy_order.size() : found->second;
            };
            std::ranges::stable_sort(track_order, {}, rank);
        }
        for (const auto i : track_order) {
            const auto& track = data->tracks[i];
            const std::span<const ObjectId> channel_selection = locked_channels
                ? std::span<const ObjectId>(*locked_channels) : viewport.selected_objects();
            const auto identity = track_id(track);
            const bool reveal = locked_channels && revealed_properties.contains(identity) && selected_tracks.contains(identity);
            if ((selected_only->isChecked() && !reveal &&
                 std::ranges::find(channel_selection, track.target) == channel_selection.end()) ||
                (animated_only->isChecked() && track.keys.empty()))
                continue;
            QString channel = QString::fromLatin1(animation_channel_info(track.channel).label);
            if (property_type->currentIndex() > 0 && channel != property_type->currentText())
                continue;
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
            auto name = channel;
            if (unity_layout && !group_by_bone && !ancestors.empty()) {
                const auto owner = QString::fromStdString(ancestors.front().name);
                name = owner + QStringLiteral(" : ") + channel;
                const auto stable_id = QStringLiteral("%1-%2/").arg(track.target.scope).arg(track.target.sequence);
                const auto axis = channel.lastIndexOf(' ');
                if (axis > 0 && (channel.sliced(axis + 1) == "X" || channel.sliced(axis + 1) == "Y" ||
                                 channel.sliced(axis + 1) == "Z")) {
                    const auto title = owner + QStringLiteral(" : ") + channel.first(axis);
                    const auto component = stable_id + channel.first(axis);
                    auto [found, inserted] = component_groups.try_emplace(component, nullptr);
                    if (inserted) {
                        auto* item = new QTreeWidgetItem(hierarchy, {title, "⋯"});
                        item->setIcon(0, channel_icon);
                        item->setToolTip(0, label.first(label.size() - channel.size()) + channel.first(axis));
                        item->setToolTip(1, "Channel actions (Shift+F10)");
                        item->setData(0, DopesheetChannels::order_role, component);
                        item->setSizeHint(0, QSize(0, TimelineLayoutProfile::row_height));
                        item->setData(0, Qt::UserRole + 3, component);
                        found->second = item;
                    }
                    parent = found->second;
                    for (const auto& key : track.keys) ++bone_counts[parent][key.time];
                    name = channel;
                }
            } else for (const auto& object : std::views::reverse(ancestors)) {
                const auto [position, added] = groups.try_emplace(object.id, nullptr);
                if (added) {
                    auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(hierarchy);
                    const auto object_name = QString::fromStdString(object.name);
                    item->setText(0, object_name);
                    item->setToolTip(0, object_name);
                    item->setSizeHint(0, QSize(0, TimelineLayoutProfile::row_height));
                    item->setData(0, Qt::UserRole, static_cast<qulonglong>(object.id.scope));
                    item->setData(0, Qt::UserRole + 1, static_cast<qulonglong>(object.id.sequence));
                    position->second = item;
                }
                parent = position->second;
                if (std::holds_alternative<BoneDefinition>(object.rig)) {
                    auto& counts = bone_counts[parent];
                    for (const auto& key : track.keys) ++counts[key.time];
                }
            }
            auto* item = new QTreeWidgetItem;
            if (parent) parent->insertChild(direct_tracks[parent]++, item);
            else hierarchy->addTopLevelItem(item);
            item->setText(0, name);
            if (unity_layout) {
                if (!parent)
                    item->setData(0, DopesheetChannels::order_role, QStringLiteral("%1-%2/%3")
                        .arg(track.target.scope).arg(track.target.sequence).arg(static_cast<unsigned>(track.channel)));
                item->setIcon(0, channel_icon);
                item->setText(1, "⋯");
                item->setToolTip(1, "Channel actions (Shift+F10)");
            }
            item->setSizeHint(0, QSize(0, TimelineLayoutProfile::row_height));
            item->setData(0, Qt::UserRole + 2, static_cast<int>(i));
            item->setSelected(selected_tracks.contains(track_id(track)));
            item->setToolTip(0, label);
            track_rows.emplace(item, static_cast<int>(i));
        }
        for (const auto& [group_id, item] : groups)
            item->setExpanded(!collapsed.contains(group_id));
        if (unity_layout && !group_by_bone) {
            const auto order = QSettings("DynaMo", "DynaMo").value(channel_order_setting()).toStringList();
            int destination = 0;
            for (const auto& key : order) {
                for (int row = destination; row < hierarchy->topLevelItemCount(); ++row) {
                    if (hierarchy->topLevelItem(row)->data(0, DopesheetChannels::order_role).toString() != key)
                        continue;
                    if (row != destination) hierarchy->insertTopLevelItem(destination, hierarchy->takeTopLevelItem(row));
                    ++destination;
                    break;
                }
            }
        }
        auto* events = new QTreeWidgetItem(hierarchy, {"Events"});
        events->setFlags(events->flags() & ~Qt::ItemIsSelectable);
        events->setSizeHint(0, QSize(0, TimelineLayoutProfile::row_height));
        for (const auto& [component_id, group] : component_groups)
            group->setExpanded(!collapsed_components.contains(component_id));
        hierarchy->doItemsLayout();
        QTreeWidgetItem* current = nullptr;
        for (auto* item = hierarchy->topLevelItem(0); item; item = hierarchy->itemBelow(item)) {
            const auto row = timeline->hierarchy_rows++;
            if (item == events) timeline->event_row = row;
            if (const auto bone = bone_counts.find(item); bone != bone_counts.end()) {
                const ObjectId bone_id{item->data(0, Qt::UserRole).toULongLong(),
                                       item->data(0, Qt::UserRole + 1).toULongLong()};
                auto& aggregate = timeline->bone_keys.emplace_back(AnimationCanvas::BoneKeys{bone_id, row, {}});
                for (const auto& [tick, count] : bone->second)
                    if (!item->isExpanded() || show_expanded_group_keys || (!unity_layout && count > 1))
                        aggregate.times.push_back(tick);
            }
            const auto entry = track_rows.find(item);
            if (entry == track_rows.end()) continue;
            const auto& track = data->tracks[static_cast<std::size_t>(entry->second)];
            const auto label = item->toolTip(0);
            timeline->lanes.push_back({&track, label, -1, row});
            if (entry->second == selected)
                current = item;
        }
        if (current && hierarchy->hasFocus()) {
            // Restore keyboard focus after Cocoa has processed the rebuilt row model.
            const QPersistentModelIndex index(hierarchy->indexFromItem(current));
            QTimer::singleShot(0, hierarchy, [tree = hierarchy, index] {
                if (!index.isValid() || !tree->hasFocus() || tree->currentItem()) return;
                const QSignalBlocker block(tree);
                tree->selectionModel()->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
            });
        }
        auto ordered = timeline->lanes | std::views::transform([](auto& lane) { return &lane; }) |
            std::ranges::to<std::vector>();
        std::ranges::sort(ordered, {}, [](const auto* lane) { return lane->track; });
        for (auto* lane : ordered) {
            lane->channel = channels->count();
            channels->addItem(lane->label, static_cast<int>(lane->track - data->tracks.data()));
        }
        timeline->setMinimumHeight(std::max(140, timeline->header_height() +
            (timeline->hierarchy_rows + (timeline->audio_name.isEmpty() ? 0 : 1)) * TimelineLayoutProfile::row_height +
            (unity_layout ? add_property_button->minimumHeight() : 0)));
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
        timeline->cancel_gesture();
        if (id != next) {
            timeline->selected_event.reset();
            viewport.cancel_animated_mesh_gesture();
            collapsed.clear();
            collapsed_components.clear();
            pending.clear();
            selected_keys.clear();
            selected_tracks.clear();
            revealed_properties.clear();
        }
        const auto previous = id == next ? playback.time() : 0;
        id = next;
        event_notice.clear();
        auto compiled_result = compile_animation(viewport.document(), id);
        compiled = compiled_result ? *compiled_result : nullptr;
        data = compiled ? std::optional{compiled->clip()} : std::nullopt;
        if (!data || (timeline->selected_event &&
            std::ranges::find(data->events, *timeline->selected_event, &AnimationEvent::id) == data->events.end()))
            timeline->selected_event.reset();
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
    void refresh_time_fields() {
        const auto show_tick = [&](TimelineNumber* input, std::optional<AnimationTick> value) {
            if (!input || (input->hasFocus() && input->isModified())) return;
            input->setEnabled(animating() && data.has_value());
            input->setText(value && data ? QString::number(
                static_cast<double>(*value) * data->frames_per_second / animation_ticks_per_second, 'g', 13) : QString{});
        };
        show_tick(time_fields[0], playback.time());
        show_tick(unity_frame, playback.time());
        refresh_record();
        if (unity_samples && !unity_samples->hasFocus()) {
            const QSignalBlocker blocker(unity_samples);
            unity_samples->setEnabled(animating() && data.has_value());
            unity_samples->setValue(data ? static_cast<int>(data->frames_per_second) : 24);
        }
        show_tick(time_fields[1], data && data->loop && data->loop->first != 0 ? std::optional(data->loop->first) : std::nullopt);
        show_tick(time_fields[2], data && data->loop && data->loop->second != data->duration ? std::optional(data->loop->second) : std::nullopt);
    }

    void set_loop_bound(bool end, std::optional<AnimationTick> tick) {
        if (!animating() || !data) return;
        auto changed = *data;
        const std::pair<AnimationTick, AnimationTick> full{0, changed.duration};
        auto range = changed.loop.value_or(full);
        if (end) range.second = tick.value_or(full.second);
        else range.first = tick.value_or(full.first);
        if (range.first < 0 || range.second > changed.duration || range.first >= range.second) return;
        changed.loop = range == full && !tick ? std::nullopt : std::optional(range);
        if (changed.loop != data->loop) edit(UpdateRig{id, std::move(changed)});
    }

    void set_loop_marker(bool end) { set_loop_bound(end, playback.time()); }

    void apply_time_field(std::size_t field, const QString& text) {
        if (!animating() || !data) return;
        bool valid = false;
        const auto frame = text.trimmed().toDouble(&valid);
        const auto tick = valid ? animation_time(frame, data->frames_per_second) : std::nullopt;
        if (field == 0) {
            if (tick && *tick <= data->duration) seek(*tick);
        } else if (tick || text.trimmed().isEmpty()) {
            set_loop_bound(field == 2, tick);
        }
        draw();
    }
    void change_event(std::uint64_t event, std::optional<AnimationTick> target) {
        if (!animating() || !data || viewport.document().revision() != revision) return;
        auto changed = *data;
        const auto existing = std::ranges::find(changed.events, event, &AnimationEvent::id);
        if (existing == changed.events.end()) return;
        if (target) {
            if (*target == existing->time || *target < 0 || *target > changed.duration) return;
            existing->time = *target;
            std::ranges::sort(changed.events, {}, [](const auto& entry) { return std::pair{entry.time, entry.id}; });
        } else {
            changed.events.erase(existing);
        }
        edit(UpdateRig{id, std::move(changed)});
    }

    void delete_timeline_selection() {
        if (timeline->isVisible() && timeline->selected_event)
            change_event(*timeline->selected_event, {});
        else delete_keys();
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
        if (auto_key) {
            recording_key = true;
            QTimer::singleShot(350, &panel, [this] {
                recording_key = false;
                refresh_record();
            });
        }
        panel.refresh();
        return true;
    }
    bool adjust_animation(ViewportScene::AdjustPhase phase, char tool,
                          std::span<const ViewportScene::BoneTransformEdit> transforms) {
        using Phase = ViewportScene::AdjustPhase;
        const auto writable = [&] {
            if (!animating() || !data || timer.isActive() || incoming) return false;
            const auto actor = viewport.document().object(viewport.previewed_character());
            const auto* link = actor ? std::get_if<CharacterDefinition>(&actor->rig) : nullptr;
            return !link || (!link->external && link->skeleton == data->rig);
        };
        if (phase == Phase::begin) {
            if (!timing_adjust || !animating()) return false;
            if (!writable() || selected_keys.empty()) {
                reject_timing("Adjust requires selected numeric keys on a writable master clip.");
                return true;
            }
            adjust_gesture = AdjustGesture{id, viewport.document().revision(), viewport.project_session(),
                                           playback.time(), selected_keys, viewport.previewed_character()};
            return true;
        }
        curve->adjust_preview.clear();
        curve->update();
        if (phase == Phase::cancel) {
            adjust_gesture.reset();
            return true;
        }
        const auto draft = adjust_gesture;
        if (phase == Phase::commit) adjust_gesture.reset();
        if (!draft || !data || !timing_adjust || !writable() || draft->clip != id ||
            draft->revision != viewport.document().revision() || draft->session != viewport.project_session() ||
            draft->playhead != playback.time() || draft->keys != selected_keys ||
            draft->character != viewport.previewed_character()) {
            if (phase == Phase::commit) reject_timing("Adjust rejected: the gesture context changed.");
            return true;
        }
        std::map<TrackId, double> deltas;
        for (const auto& transform : transforms) {
            const auto [bone, setup, original, value] = transform;
            if (tool == 'g') {
                deltas[{bone, AnimationChannel::translation_x}] = value.translation.x - original.translation.x;
                deltas[{bone, AnimationChannel::translation_y}] = value.translation.y - original.translation.y;
                continue;
            }
            const auto inverse = setup.linear.inverse();
            const auto before = inverse ? editable_linear_transform(*inverse * original.linear) : std::nullopt;
            const auto after = inverse ? editable_linear_transform(*inverse * value.linear) : std::nullopt;
            if (!before || !after) {
                if (phase == Phase::commit) reject_timing("Adjust rejected: invalid bone transform.");
                return true;
            }
            if (tool == 'r')
                deltas[{bone, AnimationChannel::rotation}] =
                    std::remainder(after->rotation - before->rotation, 2 * std::numbers::pi);
            if (tool == 's') {
                deltas[{bone, AnimationChannel::scale_x}] = after->scale.x - before->scale.x;
                deltas[{bone, AnimationChannel::scale_y}] = after->scale.y - before->scale.y;
            }
        }
        EditAnimationKeys batch{id, {}};
        auto candidate = *data;
        for (auto& row : candidate.tracks) {
            const auto delta = deltas.find(track_id(row));
            if (delta == deltas.end() || delta->second == 0) continue;
            for (auto& key : row.keys) {
                auto* number = std::get_if<double>(&key.value);
                if (!number || !draft->keys.contains(key.id)) continue;
                *number += delta->second;
                batch.edits.push_back({row.target, row.channel, key.id, key});
            }
        }
        if (batch.edits.empty() || !validate_animation(candidate)) {
            if (phase == Phase::commit && !transforms.empty())
                reject_timing("Adjust rejected: no matching keys or a value is outside its valid range.");
            return true;
        }
        if (phase == Phase::commit) edit(std::move(batch));
        else {
            for (const auto& entry : batch.edits) curve->adjust_preview.emplace(entry.id, *entry.value);
            curve->update();
        }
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
    AnimationKey sample_key(const AnimationTrack& track, const ObjectRecord& record,
                            std::uint64_t identity, bool include_pending = false) const {
        const auto channel = static_cast<unsigned>(track.channel);
        AnimationKey key{identity, playback.time()};
        if (track.channel == AnimationChannel::attachment) {
            const auto next =
                std::ranges::upper_bound(track.keys, playback.time(), {}, &AnimationKey::time);
            key.interpolation = Interpolation::stepped;
            const auto changed = pending.find({track.target, track.channel});
            key.value = include_pending && pending_time == playback.time() && changed != pending.end()
                ? changed->second : next != track.keys.begin()
                    ? std::prev(next)->value
                    : std::variant<double, std::string>{std::get<SlotDefinition>(record.rig).key};
        } else {
            double neutral = channel == 3 || channel == 4 ? 1.0 : 0.0;
            if (const auto slot = std::get_if<SlotDefinition>(&record.rig)) {
                neutral = channel <= 10 ? slot->tint[channel - 7] : slot->order;
                if (track.channel == AnimationChannel::draw_order)
                    key.interpolation = Interpolation::stepped;
            }
            if (const auto constraint = std::get_if<ConstraintDefinition>(&record.rig)) {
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
            if (const auto ffd = std::get_if<FfdVertexDefinition>(&record.rig))
                neutral = track.channel == AnimationChannel::ffd_x ? ffd->offset.x : ffd->offset.y;
            if (const auto warp = std::get_if<WarpDefinition>(&record.rig))
                neutral = warp->strength;
            if (const auto point = std::get_if<WarpPointDefinition>(&record.rig))
                neutral = track.channel == AnimationChannel::warp_point_x ? point->offset.x : point->offset.y;
            if (const auto binding = std::get_if<StackStrengthDefinition>(&record.rig)) {
                const auto parent = viewport.document().object(record.parent);
                if (const auto mesh = parent ? std::get_if<MeshDefinition>(&parent->rig) : nullptr) {
                    const auto operation = std::ranges::find(mesh->stack, binding->operation, &DeformerOperation::id);
                    if (operation != mesh->stack.end())
                        neutral = operation->strength;
                }
            }
            if (const auto control = std::get_if<ControlDefinition>(&record.rig)) {
                neutral = control->value;
                if (control->kind != ControlValueKind::scalar)
                    key.interpolation = Interpolation::stepped;
            }
            if (const auto sequence = image_sequence(record.rig);
                sequence && track.channel >= AnimationChannel::sequence_index && track.channel <= AnimationChannel::sequence_mode) {
                neutral = track.channel == AnimationChannel::sequence_index ? sequence->index :
                    track.channel == AnimationChannel::sequence_rate ? sequence->rate :
                    static_cast<double>(sequence->mode);
                key.interpolation = Interpolation::stepped;
            }
            const auto changed = pending.find({track.target, track.channel});
            key.value = changed == pending.end() || (include_pending && pending_time != playback.time())
                            ? sample_animation_number(track, playback.time()).value_or(neutral)
                            : std::get<double>(changed->second);
        }
        return key;
    }
    QString add_property_blocker() const {
        if (!animating()) return "Switch to Animate.";
        if (!data || !compiled) return "Choose an animation clip.";
        if (incoming) return "Stop playback to end the transition.";
        if (timer.isActive()) return "Pause playback.";
        if (const auto actor = viewport.previewed_character()) {
            const auto record = viewport.document().object(actor);
            const auto* character = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
            return character && character->external ? "Pinned source. Open the writable master."
                                                    : "Exit character preview to edit the master.";
        }
        bool has_property = false;
        for (const auto object : viewport.selected_objects()) {
            for (unsigned i = 0; i < static_cast<unsigned>(AnimationChannel::physics_reset); ++i) {
                const auto channel = static_cast<AnimationChannel>(i);
                if (!panel.can_edit_inspector_channel(object, channel)) continue;
                has_property = true;
                if (std::ranges::none_of(data->tracks, [&](const auto& track) {
                        return track_id(track) == TrackId{object, channel};
                    })) return {};
            }
        }
        return has_property ? "All selected properties already have channels."
                            : "Select an animatable object in this rig.";
    }

    void refresh_add_property() {
        if (!add_property_scope || !add_property_menu) return;
        const auto clip = viewport.document().object(id);
        const auto target = clip ? QString::fromStdString(clip->name) : QStringLiteral("No clip selected");
        const auto blocker = add_property_blocker();
        const auto scope = QStringLiteral("Clip: %1").arg(target);
        const auto detail = blocker.isEmpty() ? scope : scope + '\n' + blocker;
        if (add_property_scope->text() != detail) {
            add_property_scope->setText(detail);
            add_property_scope->setAccessibleName(detail);
            add_property_button->setToolTip(detail);
            auto menu_detail = blocker.isEmpty() ? target : target + QStringLiteral(" · ") + blocker;
            menu_detail.replace(QStringLiteral("&"), QStringLiteral("&&"));
            add_property_menu->setText(QStringLiteral("Add Property (%1)").arg(menu_detail));
        }
        add_property_button->setEnabled(blocker.isEmpty());
        add_property_menu->setEnabled(blocker.isEmpty());
    }

    void add_property() {
        if (const auto blocker = add_property_blocker(); !blocker.isEmpty())
            return reject_timing(blocker);
        const auto& project = viewport.document();
        const auto session = viewport.project_session();
        const EditContext context{project.id(), project.revision()};
        const auto clip = id;
        const auto tick = playback.time();
        const auto objects = std::ranges::to<std::vector<ObjectId>>(viewport.selected_objects());
        const auto exists = [&](TrackId property) {
            return std::ranges::any_of(data->tracks, [&](const auto& row) { return track_id(row) == property; });
        };

        QDialog dialog(&panel);
        dialog.setObjectName("dynamo.timeline.property_picker");
        dialog.setWindowTitle("Add Property");
        auto* layout = new QVBoxLayout(&dialog);
        auto* search = new QLineEdit(&dialog);
        search->setPlaceholderText("Find a property");
        search->setAccessibleName("Find an animation property");
        layout->addWidget(search);
        auto* list = new QTreeWidget(&dialog);
        list->setObjectName("dynamo.timeline.property_choices");
        list->setAccessibleName("Animation properties");
        list->setHeaderLabels({"Object and property", "Status"});
        list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        list->setRootIsDecorated(false);
        list->setSelectionMode(QAbstractItemView::ExtendedSelection);
        layout->addWidget(list);
        std::vector<TrackId> properties;
        for (const auto object : objects) {
            const auto record = project.object(object);
            if (!record) continue;
            for (unsigned index = 0; index < static_cast<unsigned>(AnimationChannel::physics_reset); ++index) {
                const auto channel = static_cast<AnimationChannel>(index);
                if (!panel.can_edit_inspector_channel(object, channel)) continue;
                const TrackId property{object, channel};
                const auto label = QString::fromStdString(record->name) + " : " +
                    QString::fromLatin1(animation_channel_info(channel).label);
                auto* item = new QTreeWidgetItem(list, {label});
                item->setData(0, Qt::UserRole, static_cast<int>(properties.size()));
                if (exists(property)) {
                    item->setText(1, "Already added");
                    item->setFlags(item->flags() & ~Qt::ItemIsSelectable & ~Qt::ItemIsEnabled);
                }
                properties.push_back(property);
            }
        }
        if (properties.empty()) return reject_timing("Select an animatable object in the active clip's rig.");
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        auto* apply = buttons->button(QDialogButtonBox::Ok);
        apply->setText("Add First Keys");
        apply->setEnabled(false);
        layout->addWidget(buttons);
        QObject::connect(list, &QTreeWidget::itemSelectionChanged, &dialog, [=] {
            apply->setEnabled(!list->selectedItems().empty());
        });
        QObject::connect(search, &QLineEdit::textChanged, &dialog, [list](const QString& query) {
            for (int i = 0; i < list->topLevelItemCount(); ++i) {
                auto* item = list->topLevelItem(i);
                const auto visible = item->text(0).contains(query, Qt::CaseInsensitive);
                if (!visible) item->setSelected(false);
                item->setHidden(!visible);
            }
        });
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        dialog.resize(450, 340);
        if (dialog.exec() != QDialog::Accepted) return;

        auto& current = viewport.document();
        if (!master_clip_context() || viewport.project_session() != session ||
            current.id() != context.document || current.revision() != context.revision || id != clip ||
            playback.time() != tick || !std::ranges::equal(viewport.selected_objects(), objects))
            return reject_timing("Add Property discarded because the animation context changed.");

        EditAnimationKeys batch{clip, {}};
        std::set<TrackId> tracks;
        std::set<std::uint64_t> keys;
        auto identity = current.animation_key_watermark(clip);
        for (auto* item : list->selectedItems()) {
            const auto property = properties[static_cast<std::size_t>(item->data(0, Qt::UserRole).toInt())];
            if (exists(property) || !tracks.insert(property).second)
                return reject_timing("Add Property rejected: a selected channel already exists.");
            const auto [object, channel] = property;
            const auto record = current.object(object);
            if (!record || !panel.can_edit_inspector_channel(object, channel) ||
                identity == std::numeric_limits<std::uint64_t>::max())
                return reject_timing("Add Property rejected: a selected channel cannot be keyed.");
            auto key = sample_key({object, channel, {}}, *record, ++identity, true);
            keys.insert(key.id);
            batch.edits.push_back({object, channel, key.id, std::move(key)});
        }
        if (batch.edits.empty()) return;
        const auto result = current.execute(batch, context);
        if (!result) return reject_timing(QString::fromStdString(result.error().detail));
        if (pending_time == tick)
            for (const auto& property : tracks) pending.erase(property);
        revealed_properties = tracks;
        selected_tracks = std::move(tracks);
        selected_keys = std::move(keys);
        panel.refresh();
        filter->clear();
        property_type->setCurrentIndex(0);
        collapsed.clear();
        collapsed_components.clear();
        refresh_channels();
        for (const auto& lane : timeline->lanes)
            if (selected_tracks.contains(track_id(*lane.track))) {
                channels->setCurrentIndex(lane.channel);
                break;
            }
        draw();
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
            if (scope == 3 && !selected_tracks.contains(track_id(track))) continue;
            if (scope == 2 && (hidden_tracks.contains(track_id(track)) ||
                std::ranges::find_if(timeline->lanes, [&](const auto& lane) {
                    return lane.track == &track;
                }) == timeline->lanes.end() || !timeline->isVisible() ||
                (property_type->currentIndex() > 0 &&
                 QString::fromLatin1(animation_channel_info(track.channel).label) != property_type->currentText()) ||
                !QString::fromStdString(viewport.document().object(track.target)->name + " / " +
                    std::string(animation_channel_info(track.channel).label))
                    .contains(filter->text(), Qt::CaseInsensitive))) continue;
            const auto existing = std::ranges::find(track.keys, playback.time(), &AnimationKey::time);
            if (existing != track.keys.end())
                continue;
            if (watermark == std::numeric_limits<std::uint64_t>::max())
                return;
            const auto record = viewport.document().object(track.target);
            if (!record) continue;
            auto key = sample_key(track, *record, ++watermark);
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
    void drag(AnimationKey key, const std::set<std::uint64_t>& selected, bool graph,
              bool duplicate = false, bool unsnapped = false) {
        const auto* track = active_track();
        if (!animating() || !track)
            return;
        const auto original = std::ranges::find(track->keys, key.id, &AnimationKey::id);
        if (original == track->keys.end())
            return;
        if (snap && !unsnapped && key.time != original->time) {
            const auto frame = static_cast<double>(key.time) * data->frames_per_second / 48000;
            key.time = animation_time(std::round(frame), data->frames_per_second).value_or(key.time);
        }
        const auto delta = key.time - original->time;
        if (duplicate && delta == 0) return;
        EditAnimationKeys edits{id, {}};
        auto watermark = viewport.document().animation_key_watermark(id);
        std::set<std::uint64_t> new_selection;
        const bool curve_only = graph && delta == 0;
        for (const auto& row : data->tracks)
            for (const auto& source : row.keys) {
                if (!selected.contains(source.id) || (curve_only && source.id != key.id))
                    continue;
                auto updated = source;
                if ((delta > 0 && delta > data->duration - source.time) ||
                    (delta < 0 && source.time < -delta))
                    return reject_at("Keys cannot be moved outside the clip.", track_id(row), source.time, true);
                updated.time += delta;
                if (duplicate) {
                    if (watermark == std::numeric_limits<std::uint64_t>::max()) return;
                    updated.id = ++watermark;
                    new_selection.insert(updated.id);
                }
                if (graph && source.id == key.id) {
                    updated.value = key.value;
                    updated.handles = key.handles;
                }
                edits.edits.push_back({row.target, row.channel, updated.id, std::move(updated)});
            }
        if (edits.edits.empty()) return;
        const auto before = viewport.document().revision();
        retime(std::move(edits));
        if (duplicate && viewport.document().revision() != before) {
            selected_keys = std::move(new_selection);
            draw();
        }
    }
    void select_timeline_keys() {
        if (!animating() || !data) return;
        std::set<std::uint64_t> current;
        if (const auto* row = active_track())
            for (const auto& key : row->keys) current.insert(key.id);
        if (current.empty() || selected_keys == current) {
            for (const auto& row : data->tracks)
                for (const auto& key : row.keys) current.insert(key.id);
        }
        timeline->selected_event.reset();
        selected_keys = std::move(current);
        draw();
    }
    void copy_keys_from(const AnimationDefinition& clip, const std::set<std::uint64_t>& keys) {
        const bool had_ffd = !clipboard_ffd_sources.empty();
        clipboard.clear();
        clipboard_pose = false;
        clipboard_ffd_sources.clear();
        clipboard_rig = clip.rig;
        clipboard_session = viewport.project_session();
        clipboard_rig_revision = viewport.document().rig_revision(clipboard_rig);
        for (const auto& row : clip.tracks)
            for (const auto& key : row.keys)
                if (keys.contains(key.id)) {
                    clipboard.push_back({row.target, row.channel, key.id, key});
                    if (row.channel == AnimationChannel::ffd_x || row.channel == AnimationChannel::ffd_y)
                        if (const auto source = ffd_key_source(row.target))
                            clipboard_ffd_sources.try_emplace(row.target, *source);
                }
        std::ranges::stable_sort(clipboard, {}, [](const auto& item) { return item.value->time; });
        if (had_ffd || !clipboard_ffd_sources.empty()) draw();
    }
    void copy_keys() {
        if (animating() && data && !selected_keys.empty()) copy_keys_from(*data, selected_keys);
    }
    void cut_keys() {
        if (!animating() || !data || selected_keys.empty()) return;
        const auto clip = *data;
        const auto keys = selected_keys;
        const auto revision_before = viewport.document().revision();
        delete_keys();
        if (viewport.document().revision() != revision_before) copy_keys_from(clip, keys);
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
        for (const auto& row : data->tracks) {
            if (hidden_tracks.contains(track_id(row))) continue;
            for (const auto& key : row.keys)
                if (selection().contains(key.id))
                    edits.edits.push_back({row.target, row.channel, key.id, {}});
        }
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
                reject_at("Offset keys would move outside the animation. No keys were moved.",
                          TrackId{entry.target, entry.channel}, time, true);
                return;
            }
            time += frames < 0 ? -*magnitude : *magnitude;
        }
        retime(std::move(edits));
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
        retime(std::move(edits));
    }
    void scale_box_times(AnimationTick anchor, AnimationTick edge, AnimationTick destination,
                         bool unsnapped, bool whole_clip) {
        if (!animating() || !data || edge == anchor) return;
        auto edits = selected_timing_edits();
        if (whole_clip) {
            edits.edits.clear();
            for (const auto& track : data->tracks)
                for (const auto& key : track.keys)
                    edits.edits.push_back({track.target, track.channel, key.id, key});
        }
        const auto ratio = static_cast<long double>(destination - anchor) / static_cast<long double>(edge - anchor);
        const auto map = [&](AnimationTick tick) -> std::optional<AnimationTick> {
            const auto position = static_cast<long double>(anchor) + static_cast<long double>(tick - anchor) * ratio;
            if (position < 0 || position > static_cast<long double>(data->duration)) return std::nullopt;
            if (unsnapped) return std::llround(position);
            const auto frame = position * data->frames_per_second / animation_ticks_per_second;
            const auto snapped = animation_time(std::round(frame), data->frames_per_second);
            return snapped && *snapped <= data->duration ? snapped : std::nullopt;
        };
        for (auto& entry : edits.edits) {
            const auto mapped = map(entry.value->time);
            if (!mapped) {
                reject_at("Scaled keys would move outside the animation. No keys were moved.",
                          TrackId{entry.target, entry.channel}, entry.value->time, true);
                return;
            }
            entry.value->time = *mapped;
        }
        if (!edits.edits.empty()) retime(std::move(edits));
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
                reject_at("Scaled keys would move outside the animation. No keys were moved.",
                          TrackId{entry.target, entry.channel}, entry.value->time, true);
                return;
            }
            entry.value->time = anchor + whole * units + fraction;
        }
        retime(std::move(edits));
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
    void apply_interpolation(Interpolation kind) {
        auto edits = selected_timing_edits();
        std::erase_if(edits.edits, [&](const auto& entry) { return entry.value->interpolation == kind; });
        if (edits.edits.empty()) return;
        for (auto& entry : edits.edits) {
            entry.value->interpolation = kind;
            if (kind == Interpolation::bezier)
                entry.value->handles = AnimationKey{}.handles;
        }
        edit(std::move(edits));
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

void AnimationPanel::reload_preferences() {
    if (!state_) return;
    state_->load_preferences();
    state_->draw();
}

AnimationPanel::AnimationPanel(QMainWindow& owner, Viewport& viewport, input::ActionRegistry& registry)
    : QDockWidget("Animation", &owner), state_(std::make_unique<State>(*this, viewport, registry)) {
    auto& s = *state_;
    viewport.set_animation_edit([&s](std::span<const ViewportScene::BoneTransformEdit> edits) {
        return s.bone_edit(edits);
    });
    viewport.set_animation_adjust([&s](ViewportScene::AdjustPhase phase, char tool,
                                         std::span<const ViewportScene::BoneTransformEdit> edits) {
        return s.adjust_animation(phase, tool, edits);
    });
    auto* panel = new QWidget(this);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* heading = new QHBoxLayout;
    auto* view_tabs = new QTabBar(panel);
    view_tabs->setObjectName("dynamo.timeline.views");
    view_tabs->setAccessibleName("Animation view");
    for (const auto* name : TimelineLayoutProfile::views_order) view_tabs->addTab(QString::fromLatin1(name));
    view_tabs->setCurrentIndex(1);
    class TimelineDockTitle final : public QWidget {
    public:
        using QWidget::QWidget;
        QSize sizeHint() const override { return compact_ ? QSize(0, 0) : QWidget::sizeHint(); }
        QSize minimumSizeHint() const override { return compact_ ? QSize(0, 0) : QWidget::minimumSizeHint(); }
        void set_compact(bool compact) {
            if (compact == compact_) return;
            compact_ = compact;
            setMaximumHeight(compact ? 0 : QWIDGETSIZE_MAX);
            updateGeometry();
        }

    private:
        bool compact_{};
    };
    auto* standard_title = new DockTabHeader(owner, *this);
    auto* unity_title_bar = new TimelineDockTitle(this);
    unity_title_bar->setObjectName("dynamoDockTabHeader");
    install_dock_header_drag(*unity_title_bar, owner, *this);
    unity_title_bar->setAttribute(Qt::WA_StyledBackground);
    auto* unity_title_row = new QHBoxLayout(unity_title_bar);
    unity_title_row->setContentsMargins(0, 0, 4, 0);
    unity_title_row->setSpacing(0);
    auto* unity_tab = new QLabel(windowTitle(), unity_title_bar);
    unity_tab->setObjectName("dynamoDockSingleTab");
    unity_tab->setAttribute(Qt::WA_TransparentForMouseEvents);
    unity_title_row->addWidget(unity_tab);
    unity_title_row->addStretch();
    auto* lock = new QToolButton(panel);
    lock->setIcon(timeline_icon(*lock, QString::fromUtf8("🔒")));
    lock->setToolButtonStyle(Qt::ToolButtonIconOnly);
    const auto dock_button = [unity_title_bar, unity_title_row](const QString& text, const QString& label) {
        auto* button = new QToolButton(unity_title_bar);
        button->setIcon(timeline_icon(*button, text));
        button->setAccessibleName(label);
        button->setToolTip(label);
        unity_title_row->addWidget(button);
        return button;
    };
    auto* float_dock = dock_button("❐", "Float / Dock Animation");
    auto* close_dock = dock_button("×", "Close Animation");
    connect(float_dock, &QToolButton::clicked, this, [this] { setFloating(!isFloating()); });
    connect(close_dock, &QToolButton::clicked, this, &QDockWidget::close);
    lock->setAccessibleName("Lock Animation selection");
    lock->setToolTip("Keep the Selected filter on its current objects");
    lock->setCheckable(true);
    auto* panel_menu = new QToolButton(panel);
    panel_menu->setText("⋯");
    panel_menu->setObjectName("dynamo.timeline.panel_menu");
    panel_menu->setAccessibleName("Animation panel menu");
    panel_menu->setPopupMode(QToolButton::InstantPopup);
    heading->addWidget(view_tabs);
    heading->addStretch();
    heading->addWidget(lock);
    heading->addWidget(panel_menu);
    layout->addLayout(heading);
    auto* toolbar = new TimelineTools(panel);
    toolbar->setObjectName("dynamo.timeline.tools");
    layout->addWidget(toolbar);
    auto* transport_bar = new QWidget(panel);
    transport_bar->setObjectName("dynamo.timeline.transport");
    auto* transport = new QHBoxLayout(transport_bar);
    transport->setContentsMargins(0, 0, 0, 0);
    transport->setSpacing(TimelineLayoutProfile::compact_transport_spacing);
    transport_bar->setFixedSize(TimelineLayoutProfile::transport_width, TimelineLayoutProfile::ruler_height);

    s.clips = new TimelineClipPicker(panel);
    s.channels = new QComboBox(panel);
    s.filter = new QLineEdit(panel);
    s.filter->setPlaceholderText(QStringLiteral("Filter"));
    s.selected_only = new QCheckBox("Selected", panel);
    s.animated_only = new QCheckBox("Animated", panel);
    auto* channel_tree = new DopesheetChannels(panel);
    s.hierarchy = channel_tree;
    s.hierarchy->setAccessibleName("Animation channels");
    s.hierarchy->setHeaderHidden(true);
    s.hierarchy->setIndentation(TimelineLayoutProfile::tree_indentation);
    s.hierarchy->setTextElideMode(Qt::ElideRight);
    s.hierarchy->setFrameShape(QFrame::NoFrame);
    s.hierarchy->setUniformRowHeights(true);
    s.hierarchy->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    s.hierarchy->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    s.hierarchy->setSelectionMode(QAbstractItemView::ExtendedSelection);
    s.status = new QLabel(panel);
    s.status->hide();
    s.status->setTextFormat(Qt::PlainText);
    s.clips->setAccessibleName("Animation clip");
    s.clips->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    s.clips->setMinimumContentsLength(3);
    connect(s.clips, &QComboBox::currentTextChanged, s.clips, [picker = s.clips](const QString& text) {
        picker->setToolTip(text);
        picker->updateGeometry();
    });
    s.clips->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    s.channels->setAccessibleName("Animation track");
    s.filter->setAccessibleName("Filter animation tracks");
    s.filter->setMinimumWidth(65);
    s.status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    s.animations_panel = new QDockWidget("Animations", &owner);
    s.animations_panel->setObjectName("animations");
    s.animations_panel->setTitleBarWidget(new DockTabHeader(owner, *s.animations_panel));
    auto* clip_dock_body = new QWidget(s.animations_panel);
    auto* clip_dock_layout = new QHBoxLayout(clip_dock_body);
    clip_dock_layout->setContentsMargins(0, 0, 0, 0);
    clip_dock_layout->addWidget(s.clips);
    s.animations_panel->setWidget(clip_dock_body);
    owner.addDockWidget(Qt::RightDockWidgetArea, s.animations_panel);
    s.animations_panel->hide();
    auto* filters = new QMenu(toolbar);
    filters->setToolTipsVisible(true);
    s.key_visibility_menu = new QMenu(toolbar);
    s.key_visibility_menu->setToolTipsVisible(true);
    s.key_visibility_menu->setAccessibleName("Key visibility channels");
    s.key_display_menu = new QMenu(toolbar);
    s.key_display_menu->setToolTipsVisible(true);
    s.key_display_menu->setObjectName("dynamo.timeline.key_display_menu");
    s.key_display_menu->setAccessibleName("Key display options");
    s.curve_visibility_menu = new QMenu(toolbar);
    s.curve_visibility_menu->setToolTipsVisible(true);
    s.curve_visibility_menu->setAccessibleName("Graph visible curves");
    for (const auto* label : {"All keys", "Keyed keys only"}) {
        auto* action = s.key_display_menu->addAction(QString::fromLatin1(label));
        action->setCheckable(true);
        action->setData(static_cast<int>(QString::fromLatin1(label) == "All keys"
            ? AnimationCanvas::all_keys : AnimationCanvas::keyed_only));
        connect(action, &QAction::triggered, &s.panel, [&s, action] {
            s.set_key_display(static_cast<AnimationCanvas::KeyDisplayMode>(action->data().toInt()));
        });
    }
    s.property_type = new QComboBox(filters);
    s.property_type->setAccessibleName("Animation property type");
    s.property_type->addItem("All properties");
    connect(filters, &QMenu::aboutToShow, this, [&s] {
        const QSignalBlocker blocker(s.property_type);
        const auto selected = s.property_type->currentText();
        std::set<QString> types;
        if (s.data)
            for (const auto& track : s.data->tracks)
                types.insert(QString::fromLatin1(animation_channel_info(track.channel).label));
        s.property_type->clear();
        s.property_type->addItem("All properties");
        for (const auto& type : types) s.property_type->addItem(type);
        s.property_type->setCurrentIndex(std::max(0, s.property_type->findText(selected)));
        if (s.property_type->currentText() != selected) {
            s.refresh_channels();
            s.draw();
        }
    });
    connect(s.property_type, &QComboBox::currentIndexChanged, this, [&s] {
        s.refresh_channels();
        s.draw();
    });
    for (auto* widget : std::array<QWidget*, 4>{s.property_type, s.filter, s.selected_only, s.animated_only}) {
        auto* item = new QWidgetAction(filters);
        item->setDefaultWidget(widget);
        filters->addAction(item);
    }
    auto* tabs = new QTabWidget(panel);
    tabs->tabBar()->hide();
    tabs->setDocumentMode(true);
    s.dope_scroll = new QScrollArea(tabs);
    s.dope_scroll->setWidgetResizable(true);
    s.dope_scroll->setMinimumHeight(TimelineLayoutProfile::header_height + TimelineLayoutProfile::initial_rows * TimelineLayoutProfile::row_height);
    s.timeline = new AnimationCanvas(false, s.dope_scroll, s.selected_keys);
    s.timeline->choose_lane = [&s](int channel) {
        if (!s.data || channel < 0) return;
        const auto index = s.channels->itemData(channel).toInt();
        s.selected_tracks = {State::track_id(s.data->tracks[static_cast<std::size_t>(index)])};
        s.channels->setCurrentIndex(channel);
        s.refresh_channels();
        s.draw();
    };
    auto* sheet = new TimelineSplit(s.dope_scroll);
    s.dope_scroll->setFrameShape(QFrame::NoFrame);
    auto* channel_pane = new QWidget(sheet);
    channel_pane->setMinimumWidth(TimelineLayoutProfile::channel_min_width);
    s.timeline->setMinimumWidth(TimelineLayoutProfile::timeline_min_width);
    auto* channel_column = new QVBoxLayout(channel_pane);
    channel_column->setContentsMargins(0, 0, 0, 0);
    channel_column->setSpacing(0);
    channel_column->addWidget(transport_bar, 0, Qt::AlignLeft);
    auto* unity_header = new QWidget(channel_pane);
    unity_header->setObjectName("dynamo.timeline.unity.header");
    auto* unity_rows = new QVBoxLayout(unity_header);
    unity_rows->setContentsMargins(0, 0, 0, 0);
    unity_rows->setSpacing(0);
    auto* unity_top = new QHBoxLayout;
    auto* unity_clip_row = new QHBoxLayout;
    unity_top->setSpacing(2);
    unity_clip_row->setSpacing(1);
    unity_rows->addLayout(unity_top);
    unity_rows->addLayout(unity_clip_row);
    unity_header->setFixedHeight(TimelineLayoutProfile::unity.header_rows * TimelineLayoutProfile::unity_header_row_height);
    channel_column->addWidget(unity_header);
    unity_top->addWidget(new QLabel("Preview", unity_header));
    const auto icon_button = [&](const QString& symbol, const QString& label, const QString& action) {
        auto* button = new QToolButton(unity_header);
        button->setIcon(timeline_icon(*button, symbol));
        button->setAccessibleName(label);
        button->setToolTip(label);
        button->setFixedWidth(20);
        connect(button, &QToolButton::clicked, this, [&registry, action] {
            static_cast<void>(registry.invoke(action));
        });
        return button;
    };
    s.unity_record = icon_button("●", "Record (Auto Key)", "animation.auto_key");
    s.unity_record->setCheckable(true);
    unity_top->addWidget(s.unity_record);
    unity_top->addStretch();
    s.unity_frame = new TimelineNumber(unity_header);
    s.unity_frame->setAccessibleName("Current frame");
    s.unity_frame->setObjectName("dynamo.timeline.unity.frame");
    s.unity_frame->setFixedWidth(TimelineLayoutProfile::time_field_width);
    unity_top->addWidget(s.unity_frame);
    connect(s.unity_frame, &QLineEdit::editingFinished, this, [&s] {
        if (!s.unity_frame->isModified()) return;
        s.unity_frame->setModified(false);
        s.apply_time_field(0, s.unity_frame->text());
    });
    auto* samples_label = new QLabel("Samples", unity_header);
    s.unity_samples = new QSpinBox(unity_header);
    s.unity_samples->setAccessibleName("Samples (frames per second)");
    s.unity_samples->setRange(1, 1000);
    s.unity_samples->setFixedWidth(38);
    s.unity_samples->setButtonSymbols(QAbstractSpinBox::NoButtons);
    s.unity_samples->setKeyboardTracking(false);
    unity_clip_row->addStretch();
    unity_clip_row->addWidget(samples_label);
    unity_clip_row->addWidget(s.unity_samples);
    const auto change_samples = [&s](int fps) {
        if (!s.animating() || !s.data || s.data->frames_per_second == static_cast<unsigned>(fps)) return;
        auto changed = *s.data;
        changed.frames_per_second = static_cast<unsigned>(fps);
        s.edit(UpdateRig{s.id, std::move(changed)});
    };
    connect(s.unity_samples, &QSpinBox::editingFinished, this, [&s, change_samples] {
        change_samples(s.unity_samples->value());
    });
    auto* focus_playhead = icon_button("⌖", "Center playhead", "animation.focus_playhead");
    auto* insert_key = icon_button("◇", "Key selected channels", "animation.key_tracks");
    auto* insert_event = icon_button("⚑", "Add event at playhead", "animation.events");
    for (auto* control : {focus_playhead, insert_key, insert_event}) {
        control->setFixedWidth(18);
        unity_clip_row->addWidget(control);
    }


    s.overview = new QPushButton(channel_pane);
    s.overview->setObjectName("dynamo.timeline.overview");
    s.overview->setAccessibleName("Select active animation");
    s.overview->setFlat(true);
    s.overview->setFixedHeight(TimelineLayoutProfile::row_height);
    s.overview->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    channel_column->addWidget(s.overview);
    connect(s.overview, &QPushButton::clicked, this, [&s] {
        if (s.data) s.viewport.select_object(s.id);
    });
    channel_column->addWidget(s.hierarchy, 1);
    auto* add_property = new QPushButton("Add Property", channel_pane);
    s.add_property_button = add_property;
    add_property->setObjectName("dynamo.timeline.add_property");
    add_property->setToolTip("Create the first key for an animation property at the playhead");
    connect(add_property, &QPushButton::clicked, this, [&registry] {
        static_cast<void>(registry.invoke("animation.add_property"));
    });
    add_property->setMinimumHeight(std::max(30, add_property->sizeHint().height()));
    s.add_property_scope = new QLabel(channel_pane);
    s.add_property_scope->setObjectName("dynamo.timeline.add_property_scope");
    s.add_property_scope->setTextFormat(Qt::PlainText);
    s.add_property_scope->setWordWrap(true);
    channel_column->addWidget(s.add_property_scope);
    channel_column->addWidget(add_property);
    s.hierarchy->setMinimumSize(0, 0);
    s.hierarchy->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    sheet->addWidget(channel_pane);
    sheet->addWidget(s.timeline);
    s.dope_scroll->setWidget(sheet);
    connect(s.hierarchy, &QTreeWidget::currentItemChanged, this, [&s, sheet](auto* item) {
        if (!item || !s.hierarchy->hasFocus() || !s.dope_scroll->isVisible()) return;
        const auto rect = s.hierarchy->visualItemRect(item);
        if (rect.isEmpty()) return;
        const auto point = s.hierarchy->viewport()->mapTo(sheet, rect.center());
        s.dope_scroll->ensureVisible(point.x(), point.y(), 0, TimelineLayoutProfile::row_height);
    });
    s.graph_page = new QWidget(tabs);
    auto* graph_layout = new QHBoxLayout(s.graph_page);
    graph_layout->setContentsMargins(0, 0, 0, 0);
    graph_layout->setSpacing(1);
    s.curve = new AnimationCanvas(true, s.graph_page, s.selected_keys);
    graph_layout->addWidget(s.curve, 1);
    auto* curve_split = new TimelineSplit(s.graph_page);
    curve_split->setObjectName("dynamo.timeline.curves_split");
    curve_split->hide();
    graph_layout->addWidget(curve_split, 1);
    // Reserve the possible Dopesheet scrollbar in both views' resize limits.
    const auto shared_channel_limit = [tabs, &s] {
        return std::max(TimelineLayoutProfile::unity.channel_min,
            tabs->contentsRect().width() - TimelineLayoutProfile::divider_width -
            TimelineLayoutProfile::timeline_min_width - s.dope_scroll->verticalScrollBar()->sizeHint().width());
    };
    sheet->shared_channel_limit = shared_channel_limit;
    curve_split->shared_channel_limit = shared_channel_limit;
    const auto place_channels = [=, &s](bool graph) {
        if (graph && s.unity_layout) {
            curve_split->insertWidget(0, channel_pane);
            curve_split->addWidget(s.curve);
            curve_split->show();
            s.curve->show();
            curve_split->set_profile(TimelineLayoutProfile::unity);
        } else {
            if (s.curve->parentWidget() == curve_split) {
                graph_layout->addWidget(s.curve, 1);
                s.curve->show();
            }
            curve_split->hide();
            if (graph) graph_layout->insertWidget(0, channel_pane);
            else {
                sheet->insertWidget(0, channel_pane);
                if (s.unity_layout) sheet->set_profile(TimelineLayoutProfile::unity);
                else sheet->apply_channel_width();
            }
        }
        channel_pane->show();
    };
    tabs->addTab(s.dope_scroll, "Dopesheet");
    tabs->addTab(s.graph_page, "Graph");
    connect(tabs, &QTabWidget::currentChanged, this,
            [=, &s] {
        const bool graph = tabs->currentWidget() == s.graph_page;
        place_channels(graph);
        if (graph && s.timeline->selected_event) {
            s.timeline->selected_event.reset();
            if (s.timeline->selection_changed) s.timeline->selection_changed();
        }
        channel_tree->shared_scroll = !graph;
        channel_tree->setVerticalScrollBarPolicy(graph ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
        if (!graph) channel_tree->verticalScrollBar()->setValue(0);

    });
    s.channels->hide();
    layout->addWidget(tabs, 1);
    auto* footer = new QHBoxLayout;
    footer->setSpacing(TimelineLayoutProfile::transport_spacing);
    auto* unity_footer = new QWidget(panel);
    auto* unity_view_row = new QHBoxLayout(unity_footer);
    unity_view_row->setContentsMargins(0, 0, 0, 0);
    unity_view_row->addStretch();
    auto* unity_views = new QTabBar(unity_footer);
    unity_views->setObjectName("dynamo.timeline.unity.views");
    unity_views->setAccessibleName("Animation view");
    unity_views->addTab("Dopesheet");
    unity_views->addTab("Curves");
    unity_view_row->addWidget(unity_views);
    footer->addWidget(unity_footer);
    unity_footer->setObjectName("dynamo.timeline.unity.footer");
    sheet->channel_resized = [unity_footer, tabs](int width) {
        if (tabs->currentIndex() == 0) unity_footer->setFixedWidth(width);
    };
    curve_split->channel_resized = [unity_footer, tabs](int width) {
        if (tabs->currentIndex() == 1) unity_footer->setFixedWidth(width);
    };
    connect(unity_views, &QTabBar::currentChanged, tabs, &QTabWidget::setCurrentIndex);
    connect(tabs, &QTabWidget::currentChanged, unity_views, &QTabBar::setCurrentIndex);

    auto* zoom_slider = new QSlider(Qt::Horizontal, panel);
    zoom_slider->setObjectName("dynamo.timeline.zoom");
    zoom_slider->setAccessibleName("Timeline zoom");
    zoom_slider->setRange(0, TimelineLayoutProfile::zoom_steps);
    zoom_slider->setFixedWidth(TimelineLayoutProfile::zoom_slider_width);
    const auto zoom_button = [&](const QString& text, const QString& label) {
        auto* button = new QToolButton(panel);
        button->setText(text);
        button->setAccessibleName(label);
        button->setToolTip(label);
        button->setFixedWidth(TimelineLayoutProfile::zoom_control_width);
        return button;
    };
    auto* zoom_out = zoom_button("−", "Zoom Out");
    auto* zoom_in = zoom_button("+", "Zoom In");
    auto* zoom_fit = zoom_button("↔", "Fit Clip");
    auto* time_scroll = new TimelineRange(Qt::Horizontal, panel);
    auto* scroll_left = zoom_button("‹", "Pan left");
    auto* scroll_right = zoom_button("›", "Pan right");
    time_scroll->setObjectName("dynamo.timeline.time_scroll");
    time_scroll->setAccessibleName("Animation time range");
    footer->addWidget(zoom_out);
    footer->addWidget(zoom_slider);
    footer->addWidget(zoom_in);
    footer->addWidget(zoom_fit);
    footer->addWidget(scroll_left);
    footer->addWidget(time_scroll, 1);
    footer->addWidget(scroll_right);
    connect(scroll_left, &QToolButton::clicked, this, [time_scroll] {
        time_scroll->triggerAction(QAbstractSlider::SliderSingleStepSub);
    });
    connect(scroll_right, &QToolButton::clicked, this, [time_scroll] {
        time_scroll->triggerAction(QAbstractSlider::SliderSingleStepAdd);
    });
    layout->addLayout(footer);
    connect(view_tabs, &QTabBar::currentChanged, this, [tabs](int index) { tabs->setCurrentIndex(1 - index); });
    connect(tabs, &QTabWidget::currentChanged, this, [view_tabs](int index) { view_tabs->setCurrentIndex(1 - index); });
    const auto active_canvas = [tabs, &s] { return tabs->currentIndex() == 0 ? s.timeline : s.curve; };
    constexpr int scroll_units = TimelineLayoutProfile::time_scroll_units;
    const double log_range = std::log(TimelineLayoutProfile::maximum_zoom);
    const auto sync_scroll = [=] {
        const auto* canvas = active_canvas();
        const QSignalBlocker block(time_scroll);
        const QSignalBlocker zoom_block(zoom_slider);
        const auto page = static_cast<int>(std::lround(scroll_units / canvas->zoom));
        time_scroll->setRange(0, scroll_units - page);
        time_scroll->setPageStep(page);
        time_scroll->setSingleStep(std::max(1, page / 20));
        time_scroll->setValue(static_cast<int>(std::lround(canvas->offset * scroll_units / canvas->zoom)));
        zoom_slider->setValue(static_cast<int>(std::lround(
            std::log(canvas->zoom) * TimelineLayoutProfile::zoom_steps / log_range)));
    };
    const auto update_time_view = [sync_scroll, &s](AnimationCanvas* source) {
        if (s.sync_time_views) {
            auto* other = source == s.timeline ? s.curve : s.timeline;
            other->zoom = source->zoom;
            other->offset = source->offset;
            other->update();
        }
        sync_scroll();
    };
    time_scroll->visible_interval = [active_canvas] {
        const auto* canvas = active_canvas();
        return std::pair{canvas->offset / canvas->zoom, (canvas->offset + 1) / canvas->zoom};
    };
    time_scroll->set_interval = [active_canvas, update_time_view](double first, double last) {
        auto* canvas = active_canvas();
        canvas->zoom = 1.0 / (last - first);
        canvas->offset = std::clamp(first * canvas->zoom, 0.0, canvas->zoom - 1);
        update_time_view(canvas);
        canvas->update();
    };
    s.timeline->time_view_changed = [update_time_view, &s] { update_time_view(s.timeline); };
    s.curve->time_view_changed = [update_time_view, &s] { update_time_view(s.curve); };
    connect(tabs, &QTabWidget::currentChanged, this, sync_scroll);
    connect(time_scroll, &QScrollBar::valueChanged, this, [active_canvas, update_time_view](int value) {
        auto* canvas = active_canvas();
        canvas->offset = std::min(value * canvas->zoom / scroll_units, canvas->zoom - 1);
        update_time_view(canvas);
        canvas->update();
    });
    connect(zoom_slider, &QSlider::valueChanged, this, [=](int value) {
        auto* canvas = active_canvas();
        const auto center = (canvas->offset + 0.5) / canvas->zoom;
        canvas->zoom = std::exp(value * log_range / TimelineLayoutProfile::zoom_steps);
        canvas->offset = std::clamp(center * canvas->zoom - 0.5, 0.0, canvas->zoom - 1);
        update_time_view(canvas);
        canvas->update();
    });
    connect(zoom_out, &QToolButton::clicked, this, [zoom_slider] { zoom_slider->setValue(zoom_slider->value() - 10); });
    connect(zoom_in, &QToolButton::clicked, this, [zoom_slider] { zoom_slider->setValue(zoom_slider->value() + 10); });
    connect(zoom_fit, &QToolButton::clicked, this, [zoom_slider] { zoom_slider->setValue(0); });
    sync_scroll();
    setWidget(panel);
    setObjectName("animation");
    owner.addDockWidget(Qt::BottomDockWidgetArea, this);
#ifdef FOUNDATION_PYTHON
    auto* console = new QDockWidget("Console", &owner);
    console->setObjectName("pythonConsole");
    console->setTitleBarWidget(new DockTabHeader(owner, *console));
    console->setWidget(new editor::PythonConsole(viewport, console));
    owner.setTabPosition(Qt::BottomDockWidgetArea, QTabWidget::North);
    owner.addDockWidget(Qt::BottomDockWidgetArea, console);
    owner.tabifyDockWidget(this, console);
    console->hide();
#endif
    hide();
    auto* menu = owner.menuBar()->addMenu("Animation");
    menu->setObjectName("dynamo.animation-menu");
    const auto add = [&](QString id, QString label, QString category, QString reference, auto fn,
                         std::optional<input::EditorMode> required_mode = {}, bool menu_item = true) {
        input::Action action{std::move(id), std::move(label), std::move(category), std::move(reference),
                             input::InputContext::global, false, false, [fn](input::Trigger) { fn(); }, {},
                             required_mode};
        if (menu_item) registry.menu(*menu, std::move(action));
        else registry.add(std::move(action));
    };
    auto* panel_commands = new QMenu(panel_menu);
    auto* preferences = owner.menuBar()->addMenu("Settings");
    auto* profile_menu = preferences->addMenu("Animation Layout");
    auto* profile_group = new QActionGroup(profile_menu);
    profile_group->setExclusive(true);
    auto* pick_unity = profile_group->addAction("Unity");
    auto* pick_spine = profile_group->addAction("Spine");
    profile_menu->addAction(pick_unity);
    profile_menu->addAction(pick_spine);
    pick_unity->setCheckable(true);
    pick_spine->setCheckable(true);
    pick_unity->setObjectName("dynamo.timeline.layout.unity");
    pick_spine->setObjectName("dynamo.timeline.layout.spine");
    panel_commands->addMenu(profile_menu);
    s.group_by_bone = QSettings("DynaMo", "DynaMo").value("timeline/unityGroupByBone",
        TimelineLayoutProfile::unity.grouped_channels).toBool();
    auto* grouping = panel_commands->addAction("Group by bone");
    grouping->setCheckable(true);
    grouping->setObjectName("dynamo.timeline.unity.group");
    grouping->setChecked(s.group_by_bone);
    connect(grouping, &QAction::toggled, this, [&s](bool grouped) {
        s.group_by_bone = grouped;
        QSettings("DynaMo", "DynaMo").setValue("timeline/unityGroupByBone", grouped);
        s.refresh_channels();
        s.draw();
    });
    s.channel_icon = timeline_icon(*channel_tree, "◇");
    auto* expanded_group_keys = panel_commands->addAction("Group rows show keys when expanded");
    expanded_group_keys->setObjectName("dynamo.timeline.expanded_group_keys");
    expanded_group_keys->setCheckable(true);
    const auto group_keys_setting = [](bool unity) {
        return unity ? "timeline/unityExpandedGroupKeys" : "timeline/spineExpandedGroupKeys";
    };
    connect(expanded_group_keys, &QAction::toggled, this, [&s, group_keys_setting](bool checked) {
        s.show_expanded_group_keys = checked;
        QSettings("DynaMo", "DynaMo").setValue(group_keys_setting(s.unity_layout), checked);
        s.refresh_channels();
        s.draw();
    });
    channel_tree->move_channel = [&s](const QString& source, const QString& target, bool after) {
        if (!s.data || !s.unity_layout || s.group_by_bone) return;
        QSettings settings("DynaMo", "DynaMo");
        const auto key = s.channel_order_setting();
        auto order = settings.value(key).toStringList();
        for (int row = 0; row < s.hierarchy->topLevelItemCount(); ++row) {
            const auto entry = s.hierarchy->topLevelItem(row)->data(0, DopesheetChannels::order_role).toString();
            if (!entry.isEmpty() && !order.contains(entry)) order.append(entry);
        }
        order.removeAll(source);
        const auto destination = order.indexOf(target);
        if (destination < 0) return;
        order.insert(destination + (after ? 1 : 0), source);
        settings.setValue(key, order);
        QTimer::singleShot(0, &s.panel, [&s] { s.refresh_channels(); s.draw(); });
    };
    auto* ruler_menu = new QMenu("Ruler format", panel_menu);
    auto* ruler_formats = new QActionGroup(ruler_menu);
    ruler_formats->setExclusive(true);
    for (const bool seconds : {false, true}) {
        auto* item = ruler_menu->addAction(seconds ? "Seconds:frames" : "Frames");
        ruler_formats->addAction(item);
        item->setCheckable(true);
        const auto preference = QSettings("DynaMo", "DynaMo").value("timeline/unitySecondsRuler", true).toBool();
        item->setChecked(seconds == preference);
        connect(item, &QAction::triggered, this, [&s, seconds] {
            QSettings("DynaMo", "DynaMo").setValue("timeline/unitySecondsRuler", seconds);
            for (auto* canvas : {s.timeline, s.curve}) {
                canvas->seconds_ruler = seconds;
                canvas->update();
            }
        });
    }
    panel_commands->addMenu(ruler_menu);
    auto* ruler_options = new QToolButton(s.timeline);
    ruler_options->setObjectName("dynamo.timeline.ruler_menu");
    ruler_options->setIcon(timeline_icon(*ruler_options, "⋯"));
    ruler_options->setToolButtonStyle(Qt::ToolButtonIconOnly);
    ruler_options->setStyleSheet("QToolButton::menu-indicator { image: none; }");
    ruler_options->setAccessibleName("Timeline ruler menu");
    ruler_options->setPopupMode(QToolButton::InstantPopup);
    ruler_options->setMenu(ruler_menu);
    ruler_options->setFixedSize(22, TimelineLayoutProfile::ruler_height);
    const auto place_ruler_menu = [ruler_options, &s](AnimationCanvas* canvas) {
        ruler_options->setParent(canvas);
        ruler_options->move(canvas->width() - ruler_options->width(), 0);
        ruler_options->setVisible(s.unity_layout);
    };
    s.timeline->ruler_options = ruler_options;
    connect(tabs, &QTabWidget::currentChanged, this, [=, &s](int index) {
        s.timeline->ruler_options = index == 0 ? ruler_options : nullptr;
        s.curve->ruler_options = index == 1 ? ruler_options : nullptr;
        place_ruler_menu(index == 0 ? s.timeline : s.curve);
    });
    panel_menu->setMenu(panel_commands);
    auto* strip_controls = new QWidget(&owner);
    strip_controls->setObjectName("dynamoDockStripControls");
    strip_controls->setAttribute(Qt::WA_StyledBackground);
    auto* strip_layout = new QHBoxLayout(strip_controls);
    strip_layout->setContentsMargins(0, 0, 0, 0);
    strip_layout->setSpacing(0);
    auto* strip_lock = new QToolButton(strip_controls);
    strip_lock->setIcon(lock->icon());
    strip_lock->setAccessibleName(lock->accessibleName());
    strip_lock->setToolTip(lock->toolTip());
    strip_lock->setCheckable(true);
    connect(strip_lock, &QToolButton::clicked, lock, &QToolButton::click);
    connect(lock, &QToolButton::toggled, strip_lock, &QToolButton::setChecked);
    auto* strip_menu = new QToolButton(strip_controls);
    strip_menu->setText(panel_menu->text());
    strip_menu->setAccessibleName(panel_menu->accessibleName());
    strip_menu->setPopupMode(QToolButton::InstantPopup);
    strip_menu->setMenu(panel_commands);
    strip_layout->addWidget(strip_lock);
    strip_layout->addWidget(strip_menu);
    strip_controls->hide();
    connect(this, &QObject::destroyed, strip_controls, &QObject::deleteLater);
    auto* dock_commands = panel_commands->addMenu("Dock");
    dock_commands->addAction("Float / Dock Animation", float_dock, &QToolButton::click);
    dock_commands->addAction("Close Animation", close_dock, &QToolButton::click);

    const auto update_dock_strip = [this, &owner, &s, unity_title_bar, strip_controls] {
        QTabBar* dock_bar = nullptr;
        if (s.unity_layout && isVisible() && !isFloating() &&
            owner.dockWidgetArea(this) == Qt::BottomDockWidgetArea &&
            !owner.tabifiedDockWidgets(this).isEmpty()) {
            for (auto* bar : owner.findChildren<QTabBar*>(QString{}, Qt::FindDirectChildrenOnly)) {
                const auto dock_top = mapTo(&owner, QPoint{}).y();
                const auto bar_origin = bar->mapTo(&owner, QPoint{});
                if (bar->isVisible() && bar->currentIndex() >= 0 &&
                    bar->tabText(bar->currentIndex()) == windowTitle() &&
                    std::abs(dock_top - bar_origin.y() - bar->height()) <= 4) {
                    dock_bar = bar;
                    break;
                }
            }
        }
        const auto controls = strip_controls->sizeHint();
        const int right_edge = dock_bar ? std::min(width(), dock_bar->width()) - controls.width() : 0;
        const bool fits = dock_bar && dock_bar->tabRect(dock_bar->count() - 1).right() + 8 < right_edge;
        unity_title_bar->set_compact(fits);
        if (fits) {
            const auto origin = dock_bar->mapTo(&owner, QPoint{});
            strip_controls->setGeometry(origin.x() + right_edge, origin.y(), controls.width(), dock_bar->height());
            strip_controls->show();
            strip_controls->raise();
        } else {
            strip_controls->hide();
        }
    };
    auto* dock_strip_sync = new QTimer(this);
    dock_strip_sync->setSingleShot(true);
    connect(dock_strip_sync, &QTimer::timeout, this, update_dock_strip);
    const auto schedule_dock_strip = [dock_strip_sync] { dock_strip_sync->start(0); };
    connect(this, &QDockWidget::visibilityChanged, this, schedule_dock_strip);
    connect(this, &QDockWidget::dockLocationChanged, this, schedule_dock_strip);
    connect(this, &QDockWidget::topLevelChanged, this, schedule_dock_strip);
    auto* unity_commands = panel_commands->addMenu("Timeline tools");
    unity_commands->setToolTipsVisible(true);
    auto* unity_context = new QMenu(panel);
    unity_context->setObjectName("dynamo.timeline.context");
    unity_context->setToolTipsVisible(true);
    std::array<QMenu*, std::size(TimelineLayoutProfile::groups)> unity_groups{};
    constexpr const char* group_names[]{"Sync", "Channels", "View and filter", "Clipboard",
                                        "Interpolation", "Timing modes", "Loop range"};
    for (std::size_t index = 0; index != unity_groups.size(); ++index) {
        unity_groups[index] = unity_commands->addMenu(QString::fromLatin1(group_names[index]));
        unity_groups[index]->setToolTipsVisible(true);
        unity_context->addMenu(unity_groups[index]);
    }
    auto* compact_menu = panel_commands->addMenu("Clip controls");
    compact_menu->addAction("Samples…", this, [&s, change_samples, panel] {
        if (!s.animating() || !s.data) return;
        bool ok = false;
        const int fps = QInputDialog::getInt(panel, "Samples", "Frames per second",
            static_cast<int>(s.data->frames_per_second), 1, 1000, 1, &ok);
        if (ok) change_samples(fps);
    });
    for (const auto& [label, id] : {std::pair{"Center Playhead", "animation.focus_playhead"},
                                   {"Key Selected Channels", "animation.key_tracks"},
                                   {"Add Event at Playhead…", "animation.events"},
                                   {"Reverse Playback", "animation.play_reverse"},
                                   {"Repeat Playback", "animation.repeat"}}) {
        compact_menu->addAction(QString::fromLatin1(label), this, [&registry, id] {
            static_cast<void>(registry.invoke(QString::fromLatin1(id)));
        });
    }
    panel_commands->addAction("Float / Dock", this, [this] { setFloating(!isFloating()); });
    const auto context_for = [=, &s, this](QWidget* target) {
        target->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(target, &QWidget::customContextMenuRequested, this, [=, &s](QPoint at) {
            if (!s.unity_layout) return;
            if (target == s.curve) {
                if (s.curve->preview || !s.curve->adjust_preview.empty() || s.curve->drag_delta) return;
                if (const auto* key = s.curve->graph_key_at(at); key && !s.selected_keys.contains(key->id)) {
                    s.selected_keys = {key->id};
                    s.timeline->selected_event.reset();
                    s.timeline->selection_changed();
                }
            } else if (target == s.timeline) {
                for (std::size_t index = 0; index < s.timeline->lanes.size(); ++index) {
                    if (std::abs(s.timeline->lane_center(index) - at.y()) > 7) continue;
                    const auto& lane = s.timeline->lanes[index];
                    const auto key = std::ranges::find_if(lane.track->keys, [&](const auto& entry) {
                        return std::abs(s.timeline->x(entry.time) - at.x()) <= 6;
                    });
                    if (key != lane.track->keys.end() && !s.selected_keys.contains(key->id)) {
                        s.selected_keys = {key->id};
                        s.timeline->selected_event.reset();
                        s.timeline->selection_changed();
                    }
                    break;
                }
            }
            unity_context->popup(target->mapToGlobal(at));
        });
    };
    context_for(s.timeline);
    context_for(s.curve);
    context_for(channel_tree->viewport());
    channel_tree->open_keyboard_menu = [channel_tree, unity_context, &s] {
        auto* row = channel_tree->currentItem();
        if (!s.unity_layout || !row || row->text(1).isEmpty() || unity_context->isVisible()) return false;
        const QPersistentModelIndex anchored_row(channel_tree->currentIndex().siblingAtColumn(0));
        const auto menu_cell = channel_tree->visualRect(channel_tree->currentIndex().siblingAtColumn(1));
        if (!menu_cell.intersects(channel_tree->viewport()->rect())) return false;
        QObject::connect(unity_context, &QMenu::aboutToHide, channel_tree, [channel_tree, anchored_row] {
            QTimer::singleShot(0, channel_tree, [channel_tree, anchored_row] {
                if (!anchored_row.isValid() || !channel_tree->isVisible() || !channel_tree->window()->isActiveWindow() ||
                    channel_tree->currentIndex().siblingAtColumn(0) != anchored_row || QApplication::activePopupWidget())
                    return;
                const auto* focus = QApplication::focusWidget();
                if (!focus || focus == channel_tree || channel_tree->isAncestorOf(focus))
                    channel_tree->setFocus(Qt::PopupFocusReason);
            });
        }, Qt::SingleShotConnection);
        unity_context->popup(channel_tree->viewport()->mapToGlobal(menu_cell.bottomLeft()));
        return true;
    };
    connect(channel_tree, &QTreeWidget::itemClicked, this, [=, &s](QTreeWidgetItem*, int column) {
        if (s.unity_layout && column == 1) unity_context->popup(QCursor::pos());
    });
    class DockStripLayoutObserver final : public QObject {
    public:
        DockStripLayoutObserver(QMainWindow& owner, QDockWidget& dock, QTimer& timer)
            : QObject(&dock), timer_(&timer) {
            owner.installEventFilter(this);
            dock.installEventFilter(this);
        }

        bool eventFilter(QObject* target, QEvent* event) override {
            if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Move ||
                event->type() == QEvent::Resize || event->type() == QEvent::Show ||
                event->type() == QEvent::Hide)
                if (timer_) timer_->start(0);
            return QObject::eventFilter(target, event);
        }

    private:
        QPointer<QTimer> timer_;
    };
    new DockStripLayoutObserver(owner, *this, *dock_strip_sync);
    s.select_layout = [=, &s, this](bool unity) {
        s.unity_layout = unity;
        schedule_dock_strip();
        s.show_expanded_group_keys = QSettings("DynaMo", "DynaMo").value(group_keys_setting(unity), unity).toBool();
        const QSignalBlocker group_keys_blocker(expanded_group_keys);
        expanded_group_keys->setChecked(s.show_expanded_group_keys);
        const auto& preset = unity ? TimelineLayoutProfile::unity : TimelineLayoutProfile::spine;
        pick_unity->setChecked(unity);
        pick_spine->setChecked(!unity);
        view_tabs->setVisible(preset.top_views);
        if (unity) {
            unity_title_row->addWidget(lock);
            unity_title_row->addWidget(panel_menu);
            setTitleBarWidget(unity_title_bar);
            unity_title_bar->show();
        } else {
            setTitleBarWidget(standard_title);
            unity_title_bar->hide();
            heading->addWidget(lock);
            heading->addWidget(panel_menu);
        }
        lock->setVisible(unity);
        panel_menu->show();
        unity_commands->menuAction()->setVisible(unity);
        compact_menu->menuAction()->setVisible(unity);
        toolbar->setVisible(preset.tools);
        unity_header->setVisible(unity);
        unity_footer->setVisible(preset.bottom_views);
        add_property->setVisible(unity);
        s.add_property_scope->setVisible(unity);
        grouping->setVisible(unity);
        ruler_menu->menuAction()->setVisible(unity);
        time_scroll->zoom_handles = unity;
        scroll_left->setVisible(unity);
        scroll_right->setVisible(unity);
        place_ruler_menu(tabs->currentIndex() == 0 ? s.timeline : s.curve);
        channel_column->setContentsMargins(unity ? TimelineLayoutProfile::unity_left_inset : 0, 0, 0, 0);
        channel_tree->setColumnCount(unity ? 2 : 1);
        channel_tree->setAlternatingRowColors(unity);
        if (unity) {
            channel_tree->header()->setStretchLastSection(false);
            channel_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
            channel_tree->header()->setSectionResizeMode(1, QHeaderView::Fixed);
            channel_tree->header()->resizeSection(1, 23);
        }
        for (auto* control : std::array<QWidget*, 4>{zoom_out, zoom_slider, zoom_in, zoom_fit})
            control->setVisible(preset.zoom_controls);
        static_cast<TimelineClipPicker*>(s.clips)->unity_layout = unity;
        s.clips->setSizePolicy(unity ? QSizePolicy::Preferred : QSizePolicy::Ignored, QSizePolicy::Fixed);
        if (unity) {
            unity_top->insertWidget(2, transport_bar);
            unity_clip_row->insertWidget(0, s.clips);
            s.animations_panel->hide();
        } else {
            channel_column->insertWidget(0, transport_bar, 0, Qt::AlignLeft);
            clip_dock_layout->addWidget(s.clips);
        }
        transport_bar->show();
        s.clips->show();
        for (auto* button : transport_bar->findChildren<QToolButton*>())
            button->setVisible(!unity || (button->objectName() != "animation.play_reverse" &&
                                           button->objectName() != "animation.repeat"));
        transport_bar->setFixedHeight(unity ? TimelineLayoutProfile::unity_header_row_height :
                                              TimelineLayoutProfile::ruler_height);
        transport_bar->setFixedWidth(unity ? 5 * (TimelineLayoutProfile::transport_button_width +
                                                   TimelineLayoutProfile::compact_transport_spacing)
                                          : TimelineLayoutProfile::transport_width);
        s.timeline->profile = &preset;
        s.curve->profile = &preset;
        for (auto* canvas : {s.timeline, s.curve})
            canvas->seconds_ruler = QSettings("DynaMo", "DynaMo").value("timeline/unitySecondsRuler", true).toBool();
        s.dope_scroll->setMinimumHeight(s.timeline->header_height() +
            (TimelineLayoutProfile::initial_rows + (unity ? 1 : 0)) * TimelineLayoutProfile::row_height);
        channel_pane->setMinimumWidth(preset.channel_min);
        if (!unity) channel_pane->setMaximumWidth(QWIDGETSIZE_MAX);
        s.curve->setMinimumWidth(unity ? TimelineLayoutProfile::timeline_min_width : 0);
        sheet->set_profile(preset);
        place_channels(tabs->currentWidget() == s.graph_page);
        s.refresh_channels();
        s.draw();
    };
    for (const auto& [action, use_unity] : {std::pair{pick_unity, true}, {pick_spine, false}})
        connect(action, &QAction::triggered, this, [&s, use_unity] {
            QSettings("DynaMo", "DynaMo").setValue(TimelineLayoutProfile::profile_setting,
                QString::fromLatin1(use_unity ? TimelineLayoutProfile::unity.id : TimelineLayoutProfile::spine.id));
            s.select_layout(use_unity);
        });
    add("animation.focus_playhead", "Center Playhead", {}, {}, [&s] {
        auto* canvas = s.timeline->isVisible() ? s.timeline : s.curve;
        const auto position = static_cast<double>(s.playback.time()) / static_cast<double>(canvas->duration);
        canvas->offset = std::clamp(position * canvas->zoom - 0.5, 0.0, canvas->zoom - 1);
        canvas->time_view_changed();
        canvas->update();
    });

    panel_commands->addAction("Animations", &owner, [&s] {
        if (!s.unity_layout) s.animations_panel->show();
        s.clips->setFocus();
    });
    for (const auto& [label, id] : {std::pair{"Stop", "animation.stop"},
                                   {"Collapse Tracks", "animation.collapse_all"}}) {
        panel_commands->addAction(QString::fromLatin1(label), this, [&registry, id] {
            static_cast<void>(registry.invoke(QString::fromLatin1(id)));
        });
    }
    add("animation.seek_start", "Go to Clip Start", {}, {}, [&s] { s.seek(0); s.draw(); });
    add("animation.seek_end", "Go to Clip End", {}, {}, [&s] {
        if (s.data) s.seek(s.data->duration);
        s.draw();
    });
    add("animation.mode", "Setup / Animate", "General", "Setup/Animate Mode", [&s] { s.mode(); }, std::nullopt,
        false);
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
    s.add_property_menu = registry.menu(*menu, {"animation.add_property", "Add Property", {}, {},
        input::InputContext::global, false, false, [&s](input::Trigger) { s.add_property(); }, {}});
    s.add_property_menu->setObjectName("dynamo.timeline.add_property_menu");
    add("animation.key_active", "Key Active", "Keying", "Key Active", [&s] { s.key_scope(0); });
    add("animation.key_selected", "Key Selected", "Keying", "Key Selected", [&s] { s.key_scope(1); });
    add("animation.key_tracks", "Key Selected Channels", {}, {}, [&s] { s.key_scope(3); });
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
    for (const auto& [label, suffix, kind] : {
             std::tuple{"Stepped", "stepped", Interpolation::stepped},
             {"Linear", "linear", Interpolation::linear}, {"Bezier", "bezier", Interpolation::bezier}}) {
        const auto action = QStringLiteral("animation.interpolation.") + QString::fromLatin1(suffix);
        add(action, QString::fromLatin1(label), {}, {}, [&s, kind] { s.apply_interpolation(kind); });
        for (const auto context : {input::InputContext::dopesheet, input::InputContext::graph}) {
            const auto view = context == input::InputContext::graph ? ".graph" : ".dopesheet";
            registry.add({action + QString::fromLatin1(view), QString::fromLatin1(label), "Interpolation",
                          QString::fromLatin1(label), context, false, false,
                          [&s, kind](input::Trigger) { s.apply_interpolation(kind); },
                          [&s] { return s.animating() && !s.selected_keys.empty(); }});
        }
    }
    add("animation.duplicate_keys", "Duplicate Keys at Playhead", {}, {}, [&s] {
        s.copy_keys();
        s.paste_keys();
    });
    add("animation.copy_bone_pose", "Copy Selected Bone Pose", {}, {}, [&s] { s.copy_bone_pose(); }, input::EditorMode::animate);
    add("animation.copy_keys", "Copy Keys", {}, {}, [&s] { s.copy_keys(); });
    add("animation.cut_keys", "Cut Keys", {}, {}, [&s] { s.cut_keys(); });
    add("animation.paste_keys", "Paste Keys at Playhead", {}, {}, [&s] { s.paste_keys(); });
    add("animation.delete_keys", "Delete Selected Timeline Items", {}, {}, [&s] { s.delete_timeline_selection(); });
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
    }, std::nullopt, false);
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
        auto* past_color = new QLineEdit(&dialog);
        past_color->setObjectName("ghost.past_color");
        past_color->setAccessibleName("Past ghost color");
        past_color->setText(QStringLiteral("%1").arg(s.ghost_options.past_rgb, 6, 16, QLatin1Char('0')));
        form.addRow("Past ghost color", past_color);
        auto* future_color = new QLineEdit(&dialog);
        future_color->setObjectName("ghost.future_color");
        future_color->setAccessibleName("Future ghost color");
        future_color->setText(QStringLiteral("%1").arg(s.ghost_options.future_rgb, 6, 16, QLatin1Char('0')));
        form.addRow("Future ghost color", future_color);
        auto* textured = new QCheckBox("Textured ghosts", &dialog);
        textured->setObjectName("ghost.textured");
        textured->setAccessibleName("Textured ghosts");
        textured->setChecked(s.ghost_options.textured);
        form.addRow(textured);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        form.addRow(&buttons);
        QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        bool ok1 = false, ok2 = false;
        auto past = past_color->text().toUInt(&ok1, 16);
        auto future = future_color->text().toUInt(&ok2, 16);
        if (!ok1 || !ok2) return;
        s.ghost_options = {previous->value(), next->value(), spacing->value(), opacity->value(),
            static_cast<std::uint32_t>(past), static_cast<std::uint32_t>(future), textured->isChecked()};
        s.write_ghost_preferences();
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
    add("animation.pause", "Pause", "Playback", "Pause", [&s] {
        s.playback.pause();
        s.timer.stop();
        s.stop_audio();
        s.draw();
    });
    add("animation.restart", "Restart", "Playback", "Restart", [&s] {
        if (!s.animating() || !s.data) return;
        s.playback.pause();
        s.timer.stop();
        s.stop_audio();
        s.playback.seek(0);
        s.playback.play();
        s.timer.start();
        s.draw();
    });
    add("animation.playback_speed", "Playback Speed…", "Playback", "Playback Speed", [&s] {
        bool ok = false;
        const auto speed = QInputDialog::getDouble(&s.panel, "Playback Speed", "Speed multiplier",
            s.playback_speed, 0.05, 8.0, 3, &ok);
        if (ok) s.save_playback_speed(speed);
    });
    add("animation.key_visibility", "Key Visibility", "Timeline", "Key Visibility", [&s] {
        if (auto* button = s.key_visibility_menu) button->popup(QCursor::pos());
    });
    add("animation.key_display_options", "Key Display Options", "Timeline", "Key Display Options", [&s] {
        if (auto* button = s.key_display_menu) button->popup(QCursor::pos());
    });
    add("animation.curve_visibility", "Curve Visibility", "Timeline", "Curve Visibility", [&s] {
        s.remember_curve_visibility();
        s.update_visibility_actions();
        if (auto* button = s.curve_visibility_menu) button->popup(QCursor::pos());
    });
    add("animation.curve_frame", "Frame Visible Curves", "Timeline", "Frame Visible Curves", [&s, tabs] {
        auto* canvas = s.curve;
        double low = std::numeric_limits<double>::max(), high = std::numeric_limits<double>::lowest();
        const auto include = [&](const AnimationTrack* row) {
            if (!row || s.hidden_tracks.contains(State::track_id(*row))) return;
            for (const auto& key : row->keys)
                if (const auto* value = std::get_if<double>(&key.value)) {
                    low = std::min(low, *value);
                    high = std::max(high, *value);
                }
        };
        if (s.curve->track) include(s.curve->track);
        for (const auto& row : s.curve->lanes) include(row.track);
        if (low <= high) {
            const auto span = std::max(1e-6, high - low);
            canvas->low = low - span * 0.08;
            canvas->high = high + span * 0.08;
        }
        tabs->setCurrentIndex(1);
        canvas->update();
        s.draw();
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
    const auto focus_view = [this, tabs, &s](int index) {
        show();
        tabs->setCurrentIndex(index);
        (index == 0 ? s.timeline : s.curve)->setFocus(Qt::ShortcutFocusReason);
    };
    add("animation.show_dopesheet", "Dopesheet", "Views", "Dopesheet View", [focus_view] { focus_view(0); });
    add("animation.show_graph", "Graph", "Views", "Graph View", [focus_view] { focus_view(1); });
    add("animation.show_timeline", "Timeline", "Views", "Timeline View", [focus_view] { focus_view(0); });
    for (const auto context : {input::InputContext::dopesheet, input::InputContext::graph}) {
        const auto group =
            context == input::InputContext::graph ? QStringLiteral("graph") : QStringLiteral("dopesheet");
        registry.add({"animation.cancel." + group, "Cancel Animation Edit", "Selection", "Deselect", context,
                      false, false, [&s](input::Trigger) {
                          const auto interacting = [](const AnimationCanvas& canvas) {
                              return canvas.preview || canvas.marquee || canvas.pan || canvas.event_pressed || canvas.ripple ||
                                     canvas.scale_left.has_value();
                          };
                          const bool active = interacting(*s.timeline) || interacting(*s.curve);
                          s.timeline->cancel_gesture();
                          s.curve->cancel_gesture();
                          if (!active) {
                              s.selected_tracks.clear();
                              s.selected_keys.clear();
                              s.timeline->selected_event.reset();
                              const QSignalBlocker block(s.hierarchy);
                              s.hierarchy->clearSelection();
                              s.timeline->update();
                              s.curve->update();
                          }
                      }});
        registry.add({"animation.copy." + group, "Copy Animation Keys", "Selection", "Copy", context, false,
                      false, [&s](input::Trigger) { s.copy_keys(); }});
        registry.add({"animation.cut." + group, "Cut Animation Keys", "Selection", "Cut", context, false,
                      false, [&s](input::Trigger) { s.cut_keys(); }});
        registry.add({"animation.paste." + group, "Paste Animation Keys", "Selection", "Paste", context,
                      false, false, [&s](input::Trigger) { s.paste_keys(); }});
        registry.add({"animation.select_all." + group, "Select Active Channel or All Keys", "Selection", "Select All",
                      context, false, false, [&s](input::Trigger) { s.select_timeline_keys(); }});
        registry.add({"animation.delete." + group, "Delete Animation Keys", "Selection", "Delete", context,
                      false, false, [&s](input::Trigger) { s.delete_timeline_selection(); }});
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
        const auto component = item->data(0, Qt::UserRole + 3).toString();
        if (!group && component.isEmpty()) return;
        if (!component.isEmpty()) {
            if (expanded) s.collapsed_components.erase(component);
            else s.collapsed_components.insert(component);
        } else if (expanded)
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
        if (s.timeline->selected_event) {
            s.timeline->selected_event.reset();
            s.timeline->selection_changed();
        }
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
    const auto button = [&](QString title, QString action, QString symbol) {
        auto* item = new QToolButton(transport_bar);
        item->setToolButtonStyle(Qt::ToolButtonIconOnly);
        item->setIcon(timeline_icon(*item, symbol));
        item->setIconSize(QSize(12, 12));
        item->setToolTip(title);
        item->setAccessibleName(title);
        item->setFixedSize(TimelineLayoutProfile::transport_button_width, TimelineLayoutProfile::ruler_height - 1);
        if (action == "animation.play_forward") item->setObjectName("dynamo.play");
        else item->setObjectName(action);
        transport->addWidget(item);
        connect(item, &QToolButton::clicked, this,
                [&registry, action, &s] {
                    static_cast<void>(registry.invoke(action));
                    if (s.repeat_button) s.repeat_button->setChecked(s.looping);
                });
        return item;
    };
    for (const auto& control : TimelineLayoutProfile::transport) {
        auto* item = button(QString::fromLatin1(control.label), QString::fromLatin1(control.action),
                            QString::fromUtf8(control.symbol));
        if (item->objectName() == "animation.repeat") s.repeat_button = item;
    }
    s.repeat_button->setCheckable(true);
    s.repeat_button->setChecked(s.looping);
    transport->addStretch();
    add("animation.refresh_tracks", "Refresh Tracks", {}, {}, [&s] {
        s.refresh_channels();
        s.draw();
    });
    auto* mode_group = new QActionGroup(toolbar);
    s.timing_modes = mode_group;
    const auto exclusive = QSettings("DynaMo", "DynaMo")
        .value(TimelineLayoutProfile::exclusive_timing_setting, true).toBool();
    mode_group->setExclusionPolicy(exclusive ? QActionGroup::ExclusionPolicy::ExclusiveOptional
                                             : QActionGroup::ExclusionPolicy::None);
    add("animation.timing_shift", "Toggle Shift Mode", {}, {}, [&s] {
        for (auto* item : s.timing_modes->actions())
            if (item->text() == "Shift") item->setChecked(!item->isChecked());
    });
    add("animation.timing_adjust", "Toggle Adjust Mode", {}, {}, [&s] {
        for (auto* item : s.timing_modes->actions())
            if (item->text() == "Adjust") item->setChecked(!item->isChecked());
    });
    add("animation.timing_offset", "Toggle Offset Mode", {}, {}, [&s] {
        for (auto* item : s.timing_modes->actions())
            if (item->text() == "Offset") item->setChecked(!item->isChecked());
    });
    add("animation.select_channel_target", "Select Channel Objects", {}, {}, [&s] {
        if (!s.animating() || !s.data) return;
        std::vector<ObjectId> targets;
        for (const auto& track : s.data->tracks) {
            if (!s.selected_tracks.contains(State::track_id(track)) &&
                std::ranges::none_of(track.keys, [&s](const auto& key) { return s.selected_keys.contains(key.id); }))
                continue;
            if (std::ranges::find(targets, track.target) == targets.end()) targets.push_back(track.target);
        }
        if (!targets.empty()) s.viewport.select_objects(targets);
        else if (const auto* track = s.active_track()) s.viewport.select_object(track->target);
    });
    add("animation.sync_time_views", "Sync Dopesheet and Curves", {}, {}, [&s, active_canvas, update_time_view] {
        s.sync_time_views = !s.sync_time_views;
        if (s.sync_time_action) s.sync_time_action->setChecked(s.sync_time_views);
        if (s.sync_time_views) update_time_view(active_canvas());
    });
    add("animation.lock_channels", "Lock Channel Selection", {}, {}, [&s, lock] {
        if (s.locked_channels) s.locked_channels.reset();
        else {
            const auto selection = s.viewport.selected_objects();
            s.locked_channels.emplace(selection.begin(), selection.end());
        }
        lock->setChecked(s.locked_channels.has_value());
        if (s.lock_channels_action) s.lock_channels_action->setChecked(s.locked_channels.has_value());
        s.refresh_channels();
        s.draw();
    });
    connect(lock, &QToolButton::clicked, this, [&registry] {
        static_cast<void>(registry.invoke("animation.lock_channels"));
    });
    static constexpr const char* animation_root[] = {"animation.create"};
    static constexpr const char* playback[] = {
        "animation.play_reverse", "animation.pause", "animation.restart", "animation.stop", "animation.repeat", nullptr,
        "animation.focus_playhead", "animation.seek_start", "animation.seek_end", nullptr,
        "animation.first_key", "animation.previous_key", "animation.next_key", "animation.last_key", nullptr,
        "animation.previous_frame", "animation.next_frame", "animation.back_10", "animation.forward_10", nullptr,
        "animation.snap", "animation.loop_start", "animation.loop_end", nullptr,
        "animation.playback_speed"};
    static constexpr const char* keying[] = {
        "animation.auto_key", "animation.key_edited", "animation.key", nullptr,
        "animation.key_active", "animation.key_selected", "animation.key_tracks", "animation.key_shown", nullptr,
        "animation.physics_reset", "animation.add_property", "animation.copy_bone_pose"};
    static constexpr const char* keys[] = {
        "animation.copy_keys", "animation.cut_keys", "animation.paste_keys", "animation.paste_hold",
        "animation.duplicate_keys", "animation.delete_keys", nullptr,
        "animation.offset_time", "animation.scale_time", "animation.reverse_time", nullptr,
        "animation.curve", "animation.interpolation.stepped", "animation.interpolation.linear",
        "animation.interpolation.bezier"};
    static constexpr const char* clip[] = {
        "animation.duration", "animation.events", nullptr,
        "animation.track", "animation.remove_track", nullptr,
        "animation.transition", "animation.mix_preview", nullptr,
        "animation.previous_clip", "animation.next_clip", nullptr,
        "animation.ghosting", "animation.ghost_options"};
    static constexpr const char* audio[] = {
        "animation.audio_import", "animation.audio_offset", "animation.audio_remove", "animation.audio_export"};
    static constexpr const char* timeline[] = {
        "animation.show_dopesheet", "animation.show_graph", "animation.show_timeline", nullptr,
        "animation.expand_all", "animation.collapse_all", "animation.refresh_tracks", nullptr,
        "animation.sync_time_views", "animation.lock_channels", "animation.select_channel_target", nullptr,
        "animation.timing_shift", "animation.timing_adjust", "animation.timing_offset", nullptr,
        "animation.key_visibility", "animation.key_display_options", "animation.curve_visibility",
        "animation.curve_frame"};
    const std::array animation_sections{
        ui::MenuSection{"Playback", "dynamo.animation-menu.playback", playback},
        ui::MenuSection{"Keying", "dynamo.animation-menu.keying", keying},
        ui::MenuSection{"Keys", "dynamo.animation-menu.keys", keys},
        ui::MenuSection{"Clip", "dynamo.animation-menu.clip", clip},
        ui::MenuSection{"Audio", "dynamo.animation-menu.audio", audio},
        ui::MenuSection{"Timeline", "dynamo.animation-menu.timeline", timeline}};
    ui::organize_menu(*menu, std::span{animation_root}, std::span{animation_sections});
    const auto add_group = [&](std::size_t group, std::span<const TimelineLayoutProfile::Control> controls) {
        for (const auto& control : controls) {
            auto* item = toolbar->append(group, QString::fromUtf8(control.label));
            if (control.action) {
                const auto id = QString::fromLatin1(control.action);
                if (controls.data() != TimelineLayoutProfile::modes)
                    connect(item, &QAction::triggered, this, [&registry, id] {
                    static_cast<void>(registry.invoke(id));
                });
                if (control.needs_keys) s.key_toolbar_actions.push_back(item);
                if (&control == &TimelineLayoutProfile::views[0])
                    item->setToolTip("Expand every visible object group in the channel tree");
            } else if (&control == &TimelineLayoutProfile::filters[0]) {
                item->setMenu(filters);
                toolbar->button_for(item)->setPopupMode(QToolButton::InstantPopup);
            } else {
                item->setEnabled(false);
                item->setToolTip(QStringLiteral("Coming soon (yakında)"));

            }
            if (controls.data() == TimelineLayoutProfile::time) {
                const auto index = static_cast<std::size_t>(&control - controls.data());
                item->setEnabled(true);
                if (index == 0) {
                    item->setToolTip("Edit the current frame");
                    connect(item, &QAction::triggered, this, [&s] {
                        s.time_fields[0]->setFocus();
                        s.time_fields[0]->selectAll();
                    });
                } else {
                    const auto field = index - 1;
                    auto* box = new QWidget(toolbar);
                    auto* fields = new QHBoxLayout(box);
                    fields->setContentsMargins(0, 0, 0, 0);
                    fields->setSpacing(2);
                    auto* number = new TimelineNumber(box);
                    number->setObjectName(QStringLiteral("dynamo.timeline.time.%1").arg(field));
                    number->setAccessibleName(item->text());
                    number->setFixedWidth(TimelineLayoutProfile::time_field_width);
                    number->setAlignment(Qt::AlignRight);
                    if (field != 0) {
                        auto* label = new QLabel(item->text(), box);
                        label->setBuddy(number);
                        fields->addWidget(label);
                        number->setPlaceholderText("—");
                        number->setToolTip("Double-click or clear to restore the clip boundary");
                        number->reset = [&s, field, number] {
                            number->setModified(false);
                            s.apply_time_field(field, {});
                        };
                    }
                    fields->addWidget(number);
                    s.time_fields[field] = number;
                    toolbar->replace_control(item, box);
                    connect(number, &QLineEdit::editingFinished, this, [&s, field, number] {
                        if (!number->isModified()) return;
                        number->setModified(false);
                        s.apply_time_field(field, number->text());
                    });
                    connect(item, &QAction::triggered, this, [this, &s, field, item, number] {
                        if (!s.animating() || !s.data) return;
                        bool ok = false;
                        const auto text = QInputDialog::getText(this, item->text(), "Frame", QLineEdit::Normal,
                                                                number->text(), &ok);
                        if (ok) s.apply_time_field(field, text);
                    });
                }
            }
            if (control.symbol) {
                auto* button = toolbar->button_for(item);
                button->setToolButtonStyle(Qt::ToolButtonIconOnly);
                button->setAccessibleName(item->text());
                item->setIcon(timeline_icon(*button, QString::fromUtf8(control.symbol)));
                const auto label = item->text();
                const auto shortcut = label == "Copy" ? QKeySequence(QKeySequence::Copy).toString(QKeySequence::NativeText)
                    : label == "Cut" ? QKeySequence(QKeySequence::Cut).toString(QKeySequence::NativeText)
                    : label == "Delete" ? QKeySequence(Qt::Key_Delete).toString(QKeySequence::NativeText)
                    : label == "Stepped" || label == "Linear" || label == "Bezier"
                        ? QKeySequence((input::primary_modifier() | Qt::AltModifier) |
                              (label == "Stepped" ? Qt::Key_1 : label == "Linear" ? Qt::Key_2 : Qt::Key_3))
                              .toString(QKeySequence::NativeText)
                        : QStringLiteral("No shortcut");
                item->setToolTip(label + QStringLiteral(" · ") + shortcut +
                    (control.action ? QString{} : QStringLiteral(" · Coming soon (yakında)")) +
                    (label == "Expand" ? QStringLiteral(" · Expand all channel groups") : QString{}));
            }
            if (&control == &TimelineLayoutProfile::filters[1]) {
                s.lock_channels_action = item;
                item->setCheckable(true);
                connect(item, &QAction::toggled, lock, &QToolButton::setChecked);
            }
            if (&control == &TimelineLayoutProfile::sync[0]) {
                s.sync_time_action = item;
                item->setCheckable(true);
            }
            if (controls.data() == TimelineLayoutProfile::modes) {
                item->setCheckable(true);
                mode_group->addAction(item);
                if (item->text() == "Shift")
                    connect(item, &QAction::toggled, this, [&s](bool enabled) { s.timing_shift = enabled; });
                if (item->text() == "Offset")
                    connect(item, &QAction::toggled, this, [&s](bool enabled) {
                        s.timing_offset = enabled;
                        if (!enabled) s.offset_gesture.reset();
                    });
                if (item->text() == "Adjust")
                    connect(item, &QAction::toggled, this, [&s](bool enabled) { s.timing_adjust = enabled; });
            }
            if (controls.data() != TimelineLayoutProfile::time || &control >= &TimelineLayoutProfile::time[2])
                unity_groups[group]->addAction(item);
        }
    };
    for (std::size_t group = 0; group < std::size(TimelineLayoutProfile::groups); ++group)
        add_group(group, TimelineLayoutProfile::groups[group]);
    for (const auto& [label, id] : {std::pair{"Offset Selected Key Times…", "animation.offset_time"},
                                   {"Scale Selected Key Times…", "animation.scale_time"},
                                   {"Set Loop Start at Playhead", "animation.loop_start"},
                                   {"Set Loop End at Playhead", "animation.loop_end"}}) {
        const auto group = QString::fromLatin1(id).startsWith("animation.loop_") ? 6u : 5u;
        unity_groups[group]->addAction(QString::fromLatin1(label), this, [&registry, id] {
            static_cast<void>(registry.invoke(QString::fromLatin1(id)));
        });
    }
    auto* paste = unity_groups[3]->addAction("Paste Keys at Playhead", this, [&registry] {
        static_cast<void>(registry.invoke("animation.paste_keys"));
    });
    connect(unity_groups[3], &QMenu::aboutToShow, this, [&s, paste] {
        paste->setEnabled(s.animating() && s.data && !s.clipboard.empty());
    });
    toolbar->fit();
    s.timeline->edit_event = [&s](std::uint64_t id, std::optional<AnimationTick> tick) {
        s.change_event(id, tick);
    };
    for (auto* canvas : {s.timeline, s.curve}) {
        canvas->seek = [&s](AnimationTick at) {
            s.seek(at);
            s.draw();
        };
        canvas->ripple_mode = [&s] { return s.timing_shift; };
        canvas->offset_mode = [&s] { return s.timing_offset; };
        canvas->move_ripple = [&s](AnimationCanvas::Ripple gesture, AnimationTick target, bool unsnapped,
                                   bool cyclic, const std::set<std::uint64_t>& selected) {
            if (cyclic) s.offset_loop(gesture, target, unsnapped, selected);
            else s.shift_keys(gesture, target, unsnapped, selected);
        };
        canvas->scale_range = [&s](AnimationTick anchor, AnimationTick edge, AnimationTick destination,
                                   bool unsnapped, bool overview) {
            s.scale_box_times(anchor, edge, destination, unsnapped, overview);
        };
        canvas->reject_outside_clip = [&s](std::optional<std::uint64_t> key_id, AnimationTick tick,
                                         bool overview, bool event) {
            const auto message = QStringLiteral("Keys cannot be moved outside the clip.");
            if (!s.data) return s.reject_timing(message);
            if (event) {
                const auto marker = std::ranges::find(s.data->events, key_id.value_or(0), &AnimationEvent::id);
                return s.reject_at(message, QStringLiteral("Events"),
                                   marker == s.data->events.end() ? tick : marker->time, true);
            }
            for (const auto& row : s.data->tracks)
                for (const auto& key : row.keys)
                    if (key_id ? key.id == *key_id : overview ? key.time == tick : s.selected_keys.contains(key.id))
                        return s.reject_at(message, State::track_id(row), key.time, true);
            if (overview) {
                if (std::ranges::find(s.data->events, tick, &AnimationEvent::time) != s.data->events.end())
                    return s.reject_at(message, QStringLiteral("Events"), tick, true);
                // An overview box edge can sit between keys and still affect all channels.
                for (const auto& row : s.data->tracks)
                    if (!row.keys.empty()) return s.reject_at(message, State::track_id(row), row.keys.front().time, true);
            }
            s.reject_timing(message);
        };
        canvas->setAccessibleName(canvas == s.timeline ? "Dopesheet keys" : "Animation curves");
        canvas->setFocusPolicy(Qt::StrongFocus);
        canvas->selection_changed = [&s] {
            if (s.offset_gesture && s.offset_gesture->selection != s.selected_keys)
                s.offset_gesture.reset();
            for (auto* item : s.key_toolbar_actions)
                item->setEnabled(s.animating() && (!s.selected_keys.empty() ||
                    (item->text() == "Delete" && s.timeline->isVisible() && s.timeline->selected_event)));
            s.timeline->update();
            s.curve->update();
        };
        canvas->edit = [&s](AnimationKey key, const std::set<std::uint64_t>& selected, bool graph,
                             bool duplicate, bool unsnapped) {
            s.drag(std::move(key), selected, graph, duplicate, unsnapped);
        };
        canvas->delete_selected = [&s] { s.delete_keys(); };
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
    const auto requested = qEnvironmentVariable("DYNAMO_TIMELINE_PROFILE",
        QSettings("DynaMo", "DynaMo").value(TimelineLayoutProfile::profile_setting,
            QStringLiteral("unity")).toString());
    s.load_preferences();
    s.select_layout(requested != "spine");
    refresh();
}
void AnimationPanel::register_views(QMenu& menu, input::ActionRegistry& registry) {
    using namespace input;
    auto& s = *state_;
    auto* tabs = findChild<QTabWidget*>();
    auto* animations = registry.menu(menu, {"view.animations", "Animations", "Views", {},
        InputContext::global, false, false, [&s](Trigger) {
            if (!s.unity_layout) s.animations_panel->setVisible(s.animations_panel->isHidden());
            if (s.unity_layout || !s.animations_panel->isHidden()) s.clips->setFocus();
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
            widget()->findChild<QToolButton*>("dynamo.play")->setFocus();
        }, {}, EditorMode::animate});
    auto* ghost = bind("animation.ghosting", "Ghosting");
    for (auto* item : {animations, dopesheet, timeline, graph, ghost}) item->setCheckable(true);
    const auto sync = [this, &s, tabs, animations, dopesheet, timeline, graph, ghost, playback] {
        animations->setVisible(s.animating());
        playback->setVisible(s.animating());
        ghost->setVisible(s.animating());
        animations->setChecked(!s.animations_panel->isHidden());
        dopesheet->setChecked(!isHidden() && tabs->currentIndex() == 0);
        timeline->setChecked(dopesheet->isChecked());
        graph->setChecked(!isHidden() && tabs->currentIndex() == 1);
        ghost->setChecked(s.ghosting);
    };
    connect(&menu, &QMenu::aboutToShow, this, sync);
    connect(this, &QDockWidget::visibilityChanged, &menu, sync);
    connect(s.animations_panel, &QDockWidget::visibilityChanged, &menu, sync);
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
        s.locked_channels.reset();
        if (s.lock_channels_action) s.lock_channels_action->setChecked(false);
        s.id = {};
        s.viewport_session = session;
        s.selected_tracks.clear();
        s.selected_keys.clear();
        s.pending.clear();
    }
    if (!source_changed && s.revision == project.revision()) {
        s.refresh_add_property();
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
    const auto bring_host_forward = [&] {
        if (auto* host = s.panel.window()) {
            host->show();
            host->raise();
            host->activateWindow();
            QT_WARNING_PUSH
            QT_WARNING_DISABLE_DEPRECATED
            QApplication::setActiveWindow(host);
            QT_WARNING_POP
        }
    };
    const auto ensure_exposed = [&] {
        if (s.viewport.isExposed()) return true;
        bring_host_forward();
        QEventLoop wait;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
            if (s.viewport.isExposed()) wait.quit();
        });
        poll.start(10);
        QTimer::singleShot(1000, &wait, &QEventLoop::quit);
        wait.exec();
        return s.viewport.isExposed();
    };
    const auto observe_once = [&](bool reverse, const QString& framebuffer = {}) {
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
    const auto observe = [&](bool reverse, const QString& framebuffer = {}) {
        if (!ensure_exposed()) return false;
        if (observe_once(reverse, framebuffer)) return true;
        if (s.viewport.isExposed()) return false;
        qInfo() << "Outline playback retrying after restored viewport exposure" << reverse;
        return ensure_exposed() && observe_once(reverse, framebuffer);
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
    const auto activate_vertices = [&] {
        return s.actions.invoke("tool.translate") && s.actions.invoke("mesh.viewport_vertices");
    };
    if (!s.compiled || !activate_vertices()) return false;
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
        if (!ensure_exposed()) return std::shared_ptr<const render::Image>{};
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

    if (!ensure_exposed()) return false;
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
                activate_vertices();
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
    auto* main_window = qobject_cast<QMainWindow*>(this->window());
    const auto reports = [&](const QString& reason, const QString& location) {
        return main_window && s.status->text().contains(reason) && s.status->text().endsWith(location) &&
            main_window->statusBar()->currentMessage() == s.status->text();
    };
    if (!scale(3, true) || !unchanged() ||
        !reports("outside the animation", "Torso : Translate Y · Source frame 24")) return fail("range rejection");
    if (!scale(2, true) || !unchanged() ||
        !reports("collide", "Torso : Translate Y · Frame 48")) return fail("collision rejection");
    qInfo("Native retiming rejection identifies the first channel and frame, preserving clip, dirty state and history");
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
    s.choose(source_id);
    s.selected_keys = selected;
    const auto send_pointer = [&](QEvent::Type type, QPointF position, Qt::KeyboardModifiers modifiers = {}) {
        QMouseEvent event(type, position, position, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
            type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, modifiers);
        QApplication::sendEvent(s.timeline, &event);
    };
    const auto collision_stamp = project.revision();
    const auto collision_history = project.history_usage().undo_entries;
    s.scale_box_times(2000, 26000, 96000, true, false);
    if (project.revision() != collision_stamp || project.history_usage().undo_entries != collision_history ||
        project.object(source_id) != reversed) return fail("edge scaling collision preserves all keys");
    s.scale_box_times(2000, 26000, 95999, false, false);
    if (project.revision() != collision_stamp || project.history_usage().undo_entries != collision_history ||
        project.object(source_id) != reversed) return fail("snapped edge collides with neighboring frame");
    s.scale_box_times(2000, 26000, 95999, true, false);
    const auto near_frame_record = project.object(source_id);
    if (!near_frame_record || project.revision() != collision_stamp + 1 ||
        project.history_usage().undo_entries != collision_history + 1)
        return fail("unsnapped edge keeps near-frame key");
    for (const auto& row : std::get<AnimationDefinition>(near_frame_record->rig).tracks)
        if (row.keys.size() != 3 || row.keys[1].time != 95999 || row.keys[2].time != 96000)
            return fail("adjacent fractional and whole-frame keys are distinct");
    if (!s.actions.invoke("history.undo") || project.object(source_id) != reversed)
        return fail("near-frame scale Undo");
    auto fractional = reversed;
    for (auto& row : std::get<AnimationDefinition>(fractional.rig).tracks) {
        std::swap(row.keys[0], row.keys[1]);
        row.keys[0].time = 26000;
        row.keys[1].time = 38001;
    }
    if (!clean_roundtrip(reversed, fractional, [&] {
            s.scale_box_times(26000, 2000, 38001, true, false);
            return true;
        })) return fail("fractional edge reversal preserves both IDs and exact history");
    if (s.timeline->lanes.empty()) return fail("edge drag lane");
    const auto minimum_width = widget()->minimumWidth();
    const auto maximum_width = widget()->maximumWidth();
    const auto restore_size = qScopeGuard([&] {
        widget()->setMinimumWidth(minimum_width);
        widget()->setMaximumWidth(maximum_width);
    });
    widget()->setFixedWidth(850);
    QCoreApplication::processEvents();
    auto* divider = static_cast<TimelineSplit*>(s.dope_scroll->widget());
    divider->setSizes({240, 610});
    QCoreApplication::processEvents();
    s.timeline->zoom = 1;
    s.timeline->offset = 0;
    s.timeline->time_view_changed();
    const auto y = s.timeline->lane_center(0);
    const QPointF left(s.timeline->x(22000), y - 8);
    const QPointF right(s.timeline->x(43000), y + 8);
    send_pointer(QEvent::MouseButtonPress, left);
    send_pointer(QEvent::MouseMove, right);
    send_pointer(QEvent::MouseButtonRelease, right);
    if (!s.timeline->scale_box || s.selected_keys.size() != 2) {
        qWarning() << "Box selection geometry" << left << right << s.timeline->size()
                   << "selected keys" << s.selected_keys.size() << "retained box" << bool(s.timeline->scale_box);
        return fail("box selects keys and retains edges");
    }
    const QPointF edge(right.x(), y);
    const QPointF end(s.timeline->x(48000), y);
    const auto pointer_revision = project.revision();
    const auto pointer_before = project.object(s.id);
    const auto pointer_history = project.history_usage();
    const auto outside = QPointF(s.timeline->x(s.data->duration) + 25, y);
    send_pointer(QEvent::MouseButtonPress, edge);
    send_pointer(QEvent::MouseMove, outside);
    send_pointer(QEvent::MouseButtonRelease, outside);
    if (project.revision() != pointer_revision || project.object(s.id) != pointer_before ||
        project.history_usage().undo_entries != pointer_history.undo_entries ||
        project.history_usage().redo_entries != pointer_history.redo_entries ||
        !s.status->text().contains("outside the clip")) return fail("out-of-clip edge drag rejects atomically");
    send_pointer(QEvent::MouseButtonPress, left);
    send_pointer(QEvent::MouseMove, right);
    send_pointer(QEvent::MouseButtonRelease, right);
    send_pointer(QEvent::MouseButtonPress, edge);
    send_pointer(QEvent::MouseMove, end);
    send_pointer(QEvent::MouseButtonRelease, end);
    if (project.revision() != pointer_revision + 1) return fail("edge pointer gesture commits exactly once");
    s.viewport.preview_character({});
    const auto target_object = s.data->tracks.front().target;
    const auto property = AnimationChannel::scale_x;
    const auto other_object = s.data->tracks.back().target;
    if (other_object == target_object) return fail("Add Property lock fixture needs distinct objects");
    s.viewport.select_object(other_object);
    s.selected_only->setChecked(true);
    if (!s.actions.invoke("animation.lock_channels")) return fail("Add Property lock fixture");
    s.viewport.select_object(target_object);
    s.seek(12000);
    s.pending_time = s.playback.time();
    s.pending[{target_object, property}] = 1.375;
    s.draw();
    const auto first_key_before = project.object(source_id);
    const auto first_key_revision = project.revision();
    const auto first_key_history = project.history_usage().undo_entries;
    auto* property_button = s.add_property_button;
    auto* property_menu = window()->findChild<QAction*>("dynamo.timeline.add_property_menu");
    if (s.unity_layout ? !property_button->isVisible() : !property_menu || !property_menu->isVisible() ||
        !qobject_cast<QMenu*>(property_menu->parent())) return fail("Add Property profile entry point");
    const auto open_picker = [&] {
        if (s.unity_layout) property_button->click();
        else property_menu->trigger();
    };
    const auto choose_property = [&](bool duplicate) {
        bool checked = false;
        QTimer delivery;
        delivery.setSingleShot(true);
        connect(&delivery, &QTimer::timeout, this, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog || dialog->objectName() != "dynamo.timeline.property_picker") return;
            auto* rows = dialog->findChild<QTreeWidget*>("dynamo.timeline.property_choices");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            auto* apply = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
            if (rows && apply) {
                const auto label = QString::fromLatin1(animation_channel_info(property).label);
                for (int index = 0; index < rows->topLevelItemCount(); ++index) {
                    auto* item = rows->topLevelItem(index);
                    if (!item->text(0).endsWith(" : " + label)) continue;
                    if (duplicate) {
                        checked = !item->flags().testFlag(Qt::ItemIsEnabled) && !apply->isEnabled();
                    } else {
                        rows->setCurrentItem(item, 0, QItemSelectionModel::ClearAndSelect);
                        if (!apply->isEnabled()) {
                            qWarning() << "Add Property picker could not select" << item->text(0) << item->text(1);
                            break;
                        }
                        const auto screenshot = qEnvironmentVariable("DYNAMO_ADD_PROPERTY_SCREENSHOT");
                        checked = screenshot.isEmpty() || write_timeline_capture(screenshot, dialog->grab().toImage());
                        if (checked) { apply->click(); return; }
                    }
                    break;
                }
            }
            if (!checked) qWarning() << "Add Property picker rows" << (rows ? rows->topLevelItemCount() : -1);
            dialog->reject();
        });
        delivery.start(0);
        open_picker();
        return checked;
    };
    if (!property_button->isEnabled() || !property_menu || !property_menu->isEnabled() ||
        s.add_property_scope->text() != "Clip: Idle" || !property_menu->text().contains("Idle"))
        return fail("Add Property shows the exact writable clip before invocation");
    s.viewport.select_object({});
    s.panel.refresh();
    if (property_button->isEnabled() || property_menu->isEnabled() ||
        !s.add_property_scope->text().contains("Select an animatable object"))
        return fail("Add Property explains missing selection before invocation");
    s.viewport.select_object(target_object);
    s.panel.refresh();
    if (!choose_property(false)) return fail("Add Property picker");
    const auto added_record = project.object(source_id);
    if (!added_record || project.revision() != first_key_revision + 1 ||
        project.history_usage().undo_entries != first_key_history + 1)
        return fail("Add Property single transaction");
    const auto& added_clip = std::get<AnimationDefinition>(added_record->rig);
    const auto added_track = std::ranges::find_if(added_clip.tracks, [&](const auto& row) {
        return row.target == target_object && row.channel == property;
    });
    if (added_track == added_clip.tracks.end() || added_track->keys.size() != 1 ||
        added_track->keys.front().time != 12000 || added_track->keys.front().value != AnimationKey{0, 0, 1.375}.value ||
        !s.selected_keys.contains(added_track->keys.front().id))
        return fail("Add Property sampled key");
    if (!s.locked_channels || *s.locked_channels != std::vector{other_object} ||
        !s.selected_only->isChecked() || !s.active_track() ||
        State::track_id(*s.active_track()) != State::TrackId{target_object, property} ||
        s.curve->track != s.active_track())
        return fail("Add Property reveals and focuses the channel while preserving the lock");
    if (!s.actions.invoke("history.undo") || project.object(source_id) != first_key_before ||
        !s.actions.invoke("history.redo") || project.object(source_id) != added_record)
        return fail("Add Property exact Undo/Redo");
    const auto duplicate_revision = project.revision();
    if (!choose_property(true) || project.revision() != duplicate_revision || project.object(source_id) != added_record)
        return fail("Add Property duplicate row is disabled");

    const auto dependency = project.execute(RegisterAsset{"property-pinned-source.dynamo", {}});
    if (!dependency || dependency->created_assets.size() != 1) return fail("Add Property pin asset");
    const auto actor = project.execute(CreateObject{"Pinned animation actor", {}, {}, dependency->created_assets.front(),
        CharacterDefinition{.skeleton = added_clip.rig, .external = ExternalRigPin{project.id(), project.revision()}}});
    if (!actor || actor->created_objects.size() != 1) return fail("Add Property pin context");
    s.viewport.preview_character(actor->created_objects.front());
    s.viewport.select_object(target_object);
    s.panel.refresh();
    const auto pin_revision = project.revision();
    const auto pin_history = project.history_usage();
    bool opened_on_pin = false;
    QTimer::singleShot(0, this, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (dialog && dialog->objectName() == "dynamo.timeline.property_picker") {
            opened_on_pin = true;
            dialog->reject();
        }
    });
    if (property_button->isEnabled() || property_menu->isEnabled() ||
        !s.add_property_scope->text().contains("Pinned source") || !property_menu->text().contains("Pinned source"))
        return fail("Add Property explains the pin before invocation");
    open_picker();
    QCoreApplication::processEvents();
    if (opened_on_pin || project.revision() != pin_revision || project.object(source_id) != added_record ||
        project.history_usage().undo_entries != pin_history.undo_entries ||
        project.history_usage().redo_entries != pin_history.redo_entries ||
        !s.add_property_scope->text().contains("Clip: Idle"))
        return fail("Add Property pinned write is rejected");
    qInfo("Native Add Property clip and blockers are visible before invocation");
    qInfo("Native Add Property first key, exact Undo/Redo, duplicate and external pin rejection verified");
    qInfo("Native Timeline box edge scaling, fractional reversal and atomic collision verified");
    qInfo("Native key offset, reversal, stepped cross-clip paste and exact history verified");
    qInfo("Native Dopesheet multi-channel scale, filtering, atomic rejection and history verified");
    return true;
}

bool AnimationPanel::exercise_timeline_layout() {
    auto& s = *state_;
    const auto fail = [](int line) { qWarning() << "Timeline layout failed at" << line; return false; };
    if (!s.animating()) s.mode();
    if (!s.animating()) return fail(__LINE__);
    QSettings settings("DynaMo", "DynaMo");
    const auto saved_width = settings.value(TimelineLayoutProfile::channel_width_setting);
    const auto restore_settings = qScopeGuard([&] {
        if (saved_width.isValid()) settings.setValue(TimelineLayoutProfile::channel_width_setting, saved_width);
        else settings.remove(TimelineLayoutProfile::channel_width_setting);
    });
    const auto panel_minimum = widget()->minimumWidth();
    const auto panel_maximum = widget()->maximumWidth();
    if (qEnvironmentVariableIsSet("DYNAMO_TIMELINE_PROFILE_SWITCH")) {
        const auto profile_key = TimelineLayoutProfile::profile_setting;
        constexpr auto group_key = "timeline/unityGroupByBone";
        const auto previous_profile = settings.value(profile_key);
        const auto previous_grouping = settings.value(group_key);
        const auto restore_profile = qScopeGuard([&] {
            if (previous_profile.isValid()) settings.setValue(profile_key, previous_profile);
            else settings.remove(profile_key);
            if (previous_grouping.isValid()) settings.setValue(group_key, previous_grouping);
            else settings.remove(group_key);
        });
        auto* unity_choice = window()->findChild<QAction*>("dynamo.timeline.layout.unity");
        auto* spine_choice = window()->findChild<QAction*>("dynamo.timeline.layout.spine");
        auto* group_choice = findChild<QAction*>("dynamo.timeline.unity.group");
        auto* header = findChild<QWidget*>("dynamo.timeline.unity.header");
        auto* tools = findChild<QWidget*>("dynamo.timeline.tools");
        auto* views = findChild<QTabBar*>("dynamo.timeline.unity.views");
        auto* add_property = findChild<QPushButton*>("dynamo.timeline.add_property");
        auto* range = static_cast<TimelineRange*>(findChild<QScrollBar*>("dynamo.timeline.time_scroll"));
        auto* split = static_cast<TimelineSplit*>(s.dope_scroll->widget());
        if (!unity_choice || !spine_choice || !group_choice || !header || !tools || !views ||
            !add_property || !range || !split) return fail(__LINE__);
        widget()->setFixedWidth(850);
        unity_choice->trigger();
        group_choice->setChecked(false);
        QCoreApplication::processEvents();
        const auto capture = widget()->grab();
        const auto revision = s.viewport.document().revision();
        const auto clip = s.id;
        if (capture.isNull() || settings.value(profile_key).toString() != "unity" ||
            !header->isVisible() || tools->isVisible() || !views->isVisible() ||
            !add_property->isVisible() || !s.add_property_scope->isVisible() ||
            s.hierarchy->columnCount() != 2 || !s.hierarchy->alternatingRowColors() ||
            !s.hierarchy->topLevelItem(0)->text(0).contains(" : ") ||
            s.timeline->ruler_label(25).isEmpty()) return fail(__LINE__);
        auto* groups_show = findChild<QAction*>("dynamo.timeline.expanded_group_keys");
        if (!groups_show || !s.overview->text().isEmpty()) return fail(__LINE__);
        const auto expanded_setting = settings.value("timeline/unityExpandedGroupKeys");
        const auto order_setting = settings.value(s.channel_order_setting());
        const auto order_key = s.channel_order_setting();
        const auto restore_rows = qScopeGuard([&] {
            if (expanded_setting.isValid()) settings.setValue("timeline/unityExpandedGroupKeys", expanded_setting);
            else settings.remove("timeline/unityExpandedGroupKeys");
            if (order_setting.isValid()) settings.setValue(order_key, order_setting);
            else settings.remove(order_key);
        });
        settings.remove(order_key);
        groups_show->setChecked(true);
        s.refresh_channels();
        if (!s.hierarchy->topLevelItem(0)->text(0).startsWith("Root :") ||
            s.timeline->bone_keys.empty() || s.timeline->bone_keys.front().times.empty()) return fail(__LINE__);
        groups_show->setChecked(false);
        if (s.timeline->bone_keys.front().times.size() != 0) return fail(__LINE__);
        groups_show->setChecked(true);
        auto* channel_tree = static_cast<DopesheetChannels*>(s.hierarchy);
        const auto source = channel_tree->visualItemRect(channel_tree->topLevelItem(0)).center();
        const auto destination = channel_tree->visualItemRect(channel_tree->topLevelItem(1)).bottomLeft() + QPoint(32, -1);
        const auto mouse = [](QWidget* target, QEvent::Type type, QPoint point, Qt::MouseButton button, Qt::MouseButtons buttons) {
            QMouseEvent event(type, point, target->mapToGlobal(point), button, buttons, {});
            QApplication::sendEvent(target, &event);
        };
        mouse(channel_tree->viewport(), QEvent::MouseButtonPress, source, Qt::LeftButton, Qt::LeftButton);
        mouse(channel_tree->viewport(), QEvent::MouseMove, destination, Qt::NoButton, Qt::LeftButton);
        mouse(channel_tree->viewport(), QEvent::MouseButtonRelease, destination, Qt::LeftButton, {});
        QCoreApplication::processEvents();
        if (!s.hierarchy->topLevelItem(0)->text(0).startsWith("Torso :") ||
            settings.value(order_key).toStringList().size() != 2) return fail(__LINE__);
        settings.remove(order_key);
        s.refresh_channels();
        group_choice->setChecked(true);
        if (s.hierarchy->topLevelItem(0)->text(0).contains(" : ")) return fail(__LINE__);
        group_choice->setChecked(false);
        auto* picker = static_cast<TimelineClipPicker*>(s.clips);
        const int clip_index = picker->currentIndex();
        const auto original_name = picker->itemText(clip_index);
        picker->setItemText(clip_index, "Beacon Idle Animation");
        picker->updateGeometry();
        const auto header_evidence = qEnvironmentVariable("DYNAMO_TIMELINE_HEADER_EVIDENCE");
        for (const auto [width, channel_width] : {std::pair{480, TimelineLayoutProfile::unity.channel_min},
                                                  std::pair{1200, 480}}) {
            widget()->setFixedWidth(width);
            QCoreApplication::processEvents();
            split->setSizes({channel_width, width - channel_width - split->handleWidth()});
            QCoreApplication::processEvents();
            const auto fits_row = [header](QWidget* control, bool second) {
                if (!control->isVisible()) return false;
                const QRect bounds(control->mapTo(header, QPoint{}), control->size());
                const int middle = TimelineLayoutProfile::unity_header_row_height;
                return header->rect().contains(bounds) && (second ? bounds.top() >= middle : bounds.bottom() < middle);
            };
            if (split->sizes().front() < TimelineLayoutProfile::unity.channel_min ||
                !fits_row(s.unity_frame, false) || !fits_row(s.unity_record, false) ||
                !fits_row(s.unity_samples, true) || !fits_row(picker, true) ||
                (width == 480 ? !picker->visible_label().endsWith(QChar(0x2026))
                              : picker->visible_label() != picker->currentText())) {
                qWarning() << "Unity header geometry" << width << split->sizes() << header->size()
                           << s.unity_frame->geometry() << s.unity_record->geometry()
                           << s.unity_samples->geometry() << picker->geometry()
                           << picker->visible_label() << picker->currentText();
                return fail(__LINE__);
            }
            for (auto* button : header->findChildren<QToolButton*>()) {
                if (button->isHidden() && (button->objectName() == "animation.repeat" ||
                                           button->objectName() == "animation.play_reverse")) continue;
                const bool second = button->parentWidget() == header && button != s.unity_record;
                if (!fits_row(button, second)) {
                    qWarning() << "Unity header button outside its row" << button->objectName()
                               << button->accessibleName() << button->mapTo(header, QPoint{})
                               << button->size() << header->size();
                    return fail(__LINE__);
                }
            }
            if (!header_evidence.isEmpty() &&
                !write_timeline_capture(QDir(header_evidence).filePath(QString("unity-header-%1.png").arg(width)),
                                        widget()->grab().toImage())) return fail(__LINE__);
        }
        picker->setItemText(clip_index, original_name);
        widget()->setFixedWidth(480);
        split->setSizes({TimelineLayoutProfile::unity.channel_min, 480 - TimelineLayoutProfile::unity.channel_min});
        QCoreApplication::processEvents();
        qInfo("Native Unity Timeline controls remain on two rows and the clip name elides at minimum width");
        views->setCurrentIndex(1);
        if (!s.curve->isVisible()) return fail(__LINE__);
        auto* graph_context = findChild<QMenu*>("dynamo.timeline.context");
        if (!graph_context) return fail(__LINE__);
        QAction* linear = nullptr;
        for (auto* section : graph_context->actions())
            if (section->menu())
                for (auto* action : section->menu()->actions())
                    if (action->text() == "Linear") linear = action;
        if (!linear) return fail(__LINE__);
        for (const int width : {480, 1200}) {
            widget()->setFixedWidth(width);
            QCoreApplication::processEvents();
            if (!s.curve->track || s.curve->track->keys.size() < 2) return fail(__LINE__);
            const auto first_key = s.curve->track->keys[0];
            const auto target_key = s.curve->track->keys[1];
            if (target_key.interpolation == Interpolation::linear) return fail(__LINE__);
            const auto target_at = QPointF(s.curve->x(target_key.time),
                s.curve->y(std::get<double>(target_key.value))).toPoint();
            const auto popup = [&](QPoint at) {
                QContextMenuEvent event(QContextMenuEvent::Mouse, at, s.curve->mapToGlobal(at));
                QApplication::sendEvent(s.curve, &event);
                return graph_context->isVisible();
            };
            const auto before = s.viewport.document().object(s.id);
            const auto stamp = s.viewport.document().revision();
            const auto history = s.viewport.document().history_usage();
            const std::set multi{first_key.id, target_key.id};
            s.selected_keys = multi;
            if (!popup(target_at) || s.selected_keys != multi) return fail(__LINE__);
            graph_context->hide();
            const QPoint blank(s.curve->gutter() + 12, 24);
            if (s.curve->graph_key_at(blank) || !popup(blank) || s.selected_keys != multi ||
                s.viewport.document().revision() != stamp ||
                s.viewport.document().history_usage().undo_entries != history.undo_entries ||
                s.viewport.document().history_usage().redo_entries != history.redo_entries) return fail(__LINE__);
            graph_context->hide();
            s.selected_keys = {first_key.id};
            if (!popup(target_at) || s.selected_keys != std::set{target_key.id} || !linear->isEnabled())
                return fail(__LINE__);
            linear->trigger();
            graph_context->hide();
            if (!before) return fail(__LINE__);
            auto expected = *before;
            for (auto& track : std::get<AnimationDefinition>(expected.rig).tracks)
                for (auto& key : track.keys)
                    if (key.id == target_key.id) key.interpolation = Interpolation::linear;
            if (s.viewport.document().object(s.id) != expected || s.viewport.document().revision() != stamp + 1 ||
                s.viewport.document().history_usage().undo_entries != history.undo_entries + 1 ||
                !s.actions.invoke("history.undo") || s.viewport.document().object(s.id) != before)
                return fail(__LINE__);
            qInfo() << "Native Unity Curves context target, multiple selection, empty space and single Undo verified at" << width;
        }
        views->setCurrentIndex(0);
        widget()->setFixedWidth(480);
        if (!s.timeline->isVisible() || !range->zoom_handles) return fail(__LINE__);
        const auto old_minimum = s.dope_scroll->minimumHeight();
        const auto old_maximum = s.dope_scroll->maximumHeight();
        s.dope_scroll->setFixedHeight(s.timeline->header_height() + TimelineLayoutProfile::row_height);
        QCoreApplication::processEvents();
        auto* vertical = s.dope_scroll->verticalScrollBar();
        if (!vertical->isVisible() || vertical->maximum() < 1) return fail(__LINE__);
        vertical->setValue(0);
        s.dope_scroll->setMinimumHeight(old_minimum);
        s.dope_scroll->setMaximumHeight(old_maximum);
        QCoreApplication::processEvents();
        const auto original_playhead = s.playback.time();
        const int start_x = static_cast<int>(s.timeline->x(original_playhead));
        const int dest_x = static_cast<int>(s.timeline->x(s.timeline->duration / 2));
        mouse(s.timeline, QEvent::MouseButtonPress, {start_x - 5, 4}, Qt::LeftButton, Qt::LeftButton);
        if (!s.timeline->scrubbing || s.playback.time() != original_playhead) return fail(__LINE__);
        mouse(s.timeline, QEvent::MouseMove, {dest_x, 4}, Qt::NoButton, Qt::LeftButton);
        mouse(s.timeline, QEvent::MouseButtonRelease, {dest_x, 4}, Qt::LeftButton, {});
        if (s.playback.time() != s.timeline->time(dest_x) || s.timeline->scrubbing) return fail(__LINE__);
        s.seek(original_playhead);
        s.draw();
        range->set_interval(0.25, 0.75);
        if (s.timeline->zoom != 2.0 || s.timeline->time(s.timeline->gutter()) != s.timeline->duration / 4)
            return fail(__LINE__);
        const auto evidence = qEnvironmentVariable("DYNAMO_TIMELINE_MENU_EVIDENCE");
        if (!evidence.isEmpty()) {
            QDir directory(evidence);
            widget()->setFixedWidth(850);
            range->set_interval(0, 1);
            QCoreApplication::processEvents();
            const auto capture_widget = [&](const QString& name, QWidget* target) {
                return target && write_timeline_capture(directory.filePath(name + ".png"), target->grab().toImage());
            };
            const auto capture_menu = [&](const QString& name, QMenu* menu) {
                QCoreApplication::processEvents();
                const bool ok = menu && menu->isVisible() && capture_widget(name, menu);
                if (menu) menu->hide();
                return ok;
            };
            for (const auto& [name, object] : {std::pair{"panel-menu", "dynamo.timeline.panel_menu"},
                                              {"ruler-menu", "dynamo.timeline.ruler_menu"}}) {
                auto* button = findChild<QToolButton*>(object);
                if (!button || !button->menu()) return fail(__LINE__);
                button->menu()->popup(button->mapToGlobal(button->rect().bottomLeft()));
                if (!capture_menu(QString::fromLatin1(name), button->menu())) return fail(__LINE__);
            }
            auto* context = findChild<QMenu*>("dynamo.timeline.context");
            const auto row = channel_tree->visualItemRect(channel_tree->topLevelItem(0));
            const QPoint row_menu(channel_tree->columnWidth(0) + 4, row.center().y());
            mouse(channel_tree->viewport(), QEvent::MouseButtonPress, row_menu, Qt::LeftButton, Qt::LeftButton);
            mouse(channel_tree->viewport(), QEvent::MouseButtonRelease, row_menu, Qt::LeftButton, {});
            if (!capture_menu("channel-menu", context)) return fail(__LINE__);
            const auto& lane = s.timeline->lanes.front();
            for (const auto& [name, at] : {
                    std::pair{QStringLiteral("key-context"), QPoint(static_cast<int>(s.timeline->x(lane.track->keys.front().time)),
                                                                   s.timeline->lane_center(0))},
                    {QStringLiteral("empty-context"), QPoint(s.timeline->gutter() + 70, s.timeline->height() - 4)}}) {
                QContextMenuEvent event(QContextMenuEvent::Mouse, at, s.timeline->mapToGlobal(at));
                QApplication::sendEvent(s.timeline, &event);
                if (!capture_menu(name, context)) return fail(__LINE__);
            }
            s.auto_key = false;
            s.draw();
            if (!capture_widget("record-off", widget())) return fail(__LINE__);
            s.unity_record->click();
            if (!s.auto_key || !capture_widget("record-armed", widget())) return fail(__LINE__);
            const auto bone = s.data->tracks.front().target;
            s.seek(2000);
            const std::array gesture{ViewportScene::BoneTransformEdit{bone, {}, {}, {{}, {3, 5}}}};
            if (!s.bone_edit(gesture) || !s.recording_key || !capture_widget("record-writing", widget()) ||
                !s.actions.invoke("history.undo")) return fail(__LINE__);
            s.unity_record->click();
        }
        if (evidence.isEmpty() && s.viewport.document().revision() != revision + 4) return fail(__LINE__);
        const auto revision_before_switch = s.viewport.document().revision();
        spine_choice->trigger();
        QCoreApplication::processEvents();
        if (settings.value(profile_key).toString() != "spine" || s.unity_layout ||
            header->isVisible() || !tools->isVisible() || views->isVisible() ||
            add_property->isVisible() || s.hierarchy->columnCount() != 1 || range->zoom_handles ||
            s.id != clip || s.viewport.document().revision() != revision_before_switch)
            return fail(__LINE__);
        const auto send_key = [](Qt::Key key, Qt::KeyboardModifiers modifiers = {}) {
            auto* focus = QApplication::focusWidget();
            if (!focus) return false;
            QKeyEvent event(QEvent::KeyPress, key, modifiers, key == Qt::Key_R ? QStringLiteral("r") : QString{});
            QApplication::sendEvent(focus, &event);
            return true;
        };
        const auto tab_to = [&](QWidget* destination) {
            for (int step = 0; step < 100; ++step) {
                if (QApplication::focusWidget() == destination) return true;
                if (!send_key(Qt::Key_Tab)) return false;
            }
            return false;
        };
        auto* spine_tabs = findChild<QTabBar*>("dynamo.timeline.views");
        if (!spine_tabs) return fail(__LINE__);
        for (const bool unity : {false, true}) {
            (unity ? unity_choice : spine_choice)->trigger();
            auto* view_selector = unity ? views : spine_tabs;
            for (const int width : {480, 1200}) {
                widget()->setFixedWidth(width);
                s.seek(0);
                s.draw();
                QCoreApplication::processEvents();
                s.timeline->window()->activateWindow();
                QCoreApplication::processEvents();
                view_selector->setFocus(Qt::TabFocusReason);
                const auto on_sheet = [&] { return QApplication::focusWidget() == s.timeline; };
                const auto on_curve = [&] { return QApplication::focusWidget() == s.curve; };
                if (!send_key(Qt::Key_D, Qt::AltModifier) || !on_sheet()) return fail(__LINE__);
                view_selector->setFocus(Qt::TabFocusReason);
                s.selected_keys.clear();
                if (!tab_to(s.timeline)) return fail(__LINE__);
                if (!send_key(Qt::Key_A, input::primary_modifier()) || s.selected_keys.empty()) return fail(__LINE__);
                if (!send_key(Qt::Key_R) || s.playback.time() != animation_time(1, s.data->frames_per_second))
                    return fail(__LINE__);
                if (!send_key(Qt::Key_G, Qt::AltModifier) || !on_curve()) return fail(__LINE__);
                view_selector->setFocus(Qt::TabFocusReason);
                s.selected_keys.clear();
                if (!tab_to(s.curve) || !send_key(Qt::Key_A, input::primary_modifier()) ||
                    s.selected_keys.empty() || !send_key(Qt::Key_R) ||
                    s.playback.time() != animation_time(2, s.data->frames_per_second) ||
                    !send_key(Qt::Key_D, Qt::AltModifier) || !on_sheet()) return fail(__LINE__);
                if (unity) {
                    auto* tree = s.hierarchy;
                    auto* row = tree->topLevelItem(0);
                    auto* peer = tree->topLevelItem(1);
                    if (!row || !peer || row->text(1).isEmpty()) return fail(__LINE__);
                    tree->setFocus(Qt::TabFocusReason);
                    tree->setCurrentItem(row, 0, QItemSelectionModel::ClearAndSelect);
                    peer->setSelected(true);
                    const QPersistentModelIndex current(tree->currentIndex());
                    const auto selected_rows = tree->selectionModel()->selectedRows();
                    const auto selection = s.selected_keys;
                    const auto selected_tracks = s.selected_tracks;
                    const auto revision_at_menu = s.viewport.document().revision();
                    for (const auto shortcut : {Qt::Key_F10, Qt::Key_Menu}) {
                        if (!send_key(shortcut, shortcut == Qt::Key_F10 ? Qt::ShiftModifier : Qt::NoModifier) ||
                            !graph_context->isVisible() || QApplication::activePopupWidget() != graph_context)
                            return fail(__LINE__);
                        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                        QApplication::sendEvent(QApplication::activePopupWidget(), &escape);
                        QCoreApplication::processEvents();
                        if (graph_context->isVisible() || !tree->hasFocus() || tree->currentIndex() != current ||
                            tree->selectionModel()->selectedRows() != selected_rows || s.selected_keys != selection ||
                            s.selected_tracks != selected_tracks || s.viewport.document().revision() != revision_at_menu)
                            return fail(__LINE__);
                    }
                    qInfo() << "Native Unity channel menu keyboard access and Escape focus/selection verified at" << width;
                }
                qInfo() << "Native Timeline keyboard focus, Tab and view/frame shortcuts verified"
                        << (unity ? "Unity" : "Spine") << width;
            }
        }
        auto* curve_split = static_cast<TimelineSplit*>(findChild<QSplitter*>("dynamo.timeline.curves_split"));
        auto* unity_footer = findChild<QWidget*>("dynamo.timeline.unity.footer");
        if (!curve_split || !unity_footer) return fail(__LINE__);
        const auto width_key = TimelineLayoutProfile::unity_width_setting;
        const auto prior_width = settings.value(width_key);
        const auto restore_width = qScopeGuard([&] {
            if (prior_width.isValid()) settings.setValue(width_key, prior_width);
            else settings.remove(width_key);
        });
        const auto aligned = [&](TimelineSplit* active) {
            return active->count() == 2 && active->handle(1)->isVisible() &&
                active->sizes().front() == unity_footer->width() &&
                active->handle(1)->mapToGlobal(QPoint{}).x() ==
                    unity_footer->mapToGlobal(QPoint(unity_footer->width(), 0)).x();
        };
        const auto drag_handle = [](TimelineSplit* active, int delta) {
            auto* handle = active->handle(1);
            const auto start = handle->mapToGlobal(handle->rect().center());
            const auto send = [&](QEvent::Type type, QPoint at, Qt::MouseButton button, Qt::MouseButtons buttons) {
                QMouseEvent event(type, handle->mapFromGlobal(at), at, button, buttons, {});
                QApplication::sendEvent(handle, &event);
            };
            send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
            send(QEvent::MouseMove, start + QPoint(delta, 0), Qt::NoButton, Qt::LeftButton);
            send(QEvent::MouseButtonRelease, start + QPoint(delta, 0), Qt::LeftButton, {});
        };
        for (const int width : {480, 1200}) {
            widget()->setFixedWidth(width);
            settings.setValue(width_key, TimelineLayoutProfile::unity.channel_min);
            split->set_profile(TimelineLayoutProfile::unity);
            QCoreApplication::processEvents();
            if (!aligned(split)) return fail(__LINE__);
            const auto minimum = split->sizes().front();
            drag_handle(split, 22);
            const auto sheet_width = split->sizes().front();
            if (sheet_width <= minimum || !aligned(split)) return fail(__LINE__);
            views->setCurrentIndex(1);
            QCoreApplication::processEvents();
            if (!aligned(curve_split) || curve_split->sizes().front() != sheet_width) return fail(__LINE__);
            drag_handle(curve_split, 14);
            const auto curve_width = curve_split->sizes().front();
            if (curve_width <= sheet_width || !aligned(curve_split) || settings.value(width_key).toInt() != curve_width)
                return fail(__LINE__);
            views->setCurrentIndex(0);
            QCoreApplication::processEvents();
            if (!aligned(split) || split->sizes().front() != curve_width) return fail(__LINE__);
            const auto scroll_height = s.dope_scroll->maximumHeight();
            s.dope_scroll->setMaximumHeight(s.dope_scroll->minimumHeight());
            QCoreApplication::processEvents();
            if (!s.dope_scroll->verticalScrollBar()->isVisible()) return fail(__LINE__);
            views->setCurrentIndex(1);
            QCoreApplication::processEvents();
            drag_handle(curve_split, width);
            const auto maximum = curve_split->sizes().front();
            if (maximum <= curve_width || !aligned(curve_split)) return fail(__LINE__);
            views->setCurrentIndex(0);
            QCoreApplication::processEvents();
            if (!aligned(split) || split->sizes().front() != maximum) return fail(__LINE__);
            s.dope_scroll->setMaximumHeight(scroll_height);
            qInfo() << "Native Unity Timeline shared channel width, divider and footer alignment verified at" << width;
        }
        if (s.viewport.document().revision() != revision_before_switch) return fail(__LINE__);
        qInfo("Native Timeline profiles switch without changing the animation document");
        return true;
    }
    const auto golden_dir = qEnvironmentVariable("DYNAMO_TIMELINE_GOLDEN_DIR");
    if (!golden_dir.isEmpty()) {
        const bool update = qEnvironmentVariableIsSet("DYNAMO_UPDATE_TIMELINE_GOLDENS");
        const QDir directory(golden_dir);
        if (!directory.exists()) return fail(__LINE__);
        const int height = s.unity_layout ? 310 : 260;
        if (s.unity_layout) {
            s.group_by_bone = false;
            s.refresh_channels();
            s.timeline->seconds_ruler = true;
            s.draw();
        }
        widget()->setFixedHeight(height);
        auto* split = static_cast<TimelineSplit*>(s.dope_scroll->widget());
        for (const auto width : {480, 850, 1200, 1600}) {
            widget()->setFixedWidth(width);
            QCoreApplication::processEvents();
            const int left = s.unity_layout ? std::max(TimelineLayoutProfile::unity.channel_min,
                static_cast<int>(std::lround(width * TimelineLayoutProfile::unity.channel_fraction)))
                : TimelineLayoutProfile::channel_default_width;
            split->setSizes({left, width - left - split->handleWidth()});
            if (s.unity_layout && split->channel_resized) split->channel_resized(split->sizes().front());
            QCoreApplication::processEvents();
            const auto screenshot = widget()->grab().toImage().scaled(width, height, Qt::IgnoreAspectRatio,
                Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
            const auto path = directory.filePath(QStringLiteral("timeline-%1.png").arg(width));
            if (screenshot.isNull() || widget()->size() != QSize(width, height)) return fail(__LINE__);
            if (update) {
                if (!write_timeline_capture(path, screenshot)) return fail(__LINE__);
                continue;
            }
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) return fail(__LINE__);
            const auto bytes = file.readAll();
            const auto decoded = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                                    static_cast<std::size_t>(bytes.size())});
            if (!decoded || decoded->width != static_cast<std::uint32_t>(width) ||
                decoded->height != static_cast<std::uint32_t>(height))
                return fail(__LINE__);
            const auto expected = QImage(decoded->rgba.data(), width, height, QImage::Format_RGBA8888)
                .convertToFormat(QImage::Format_RGB32);
            int changed = 0;
            for (int y = 0; y < height; ++y) {
                for (int x = 0; x < width; ++x) {
                    const auto a = screenshot.pixel(x, y);
                    const auto b = expected.pixel(x, y);
                    if (std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)),
                                  std::abs(qBlue(a) - qBlue(b))}) > 32)
                        ++changed;
                }
            }
            // Allow small font rasterization differences while rejecting geometry drift.
            constexpr int raster_tolerance_percent = 1;
            if (changed > width * height * raster_tolerance_percent / 100) {
                qWarning() << "Timeline golden differs" << width << "changed pixels" << changed;
                return fail(__LINE__);
            }
        }
        qInfo("Native Timeline golden images verified at 480, 850, 1200 and 1600 px");
        return true;
    }
    const auto restore_panel = qScopeGuard([&] {
        widget()->setMinimumWidth(panel_minimum);
        widget()->setMaximumWidth(panel_maximum);
    });
    QCoreApplication::processEvents();
    auto* toolbar = static_cast<TimelineTools*>(findChild<QWidget*>("dynamo.timeline.tools"));
    auto* views = findChild<QTabBar*>("dynamo.timeline.views");
    auto* transport = findChild<QWidget*>("dynamo.timeline.transport");
    auto* zoom = findChild<QSlider*>("dynamo.timeline.zoom");
    auto* time_scroll = findChild<QScrollBar*>("dynamo.timeline.time_scroll");
    auto* split = static_cast<TimelineSplit*>(s.dope_scroll->widget());
    if (!toolbar || !views || !transport || !zoom || !time_scroll || !split ||
        views->tabText(0) != "Graph" || views->tabText(1) != "Dopesheet" ||
        views->mapToGlobal(QPoint()).y() >= toolbar->mapToGlobal(QPoint()).y() ||
        zoom->mapToGlobal(QPoint()).y() <= s.timeline->mapToGlobal(QPoint()).y())
        return fail(__LINE__);
    if (split->sizes().front() < TimelineLayoutProfile::channel_min_width || s.timeline->summary_keys().empty() ||
        transport->parentWidget()->parentWidget() != split || transport->y() != 0 ||
        transport->mapToGlobal(transport->rect().topRight()).x() >= s.timeline->mapToGlobal(QPoint()).x() || !split->handle(1)->isVisible())
        return fail(__LINE__);
    auto* divider = split->handle(1);
    const auto drag_divider = [&](int delta) {
        const auto origin = divider->mapToGlobal(divider->rect().center());
        const auto send = [&](QEvent::Type type, QPoint global, Qt::MouseButton button, Qt::MouseButtons buttons) {
            QMouseEvent event(type, divider->mapFromGlobal(global), global, button, buttons, {});
            QCoreApplication::sendEvent(divider, &event);
        };
        send(QEvent::MouseButtonPress, origin, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, origin + QPoint(delta, 0), Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, origin + QPoint(delta, 0), Qt::LeftButton, {});
    };
    widget()->setFixedWidth(TimelineLayoutProfile::normal_smoke_width);
    QCoreApplication::processEvents();
    if (!toolbar->findChild<QToolButton*>("dynamo.timeline.overflow")->isHidden())
        return fail(__LINE__);
    widget()->setFixedWidth(TimelineLayoutProfile::wide_smoke_width);
    QCoreApplication::processEvents();
    if (toolbar->width() != TimelineLayoutProfile::wide_smoke_width ||
        !toolbar->group_visible(5) || !toolbar->group_visible(6))
        return fail(__LINE__);
    drag_divider(-split->width());
    if (split->sizes().front() != TimelineLayoutProfile::channel_min_width ||
        settings.value(TimelineLayoutProfile::channel_width_setting).toInt() != TimelineLayoutProfile::channel_min_width)
        return fail(__LINE__);
    const auto first_track = std::ranges::find_if(s.timeline->lanes, [](const auto& lane) {
        return lane.track && !lane.track->keys.empty();
    });
    if (first_track == s.timeline->lanes.end()) return fail(__LINE__);
    QTreeWidgetItem* leaf = nullptr;
    for (auto* item = s.hierarchy->topLevelItem(0); item; item = s.hierarchy->itemBelow(item)) {
        if (item->toolTip(0) == first_track->label) {
            leaf = item;
            break;
        }
    }
    if (!leaf || leaf->toolTip(0).isEmpty() || s.hierarchy->textElideMode() != Qt::ElideRight)
        return fail(__LINE__);
    const auto original = leaf->text(0);
    const auto long_label = original + QStringLiteral(" — Long property name used in the layout fixture");
    leaf->setText(0, long_label);
    const auto elided = s.hierarchy->fontMetrics().elidedText(leaf->text(0), s.hierarchy->textElideMode(),
                                                            s.hierarchy->visualItemRect(leaf).width());
    if (elided == long_label || !elided.endsWith(QChar(0x2026)) || leaf->toolTip(0) != first_track->label)
        return fail(__LINE__);
    leaf->setText(0, original);
    drag_divider(80);
    const auto dragged_width = split->sizes().front();
    if (dragged_width <= TimelineLayoutProfile::channel_min_width ||
        settings.value(TimelineLayoutProfile::channel_width_setting).toInt() != dragged_width)
        return fail(__LINE__);
    widget()->setFixedWidth(TimelineLayoutProfile::max_smoke_width);
    QCoreApplication::processEvents();
    if (split->sizes().front() != dragged_width || !toolbar->group_visible(3) || !toolbar->group_visible(4))
        return fail(__LINE__);
    widget()->setFixedWidth(TimelineLayoutProfile::narrow_smoke_width);
    QCoreApplication::processEvents();
    auto* overflow = toolbar->findChild<QToolButton*>("dynamo.timeline.overflow");
    if (toolbar->width() != TimelineLayoutProfile::narrow_smoke_width || !overflow ||
        !overflow->isVisible() || !toolbar->rect().contains(overflow->geometry()) ||
        toolbar->group_visible(3) || toolbar->group_visible(4) ||
        !toolbar->group_visible(5) || !toolbar->group_visible(6))
        return fail(__LINE__);
    const auto overflow_actions = overflow->menu()->actions();
    const auto present = [&](const QString& label) {
        return std::ranges::any_of(overflow_actions, [&](auto* action) { return action->text() == label; });
    };
    if (!present("Copy") || !present("Stepped") || present("Shift") || present("Current"))
        return fail(__LINE__);
    const auto zero_x = static_cast<int>(s.timeline->x(0));
    const auto summary_y = TimelineLayoutProfile::summary_center;
    QImage frame(s.timeline->size(), QImage::Format_ARGB32_Premultiplied);
    s.timeline->render(&frame);
    const QColor summary_color(134, 219, 220);
    if (frame.pixelColor(zero_x - 2, summary_y) != summary_color ||
        frame.pixelColor(zero_x + 2, summary_y) != summary_color)
        return fail(__LINE__);
    const auto revision = s.viewport.document().revision();
    zoom->setValue(zoom->maximum() / 2);
    if (s.timeline->zoom <= 1 || time_scroll->maximum() <= 0) return fail(__LINE__);
    time_scroll->setValue(time_scroll->maximum());
    if (s.timeline->offset <= 0) return fail(__LINE__);
    views->setCurrentIndex(0);
    if (transport->parentWidget()->parentWidget() != s.graph_page || zoom->value() != 0) return fail(__LINE__);
    views->setCurrentIndex(1);
    if (transport->parentWidget()->parentWidget() != split || time_scroll->value() == 0 ||
        s.viewport.document().revision() != revision)
        return fail(__LINE__);
    zoom->setValue(0);
    widget()->setFixedWidth(TimelineLayoutProfile::normal_smoke_width);
    QCoreApplication::processEvents();
    const auto change_field = [&](std::size_t field, const QString& text, int key = Qt::Key_Return) {
        auto* input = s.time_fields[field];
        input->setFocus();
        input->setText(text);
        input->setModified(true);
        QKeyEvent commit(QEvent::KeyPress, key, {});
        QApplication::sendEvent(input, &commit);
    };
    change_field(0, "1.5");
    if (s.playback.time() != animation_time(1.5, s.data->frames_per_second) ||
        s.viewport.document().revision() != revision) return fail(__LINE__);
    change_field(1, "2.5");
    change_field(2, "10.25", Qt::Key_Tab);
    if (!s.data->loop || s.data->loop->first != animation_time(2.5, s.data->frames_per_second) ||
        s.data->loop->second != animation_time(10.25, s.data->frames_per_second))
        return fail(__LINE__);
    change_field(1, "");
    auto* end_field = s.time_fields[2];
    QMouseEvent reset_end(QEvent::MouseButtonDblClick, QPointF(5, 5), QPointF(5, 5), Qt::LeftButton,
                          Qt::LeftButton, {});
    QApplication::sendEvent(end_field, &reset_end);
    if (s.data->loop || !s.overview->isEnabled() || s.overview->text() != "Idle")
        return fail(__LINE__);
    s.overview->click();
    if (s.viewport.selected_object() != s.id) return fail(__LINE__);

    const auto initial_clip = *s.data;
    if (initial_clip.events.empty() || s.timeline->event_row < 0) return fail(__LINE__);
    const auto marker = initial_clip.events.front();
    const auto y = TimelineLayoutProfile::header_height +
        s.timeline->event_row * TimelineLayoutProfile::row_height + TimelineLayoutProfile::row_height / 2.0;
    const auto send_event_mouse = [&](QEvent::Type type, double x, Qt::MouseButton button, Qt::MouseButtons buttons) {
        const QPointF point(x, y);
        QMouseEvent event(type, point, point, button, buttons, {});
        QApplication::sendEvent(s.timeline, &event);
    };
    const auto destination = marker.time / 2;
    const auto event_revision = s.viewport.document().revision();
    send_event_mouse(QEvent::MouseButtonPress, s.timeline->x(marker.time), Qt::LeftButton, Qt::LeftButton);
    if (s.timeline->selected_event != marker.id) return fail(__LINE__);
    send_event_mouse(QEvent::MouseMove, s.timeline->x(destination), Qt::NoButton, Qt::LeftButton);
    if (s.viewport.document().revision() != event_revision) return fail(__LINE__);
    send_event_mouse(QEvent::MouseButtonRelease, s.timeline->x(destination), Qt::LeftButton, {});
    auto moved = initial_clip;
    moved.events.front().time = destination;
    if (*s.data != moved || s.viewport.document().revision() != event_revision + 1 ||
        !s.actions.invoke("animation.delete.dopesheet") || !s.data->events.empty() ||
        !s.actions.invoke("history.undo") || *s.data != moved ||
        !s.actions.invoke("history.undo") || *s.data != initial_clip ||
        !s.actions.invoke("history.redo") || *s.data != moved ||
        !s.actions.invoke("history.undo") || *s.data != initial_clip)
        return fail(__LINE__);

    auto aggregate_fixture = initial_clip;
    const auto root = aggregate_fixture.tracks[1].target;
    auto key = aggregate_fixture.tracks[1].keys.front();
    key.id = ++aggregate_fixture.last_identity;
    constexpr AnimationTick single = 6000;
    key.time = single;
    aggregate_fixture.tracks[1].keys.insert(aggregate_fixture.tracks[1].keys.begin() + 1, key);
    s.edit(UpdateRig{s.id, std::move(aggregate_fixture)});
    const auto root_ticks = [&] {
        const auto group = std::ranges::find(s.timeline->bone_keys, root, &AnimationCanvas::BoneKeys::bone);
        return group != s.timeline->bone_keys.end() ? group->times : std::vector<AnimationTick>{};
    };
    if (root_ticks() != std::vector<AnimationTick>{0, 48000, 96000}) return fail(__LINE__);
    QTreeWidgetItem* root_row = nullptr;
    for (auto* row = s.hierarchy->topLevelItem(0); row; row = s.hierarchy->itemBelow(row)) {
        if (row->data(0, Qt::UserRole).toULongLong() == root.scope &&
            row->data(0, Qt::UserRole + 1).toULongLong() == root.sequence) {
            root_row = row;
            break;
        }
    }
    if (!root_row) return fail(__LINE__);
    root_row->setExpanded(false);
    QCoreApplication::processEvents();
    if (root_ticks() != std::vector<AnimationTick>{0, single, 48000, 96000}) return fail(__LINE__);
    qInfo("Native Timeline fractional fields, Overview selection, event history and bone summaries verified");
    qInfo("Native Timeline layout, splitter, overflow and zoom verified");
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
    const auto transport_revision = s.viewport.document().revision();
    const auto transport_history = s.viewport.document().history_usage();
    if (!loop_button || !s.actions.invoke("animation.next_frame")) return failed(__LINE__);
    if (s.timeline->playhead != animation_time(1, s.data->frames_per_second) ||
        s.curve->playhead != s.timeline->playhead ||
        s.timeline->ruler_fps != s.data->frames_per_second) return failed(__LINE__);
    if (!s.actions.invoke("animation.previous_frame") || s.playback.time() != 0) return failed(__LINE__);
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
    tabs->setCurrentWidget(s.dope_scroll);
    s.selected_keys.clear();
    QKeyEvent select_row(QEvent::KeyPress, Qt::Key_A, input::primary_modifier(), "a");
    QCoreApplication::sendEvent(s.timeline, &select_row);
    if (!s.active_track() || s.selected_keys.size() != s.active_track()->keys.size())
        return failed(__LINE__);
    QKeyEvent select_all(QEvent::KeyPress, Qt::Key_A, input::primary_modifier(), "a");
    QCoreApplication::sendEvent(s.timeline, &select_all);
    if (s.selected_keys.size() <= s.active_track()->keys.size() || s.curve->selected != s.timeline->selected)
        return failed(__LINE__);
    const auto original_clip = *s.data;
    const auto first_key = s.active_track()->keys.front();
    s.selected_keys = {first_key.id};
    const auto gesture = [&](QEvent::Type type, AnimationTick tick, Qt::MouseButton button,
                             Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers) {
        const auto at = pixel(tick);
        QMouseEvent event(type, at, at, button, buttons, modifiers);
        QCoreApplication::sendEvent(s.timeline, &event);
    };
    const auto duplicate_modifier = input::primary_modifier() | Qt::ShiftModifier;
    gesture(QEvent::MouseButtonPress, first_key.time, Qt::LeftButton, Qt::LeftButton, duplicate_modifier);
    gesture(QEvent::MouseMove, 4000, Qt::NoButton, Qt::LeftButton, duplicate_modifier);
    gesture(QEvent::MouseButtonRelease, 4000, Qt::LeftButton, {}, duplicate_modifier);
    const auto copy = std::ranges::find(s.active_track()->keys, AnimationTick{4000}, &AnimationKey::time);
    if (copy == s.active_track()->keys.end() || copy->id == first_key.id || copy->value != first_key.value ||
        !s.selected_keys.contains(copy->id) || !s.actions.invoke("history.undo") || *s.data != original_clip ||
        !s.actions.invoke("history.redo")) return failed(__LINE__);
    gesture(QEvent::MouseButtonDblClick, 4000, Qt::LeftButton, Qt::LeftButton, {});
    if (std::ranges::find(s.active_track()->keys, AnimationTick{4000}, &AnimationKey::time) != s.active_track()->keys.end() ||
        !s.actions.invoke("history.undo") || !s.actions.invoke("history.undo") || *s.data != original_clip)
        return failed(__LINE__);
    s.selected_keys.clear();
    s.seek(0);
    s.draw();
    qInfo("Native Timeline row and clip selection, copy drag and double-click deletion verified");
    const auto cut_source = *s.data;
    const auto cut_key = s.active_track()->keys.front();
    s.selected_keys = {cut_key.id};
    QKeyEvent cut_event(QEvent::KeyPress, Qt::Key_X, input::primary_modifier(), "x");
    QCoreApplication::sendEvent(s.timeline, &cut_event);
    if (s.clipboard.size() != 1 || s.clipboard.front().id != cut_key.id ||
        std::ranges::find(s.active_track()->keys, cut_key.id, &AnimationKey::id) != s.active_track()->keys.end())
        return failed(__LINE__);
    const auto after_cut = *s.data;
    s.seek(6000);
    QKeyEvent paste_event(QEvent::KeyPress, Qt::Key_V, input::primary_modifier(), "v");
    QCoreApplication::sendEvent(s.timeline, &paste_event);
    const auto pasted = std::ranges::find(s.active_track()->keys, AnimationTick{6000}, &AnimationKey::time);
    if (pasted == s.active_track()->keys.end() || pasted->value != cut_key.value || pasted->id == cut_key.id ||
        !s.actions.invoke("history.undo") || *s.data != after_cut ||
        !s.actions.invoke("history.undo") || *s.data != cut_source)
        return failed(__LINE__);
    s.seek(0);
    s.draw();
    qInfo("Native Timeline Cut and Paste at playhead verified with exact history");
    const auto before_mode = *s.data;
    s.selected_keys = {s.active_track()->keys.front().id};
    for (const auto& [keyboard, mode] : {std::pair{Qt::Key_1, Interpolation::stepped},
                                         {Qt::Key_2, Interpolation::linear}, {Qt::Key_3, Interpolation::bezier}}) {
        QKeyEvent shortcut(QEvent::KeyPress, keyboard, input::primary_modifier() | Qt::AltModifier);
        QCoreApplication::sendEvent(s.timeline, &shortcut);
        if (s.active_track()->keys.front().interpolation != mode) return failed(__LINE__);
    }
    for (int undo = 0; undo != 3 && *s.data != before_mode; ++undo)
        if (!s.actions.invoke("history.undo")) return failed(__LINE__);
    if (*s.data != before_mode) return failed(__LINE__);
    qInfo("Native Timeline direct interpolation shortcuts and exact history verified");
    const auto ripple_before = *s.data;
    const auto anchor = s.active_track()->keys.back();
    const auto ripple_target = anchor.time - 2000;
    if (ripple_target <= 0) return failed(__LINE__);
    gesture(QEvent::MouseButtonPress, anchor.time, Qt::LeftButton, Qt::LeftButton, Qt::AltModifier);
    gesture(QEvent::MouseMove, ripple_target, Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
    gesture(QEvent::MouseButtonRelease, ripple_target, Qt::LeftButton, {}, Qt::AltModifier);
    const auto shifted = *s.data;
    if (s.active_track()->keys.back().time != ripple_target || !s.actions.invoke("history.undo") ||
        *s.data != ripple_before || !s.actions.invoke("animation.timing_shift")) return failed(__LINE__);
    gesture(QEvent::MouseButtonPress, anchor.time, Qt::LeftButton, Qt::LeftButton, {});
    // The release position can differ from the final delivered move sample.
    gesture(QEvent::MouseMove, s.data->duration + 6000, Qt::NoButton, Qt::LeftButton, {});
    gesture(QEvent::MouseButtonRelease, ripple_target, Qt::LeftButton, {}, {});
    if (*s.data != shifted || !s.actions.invoke("history.undo") ||
        !s.actions.invoke("animation.timing_shift") || *s.data != ripple_before) return failed(__LINE__);
    const auto rejected_revision = s.viewport.document().revision();
    s.shift_keys({0, {}, true}, 2000, false, {});
    if (*s.data != ripple_before || s.viewport.document().revision() != rejected_revision ||
        !s.status->text().contains("Shift rejected")) return failed(__LINE__);
    const auto boundary_history = s.viewport.document().history_usage();
    const auto boundary_dirty = s.viewport.document().dirty();
    const auto rejects_pointer = [&](Qt::KeyboardModifiers modifiers) {
        const auto at = s.active_track()->keys[1].time;
        const auto outside = s.data->duration + 6000;
        gesture(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, modifiers);
        gesture(QEvent::MouseMove, outside, Qt::NoButton, Qt::LeftButton, modifiers);
        gesture(QEvent::MouseButtonRelease, outside, Qt::LeftButton, {}, modifiers);
        const auto history = s.viewport.document().history_usage();
        const bool rejected = *s.data == ripple_before && s.viewport.document().revision() == rejected_revision &&
            s.viewport.document().dirty() == boundary_dirty && history.undo_entries == boundary_history.undo_entries &&
            history.redo_entries == boundary_history.redo_entries && s.status->text().contains("outside the clip");
        s.draw();
        return rejected;
    };
    if (!rejects_pointer(Qt::AltModifier) || !s.actions.invoke("animation.timing_shift") ||
        !rejects_pointer({}) || !s.actions.invoke("animation.timing_shift") ||
        !s.actions.invoke("animation.timing_offset") || !rejects_pointer({}) ||
        !s.actions.invoke("animation.timing_offset")) return failed(__LINE__);
    qInfo("Native out-of-clip Shift, Alt-drag and Offset are rejected atomically");
    qInfo("Native Shift mode and Alt drag share an atomic ripple operation");
    using AdjustPhase = ViewportScene::AdjustPhase;
    const auto adjust_source = *s.data;
    const auto adjust_revision = s.viewport.document().revision();
    const auto adjust_row = *s.active_track();
    s.selected_keys = {adjust_row.keys.front().id, adjust_row.keys.back().id};
    const std::array delta_edit{ViewportScene::BoneTransformEdit{adjust_row.target, {}, {}, {{}, {3, 5}}}};
    if (!s.actions.invoke("animation.timing_adjust") || !s.adjust_animation(AdjustPhase::begin, 'g', {}) ||
        !s.adjust_animation(AdjustPhase::preview, 'g', delta_edit) ||
        s.curve->adjust_preview.size() != 2 || *s.data != adjust_source ||
        s.viewport.document().revision() != adjust_revision ||
        !s.adjust_animation(AdjustPhase::cancel, 'g', {}) || !s.curve->adjust_preview.empty() ||
        !s.adjust_animation(AdjustPhase::begin, 'g', {}) ||
        !s.adjust_animation(AdjustPhase::commit, 'g', delta_edit) ||
        s.viewport.document().revision() != adjust_revision + 1) return failed(__LINE__);
    const double expected_delta = adjust_row.channel == AnimationChannel::translation_x ? 3.0 : 5.0;
    for (const auto& source : adjust_row.keys) {
        auto expected_key = source;
        if (s.selected_keys.contains(source.id)) std::get<double>(expected_key.value) += expected_delta;
        const auto actual = std::ranges::find(s.active_track()->keys, source.id, &AnimationKey::id);
        if (actual == s.active_track()->keys.end() || *actual != expected_key) return failed(__LINE__);
    }
    if (!s.actions.invoke("history.undo") || *s.data != adjust_source ||
        !s.actions.invoke("animation.timing_adjust")) return failed(__LINE__);
    qInfo("Native Adjust relative preview, cancellation and exact undo verified");
    const auto offset_before = *s.data;
    const auto offset_source = *s.active_track();
    const auto offset_anchor = offset_source.keys.front();
    s.selected_keys = {offset_anchor.id};
    s.offset_loop({offset_anchor.time, offset_anchor.id, false}, 2000, false, s.selected_keys);
    if (!s.offset_gesture || !s.offset_gesture->seam_id ||
        s.active_track()->keys.size() != offset_source.keys.size() + 1) return failed(__LINE__);
    const auto seam_id = *s.offset_gesture->seam_id;
    const auto first_offset = *s.data;
    s.offset_loop({2000, offset_anchor.id, false}, 4000, false, s.selected_keys);
    if (!s.offset_gesture || s.offset_gesture->seam_id != seam_id ||
        s.active_track()->keys.size() != offset_source.keys.size() + 1 ||
        s.active_track()->keys.front().id != seam_id ||
        s.active_track()->keys.front().value != s.active_track()->keys.back().value)
        return failed(__LINE__);
    s.selected_keys.clear();
    s.timeline->selection_changed();
    if (s.offset_gesture || !s.actions.invoke("history.undo") || *s.data != first_offset ||
        !s.actions.invoke("history.undo") || *s.data != offset_before) return failed(__LINE__);
    auto mismatch = offset_before;
    for (auto& mismatch_row : mismatch.tracks)
        if (State::track_id(mismatch_row) == State::track_id(offset_source))
            std::get<double>(mismatch_row.keys.back().value) += 1;
    s.edit(UpdateRig{s.id, mismatch});
    const auto mismatch_revision = s.viewport.document().revision();
    s.offset_loop({offset_anchor.time, offset_anchor.id, false}, 2000, false, {});
    if (s.viewport.document().revision() != mismatch_revision || !s.status->text().contains("matching keys") ||
        !s.actions.invoke("history.undo") || *s.data != offset_before) return failed(__LINE__);
    qInfo("Native cyclic Offset seam identity, repeat, selection reset and endpoint rejection verified");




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
            if (bounds.height() != TimelineLayoutProfile::row_height ||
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
    if (scroll_end < TimelineLayoutProfile::row_height || !aligned_rows())
        return failed(__LINE__);
    scroll->setValue(TimelineLayoutProfile::row_height);
    if (s.timeline->mapToGlobal(QPoint()).y() != origin - TimelineLayoutProfile::row_height || !aligned_rows())
        return failed(__LINE__);
    scroll->setValue(0);
    s.timeline->setMinimumHeight(original_height);
    const auto* summary_track = s.timeline->lanes.front().track;
    if (summary_track->keys.empty() || !s.timeline->summary_keys().contains(summary_track->keys.front().time))
        return failed(__LINE__);
    auto* time_scroll = findChild<QScrollBar*>("dynamo.timeline.time_scroll");
    if (!time_scroll || time_scroll->maximum() != 0) return failed(__LINE__);
    const auto time_revision = s.viewport.document().revision();
    const auto original_time = s.playback.time();
    s.timeline->zoom = 2;
    s.timeline->time_view_changed();
    if (time_scroll->maximum() == 0) return failed(__LINE__);
    time_scroll->setValue(time_scroll->maximum());
    if (s.timeline->time(s.timeline->gutter()) != s.timeline->duration / 2)
        return failed(__LINE__);
    const QPointF ruler{s.timeline->x(s.timeline->duration), 12};
    synthesize(QEvent::MouseButtonPress, ruler, Qt::LeftButton, Qt::LeftButton);
    synthesize(QEvent::MouseButtonRelease, ruler, Qt::LeftButton, {});
    if (s.playback.time() != s.timeline->duration || s.viewport.document().revision() != time_revision)
        return failed(__LINE__);
    s.seek(original_time);
    s.timeline->zoom = 1;
    s.timeline->offset = 0;
    s.timeline->time_view_changed();
    s.draw();
    const auto left = s.timeline->x(0);
    const auto top = s.timeline->lane_center(0) - 11.0;
    const auto bottom = s.timeline->lane_center(1) + 8.0;
    synthesize(QEvent::MouseButtonPress, {left + 2, top}, Qt::LeftButton, Qt::LeftButton);
    synthesize(QEvent::MouseMove, {left + 6, bottom}, Qt::NoButton, Qt::LeftButton);
    synthesize(QEvent::MouseButtonRelease, {left + 6, bottom}, Qt::LeftButton, {});
    if (s.selection().size() != 2 || s.timeline->selected != s.curve->selected)
        return failed(__LINE__);
    const auto group = s.selection();
    // Flat Unity rows remain visible when the rig group is collapsed.
    const bool flat = s.unity_layout && !s.group_by_bone;
    const auto lane_count = s.timeline->lanes.size();
    s.collapsed.insert(s.data->rig);
    s.refresh_channels();
    s.draw();
    if (s.timeline->lanes.size() != (flat ? lane_count : 0) || s.selection() != group)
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
    if (!std::ranges::all_of(s.data->tracks, [&](const auto& track) {
            return !track.keys.empty() && group.contains(track.keys.front().id) &&
                track.keys.front().time == destination;
        })) return failed(__LINE__);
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
    const auto view_stamp = project.revision();
    const auto restore_selection = std::ranges::to<std::vector<ObjectId>>(s.viewport.selected_objects());
    const auto channel_target = s.active_track()->target;
    s.selected_tracks = {State::track_id(*s.active_track())};
    s.selected_keys.clear();
    if (!s.actions.invoke("animation.select_channel_target") || s.viewport.selected_object() != channel_target)
        return failed(__LINE__);
    s.selected_only->setChecked(true);
    const auto locked_rows = s.channels->count();
    if (!s.actions.invoke("animation.lock_channels") || !s.locked_channels || locked_rows == 0)
        return failed(__LINE__);
    s.viewport.select_object({});
    refresh();
    if (s.channels->count() != locked_rows || !s.actions.invoke("animation.lock_channels") ||
        s.locked_channels || s.channels->count() != 0)
        return failed(__LINE__);
    s.selected_only->setChecked(false);
    s.viewport.select_objects(restore_selection);
    const auto sheet_zoom = s.timeline->zoom;
    const auto sheet_pan = s.timeline->offset;
    const auto graph_zoom = s.curve->zoom;
    const auto graph_pan = s.curve->offset;
    if (!s.actions.invoke("animation.sync_time_views") || !s.sync_time_views) return failed(__LINE__);
    s.timeline->zoom = 3;
    s.timeline->offset = 0.8;
    s.timeline->time_view_changed();
    if (s.curve->zoom != 3 || s.curve->offset != 0.8) return failed(__LINE__);
    s.curve->zoom = 2;
    s.curve->offset = 0.25;
    s.curve->time_view_changed();
    if (s.timeline->zoom != 2 || s.timeline->offset != 0.25 ||
        !s.actions.invoke("animation.sync_time_views") || s.sync_time_views ||
        project.revision() != view_stamp)
        return failed(__LINE__);
    s.timeline->zoom = sheet_zoom;
    s.timeline->offset = sheet_pan;
    s.curve->zoom = graph_zoom;
    s.curve->offset = graph_pan;
    s.timeline->time_view_changed();
    qInfo("Native Timeline Lock, Select and bidirectional time-view Sync verified");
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
