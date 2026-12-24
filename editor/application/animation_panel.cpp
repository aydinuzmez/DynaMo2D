#include <QEventLoop>
#include <QDir>
#include <QFileInfo>
#include <QColorDialog>
#include <QFileDialog>
#include <QSaveFile>
#include "audio_output.hpp"
#include <foundation/audio.hpp>
#include <QFile>
#include "animation_panel.hpp"
#include "event_section.hpp"
#include "inline_prompt.hpp"
#include "key_section.hpp"
#include "property_picker.hpp"
#include "property_rows.hpp"
#include "settings_bar.hpp"
#ifdef FOUNDATION_VIEWPORT_FORMAT
#include "clip_reducer.hpp"
#endif
#include "dock_tab_header.hpp"
#include "menu_organizer.hpp"
#ifdef FOUNDATION_VIEWPORT_FORMAT
#include <foundation/project_format.hpp>
#endif
#include "../transform_components.hpp"
#include "renderer/png.hpp"

#include <QApplication>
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
#include <QLabel>
#include <QLineEdit>
#include <QAccessible>
#include <QStyledItemDelegate>
#include <QStyleHints>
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
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QDateTime>
#include <QTimer>
#include <QToolTip>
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

struct TimelineLayout {
    static constexpr auto exclusive_timing_setting = "timeline/exclusiveTimingModes";
    static constexpr int channel_default_width = 262;
    static constexpr int channel_min_width = 120;
    static constexpr int picker_width = 280;
    static constexpr int timeline_min_width = 180;
    static constexpr auto channel_width_setting = "timeline/channelWidth";
    static constexpr int divider_width = 4;
    static constexpr int tree_indentation = 9;
    static constexpr int row_key_width = 22;
    static constexpr int row_value_width = 58;
    /// A narrower channel list keeps the names and key buttons and drops the values.
    static constexpr int row_value_min_list = 180;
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
    static constexpr int time_field_width = 60;
    static constexpr const char* views_order[]{"Graph", "Dopesheet"};
    static constexpr int ruler_height = 25;
    static constexpr int row_height = 21;
    static constexpr int summary_center = ruler_height + row_height / 2;
    static constexpr int summary_key_radius = 4;
    static constexpr int header_height = ruler_height + row_height;
    // Rows that stay visible at the smallest height. More would ask for a taller panel than Graph needs.
    static constexpr int minimum_rows = 4;
    static constexpr int transport_button_width = 22;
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
    static constexpr int playback_group_gap = 7;
    static constexpr int transport_width = 2 * (playback_group_gap + compact_transport_spacing) + static_cast<int>(std::size(transport)) *
        (transport_button_width + compact_transport_spacing) - compact_transport_spacing;
    struct Control {
        const char* label;
        const char* action;
        bool needs_keys;
        const char* symbol;
    };
    static constexpr Control curves[]{{"Stepped", "animation.interpolation.stepped", true, "⌟"}, {"Linear", "animation.interpolation.linear", true, "╱"},
                                      {"Bezier", "animation.interpolation.bezier", true, "∿"}};
    // Header groups. Clip settings leave a narrow header first. They stay in the overflow menu.
    enum HeaderGroup : std::size_t { clip_group, frame_group, settings_group, header_groups };
    static constexpr std::size_t overflow_order[]{settings_group, clip_group, frame_group};
    static constexpr int clip_picker_width = 150;
    static constexpr int compact_footer_width = 660;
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
    if (symbol == "curve-editor") {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(widget.palette().color(QPalette::ButtonText), 1.4));
        for (const int y : {3, 7, 11}) {
            painter.drawLine(1, y, 13, y);
            const int x = y == 7 ? 4 : 10;
            painter.drawLine(x, y - 2, x, y + 2);
        }
    } else if (symbol == "filter") {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(widget.palette().color(QPalette::ButtonText));
        painter.setPen(Qt::NoPen);
        painter.drawPolygon(QPolygonF{{2, 3}, {12, 3}, {8, 7.5}, {8, 12}, {6, 10.5}, {6, 7.5}});
    } else painter.drawText(QRect(0, 0, size, size), Qt::AlignCenter, symbol);
    painter.end();
    return QIcon(pixmap);
}

struct KeyDetailsButton final : QToolButton {
    using QToolButton::QToolButton;
    QSize minimumSizeHint() const override { return {64, QToolButton::minimumSizeHint().height()}; }
    void resizeEvent(QResizeEvent* event) override {
        QToolButton::resizeEvent(event);
        setText(fontMetrics().horizontalAdvance(toolTip()) + 18 <= width() ? toolTip() : "Edit…");
    }
    QSize sizeHint() const override {
        return {std::min(250, fontMetrics().horizontalAdvance(toolTip()) + 18), QToolButton::sizeHint().height()};
    }
};

struct TimelineTransport final : QWidget {
    using QWidget::QWidget;
    QList<QToolButton*> controls;
    QList<QWidget*> gaps;
    QToolButton* more{};

    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        if (!more) return;
        const bool compact = width() < TimelineLayout::transport_width;
        for (auto* gap : gaps) gap->setVisible(!compact);
        for (auto* control : controls) {
            const auto name = control->objectName();
            const bool primary = name == "animation.previous_key" || name == "dynamo.play" ||
                                 name == "animation.pause" || name == "animation.next_key";
            control->setVisible(!compact || primary);
        }
        more->setVisible(compact);
    }
};

struct TimelineNumber final : QLineEdit {
    using QLineEdit::QLineEdit;
    std::function<void()> reset;
    /// Restores the current value after Escape.
    std::function<void()> revert;

    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape && isModified() && revert) {
            setModified(false);
            revert();
            event->accept();
            return;
        }
        QLineEdit::keyPressEvent(event);
        // A menu around the field must not read Return as a choice.
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) event->accept();
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (reset && event->button() == Qt::LeftButton) {
            reset();
            event->accept();
        } else {
            QLineEdit::mouseDoubleClickEvent(event);
        }
    }
};

/// Types into a field of the key section like a user and accepts the text.
void type_key_field(QLineEdit& field, const QString& text) {
    field.setFocus(Qt::OtherFocusReason);
    field.selectAll();
    field.insert(text);
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(&field, &press);
}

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

using inspector::parse_number;

/// Rotation keys store radians. The editor shows and accepts degrees, as the Inspector does.
bool shows_degrees(AnimationChannel channel) { return channel == AnimationChannel::rotation; }

/// Factor from the stored value of a channel to the value the editor shows.
double display_factor(AnimationChannel channel) { return shows_degrees(channel) ? 180 / std::numbers::pi : 1; }

QString frame_text(double frame) {
    auto text = QString::number(frame, 'f', 3);
    while (text.endsWith(QLatin1Char('0'))) text.chop(1);
    if (text.endsWith(QLatin1Char('.'))) text.chop(1);
    return text.replace(QLatin1Char('.'), QLocale().decimalPoint());
}

/// Scrolling past the header must not switch the open clip.
struct ClipPicker final : QComboBox {
    using QComboBox::QComboBox;
    void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};

struct TimelineFooter final : QWidget {
    using QWidget::QWidget;
    QList<QToolButton*> curves;
    QList<QWidget*> wide_only;

    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        const bool compact = width() < TimelineLayout::compact_footer_width;
        for (auto* button : curves) button->setToolButtonStyle(compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
        for (auto* control : wide_only) control->setVisible(!compact);
    }
};

class TimelineTools final : public QWidget {
public:
    explicit TimelineTools(QWidget* parent) : QWidget(parent), row(new QHBoxLayout(this)),
        more(new QToolButton(this)), overflow(new QMenu(more)) {
        setFixedHeight(TimelineLayout::toolbar_height);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(TimelineLayout::toolbar_spacing);
        row->addStretch();
        more->setText("»");
        more->setObjectName("dynamo.timeline.overflow");
        more->setAccessibleName("More clip settings");
        more->setToolTip(more->accessibleName());
        more->setPopupMode(QToolButton::InstantPopup);
        more->setMenu(overflow);
        overflow->setToolTipsVisible(true);
        more->setFixedWidth(TimelineLayout::zoom_control_width);
        row->addWidget(more);
        more->hide();
    }

    QAction* append(std::size_t group, const QString& label) {
        if (group != 0 && controls[group].empty()) {
            auto* divider = new QFrame(this);
            divider->setFrameShape(QFrame::VLine);
            divider->setFixedWidth(4);
            dividers[group] = divider;
            row->insertWidget(row->count() - 2, divider);
        }
        auto* action = new QAction(label, this);
        auto* button = new QToolButton(this);
        button->setAttribute(Qt::WA_LayoutUsesWidgetRect);
        button->setDefaultAction(action);
        button->setFixedHeight(TimelineLayout::toolbar_height);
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
        std::array<int, TimelineLayout::header_groups> widths{};
        std::array<bool, widths.size()> visible{};
        visible.fill(true);
        int total = 0;
        for (std::size_t group = 0; group < controls.size(); ++group) {
            for (const auto& [action, button] : controls[group]) {
                if (!qobject_cast<QToolButton*>(button)) {
                    widths[group] += button->sizeHint().width() + row->spacing();
                    continue;
                }
                const auto text_width = button->fontMetrics().horizontalAdvance(action->text()) + TimelineLayout::toolbar_padding;
                const auto target_width = action->icon().isNull()
                    ? text_width + TimelineLayout::toolbar_padding +
                          (action->menu() ? TimelineLayout::toolbar_padding : 0)
                    : TimelineLayout::tool_icon_width;
                button->setFixedWidth(target_width);
                widths[group] += target_width + row->spacing();
            }
            widths[group] += dividers[group] ? 4 + row->spacing() : 0;
            total += widths[group];
        }
        // Tighten group gaps before sending commands to overflow.
        const int divider_width = total <= width() ? 4 : (total - 2 * (static_cast<int>(controls.size()) - 1) <= width() ? 2 : 1);
        for (std::size_t group = 0; group < controls.size(); ++group) {
            if (!dividers[group]) continue;
            const int reduction = 4 - divider_width;
            total -= reduction;
            widths[group] -= reduction;
            dividers[group]->setFixedWidth(divider_width);
        }
        const bool needs_overflow = total > width();
        if (needs_overflow) {
            total += more->width() + row->spacing();
            for (const auto group : TimelineLayout::overflow_order) {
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
    std::array<std::vector<Entry>, TimelineLayout::header_groups> controls;
    std::array<QFrame*, TimelineLayout::header_groups> dividers{};
};

struct TimelineSplit final : QSplitter {
    explicit TimelineSplit(QWidget* parent) : QSplitter(Qt::Horizontal, parent) {
        setHandleWidth(TimelineLayout::divider_width);
        setChildrenCollapsible(false);
        connect(this, &QSplitter::splitterMoved, this, [this](int position) {
            channel_width = std::max(TimelineLayout::channel_min_width, position);
            QSettings("DynaMo", "DynaMo").setValue(TimelineLayout::channel_width_setting, *channel_width);
        });
    }

    void restore_channel_width() {
        const auto saved = QSettings("DynaMo", "DynaMo").value(TimelineLayout::channel_width_setting);
        channel_width = saved.isValid() ? std::optional(saved.toInt()) : std::nullopt;
        apply_channel_width();
    }

    void apply_channel_width() {
        if (count() != 2) return;
        const auto available = width() - handleWidth();
        const auto max_channel = std::max(TimelineLayout::channel_min_width, available - TimelineLayout::timeline_min_width);
        const auto left = std::clamp(channel_width.value_or(TimelineLayout::channel_default_width),
                                     TimelineLayout::channel_min_width, max_channel);
        setSizes({left, std::max(TimelineLayout::timeline_min_width, available - left)});
    }

    void resizeEvent(QResizeEvent* event) override {
        QSplitter::resizeEvent(event);
        apply_channel_width();
    }

private:
    std::optional<int> channel_width;
};

// Only shorten the painted path. The model, tooltip and accessibility name stay intact.
QString graph_path_label(const QString& path, const QFontMetrics& metrics, int available) {
    if (metrics.horizontalAdvance(path) <= available) return path;
    const auto separator = QStringLiteral(" / ");
    const auto prefix = QStringLiteral("… / ");
    const auto leaf = path.section(separator, -1);
    if (metrics.horizontalAdvance(prefix + leaf) > available) {
        if (metrics.horizontalAdvance(leaf) <= available) return leaf;
        return metrics.horizontalAdvance(QStringLiteral("…")) <= available ? QStringLiteral("…") : QString{};
    }
    auto start = path.lastIndexOf(separator);
    while (start > 0) {
        const auto previous = path.lastIndexOf(separator, start - 1);
        if (previous < 0 || metrics.horizontalAdvance(prefix + path.mid(previous + separator.size())) > available)
            break;
        start = previous;
    }
    return prefix + path.mid(start + separator.size());
}

/// Data roles of the channel rows. The first two hold the object of a group row.
struct ChannelRole {
    static constexpr int track = Qt::UserRole + 2;
    static constexpr int pair_x = Qt::UserRole + 3;
    static constexpr int pair_y = Qt::UserRole + 4;
};

/// The Y channel that shares a Dopesheet group with this X channel.
std::optional<AnimationChannel> paired_channel(AnimationChannel channel) {
    using enum AnimationChannel;
    switch (channel) {
    case translation_x: return translation_y;
    case scale_x: return scale_y;
    case shear_x: return shear_y;
    case constraint_x: return constraint_y;
    case ffd_x: return ffd_y;
    case warp_point_x: return warp_point_y;
    case physics_force_x: return physics_force_y;
    default: return {};
    }
}

/// Every second row is lighter. The channel list and the keys use the same rows and color.
bool striped_row(int row) { return row % 2 == 1; }
QColor stripe_color() { return QColor(36, 43, 53); }
/// Background of the rows that belong to the selected objects.
QColor selection_color() { return QColor(43, 69, 96); }

/// Value and key button of one channel row at the playhead.
struct ChannelRowState {
    enum class Key { none, some, all, changed };
    QString value;
    Key key = Key::none;
    bool controls{}, enabled{};
};

struct DopesheetChannels final : QTreeWidget {
    using QTreeWidget::QTreeWidget;
    enum class Part { value, key };

    bool shared_scroll = true;
    /// Rows of the selected objects, counted from the first row.
    std::vector<int> selection_rows;
    std::function<ChannelRowState(const QTreeWidgetItem&)> row_state;
    std::function<void(QTreeWidgetItem&, Part)> activated;
    /// Dragging a numeric row left or right. A start or move that returns false ends the drag.
    std::function<bool(QTreeWidgetItem&)> drag_start;
    std::function<bool(double)> drag_move;
    std::function<void(bool)> drag_finish;

    QRect key_rect(const QRect& row) const {
        return {viewport()->width() - TimelineLayout::row_key_width, row.top(), TimelineLayout::row_key_width, row.height()};
    }
    QRect value_rect(const QRect& row) const {
        if (viewport()->width() < TimelineLayout::row_value_min_list) return {};
        return {key_rect(row).left() - TimelineLayout::row_value_width, row.top() + 2,
                TimelineLayout::row_value_width, row.height() - 4};
    }
    std::optional<std::pair<QTreeWidgetItem*, Part>> control_at(QPoint point) const {
        auto* item = itemAt(point);
        const auto state = item && row_state ? row_state(*item) : ChannelRowState{};
        if (!state.controls) return {};
        const auto row = visualItemRect(item);
        if (key_rect(row).contains(point)) return std::pair{item, Part::key};
        if (!state.value.isEmpty() && value_rect(row).contains(point)) return std::pair{item, Part::value};
        return {};
    }
    void wheelEvent(QWheelEvent* event) override {
        if (shared_scroll) event->ignore();
        else QTreeWidget::wheelEvent(event);
    }
    void mousePressEvent(QMouseEvent* event) override {
        pressed_.reset();
        end_drag(false);
        drag_row_.reset();
        if (event->button() == Qt::LeftButton && event->modifiers() == Qt::NoModifier)
            if (auto* item = draggable_at(event->position().toPoint()))
                drag_row_ = {QPersistentModelIndex(indexFromItem(item)), event->globalPosition().x()};
        if (event->button() == Qt::LeftButton)
            if (const auto control = control_at(event->position().toPoint())) {
                pressed_ = {QPersistentModelIndex(indexFromItem(control->first)), control->second};
                return;
            }
        QTreeWidget::mousePressEvent(event);
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (control_at(event->position().toPoint())) mousePressEvent(event);
        else QTreeWidget::mouseDoubleClickEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (event->buttons() == Qt::NoButton) {
            const auto at = event->position().toPoint();
            const auto control = control_at(at);
            if (control && control->second == Part::value) viewport()->setCursor(Qt::IBeamCursor);
            else if (!control && draggable_at(at)) viewport()->setCursor(Qt::SizeHorCursor);
            else viewport()->unsetCursor();
        }
        if (drag_row_ && event->buttons().testFlag(Qt::LeftButton)) return drag(event->globalPosition().x());
        if (!pressed_ && !dragged_) QTreeWidget::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        const auto pressed = std::exchange(pressed_, {});
        end_drag(true);
        drag_row_.reset();
        if (std::exchange(dragged_, false)) {
            // The row was selected by the press. A drag is not a click on the value.
            if (!pressed) QTreeWidget::mouseReleaseEvent(event);
            return;
        }
        if (!pressed) return QTreeWidget::mouseReleaseEvent(event);
        const auto control = control_at(event->position().toPoint());
        if (control && activated && control->second == pressed->second &&
            QPersistentModelIndex(indexFromItem(control->first)) == pressed->first)
            activated(*control->first, control->second);
    }
    void focusOutEvent(QFocusEvent* event) override {
        end_drag(false);
        QTreeWidget::focusOutEvent(event);
    }
    bool event(QEvent* event) override {
        if (dragging_ && event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
            event->accept();
            return true;
        }
        return QTreeWidget::event(event);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (dragging_ && event->key() == Qt::Key_Escape) return end_drag(false);
        if (event->key() == Qt::Key_F2 && currentItem() && row_state && activated) {
            const auto state = row_state(*currentItem());
            if (state.controls && !state.value.isEmpty()) return activated(*currentItem(), Part::value);
        }
        QTreeWidget::keyPressEvent(event);
    }
    bool viewportEvent(QEvent* event) override {
        if (event->type() == QEvent::UngrabMouse || event->type() == QEvent::Hide) end_drag(false);
        if (event->type() == QEvent::ToolTip) {
            const auto* help = static_cast<QHelpEvent*>(event);
            if (const auto control = control_at(help->pos())) {
                const auto state = row_state(*control->first);
                QToolTip::showText(help->globalPos(), tip(state, control->second), viewport());
                return true;
            }
        }
        return QTreeWidget::viewportEvent(event);
    }
    void drawRow(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const int row = (option.rect.top() + verticalOffset()) / TimelineLayout::row_height;
        const bool shown = std::ranges::binary_search(selection_rows, row);
        if (shown || striped_row(row))
            painter->fillRect(QRect(0, option.rect.top(), viewport()->width(), option.rect.height()),
                              shown ? selection_color() : stripe_color());
        QTreeWidget::drawRow(painter, option, index);
    }
    static QString tip(const ChannelRowState& state, Part part) {
        if (!state.enabled) return QStringLiteral("Open Animate and finish the transition to edit this channel.");
        if (part == Part::value) return QStringLiteral("Value at the playhead. Click to type, or drag the row left or right.");
        switch (state.key) {
        case ChannelRowState::Key::all: return QStringLiteral("Remove the key at the playhead");
        case ChannelRowState::Key::some: return QStringLiteral("Add the missing key at the playhead");
        case ChannelRowState::Key::changed: return QStringLiteral("Key the changed value at the playhead");
        case ChannelRowState::Key::none: break;
        }
        return QStringLiteral("Add a key at the playhead");
    }

private:
    QTreeWidgetItem* draggable_at(QPoint point) const {
        auto* item = itemAt(point);
        const auto state = item && row_state ? row_state(*item) : ChannelRowState{};
        return state.controls && state.enabled && !state.value.isEmpty() && !key_rect(visualItemRect(item)).contains(point)
            ? item : nullptr;
    }
    void drag(double position) {
        if (!dragged_) {
            const auto distance = position - drag_row_->second;
            const auto reach = QApplication::startDragDistance();
            if (std::abs(distance) < reach) return;
            // The value starts to move from here, so it does not jump.
            drag_row_->second += std::copysign(reach, distance);
            dragged_ = true;
            auto* item = drag_row_->first.isValid() ? itemFromIndex(drag_row_->first) : nullptr;
            dragging_ = item && drag_start && drag_start(*item);
            setProperty("dynamo.localInput", dragging_);
        }
        if (dragging_ && !drag_move(position - drag_row_->second)) end_drag(false);
    }
    void end_drag(bool commit) {
        if (!std::exchange(dragging_, false)) return;
        setProperty("dynamo.localInput", false);
        drag_finish(commit);
    }

    std::optional<std::pair<QPersistentModelIndex, Part>> pressed_;
    /// The pressed row and the pointer position where its value has not changed.
    std::optional<std::pair<QPersistentModelIndex, double>> drag_row_;
    bool dragged_{}, dragging_{};
};

/// Reports the value and key of its row to accessibility clients when they ask for it.
struct ChannelRow final : QTreeWidgetItem {
    using QTreeWidgetItem::QTreeWidgetItem;
    QVariant data(int column, int role) const override {
        const auto stored = QTreeWidgetItem::data(column, role);
        if (role != Qt::AccessibleDescriptionRole || column != 0) return stored;
        const auto* tree = dynamic_cast<const DopesheetChannels*>(treeWidget());
        const auto state = tree && tree->row_state ? tree->row_state(*this) : ChannelRowState{};
        if (!state.controls) return stored;
        QStringList parts;
        if (!stored.toString().isEmpty()) parts << stored.toString();
        if (!state.value.isEmpty()) parts << QStringLiteral("Value %1").arg(state.value);
        parts << (state.key == ChannelRowState::Key::all ? QStringLiteral("Key at the playhead")
                  : state.key == ChannelRowState::Key::changed ? QStringLiteral("Unkeyed change") : QStringLiteral("No key at the playhead"));
        return parts.join(QStringLiteral(". "));
    }
};

/// Edits one row value in place. Leaving the field accepts the value and Escape drops it.
struct ChannelValueField final : QLineEdit {
    using QLineEdit::QLineEdit;
    /// The step is 1 for Tab, -1 for Shift+Tab and 0 otherwise.
    std::function<void(bool accept, int step)> finished;
    bool event(QEvent* event) override {
        if (event->type() == QEvent::KeyPress) {
            const auto key = static_cast<QKeyEvent*>(event)->key();
            if (key == Qt::Key_Tab || key == Qt::Key_Backtab) {
                finished(true, key == Qt::Key_Tab ? 1 : -1);
                return true;
            }
        }
        return QLineEdit::event(event);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape) finished(false, 0);
        else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) finished(true, 0);
        else QLineEdit::keyPressEvent(event);
    }
    void focusOutEvent(QFocusEvent* event) override {
        QLineEdit::focusOutEvent(event);
        // A menu or another application does not end typing.
        if (event->reason() != Qt::PopupFocusReason && event->reason() != Qt::ActiveWindowFocusReason) finished(true, 0);
    }
};

struct ChannelPathDelegate final : QStyledItemDelegate {
    using QStyledItemDelegate::QStyledItemDelegate;
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        if (!option->rect.isValid() || !index.data(Qt::AccessibleTextRole).isValid()) return;
        const auto* style = option->widget ? option->widget->style() : QApplication::style();
        const int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, option, option->widget) + 1;
        option->text = graph_path_label(option->text, option->fontMetrics, option->rect.width() - 2 * margin);
        option->textElideMode = Qt::ElideNone;
    }
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const auto* tree = static_cast<const DopesheetChannels*>(option.widget);
        const auto* item = tree ? tree->itemFromIndex(index) : nullptr;
        const auto state = item && tree->row_state ? tree->row_state(*item) : ChannelRowState{};
        if (!state.controls) return QStyledItemDelegate::paint(painter, option, index);
        // The background covers the whole row and the name ends before the controls.
        auto row = option;
        initStyleOption(&row, index);
        row.text.clear();
        tree->style()->drawControl(QStyle::CE_ItemViewItem, &row, painter, tree);
        const auto key = tree->key_rect(option.rect);
        const auto value = state.value.isEmpty() ? QRect{} : tree->value_rect(option.rect);
        auto name = option;
        name.rect.setRight((value.isEmpty() ? key.left() : value.left()) - 3);
        name.state &= ~QStyle::State_HasFocus;
        if (name.rect.width() > 0) QStyledItemDelegate::paint(painter, name, index);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (!value.isEmpty()) {
            painter->setPen(QColor(52, 62, 76));
            painter->setBrush(QColor(17, 21, 28));
            painter->drawRoundedRect(QRectF(value).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
            painter->setPen(state.enabled ? QColor(225, 231, 238) : QColor(125, 137, 152));
            painter->drawText(value.adjusted(4, 0, -5, 0), Qt::AlignRight | Qt::AlignVCenter,
                              option.fontMetrics.elidedText(state.value, Qt::ElideRight, value.width() - 9));
        }
        using Key = ChannelRowState::Key;
        const QColor accent(122, 232, 196), quiet(147, 162, 180), dim(84, 96, 112), changed(255, 206, 121);
        const auto line = !state.enabled ? dim : state.key == Key::changed ? changed : state.key == Key::none ? quiet : accent;
        painter->setPen(QPen(line, 1.3));
        painter->setBrush(state.key == Key::all ? QBrush(line) : QBrush(Qt::NoBrush));
        const auto center = QRectF(key).center();
        constexpr double radius = 4.5;
        painter->drawPolygon(QPolygonF{center + QPointF(-radius, 0), center + QPointF(0, -radius),
                                       center + QPointF(radius, 0), center + QPointF(0, radius)});
        painter->restore();
    }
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
    QString active_channel;
    static QColor channel_background() { return QColor(36, 58, 63); }
    static QColor channel_accent() { return QColor(122, 232, 196); }
    int ruler_height() const { return TimelineLayout::ruler_height; }
    int header_height() const { return ruler_height() + TimelineLayout::row_height; }
    int time_right() const { return width(); }
    int time_width() const { return std::max(1, time_right() - gutter() - 11); }
    int summary_center() const { return ruler_height() + TimelineLayout::row_height / 2; }
    QString ruler_label(double frame) const {
        return QString::number(frame, 'f', 0);
    }
    QColor key_color(bool marked, QColor color, bool leaves = false) const {
        if (marked) color = QColor(255, 206, 121);
        if (leaves) color.setAlpha(70);
        return color;
    }
    /// Keys that the shown preview takes out. They are drawn dim.
    std::set<std::uint64_t> leaving;
    /// The previewed version of the clip. Its active curve is drawn over the dimmed original.
    std::shared_ptr<const CompiledAnimation> reduced;
    const AnimationTrack* track{};
    std::map<std::uint64_t, AnimationKey> adjust_preview;
    struct Lane {
        const AnimationTrack* track;
        QString label;
        int channel;
        int row = -1;
    };
    std::vector<Lane> lanes;
    /// Every channel that passes the filters, including those inside collapsed groups.
    std::vector<const AnimationTrack*> summary_tracks;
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
        std::map<AnimationTick, std::vector<std::uint64_t>> keys{};
        /// The keys have no rows of their own, so a selection box takes them here.
        bool alone{};
    };
    std::vector<BoneKeys> bone_keys;
    /// Rows of the selected objects, counted from the first row.
    std::vector<int> selection_rows;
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
    int audio_row() const { return header_height() + hierarchy_rows * TimelineLayout::row_height + TimelineLayout::row_height / 2; }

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
    /// Nearest frame while Snap to Frames is on. Returns the input otherwise.
    std::function<AnimationTick(AnimationTick)> snap_tick;
    std::function<void()> edit_selected;
    std::function<void()> time_view_changed;
    /// Every key behind one summary or group diamond.
    struct KeyGroup { AnimationTick tick; std::vector<std::uint64_t> keys; };
    struct GroupDrag {
        AnimationTick tick;
        std::uint64_t key;
        double press_x;
        bool select_only{}; ///< The press only changed the selection.
        bool moving{};      ///< The pointer left the click distance.
    };
    std::optional<GroupDrag> group_drag;
    std::optional<std::pair<AnimationTick, AnimationTick>> loop_range;
    bool open_key_settings{};
    bool open_event_settings{};
    QPointF press_point;
    /// Keys that stay selected when a plain press on a larger selection ends without a drag.
    std::set<std::uint64_t> click_selection;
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
    std::function<void()> resized;
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        if (resized) resized();
    }
    AnimationCanvas(bool curve, QWidget* parent, std::set<std::uint64_t>& keys)
        : QWidget(parent), graph(curve), selected(keys) {
        setMinimumHeight(140);
    }
    // Keep the same frame origin and scale when swapping timeline surfaces.
    int gutter() const { return 64; }
    int lane_center(std::size_t index) const {
        const auto row = lanes[index].row < 0 ? static_cast<int>(index) : lanes[index].row;
        return header_height() + row * TimelineLayout::row_height + TimelineLayout::row_height / 2;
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
    AnimationTick playhead_time(const QMouseEvent& event) const {
        const auto tick = time(event.position().x());
        return snap_tick && !event.modifiers().testFlag(Qt::ShiftModifier) ? std::min(snap_tick(tick), duration) : tick;
    }
    std::optional<KeyGroup> group_at(QPointF point) const {
        constexpr double reach = 6;
        if (graph || point.x() < gutter() - reach || point.y() < ruler_height()) return {};
        double nearest = reach;
        std::optional<KeyGroup> found;
        const auto closer = [&](AnimationTick tick) {
            const auto distance = std::abs(x(tick) - point.x());
            if (distance >= nearest) return false;
            nearest = distance;
            return true;
        };
        if (point.y() < header_height()) {
            for (const auto tick : summary_keys())
                if (closer(tick)) found = KeyGroup{tick, {}};
            if (found)
                for (const auto* row : summary_tracks)
                    if (!hidden_tracks.contains({row->target, row->channel}))
                        for (const auto& key : row->keys)
                            if (key.time == found->tick) found->keys.push_back(key.id);
        } else {
            const auto row = static_cast<int>((point.y() - header_height()) / TimelineLayout::row_height);
            const auto bone = std::ranges::find(bone_keys, row, &BoneKeys::row);
            if (bone == bone_keys.end()) return {};
            for (const auto tick : bone->times)
                if (closer(tick)) found = KeyGroup{tick, {}};
            if (found)
                if (const auto entry = bone->keys.find(found->tick); entry != bone->keys.end()) found->keys = entry->second;
        }
        return found && !found->keys.empty() ? found : std::nullopt;
    }
    /// Diamond positions with their selection state. A whole selected group follows the pointer while it moves.
    struct SummaryMark { bool marked, leaves; };
    std::map<AnimationTick, SummaryMark> summary_marks() const {
        std::map<AnimationTick, SummaryMark> marks;
        for (const auto* row : summary_tracks) {
            if (hidden_tracks.contains({row->target, row->channel})) continue;
            const auto first = std::ranges::lower_bound(row->keys, time(gutter()), {}, &AnimationKey::time);
            const auto last = std::ranges::upper_bound(row->keys, time(width()), {}, &AnimationKey::time);
            for (auto key = first; key != last; ++key) {
                const bool marked = selected.contains(key->id);
                const auto tick = key->time + (marked ? drag_delta : 0);
                const bool leaves = leaving.contains(key->id);
                const auto [entry, added] = marks.try_emplace(tick, SummaryMark{marked, leaves});
                if (!added) entry->second = {entry->second.marked && marked, entry->second.leaves && leaves};
            }
        }
        return marks;
    }
    int plot_top() const { return ruler_height() + 9; }
    int plot_bottom() const { return height() - 25; }
    int plot_height() const { return std::max(1, plot_bottom() - plot_top()); }
    static double grid_interval(double span, int pixels, int spacing) {
        const auto target = span / std::clamp(pixels / spacing, 2, 10);
        const auto base = std::pow(10.0, std::floor(std::log10(target)));
        for (const double multiple : {1., 2., 2.5, 5.})
            if (multiple * base >= target) return multiple * base;
        return 10 * base;
    }
    /// Position of a displayed value. `low` and `high` use displayed units, so curves of different channels share the axis.
    double axis_y(double displayed) const {
        return plot_bottom() - (displayed - low) / (high - low) * plot_height();
    }
    /// Position of a stored value on the active channel.
    double y(double value) const {
        return graph ? axis_y(track ? value * display_factor(track->channel) : value) : track_center();
    }
    /// Stored value of the active channel at a position.
    double value(double position) const {
        const auto displayed = low + (plot_bottom() - position) / plot_height() * (high - low);
        return track ? displayed / display_factor(track->channel) : displayed;
    }
    const AnimationKey* graph_key_at(QPointF point) const {
        if (!graph || !track || point.y() < ruler_height() || !rect().contains(point.toPoint())) return nullptr;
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
        for (const auto* row : summary_tracks) {
            if (hidden_tracks.contains({row->target, row->channel})) continue;
            const auto first = std::ranges::lower_bound(row->keys, time(gutter()), {}, &AnimationKey::time);
            const auto last = std::ranges::upper_bound(row->keys, time(width()), {}, &AnimationKey::time);
            for (auto key = first; key != last; ++key) ticks.insert(key->time);
        }
        return ticks;
    }
    void paintEvent(QPaintEvent* event) override {
        QPainter painter(this);
        paint(painter, event->rect());
    }
    /// Draws the part of the sheet inside `exposed`.
    void paint(QPainter& painter, QRect exposed) {
        painter.fillRect(rect(), QColor(28, 34, 42));
        const auto focus_border = qScopeGuard([&] {
            if (!hasFocus() || !show_keyboard_focus) return;
            painter.setClipping(false);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(palette().highlight().color(), 2));
            painter.drawRect(rect().adjusted(1, 1, -1, -1));
        });
        if (!graph && !ruler_fps && !accessibleDescription().isEmpty()) {
            painter.setPen(palette().color(QPalette::WindowText));
            painter.drawText(rect().adjusted(gutter() + 12, header_height(), -12, -8),
                             Qt::AlignCenter | Qt::TextWordWrap, accessibleDescription());
        }
        if (!graph)
            for (int row = 0; row < hierarchy_rows; ++row)
                if (const bool shown = std::ranges::binary_search(selection_rows, row); shown || striped_row(row))
                    painter.fillRect(0, header_height() + row * TimelineLayout::row_height,
                                     width(), TimelineLayout::row_height, shown ? selection_color() : stripe_color());
        if (!graph && track) {
            const auto lane = std::ranges::find(lanes, track, &Lane::track);
            if (lane != lanes.end() && lane->row >= 0)
                painter.fillRect(0, header_height() + lane->row * TimelineLayout::row_height,
                                 width(), TimelineLayout::row_height, channel_background());
        }
        const auto ruler_width = time_right() - gutter() - 11;
        if (ruler_fps && ruler_width > 0) {
            painter.setPen(QColor(174, 191, 207));
            painter.drawText(QRect(2, 0, gutter() - 9, 20), Qt::AlignRight | Qt::AlignVCenter, "Frame");
            painter.save();
            painter.setClipRect(QRect(gutter(), 0, time_right() - gutter(), height()));
            painter.fillRect(QRect(gutter(), 0, width() - gutter(), 20), QColor(38, 49, 62));
            if (loop_range)
                painter.fillRect(QRectF(QPointF(x(loop_range->first), 0), QPointF(x(loop_range->second), 3)),
                                 channel_accent());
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
                if (px >= time_right()) continue;
                const auto text_x = std::min(px + 4, double(time_right() - painter.fontMetrics().horizontalAdvance(label) - 2));
                painter.drawText(QPointF(text_x, 14), label);
            }
            painter.restore();
        }
        if (graph) {
            const auto interval = grid_interval(high - low, plot_height(), fontMetrics().height() + 5);
            const int first = static_cast<int>(std::ceil(low / interval));
            const int last = static_cast<int>(std::floor(high / interval));
            for (int i = first; i <= last; ++i) {
                const double level = i * interval;
                const int py = qRound(axis_y(level));
                painter.setPen(i == 0 ? QColor(126, 151, 176) : QColor(55, 68, 83));
                painter.drawLine(gutter(), py, width(), py);
                painter.setPen(i == 0 ? QColor(223, 234, 245) : QColor(174, 191, 207));
                painter.drawText(QRect(1, py - 10, gutter() - 7, 20), Qt::AlignRight | Qt::AlignVCenter,
                                 QString::number(level, 'g', 4) + (track && shows_degrees(track->channel) ? QStringLiteral("°") : QString{}));
            }
            const auto draw_curve = [&](const AnimationTrack& row, QColor color, int step) {
                painter.setPen(color);
                auto adjusted = row;
                if (!adjust_preview.empty())
                    for (auto& key : adjusted.keys)
                        if (const auto found = adjust_preview.find(key.id); found != adjust_preview.end())
                            key = found->second;
                const auto& source = adjust_preview.empty() ? row : adjusted;
                const auto factor = display_factor(row.channel);
                QPainterPath curve;
                bool started = false;
                for (int px = gutter(); px < width(); px += step) {
                    const auto sample = sample_animation_number(source, time(px));
                    if (!sample || !std::isfinite(*sample)) continue;
                    if (started) curve.lineTo(px, axis_y(*sample * factor));
                    else {
                        curve.moveTo(px, axis_y(*sample * factor));
                        started = true;
                    }
                }
                painter.save();
                painter.setClipRect(rect().adjusted(gutter() - 5, ruler_height(), 0, -17));
                painter.drawPath(curve);
                painter.restore();
            };
            constexpr std::array colors{0x8ebafb, 0xeaa6db, 0xe4b98d, 0xc3adff};
            painter.setPen(channel_accent());
            const auto name = graph_path_label(active_channel, painter.fontMetrics(), width() - gutter() - 6);
            painter.drawText(QPointF(gutter(), height() - 4), name);
            int label_x = gutter() + painter.fontMetrics().horizontalAdvance(name) + 18;
            for (std::size_t index = 0; index < lanes.size(); ++index) {
                const auto& row = lanes[index];
                if (row.track == track) continue;
                const auto color = QColor::fromRgb(static_cast<QRgb>(colors[index % colors.size()]));
                draw_curve(*row.track, color, 2);
                const auto label = graph_path_label(row.label, painter.fontMetrics(),
                                                    std::min(150, width() - label_x - 4));
                if (label_x < width()) painter.drawText(QPointF(label_x, height() - 3), label);
                label_x += painter.fontMetrics().horizontalAdvance(label) + 14;
            }
            if (track) {
                auto color = channel_accent();
                if (reduced) color.setAlpha(90);
                draw_curve(*track, color, 1);
                if (reduced)
                    for (const auto& row : reduced->clip().tracks)
                        if (row.target == track->target && row.channel == track->channel) draw_curve(row, QColor(255, 206, 121), 1);
            }
        }
        if (!graph && hierarchy_rows != 0 && exposed.top() < header_height()) {
            painter.save();
            const auto radius = TimelineLayout::summary_key_radius;
            const auto left = gutter() - radius;
            const QRect strip(left, ruler_height(), width() - left,
                              TimelineLayout::row_height);
            painter.setClipRect(strip);
            painter.fillRect(strip, QColor(38, 49, 62));
            painter.setPen(Qt::NoPen);
            for (const auto& [tick, mark] : summary_marks()) {
                painter.setBrush(key_color(mark.marked, QColor(134, 219, 220), mark.leaves));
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
            const int left = gutter();
            painter.setClipRect(QRect(left, 0, time_right() - left, height()));
            painter.setPen(QPen(active, 1.5));
            painter.drawLine(QPointF(cursor, 20), QPointF(cursor, height()));
            painter.setPen(Qt::NoPen);
            painter.setBrush(active);
            painter.drawPolygon(QPolygonF{{cursor - 5, 14}, {cursor + 5, 14}, {cursor, 19}});
            painter.restore();
        }
        if (!graph) {
            painter.save();
            painter.setClipRect(QRect(gutter(), 20, time_right() - gutter(), ruler_height() - 20));
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(201, 163, 255));
            for (const auto& marker : markers) {
                const auto position = qRound(x(marker.time));
                if (position < gutter() || position >= time_right()) continue;
                const int direction = position + 9 <= time_right() ? 1 : -1;
                painter.drawRect(position, 20, 1, ruler_height() - 20);
                painter.drawPolygon(QPolygon{{position, 20}, {position + direction * 9, 20},
                                             {position + direction * 6, 22}, {position + direction * 9, 24},
                                             {position, 24}});
            }
            painter.restore();
        }
        if (!graph) {
            painter.setPen(QColor(70, 83, 99));
            for (int row = 0; row < hierarchy_rows; ++row) {
                const auto bottom = header_height() + (row + 1) * TimelineLayout::row_height - 1;
                if (bottom >= exposed.top() && bottom <= exposed.bottom())
                    painter.drawLine(0, bottom, width(), bottom);
            }
            painter.setPen(Qt::NoPen);
            const auto first_tick = time(gutter());
            const auto last_tick = time(width());
            for (const auto& bone : bone_keys) {
                const auto center = header_height() +
                    bone.row * TimelineLayout::row_height + TimelineLayout::row_height / 2;
                if (center < exposed.top() - 5 || center > exposed.bottom() + 5) continue;
                for (const auto tick : bone.times) {
                    if (tick < first_tick || tick > last_tick) continue;
                    const auto group = bone.keys.find(tick);
                    const bool marked = group != bone.keys.end() && !group->second.empty() &&
                        std::ranges::all_of(group->second, [this](auto id) { return selected.contains(id); });
                    const bool leaves = group != bone.keys.end() && !group->second.empty() &&
                        std::ranges::all_of(group->second, [this](auto id) { return leaving.contains(id); });
                    painter.setBrush(key_color(marked, QColor(103, 149, 186), leaves));
                    const auto px = x(tick + (marked ? drag_delta : 0));
                    const double size = bone.alone ? 4 : 3;
                    painter.drawPolygon(QPolygonF{{px - size, center + 0.0}, {px, center - size},
                                                  {px + size, center + 0.0}, {px, center + size}});
                }
            }
            if (event_row >= 0) {
                const auto center = header_height() +
                    event_row * TimelineLayout::row_height + TimelineLayout::row_height / 2;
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
                    painter.setBrush(key_color(marked, QColor(103, 149, 186), leaving.contains(key->id)));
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
        if (graph) painter.setClipRect(rect().adjusted(gutter() - 5, ruler_height(), 0, -17));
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
            painter.setBrush(key_color(selected.contains(key.id), QColor(134, 219, 220), leaving.contains(key.id)));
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
        group_drag.reset();
        open_key_settings = false;
        click_selection.clear();
        press_point = event->position();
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
        const auto event_top = header_height() + event_row * TimelineLayout::row_height;
        if (!graph && event_row >= 0 && event->position().y() >= event_top &&
            event->position().y() < event_top + TimelineLayout::row_height) {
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
        const bool remove_box = event->modifiers().testFlag(Qt::AltModifier);
        if (const auto group = remove_box ? std::nullopt : group_at(event->position())) {
            const bool add = event->modifiers().testFlag(Qt::ShiftModifier);
            const bool command = event->modifiers().testFlag(input::primary_modifier());
            const bool all = std::ranges::all_of(group->keys, [this](auto id) { return selected.contains(id); });
            if (command && !add) {
                for (const auto id : group->keys) {
                    if (all) selected.erase(id);
                    else selected.insert(id);
                }
                group_drag = GroupDrag{group->tick, group->keys.front(), event->position().x(), true};
            } else {
                if (!add && !all) selected.clear();
                if (!add && !command && !wants_ripple) click_selection = {group->keys.begin(), group->keys.end()};
                selected.insert(group->keys.begin(), group->keys.end());
                group_drag = GroupDrag{group->tick, group->keys.front(), event->position().x(), wants_ripple};
                duplicate_drag = command && add;
                unsnapped_drag = false;
                seek(group->tick);
            }
            selection_changed();
            update();
            return;
        }
        if (!graph && event->position().x() >= gutter() && event->position().y() >= ruler_height() &&
            event->position().y() < header_height()) {
            marquee = QRectF(event->position(), event->position());
            marquee_modifiers = event->modifiers();
            return;
        }
        if (!graph && event->position().x() >= gutter() && event->position().y() < header_height()) {
            scrubbing = true;
            seek(playhead_time(*event));
            return;
        }
        if (!graph && event->position().y() >= header_height()) {
            const auto row = static_cast<int>((event->position().y() - header_height()) /
                                              TimelineLayout::row_height);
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
        else if (event->modifiers() == Qt::NoModifier)
            click_selection = {preview->id};
        if (preview)
            selected.insert(preview->id);
        selection_changed();
        seek(preview ? preview->time : playhead_time(*event));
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
            event_drag = playhead_time(*event);
        } else if (scrubbing) {
            seek(playhead_time(*event));
        } else if (group_drag) {
            group_drag->moving = !group_drag->select_only && (group_drag->moving ||
                std::abs(event->position().x() - group_drag->press_x) >= QApplication::startDragDistance());
            if (!group_drag->moving) return;
            unsnapped_drag = event->modifiers().testFlag(Qt::ShiftModifier) && !duplicate_drag;
            drag_delta = time(event->position().x()) - time(group_drag->press_x);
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
            seek(playhead_time(*event));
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
        if (std::exchange(open_key_settings, false) && !handle && (preview || (ripple && ripple->key)) &&
            (event->position() - press_point).manhattanLength() < QApplication::startDragDistance()) {
            const auto key = preview ? preview->id : *ripple->key;
            cancel_gesture();
            selected = {key};
            selection_changed();
            if (edit_selected) edit_selected();
            return;
        }
        if (const auto move = std::exchange(ripple, std::nullopt)) {
            drag_delta = 0;
            const auto position = event->position().x();
            const auto target = time(position);
            if (position == ripple_press_x) {
                if (const auto group = move->overview ? group_at(event->position()) : std::nullopt) {
                    selected = {group->keys.begin(), group->keys.end()};
                    seek(group->tick);
                    selection_changed();
                }
                update();
                return;
            }
            if (outside_clip(position)) reject_outside_clip(move->key, move->anchor, move->overview, false);
            else if (target != move->anchor && move_ripple)
                move_ripple(*move, target, event->modifiers().testFlag(Qt::ShiftModifier), cyclic_drag, selected);
            update();
            return;
        }
        if (std::exchange(event_pressed, false)) {
            const auto target = std::exchange(event_drag, std::nullopt);
            const bool open = std::exchange(open_event_settings, false);
            if (target && outside_clip(event->position().x())) reject_outside_clip(selected_event, *target, false, true);
            else if (target && selected_event && edit_event) edit_event(*selected_event, playhead_time(*event));
            else if (open && edit_selected) edit_selected();
            return;
        }
        if (std::exchange(scrubbing, false)) return;
        if (const auto group = std::exchange(group_drag, std::nullopt)) {
            const auto delta = std::exchange(drag_delta, 0);
            if (delta != 0) {
                if (outside_clip(event->position().x())) reject_outside_clip(group->key, group->tick, false, false);
                else {
                    AnimationKey key;
                    key.id = group->key;
                    key.time = group->tick + delta;
                    edit(std::move(key), selected, false, duplicate_drag, unsnapped_drag);
                }
            } else if (!group->moving) {
                finish_click(event->position());
            }
            update();
            return;
        }
        if (marquee) {
            marquee->setBottomRight(event->position());
            const auto bounds = marquee->normalized();
            scale_overview = !graph && marquee->top() >= ruler_height() && marquee->top() < header_height();
            if (scale_overview && bounds.width() < QApplication::startDragDistance()) {
                marquee.reset();
                seek(playhead_time(*event));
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
            else if (!graph) {
                for (std::size_t i = 0; i < lanes.size(); ++i)
                    select_track(*lanes[i].track, lane_center(i));
                for (const auto& row : bone_keys) {
                    if (!row.alone) continue;
                    const auto center = header_height() + row.row * TimelineLayout::row_height + TimelineLayout::row_height / 2;
                    for (const auto& [tick, keys] : row.keys)
                        if (area.contains(QPointF(x(tick), center)))
                            for (const auto key : keys) {
                                if (remove) selected.erase(key);
                                else selected.insert(key);
                            }
                }
            }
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
            } else {
                finish_click(event->position());
            }
        }
        update();
    }
    /// A plain click inside a larger selection leaves only the clicked keys selected. A drag keeps them all.
    void finish_click(QPointF at) {
        const auto keys = std::exchange(click_selection, {});
        if (keys.empty() || keys == selected ||
            (at - press_point).manhattanLength() >= QApplication::startDragDistance()) return;
        selected = keys;
        selection_changed();
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (graph || event->button() != Qt::LeftButton || event->modifiers() != Qt::NoModifier) return;
        // The second press can still start a drag, so settings open on release.
        mousePressEvent(event);
        open_key_settings = preview || (ripple && ripple->key);
        open_event_settings = event_pressed;
    }
    void cancel_gesture() {
        ripple.reset();
        group_drag.reset();
        open_key_settings = false;
        open_event_settings = false;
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
        const auto anchor = static_cast<double>(time(event->position().x())) / static_cast<double>(duration);
        const auto local = (event->position().x() - gutter()) / time_width();
        zoom = std::clamp(zoom * std::exp(event->angleDelta().y() / 600.0), 1.0, TimelineLayout::maximum_zoom);
        offset = std::clamp(anchor * zoom - local, 0.0, zoom - 1);
        if (time_view_changed) time_view_changed();
        update();
    }
};

/// The ruler and the summary row of a scrolled sheet. It covers the top of the visible part, and its own coordinates are
/// those of the sheet's header, so the sheet handles its pointer input without a conversion.
struct PinnedRuler final : QWidget {
    explicit PinnedRuler(AnimationCanvas& sheet) : QWidget(&sheet), sheet_(sheet) {
        setObjectName("dynamo.timeline.pinned_ruler");
        setAttribute(Qt::WA_OpaquePaintEvent);
        setFocusProxy(&sheet);
        hide();
    }
    void pin(int scrolled) {
        setGeometry(0, scrolled, sheet_.width(), sheet_.header_height());
        setVisible(scrolled > 0);
        raise();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setFont(sheet_.font());
        sheet_.paint(painter, rect());
    }
    void mousePressEvent(QMouseEvent* event) override { sheet_.mousePressEvent(event); }
    void mouseMoveEvent(QMouseEvent* event) override { sheet_.mouseMoveEvent(event); }
    void mouseReleaseEvent(QMouseEvent* event) override { sheet_.mouseReleaseEvent(event); }
    void mouseDoubleClickEvent(QMouseEvent* event) override { sheet_.mouseDoubleClickEvent(event); }
    void wheelEvent(QWheelEvent* event) override { sheet_.wheelEvent(event); }

private:
    AnimationCanvas& sheet_;
};

/// The channel list with its two control bars, which stay in view while the rows scroll.
struct ChannelPane final : QWidget {
    using QWidget::QWidget;
    QWidget* header{};
    int scrolled{};
    void pin(int value) {
        scrolled = value;
        if (!header) return;
        header->setGeometry(0, scrolled, width(), TimelineLayout::header_height);
        header->raise();
    }
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        pin(scrolled);
    }
};

} // namespace

struct AnimationPanel::State {
    AnimationPanel& panel;
    Viewport& viewport;
    input::ActionRegistry& actions;
    std::function<void()> mode_changing;
    std::function<void(bool)> mode_changed;
    std::function<void(const QString&)> clip_changed;
    std::function<void()> key_transform;
    QComboBox *clips{}, *channels{};
    QToolButton* auto_key_button{};
    QToolButton* key_button{};
    QToolButton* pending_button{};
    QToolButton* key_details{};
    /// Belongs to the panel until the Inspector takes it.
    QPointer<inspector::KeySection> key_section;
    QPointer<inspector::EventSection> event_section;
    QLineEdit* filter{};
    QComboBox* property_type{};
    QTreeWidget* hierarchy{};
    QCheckBox *selected_only{}, *animated_only{};
    std::set<ObjectId> collapsed;
    ChannelValueField* value_field{};
    /// The row value that is being typed, with the frame it belongs to.
    struct ValueEdit {
        ObjectId clip;
        std::pair<ObjectId, AnimationChannel> track;
        AnimationTick time;
        QString text;
    };
    std::optional<ValueEdit> value_edit;
    // Both canvases reference this clip-scoped selection, independent of object selection.
    std::set<std::uint64_t> selected_keys;
    using TrackId = std::pair<ObjectId, AnimationChannel>;
    std::set<TrackId> selected_tracks;
    /// X and Y groups that hide their rows, named by the X channel.
    std::set<TrackId> collapsed_pairs;
    std::set<TrackId> revealed_properties;
    std::set<TrackId> hidden_tracks;
    std::set<TrackId> visible_curves;
    double playback_speed = 1.0;
    bool playback_reverse = false;
    std::uint64_t viewport_session{};
    static TrackId track_id(const AnimationTrack& track) { return {track.target, track.channel}; }
    std::vector<ObjectId> inspected_selection;
    /// Every row of an object: its group, or its channels where the list has no groups. Rebuilt with the list.
    std::map<ObjectId, std::vector<QTreeWidgetItem*>> object_rows;
    /// The "Mesh points" rows with the tracks of all points of their mesh.
    struct ShapeRow { ObjectId mesh; std::vector<std::size_t> tracks; };
    std::map<const QTreeWidgetItem*, ShapeRow> shape_rows;
    /// The open clip that last scrolled to the selection. Empty outside Animate.
    ObjectId followed_clip{};
    QLabel* status{};
    std::array<TimelineNumber*, 5> time_fields{};
    QComboBox* clip_picker{};
    QToolButton* mode_state{};
    bool timing_shift{};
    bool sync_time_views{};
    std::optional<std::vector<ObjectId>> locked_channels;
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
    bool show_expanded_group_keys{};
    QPushButton* overview{};
    QAction* add_property_menu{};
    PropertyPicker* property_picker{};
    QPointer<SettingsBar> ghost_bar, mix_bar, reduce_bar;
#ifdef FOUNDATION_VIEWPORT_FORMAT
    /// Settings and project state that a reduction of the keys belongs to.
    struct ReduceContext {
        std::uint64_t session{};
        ObjectId clip;
        Revision revision{};
        std::set<std::uint64_t> keys;
        double limit{};
        friend bool operator==(const ReduceContext&, const ReduceContext&) = default;
    };
    ReduceContext reduce_context;
    ClipReducer reducer;
    QTimer* reduce_delay{};
    QDoubleSpinBox* reduce_limit{};
    QPushButton* reduce_apply{};
    /// The rig whose size the limit was made for.
    ObjectId reduce_rig;
#endif
    /// The open clip with fewer keys, while Reduce Keys shows it.
    std::shared_ptr<const CompiledAnimation> reduced;
    InlinePrompt* prompt{};
    /// The project and clip that the open prompt belongs to.
    std::pair<std::uint64_t, ObjectId> prompt_context;
    /// The last refusal, for the prompt that caused it.
    QString refusal;
    /// The notices that a redraw found last, so that each one is announced once.
    QString told_dropped, told_audio_error;
    /// The clips that the mix preview offers, and the state they belong to.
    std::vector<std::shared_ptr<const CompiledAnimation>> mix_choices;
    std::tuple<std::uint64_t, Revision, ObjectId> mix_context;
    /// The rows of the property list. An empty track gets no first key.
    std::vector<std::pair<ObjectId, AnimationChannel>> picker_properties;
    bool picker_adds_empty_track{};
    QMenu* key_visibility_menu{};
    QMenu* key_display_menu{};
    QMenu* curve_visibility_menu{};
    QAction* key_display_group{};
    QAction* speed_option{};
    QDockWidget* animations_panel{};
    std::vector<QAction*> key_toolbar_actions;
    QToolButton* repeat_button{};
    /// Footer buttons that light up for the interpolation of the selected keys.
    std::vector<std::pair<Interpolation, QAction*>> curve_actions;
    AnimationCanvas *timeline{}, *curve{};
    QScrollArea* dope_scroll{};
    QWidget* graph_page{};
    bool graph_channels{};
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
    /// The last clip with an unkeyed pose in it, for the motion path.
    struct {
        std::shared_ptr<const CompiledAnimation> base;
        AnimationTick time{};
        decltype(pending) values;
        std::shared_ptr<const CompiledAnimation> clip;
    } posed_preview;
    AnimationTick pending_time{};
    /// The unkeyed state before one change, and the position in the project history at that moment.
    struct PoseStep {
        decltype(pending) values;
        std::vector<ViewportScene::PosedBone> bones;
        std::uint64_t project_edits{};
        /// The project edit below this step added the points that it moves.
        bool added_points{};
    };
    /// A row value that follows the pointer. It becomes one change when the button is released.
    struct ValueDrag {
        ObjectId clip;
        std::pair<ObjectId, AnimationChannel> track;
        AnimationTick time;
        double start;
        bool changed{};
        std::vector<PoseStep> redo{};
    };
    std::optional<ValueDrag> value_drag;
    static constexpr std::size_t pose_step_limit = 256;
    std::vector<PoseStep> pose_undo, pose_redo;
    /// The unkeyed pose that a move of the playhead or a change of the clip dropped. Undo returns to it, after it took
    /// back the project edits that were made since.
    struct DroppedPose {
        ObjectId clip;
        std::uint64_t session{};
        std::uint64_t project_edits{};
        AnimationTick time{};
        decltype(pending) values;
        std::vector<ViewportScene::PosedBone> bones;
        std::vector<PoseStep> steps;
    };
    std::optional<DroppedPose> dropped_pose;
    struct HeldView {
        AnimationPanel::View view;
        std::optional<DroppedPose> pose;
        /// The pose was on screen, not only kept for Undo.
        bool shown{};
    };
    std::optional<HeldView> held_view;
    /// The clips that were open before, the latest last.
    std::vector<ObjectId> visited_clips;
    /// The open clip that left the project. It opens again when Undo or Redo brings it back.
    ObjectId removed_clip;
    /// Normal sessions keep Auto Key for the next start.
    bool remembers_auto_key{};
    std::vector<ViewportScene::PosedBone> posed_bones;
    /// Redo ends when the project changes in another way than through its history.
    Revision pose_redo_revision{};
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
            !viewport.previewed_character() && !mixing() && !reducing();
    }

    void copy_bone_pose() {
        if (!master_clip_context()) {
            tell("Pause on a master rig clip to copy a bone pose.");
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
            tell("Select bones in the active rig to copy their channel pose.");
            return;
        }
        clipboard = std::move(pose);
        clipboard_pose = true;
        clipboard_ffd_sources.clear();
        clipboard_rig = data->rig;
        clipboard_session = viewport.project_session();
        clipboard_rig_revision = viewport.document().rig_revision(clipboard_rig);
        tell("Copied selected bone channel pose.");
    }

    std::optional<std::map<ObjectId, ObjectId>> confirm_bone_transfer() {
        const auto reject = [this] {
            tell("Transfer requires matching unique bone paths, bind transforms and bone channels.");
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
    /// Setup shows the clip without editing it. Only the Weights tab offers this.
    bool shows_clip() const { return animating() || setup_preview; }
    void begin_setup_preview() {
        if (setup_preview || animating() || !preview_offered || !compiled) return;
        setup_preview = true;
        viewport.preview_clip_in_setup(true);
        if (playback.time() == compiled->clip().duration) playback.seek(0);
        draw();
    }
    void end_setup_preview() {
        if (!setup_preview) return;
        playback.pause();
        timer.stop();
        stop_audio();
        setup_preview = false;
        viewport.preview_clip_in_setup(false);
        draw();
    }
    bool setup_preview{}, preview_offered{};
    std::function<void(AnimationPanel::SetupPreview)> setup_preview_changed;
    static constexpr int notice_ms = 4500;
    void reject_timing(const QString& message) {
        refusal = message;
        tell(message);
    }
    /// Shows the result of a command in the status bar. The panel has no line of its own for it.
    void tell(const QString& message) {
        status->setText(message);
        announce(message);
    }
    void announce(const QString& message) {
        if (auto* window = qobject_cast<QMainWindow*>(panel.window()))
        {
            // The viewport reports its metrics here too. Keep a refusal readable for its full time.
            window->statusBar()->setProperty("dynamo.noticeUntil", QDateTime::currentMSecsSinceEpoch() + notice_ms);
            window->statusBar()->showMessage(message, notice_ms);
        }
    }
    /// Asks in the panel instead of a window. The commit returns the problem, or an empty text.
    void ask(InlinePrompt::Request request) {
        prompt_context = {viewport.project_session(), id};
        prompt->open(std::move(request));
    }
    /// Runs a change and returns why it was refused, or an empty text.
    QString refused(const std::function<void()>& change) {
        refusal.clear();
        change();
        return std::exchange(refusal, {});
    }
    /// Focuses a number of the header, or asks for it when the header has no room for it.
    void edit_time_field(std::size_t field, const QString& label, const QString& note) {
        if (!animating() || !data) return;
        auto* number = time_fields[field];
        if (number->isVisible()) {
            number->setFocus(Qt::OtherFocusReason);
            number->selectAll();
            return;
        }
        ask({label, number->text(), note, {}, "Apply", [this, field](const QString& text, int) {
            return refused([&] { apply_time_field(field, text); });
        }});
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
            tell(QString::fromStdString(result.error().detail));
            return false;
        }
        panel.refresh();
        return true;
    }
    void import_audio() {
        if (!master_clip_context()) return;
        if (viewport.project_path().isEmpty()) {
            tell("Save the project before importing audio");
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
        if (!set_audio_reference(path, 0)) tell("Audio import failed: choose a readable PCM WAV inside the project directory");
    }
    void offset_audio() {
        if (!master_clip_context() || !data) return;
        const auto record = viewport.document().object(id);
        if (!record || !record->asset) return;
        ask({"Audio start", QString::number(static_cast<double>(data->audio_offset) / animation_ticks_per_second, 'g', 10),
             "Seconds from the start of the clip. A negative time skips the start of the sound.", {}, "Apply",
             [this](const QString& text, int) -> QString {
                 const auto seconds = parse_number(text);
                 if (!seconds || std::abs(*seconds) > 86400) return "Enter a time from -86400 to 86400 seconds.";
                 if (!master_clip_context()) return "Pause on a clip of this project first.";
                 auto changed = *data;
                 changed.audio_offset = static_cast<AnimationTick>(std::llround(*seconds * animation_ticks_per_second));
                 if (changed.audio_offset == data->audio_offset) return {};
                 return refused([&] { edit(UpdateRig{id, std::move(changed)}); });
             }});
    }
    void export_audio() {
        if (!audio || !data) return;
        const auto bytes = encode_timeline_wav(*audio, data->audio_offset, data->duration);
        if (!bytes) {
            tell(QString::fromStdString(bytes.error().detail));
            return;
        }
        const auto path = QFileDialog::getSaveFileName(&panel, "Export Timeline Audio", {}, "PCM WAV (*.wav)");
        if (path.isEmpty()) return;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(reinterpret_cast<const char*>(bytes->data()),
            static_cast<qint64>(bytes->size())) != static_cast<qint64>(bytes->size()) || !file.commit())
            tell("Audio export failed");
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
        label_speed();
        tell(QStringLiteral("Playback speed %1×").arg(bounded, 0, 'g', 3));
    }
    void label_speed() {
        if (speed_option) speed_option->setText(QStringLiteral("Playback Speed… (%1×)").arg(QLocale().toString(playback_speed, 'g', 3)));
    }
    void load_preferences() {
        QSettings settings("DynaMo", "DynaMo");
        playback_speed = std::clamp(settings.value("playback/v1/speed", 1.0).toDouble(), 0.05, 8.0);
        label_speed();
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
    void refresh_key_details() {
        key_section->set(selected_keys.empty() ? std::nullopt : key_view());
        event_section->set(event_view());
        QString details;
        if (animating() && data && selected_keys.size() == 1) {
            for (const auto& row : data->tracks) {
                const auto it = std::ranges::find(row.keys, *selected_keys.begin(), &AnimationKey::id);
                if (it == row.keys.end()) continue;
                const auto* number = std::get_if<double>(&it->value);
                details = QStringLiteral("Key frame %1   Value %2   %3")
                    .arg(static_cast<double>(it->time) * data->frames_per_second / animation_ticks_per_second, 0, 'g', 7)
                    .arg(number ? QString::number(*number * display_factor(row.channel), 'g', 7) + (shows_degrees(row.channel) ? QStringLiteral("°") : QString{}) : QString::fromStdString(std::get<std::string>(it->value)))
                    .arg(it->interpolation == Interpolation::bezier ? "Bézier" :
                         it->interpolation == Interpolation::linear ? "Linear" : "Stepped");
                break;
            }
        } else if (animating() && selected_keys.size() > 1) {
            details = QStringLiteral("%1 keys · Interpolation…").arg(selected_keys.size());
        }
        std::optional<Interpolation> shared;
        bool mixed = false;
        if (animating() && data && !selected_keys.empty())
            for (const auto& row : data->tracks)
                for (const auto& key : row.keys) {
                    if (!selected_keys.contains(key.id)) continue;
                    mixed |= shared && *shared != key.interpolation;
                    shared = key.interpolation;
                }
        for (const auto& [kind, item] : curve_actions) item->setChecked(!mixed && shared == kind);
        key_details->setVisible(!details.isEmpty());
        key_details->setToolTip(details);
        key_details->setText(key_details->fontMetrics().horizontalAdvance(details) + 18 > key_details->width() ? "Edit…" : details);
        if (!data) {
            curve->setAccessibleDescription(timeline->accessibleDescription());
            return;
        }
        const auto selection = details.isEmpty() ? QStringLiteral("No keys selected") : details;
        const auto context = channels->currentText() + ". " + selection;
        timeline->setAccessibleDescription("Dopesheet. " + context);
        curve->setAccessibleDescription("Graph. " + context);
        key_details->setAccessibleName("Edit selected keys. " + context);
    }

    void discard_pending() {
        pending.clear();
        pose_undo.clear();
        pose_redo.clear();
        posed_bones.clear();
        dropped_pose.reset();
    }
    /// The playhead or the clip leaves the unkeyed pose. It is set aside, so that Undo can return to it.
    void drop_pending() {
        auto kept = std::move(dropped_pose);
        if (!pending.empty())
            kept = DroppedPose{id, viewport.project_session(), viewport.document().history_usage().position, pending_time, pending,
                               posed_bones, pose_undo};
        discard_pending();
        dropped_pose = std::move(kept);
    }
    [[nodiscard]] bool can_restore_pose() const {
        return dropped_pose && pending.empty() && pose_undo.empty() && animating() && data &&
            std::ranges::contains(ids, dropped_pose->clip) && dropped_pose->session == viewport.project_session() &&
            viewport.document().history_usage().position <= dropped_pose->project_edits;
    }
    void restore_pose() {
        auto pose = std::move(*dropped_pose);
        dropped_pose.reset();
        pause_playback();
        open_clip(pose.clip);
        seek(pose.time);
        draw();
        pending = std::move(pose.values);
        posed_bones = std::move(pose.bones);
        pose_undo = std::move(pose.steps);
        pending_time = playback.time();
        viewport.restore_animation_pose(posed_bones);
        draw();
    }
    /// A project edit compiles the clip anew, which clears the bones that the viewport shows over it. The pending values
    /// stay, so they are drawn again.
    void show_pending_bones() {
        if (pending.empty() || !animating() || !viewport.animation_pose().empty()) return;
        std::set<ObjectId> bones;
        for (const auto& [channel, value] : pending)
            if (channel.second <= AnimationChannel::shear_y) bones.insert(channel.first);
        for (const auto bone : bones) static_cast<void>(pose_channels(bone));
    }
    /// Undo in Setup can go below a pose. Later edits are newer than the pose then, so Undo takes them back first.
    void follow_history_down() {
        const auto position = viewport.document().history_usage().position;
        if (dropped_pose) dropped_pose->project_edits = std::min(dropped_pose->project_edits, position);
        for (auto& step : pose_undo) step.project_edits = std::min(step.project_edits, position);
    }
    void open_clip(ObjectId clip) {
        if (const auto found = std::ranges::find(ids, clip); found != ids.end())
            clips->setCurrentIndex(static_cast<int>(found - ids.begin()));
    }
    /// Keys every bone turn, the position of root bones and every channel of the clip.
    void key_whole_pose() {
        if (!animating() || !data) return;
        pause_playback();
        const auto& project = viewport.document();
        std::set<TrackId> channels_to_key;
        std::vector<ObjectId> open{data->rig};
        while (!open.empty()) {
            const auto parent = open.back();
            open.pop_back();
            for (const auto child : project.children(parent)) {
                open.push_back(child);
                const auto record = project.object(child);
                if (!record || !std::holds_alternative<BoneDefinition>(record->rig)) continue;
                channels_to_key.emplace(child, AnimationChannel::rotation);
                if (parent == data->rig) {
                    channels_to_key.emplace(child, AnimationChannel::translation_x);
                    channels_to_key.emplace(child, AnimationChannel::translation_y);
                }
            }
        }
        for (const auto& track : data->tracks)
            if (track.channel != AnimationChannel::physics_reset) channels_to_key.insert(track_id(track));
        if (pending_time == playback.time())
            for (const auto& [channel, value] : pending) channels_to_key.insert(channel);
        const std::vector<TrackId> list(channels_to_key.begin(), channels_to_key.end());
        const auto before = project.revision();
        if (panel.key_channels(list) && project.revision() != before)
            tell(QStringLiteral("Keyed the whole pose at frame %1.")
                .arg(frame_text(static_cast<double>(playback.time()) * data->frames_per_second / animation_ticks_per_second)));
        else if (project.revision() == before) reject_timing("The whole pose has keys at this frame already.");
    }
    /// Call before a change of `pending`.
    void begin_pose_step() {
        if (pending_time != playback.time()) drop_pending();
        pending_time = playback.time();
        pose_redo.clear();
        if (pose_undo.size() == pose_step_limit) pose_undo.erase(pose_undo.begin());
        pose_undo.push_back({pending, posed_bones, viewport.document().history_usage().position});
    }
    /// These channels have keys now, so no earlier unkeyed value may return.
    void forget_pending(const auto& keyed) {
        for (const auto& channel : keyed) {
            pending.erase(channel);
            for (auto& step : pose_undo) step.values.erase(channel);
        }
        pose_redo.clear();
        posed_bones.clear();
        for (auto& step : pose_undo) step.bones.clear();
        for (std::size_t i = pose_undo.size(); i-- > 0;)
            if (pose_undo[i].values == (i + 1 < pose_undo.size() ? pose_undo[i + 1].values : pending))
                pose_undo.erase(pose_undo.begin() + static_cast<std::ptrdiff_t>(i));
    }
    /// The visible rows that stand for an object. A row inside a folded group is shown by that group. Artwork and slots
    /// without a row are shown by the slot or bone that carries them.
    [[nodiscard]] std::vector<QTreeWidgetItem*> rows_of(ObjectId object) const {
        std::vector<QTreeWidgetItem*> rows;
        for (auto record = viewport.document().object(object); record; record = viewport.document().object(record->parent)) {
            auto found = object_rows.find(record->id);
            if (const auto* attachment = std::get_if<MeshAttachmentDefinition>(&record->rig); attachment && found == object_rows.end())
                found = object_rows.find(attachment->mesh);
            if (found != object_rows.end()) rows = found->second;
            for (auto*& row : rows)
                for (auto* parent = row->parent(); parent; parent = parent->parent())
                    if (!parent->isExpanded()) row = parent;
            const auto carrier = viewport.document().object(record->parent);
            const bool carried = std::holds_alternative<SlotDefinition>(record->rig) ||
                (carrier && std::holds_alternative<SlotDefinition>(carrier->rig));
            if (!rows.empty() || !carried) break;
        }
        return rows;
    }
    /// Marks the rows of the selected objects in the list and beside their keys.
    void mark_selection() {
        std::set<const QTreeWidgetItem*> marked;
        for (const auto object : viewport.selected_objects())
            for (const auto* row : rows_of(object)) marked.insert(row);
        std::vector<int> rows;
        int index = 0;
        for (auto* item = hierarchy->topLevelItem(0); item && !marked.empty(); item = hierarchy->itemBelow(item), ++index)
            if (marked.contains(item)) rows.push_back(index);
        auto& tree = static_cast<DopesheetChannels&>(*hierarchy);
        if (rows == timeline->selection_rows && rows == tree.selection_rows) return;
        tree.selection_rows = rows;
        timeline->selection_rows = std::move(rows);
        hierarchy->viewport()->update();
        timeline->update();
    }
    /// Scrolls the Dopesheet until the rows between two list positions are below the pinned bars.
    void scroll_to(int top, int bottom) {
        auto* bar = dope_scroll->verticalScrollBar();
        const int room = dope_scroll->viewport()->height() - TimelineLayout::header_height;
        // The first row matters most when they do not all fit.
        const int hidden = std::max(0, bottom - std::max(room, TimelineLayout::row_height));
        // Whole rows, so no half row stays below the pinned bars.
        const int lowest = (hidden + TimelineLayout::row_height - 1) / TimelineLayout::row_height * TimelineLayout::row_height;
        if (top < bar->value() || lowest > top) bar->setValue(top);
        else if (bar->value() < lowest) bar->setValue(lowest);
    }
    /// Brings the row of the selected object and its own channels into view.
    void show_selection() {
        if (!animating() || locked_channels) return;
        const auto rows = rows_of(viewport.selected_object());
        if (rows.empty()) return;
        auto* last = rows.back();
        if (graph_channels) {
            hierarchy->scrollToItem(last);
            return hierarchy->scrollToItem(rows.front());
        }
        const auto object = [](const QTreeWidgetItem& item) { return item.data(0, Qt::UserRole).isValid(); };
        for (auto* below = hierarchy->itemBelow(last); below && !object(*below) && below->parent(); below = hierarchy->itemBelow(below))
            last = below;
        scroll_to(hierarchy->visualItemRect(rows.front()).top(), hierarchy->visualItemRect(last).bottom() + 1);
    }
    /// Shows the selection once the list of a newly opened clip or page has its size.
    void show_selection_later() {
        QTimer::singleShot(0, hierarchy, [this] { show_selection(); });
    }
    void draw() {
        if (const auto clip = animating() ? id : ObjectId{}; std::exchange(followed_clip, clip) != clip && clip)
            show_selection_later();
        refresh_add_property();
        if (pending_time != playback.time())
            drop_pending();
        std::vector<AnimationPreviewValue> deformation_preview;
        for (const auto& [target, value] : pending)
            if (target.second >= AnimationChannel::tint_r) {
                if (const auto* number = std::get_if<double>(&value))
                    deformation_preview.push_back({target.first, target.second, *number});
                else deformation_preview.push_back({target.first, target.second, 0, std::get<std::string>(value)});
            }
        sync_reduction();
        viewport.animate_clip(shows_clip() ? reduced ? reduced : compiled : nullptr, playback.time(), deformation_preview);
        show_pending_bones();
        if (setup_preview && !compiled) {
            setup_preview = false;
            viewport.preview_clip_in_setup(false);
        }
        if (animating() && incoming && transition_ticks > 0)
            viewport.blend_clip(incoming, incoming_clock.time(),
                                static_cast<double>(transition_progress) /
                                    static_cast<double>(transition_ticks));
        show_mix();
        if (prompt && prompt_context != std::pair{viewport.project_session(), id}) prompt->close_prompt();
        if (ghost_bar && !animating()) ghost_bar->close_bar();
        refresh_time_fields();
        refresh_mode_state();
        if (clip_picker) {
            const QSignalBlocker block(clip_picker);
            clip_picker->setCurrentIndex(clips->currentIndex());
            clip_picker->setToolTip(clips->currentText());
        }
        if (clip_changed) clip_changed(clips->currentText());
        if (setup_preview_changed)
            setup_preview_changed({preview_offered, compiled != nullptr, setup_preview, setup_preview && timer.isActive(), looping,
                data ? static_cast<int>(playback.time() * data->frames_per_second / animation_ticks_per_second) : 0});
        if (overview) {
            const auto clip = viewport.document().object(id);
            const auto name = clip ? QString::fromStdString(clip->name) : QString{};
            overview->setToolTip(name.isEmpty() ? QString{} : QStringLiteral("Select %1 in the Hierarchy").arg(name));
            overview->setEnabled(data.has_value());
        }
        if (offset_gesture && (offset_gesture->selection != selected_keys || offset_gesture->clip != id ||
                               offset_gesture->revision != viewport.document().revision()))
            offset_gesture.reset();
        for (auto* item : key_toolbar_actions) item->setEnabled(animating() && !selected_keys.empty());
        status->setText(
            (animating() ? QStringLiteral("Animate") : QStringLiteral("Setup")) +
            QStringLiteral("   Frame %1   ·   %2 s")
                .arg(static_cast<double>(playback.time()) * (data ? data->frames_per_second : 0) /
                         animation_ticks_per_second, 0, 'f', 2)
                .arg(static_cast<double>(playback.time()) / animation_ticks_per_second, 0, 'f', 3) +
            (auto_key ? QStringLiteral("   Auto Key") : QString{}) +
            (pending.empty() ? QString{} : QStringLiteral("   Unkeyed edits")));
        QString dropped;
        if (can_restore_pose() && !timer.isActive())
            dropped = QStringLiteral("The unkeyed pose at frame %1%2 was dropped. Undo returns to it.")
                .arg(frame_text(static_cast<double>(dropped_pose->time) * data->frames_per_second /
                                animation_ticks_per_second),
                     dropped_pose->clip == id ? QString{}
                                              : " of " + QString::fromStdString(viewport.document().object(dropped_pose->clip)->name));
        if (!dropped.isEmpty()) status->setText(dropped + QStringLiteral("   ") + status->text());
        if (animating() && !event_notice.isEmpty())
            status->setText(status->text() + QStringLiteral("   ") + event_notice);
        if (!audio_error.isEmpty()) status->setText(status->text() + "   " + audio_error);
        // A redraw repeats these. The user is told once.
        for (const auto& [notice, told] : {std::pair{&dropped, &told_dropped}, std::pair{&audio_error, &told_audio_error}}) {
            if (*notice == *told) continue;
            *told = *notice;
            if (!notice->isEmpty()) announce(*notice);
        }
        show_ffd_key_scope();
        timeline->markers = data ? std::span<const AnimationEvent>(data->events) : std::span<const AnimationEvent>{};
        const auto* track = active_track();
        for (auto* canvas : {timeline, curve}) {
            canvas->track = track;
            canvas->duration = data ? std::max<AnimationTick>(1, data->duration) : 1;
            canvas->playhead = playback.time();
            canvas->loop_range = data && data->loop != std::pair<AnimationTick, AnimationTick>{0, data->duration}
                ? data->loop : std::nullopt;
            canvas->ruler_fps = data ? data->frames_per_second : 0;
            canvas->update();
        }
        refresh_key_details();
        hierarchy->viewport()->update();
        auto_key_button->setEnabled(animating());
        key_button->setEnabled(animating() && data.has_value());
        auto_key_button->setChecked(auto_key);
        auto_key_button->setText(auto_key ? "Auto Key On" : "Auto Key Off");
        pending_button->setVisible(animating() && !pending.empty());
        pending_button->setText(QStringLiteral("%1 unkeyed").arg(pending.size()));
        curve->active_channel = channels->currentText();
        double low = std::numeric_limits<double>::max(), high = std::numeric_limits<double>::lowest();
        curve->lanes.clear();
        const auto include_range = [&](const AnimationTrack& row) {
            if (hidden_tracks.contains(track_id(row))) return;
            const auto factor = display_factor(row.channel);
            const auto include = [&](double value) {
                if (!(std::abs(value) < 1e20)) return;
                low = std::min(low, value * factor);
                high = std::max(high, value * factor);
            };
            for (std::size_t i = 0; i < row.keys.size(); ++i) {
                const auto& key = row.keys[i];
                const auto* numeric = std::get_if<double>(&key.value);
                if (!numeric) continue;
                include(*numeric);
                if (key.interpolation != Interpolation::bezier || i + 1 == row.keys.size()) continue;
                // A curve stays between its keys and handles, so an overshoot is in view too.
                if (const auto* next = std::get_if<double>(&row.keys[i + 1].value))
                    for (const auto handle : {key.handles[1], key.handles[3]})
                        include(*numeric + (*next - *numeric) * handle);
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
        // The value axis fits the visible curves. A flat curve keeps some room around it.
        if (low > high) low = -1, high = 1;
        const auto span = high - low;
        const auto room = span > std::max(1e-6, std::abs(high) * 1e-6) ? span * 0.08 : std::max(0.1, std::abs(high) * 0.1);
        curve->low = low - room;
        curve->high = high + room;
    }
    /// Objects of the selected object rows, in the order of the list.
    [[nodiscard]] std::vector<ObjectId> selected_row_objects() const {
        std::vector<ObjectId> objects;
        for (auto* item = hierarchy->topLevelItem(0); item; item = hierarchy->itemBelow(item))
            if (const ObjectId object{item->data(0, Qt::UserRole).toULongLong(), item->data(0, Qt::UserRole + 1).toULongLong()};
                object && item->isSelected() && viewport.document().object(object))
                objects.push_back(object);
        return objects;
    }
    [[nodiscard]] int channel_index() const {
        return channels->currentIndex() < 0 ? -1 : channels->currentData().toInt();
    }
    [[nodiscard]] bool rows_editable() const { return animating() && data && compiled && !incoming; }
    [[nodiscard]] std::vector<const AnimationTrack*> row_tracks(const QTreeWidgetItem& item) const {
        std::vector<const AnimationTrack*> tracks;
        if (!data) return tracks;
        for (const int role : {ChannelRole::track, ChannelRole::pair_x, ChannelRole::pair_y})
            if (const auto index = item.data(0, role); index.isValid() && index.toUInt() < data->tracks.size())
                tracks.push_back(&data->tracks[index.toUInt()]);
        if (const auto shape = shape_rows.find(&item); shape != shape_rows.end())
            for (const auto index : shape->second.tracks)
                if (index < data->tracks.size()) tracks.push_back(&data->tracks[index]);
        return tracks;
    }
    [[nodiscard]] bool unkeyed_here(const TrackId& channel) const {
        return pending_time == playback.time() && pending.contains(channel);
    }
    /// The stored number of a channel at the playhead, including an unkeyed change. Empty for image changes.
    [[nodiscard]] std::optional<double> channel_number(const TrackId& channel) const {
        if (!data || channel.second == AnimationChannel::attachment) return {};
        if (unkeyed_here(channel))
            if (const auto* number = std::get_if<double>(&pending.at(channel))) return *number;
        const auto track = std::ranges::find_if(data->tracks, [&](const auto& row) { return track_id(row) == channel; });
        if (track != data->tracks.end())
            if (const auto number = sample_animation_number(*track, playback.time())) return number;
        // Before the first key the clip shows the setup.
        const auto record = viewport.document().object(channel.first);
        if (!record || !animation_target_matches(channel.second, record->rig)) return {};
        const auto key = sample_key({channel.first, channel.second, {}}, *record, 1);
        const auto* number = std::get_if<double>(&key.value);
        return number ? std::optional(*number) : std::nullopt;
    }
    static bool whole_numbers(AnimationChannel channel) {
        using enum AnimationChannel;
        return channel == draw_order || channel == ik_bend || channel == sequence_index || channel == sequence_mode ||
            channel == physics_reset;
    }
    static QString channel_text(AnimationChannel channel, double number, bool exact = false) {
        auto locale = QLocale();
        locale.setNumberOptions(QLocale::OmitGroupSeparator);
        const auto shown = number * display_factor(channel);
        if (exact) {
            const auto rounded = std::round(shown * 1e6) / 1e6;
            return locale.toString(rounded == 0 ? 0.0 : rounded, 'f', QLocale::FloatingPointShortest);
        }
        const int decimals = whole_numbers(channel) ? 0 : channel <= AnimationChannel::rotation ? 1 : 2;
        const auto step = std::pow(10.0, decimals);
        const auto rounded = std::round(shown * step) / step;
        return locale.toString(rounded == 0 ? 0.0 : rounded, 'f', decimals) +
            (shows_degrees(channel) ? QStringLiteral("°") : QString{});
    }
    [[nodiscard]] ChannelRowState row_state(const QTreeWidgetItem& item) const {
        const auto tracks = row_tracks(item);
        ChannelRowState state;
        if (tracks.empty()) return state;
        state.controls = true;
        state.enabled = rows_editable();
        if (tracks.size() == 1)
            if (const auto number = channel_number(track_id(*tracks.front())))
                state.value = channel_text(tracks.front()->channel, *number);
        using Key = ChannelRowState::Key;
        const auto keyed = std::ranges::count_if(tracks, [&](const auto* track) {
            return std::ranges::binary_search(track->keys, playback.time(), {}, &AnimationKey::time);
        });
        if (std::ranges::any_of(tracks, [&](const auto* track) { return unkeyed_here(track_id(*track)); }))
            state.key = Key::changed;
        else if (keyed != 0) state.key = static_cast<std::size_t>(keyed) == tracks.size() ? Key::all : Key::some;
        return state;
    }
    /// Adds the missing keys of a row at the playhead, or removes them when every channel has one.
    void toggle_row_key(const QTreeWidgetItem& item) {
        if (!rows_editable()) return;
        if (timer.isActive()) pause_playback();
        const bool remove = row_state(item).key == ChannelRowState::Key::all;
        std::vector<TrackId> targets;
        EditAnimationKeys edits{id, {}};
        for (const auto* track : row_tracks(item)) {
            targets.push_back(track_id(*track));
            if (!remove) continue;
            const auto key = std::ranges::find(track->keys, playback.time(), &AnimationKey::time);
            edits.edits.push_back({track->target, track->channel, key->id, {}});
        }
        if (targets.empty()) return;
        if (remove) edit(std::move(edits));
        else static_cast<void>(panel.key_channels(targets));
    }
    /// Checks the range of a channel value.
    [[nodiscard]] ProjectResult<void> check_number(const TrackId& channel, double number) const {
        AnimationDefinition probe{data->rig, data->duration, data->frames_per_second};
        probe.tracks.push_back({channel.first, channel.second, {{1, 0, number, Interpolation::stepped}}});
        return validate_animation(probe);
    }
    /// Shows the bone with the channel values at the playhead, including unkeyed ones.
    bool pose_channels(ObjectId bone) {
        ViewportScene::BoneChannels values{};
        for (std::size_t i = 0; i < values.size(); ++i)
            values[i] = channel_number({bone, static_cast<AnimationChannel>(i)}).value_or(0);
        if (!viewport.pose_clip_bone(bone, values)) return false;
        posed_bones = viewport.animation_pose();
        return true;
    }
    /// Shown change of the value for one pixel. Transform and position rows match the Inspector labels.
    static double drag_rate(AnimationChannel channel) {
        using enum AnimationChannel;
        if (whole_numbers(channel)) return 0.1;
        switch (channel) {
        case translation_x: case translation_y: case rotation: case constraint_x: case constraint_y: case ffd_x: case ffd_y:
        case warp_point_x: case warp_point_y: case physics_force_x: case physics_force_y: return 1;
        case sequence_rate: return 0.1;
        default: return 0.01;
        }
    }
    bool begin_value_drag(const TrackId& channel) {
        finish_value_edit(true);
        if (!rows_editable()) return false;
        if (timer.isActive()) pause_playback();
        const auto number = channel_number(channel);
        if (!number) return false;
        value_drag = ValueDrag{id, channel, playback.time(), *number};
        return true;
    }
    bool move_value_drag(double distance) {
        if (!value_drag || !rows_editable() || id != value_drag->clip || playback.time() != value_drag->time) return false;
        const auto& channel = value_drag->track;
        auto shown = distance * drag_rate(channel.second);
        if (whole_numbers(channel.second)) shown = std::trunc(shown);
        auto number = value_drag->start + shown / display_factor(channel.second);
        // Outside the range the value stays at the limit it passed.
        if (!check_number(channel, number)) {
            if (!check_number(channel, value_drag->start) || whole_numbers(channel.second)) return true;
            double inside = value_drag->start, outside = number;
            for (int step = 0; step < 60; ++step) {
                const auto middle = std::midpoint(inside, outside);
                (check_number(channel, middle) ? inside : outside) = middle;
            }
            number = inside;
        }
        if (channel_number(channel) == number) return true;
        if (!value_drag->changed) {
            value_drag->redo = pose_redo;
            begin_pose_step();
            value_drag->changed = true;
        }
        const auto before = pending;
        pending.insert_or_assign(channel, number);
        if (channel.second <= AnimationChannel::shear_y && !pose_channels(channel.first)) pending = before;
        draw();
        return true;
    }
    void finish_value_drag(bool commit, bool redraw = true) {
        const auto drag = std::exchange(value_drag, {});
        if (!drag || !drag->changed || pose_undo.empty() || pending_time != drag->time || id != drag->clip) return;
        const auto number = channel_number(drag->track);
        if (commit && number && *number != drag->start) {
            const std::array only{AnimationPreviewValue{drag->track.first, drag->track.second, *number}};
            const bool bone = drag->track.second <= AnimationChannel::shear_y;
            if (!auto_key || key_pending(bone ? std::span<const AnimationPreviewValue>{} : only)) return draw();
        }
        pending = std::move(pose_undo.back().values);
        posed_bones = std::move(pose_undo.back().bones);
        pose_undo.pop_back();
        pose_redo = drag->redo;
        viewport.restore_animation_pose(posed_bones);
        if (redraw) draw();
    }
    /// Changes one channel at the playhead. Auto Key keys it, otherwise it stays an unkeyed change.
    void set_channel_number(const TrackId& channel, double number) {
        if (!rows_editable() || channel_number(channel) == number) return;
        if (const auto valid = check_number(channel, number); !valid)
            return reject_timing(QString::fromStdString(valid.error().detail));
        if (channel.second > AnimationChannel::shear_y) {
            const std::array values{AnimationPreviewValue{channel.first, channel.second, number}};
            return panel.stage_inspector_values(values, true);
        }
        begin_pose_step();
        pending.insert_or_assign(channel, number);
        if (!pose_channels(channel.first)) {
            pending = std::move(pose_undo.back().values);
            pose_undo.pop_back();
            draw();
            return reject_timing(QStringLiteral("This bone cannot be posed in the open clip."));
        }
        if (auto_key) key_pending();
        else draw();
    }
    [[nodiscard]] QTreeWidgetItem* track_row(const TrackId& channel) const {
        for (auto* item = hierarchy->topLevelItem(0); item; item = hierarchy->itemBelow(item))
            if (item->data(0, ChannelRole::track).isValid() && track_id(*row_tracks(*item).front()) == channel) return item;
        return nullptr;
    }
    void begin_value_edit(const TrackId& channel) {
        if (!rows_editable()) return;
        if (timer.isActive()) pause_playback();
        const auto number = channel_number(channel);
        auto* item = track_row(channel);
        if (!number || !item) return;
        hierarchy->scrollToItem(item);
        const auto rect = static_cast<const DopesheetChannels*>(hierarchy)->value_rect(hierarchy->visualItemRect(item));
        if (rect.isEmpty()) return;
        value_edit = ValueEdit{id, channel, playback.time(), channel_text(channel.second, *number, true)};
        value_field->setText(value_edit->text);
        value_field->setAccessibleName(item->toolTip(0));
        value_field->setGeometry(rect);
        value_field->show();
        value_field->selectAll();
        value_field->setFocus(Qt::OtherFocusReason);
    }
    void finish_value_edit(bool accept, int step = 0) {
        if (!value_edit) return;
        const auto edited = *std::exchange(value_edit, {});
        const auto text = value_field->text();
        const bool focused = value_field->hasFocus();
        value_field->hide();
        if (focused) hierarchy->setFocus(Qt::OtherFocusReason);
        if (accept && text != edited.text) {
            const auto number = parse_number(QString(text).remove(QChar(0xb0)));
            if (id != edited.clip || playback.time() != edited.time)
                reject_timing(QStringLiteral("The frame changed before the value was entered."));
            else if (!number) reject_timing(QStringLiteral("Enter a number."));
            else set_channel_number(edited.track, *number / display_factor(edited.track.second));
        }
        if (step == 0) return;
        std::vector<TrackId> rows;
        for (const auto& lane : timeline->lanes)
            if (channel_number(track_id(*lane.track))) rows.push_back(track_id(*lane.track));
        const auto current = std::ranges::find(rows, edited.track);
        if (current == rows.end()) return;
        const auto next = current - rows.begin() + step;
        if (next >= 0 && next < std::ssize(rows)) begin_value_edit(rows[static_cast<std::size_t>(next)]);
    }
    static bool shape_channel(AnimationChannel channel) {
        return channel == AnimationChannel::ffd_x || channel == AnimationChannel::ffd_y;
    }
    /// The meshes among these objects, including the meshes that selected artwork shows.
    [[nodiscard]] std::set<ObjectId> shape_meshes(std::span<const ObjectId> objects) const {
        std::set<ObjectId> meshes;
        for (const auto object : objects) {
            const auto record = viewport.document().object(object);
            if (!record) continue;
            if (std::holds_alternative<MeshDefinition>(record->rig)) meshes.insert(object);
            if (const auto* attachment = std::get_if<MeshAttachmentDefinition>(&record->rig)) meshes.insert(attachment->mesh);
        }
        return meshes;
    }
    void refresh_channels() {
        finish_value_edit(false);
        finish_value_drag(false, false);
        const auto selected = channel_index();
        const QSignalBlocker blocker(channels);
        const QSignalBlocker block_tree(hierarchy);
        const auto updates_enabled = hierarchy->updatesEnabled();
        hierarchy->setUpdatesEnabled(false);
        const auto restore_updates = qScopeGuard([&] { hierarchy->setUpdatesEnabled(updates_enabled); });
        channels->clear();
        timeline->lanes.clear();
        timeline->summary_tracks.clear();
        timeline->bone_keys.clear();
        timeline->hierarchy_rows = 0;
        timeline->event_row = -1;
        // Retire indices while the old rows still exist for accessibility clients.
        hierarchy->selectionModel()->clear();
        const QSignalBlocker block_selection(hierarchy->selectionModel());
        object_rows.clear();
        shape_rows.clear();
        hierarchy->clear();
        if (!data) {
            timeline->setMinimumHeight(140);
            return;
        }
        std::map<ObjectId, QTreeWidgetItem*> groups;
        std::map<QTreeWidgetItem*, int> track_rows;
        std::map<QTreeWidgetItem*, int> direct_tracks;
        struct GroupTick { unsigned count{}; std::vector<std::uint64_t> visible; };
        std::map<QTreeWidgetItem*, std::map<AnimationTick, GroupTick>> bone_counts;
        std::map<ObjectId, QTreeWidgetItem*> shapes;
        const std::span<const ObjectId> channel_selection = locked_channels
            ? std::span<const ObjectId>(*locked_channels) : viewport.selected_objects();
        const auto shape_selection = shape_meshes(channel_selection);
        for (std::size_t i = 0; i < data->tracks.size(); ++i) {
            const auto& track = data->tracks[i];
            const auto identity = track_id(track);
            const bool point = shape_channel(track.channel);
            const bool reveal = locked_channels && revealed_properties.contains(identity) && selected_tracks.contains(identity);
            if ((selected_only->isChecked() && !reveal &&
                 std::ranges::find(channel_selection, track.target) == channel_selection.end() &&
                 !(point && shape_selection.contains(viewport.document().object(track.target)->parent))) ||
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
            const bool shape = point && !graph_channels;
            if (shape) {
                // All points of a mesh share one row.
                label = QStringLiteral("Mesh points");
                ancestors.erase(ancestors.begin());
                for (const auto& object : ancestors) label.prepend(QString::fromStdString(object.name) + QStringLiteral(" / "));
            }
            if (!label.contains(filter->text(), Qt::CaseInsensitive))
                continue;
            // Graph exposes a flat curve selector. Build only the rows actually shown
            // so native accessibility clients never inherit hidden Dopesheet groups.
            if (graph_channels && std::ranges::none_of(track.keys, [](const auto& key) {
                    return std::holds_alternative<double>(key.value);
                })) continue;
            timeline->summary_tracks.push_back(&track);
            QTreeWidgetItem* parent = nullptr;
            if (!graph_channels) for (const auto& object : std::views::reverse(ancestors)) {
                const auto [position, added] = groups.try_emplace(object.id, nullptr);
                if (added) {
                    auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(hierarchy);
                    const auto object_name = QString::fromStdString(object.name);
                    item->setText(0, object_name);
                    item->setToolTip(0, object_name);
                    item->setSizeHint(0, QSize(0, TimelineLayout::row_height));
                    item->setData(0, Qt::UserRole, static_cast<qulonglong>(object.id.scope));
                    item->setData(0, Qt::UserRole + 1, static_cast<qulonglong>(object.id.sequence));
                    position->second = item;
                    object_rows[object.id].push_back(item);
                }
                parent = position->second;
                if (std::holds_alternative<BoneDefinition>(object.rig) || (shape && collapsed.contains(object.id))) {
                    auto& counts = bone_counts[parent];
                    const bool hidden = hidden_tracks.contains(identity);
                    for (const auto& key : track.keys) {
                        auto& entry = counts[key.time];
                        ++entry.count;
                        if (!hidden) entry.visible.push_back(key.id);
                    }
                }
            }
            if (shape) {
                auto& row = shapes[ancestors.front().id];
                if (!row) {
                    row = new ChannelRow;
                    row->setText(0, QStringLiteral("Mesh points"));
                    row->setToolTip(0, label + QStringLiteral("\nEach key holds the shape of the whole mesh."));
                    row->setSizeHint(0, QSize(0, TimelineLayout::row_height));
                    parent->addChild(row);
                    shape_rows[row].mesh = ancestors.front().id;
                }
                shape_rows[row].tracks.push_back(i);
                object_rows[track.target].push_back(row);
                auto& counts = bone_counts[row];
                const bool hidden = hidden_tracks.contains(identity);
                for (const auto& key : track.keys) {
                    auto& entry = counts[key.time];
                    ++entry.count;
                    if (!hidden) entry.visible.push_back(key.id);
                }
                continue;
            }
            auto* item = new ChannelRow;
            if (parent) parent->insertChild(direct_tracks[parent]++, item);
            else hierarchy->addTopLevelItem(item);
            item->setText(0, graph_channels ? label : channel);
            if (graph_channels) item->setData(0, Qt::AccessibleTextRole, label);
            item->setSizeHint(0, QSize(0, TimelineLayout::row_height));
            item->setData(0, Qt::UserRole + 2, static_cast<int>(i));
            item->setToolTip(0, label);
            track_rows.emplace(item, static_cast<int>(i));
            if (graph_channels) object_rows[track.target].push_back(item);
        }
        std::map<QTreeWidgetItem*, TrackId> pairs;
        if (!graph_channels)
            for (const auto& [group, count] : direct_tracks) pair_rows(*group, count, pairs, [&](auto* pair, const auto& track) {
                auto& counts = bone_counts[pair];
                const bool hidden = hidden_tracks.contains(track_id(track));
                for (const auto& key : track.keys) {
                    auto& entry = counts[key.time];
                    ++entry.count;
                    if (!hidden) entry.visible.push_back(key.id);
                }
            });
        for (const auto& [item, index] : track_rows)
            item->setSelected(selected_tracks.contains(track_id(data->tracks[static_cast<std::size_t>(index)])));
        for (const auto& [mesh, row] : shapes)
            row->setSelected(std::ranges::all_of(row_tracks(*row), [&](const auto* track) { return selected_tracks.contains(track_id(*track)); }));
        if (overview) overview->setText(timeline->summary_tracks.size() < data->tracks.size() ? "Filtered Keys" : "All Keys");
        for (const auto& [group_id, item] : groups)
            item->setExpanded(!collapsed.contains(group_id));
        for (const auto& [item, pair] : pairs) item->setExpanded(!collapsed_pairs.contains(pair));
        QTreeWidgetItem* events = nullptr;
        if (!graph_channels) {
            events = new QTreeWidgetItem(hierarchy, {"Events"});
            events->setFlags(events->flags() & ~Qt::ItemIsSelectable);
            events->setSizeHint(0, QSize(0, TimelineLayout::row_height));
        }
        hierarchy->doItemsLayout();
        QTreeWidgetItem* current = nullptr;
        for (auto* item = hierarchy->topLevelItem(0); item; item = hierarchy->itemBelow(item)) {
            const auto row = timeline->hierarchy_rows++;
            if (item == events) timeline->event_row = row;
            if (const auto bone = bone_counts.find(item); bone != bone_counts.end()) {
                const ObjectId bone_id{item->data(0, Qt::UserRole).toULongLong(),
                                       item->data(0, Qt::UserRole + 1).toULongLong()};
                auto& aggregate = timeline->bone_keys.emplace_back(AnimationCanvas::BoneKeys{bone_id, row, {}, {}, shape_rows.contains(item)});
                for (const auto& [tick, entry] : bone->second)
                    if (!item->isExpanded() || show_expanded_group_keys || entry.count > 1) {
                        aggregate.times.push_back(tick);
                        aggregate.keys.emplace(tick, entry.visible);
                    }
            }
            const auto entry = track_rows.find(item);
            if (entry == track_rows.end()) continue;
            const auto& track = data->tracks[static_cast<std::size_t>(entry->second)];
            const auto label = item->toolTip(0);
            timeline->lanes.push_back({&track, label, -1, row});
            if (entry->second == selected)
                current = item;
        }
        if (graph_channels && current) hierarchy->scrollToItem(current);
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
            (timeline->hierarchy_rows + (timeline->audio_name.isEmpty() ? 0 : 1)) * TimelineLayout::row_height));
        const auto index = channels->findData(selected);
        if (index >= 0)
            channels->setCurrentIndex(index);
        highlight_channel();
        mark_selection();
    }
    /// Puts X and Y rows of one property below a shared row when both are listed.
    void pair_rows(QTreeWidgetItem& group, int count, std::map<QTreeWidgetItem*, TrackId>& pairs, const auto& include) {
        const auto track = [&](int row) -> const AnimationTrack* {
            const auto index = group.child(row)->data(0, ChannelRole::track);
            return index.isValid() ? &data->tracks[index.toUInt()] : nullptr;
        };
        for (int row = 0; row < count; ++row) {
            const auto* first = track(row);
            const auto partner = first ? paired_channel(first->channel) : std::nullopt;
            if (!partner) continue;
            int other = 0;
            while (other < count && !(track(other) && track(other)->channel == *partner)) ++other;
            if (other == count) continue;
            const auto* second = track(other);
            auto* pair = new ChannelRow;
            pair->setText(0, group.child(row)->text(0).chopped(2));
            pair->setToolTip(0, group.child(row)->toolTip(0).chopped(2));
            pair->setSizeHint(0, QSize(0, TimelineLayout::row_height));
            pair->setData(0, ChannelRole::pair_x, group.child(row)->data(0, ChannelRole::track));
            pair->setData(0, ChannelRole::pair_y, group.child(other)->data(0, ChannelRole::track));
            auto* x = group.child(row);
            auto* y = group.child(other);
            const auto place = std::min(row, other);
            group.removeChild(x);
            group.removeChild(y);
            x->setText(0, QStringLiteral("X"));
            y->setText(0, QStringLiteral("Y"));
            group.insertChild(place, pair);
            pair->addChildren({x, y});
            pairs.emplace(pair, track_id(*first));
            include(pair, *first);
            include(pair, *second);
            --count;
            row = place;
        }
    }
    void highlight_channel() {
        const int active = channel_index();
        for (QTreeWidgetItemIterator it(hierarchy); *it; ++it) {
            const auto index = (*it)->data(0, Qt::UserRole + 2);
            if (!index.isValid()) continue;
            const bool primary = index.toInt() == active;
            (*it)->setBackground(0, primary ? QBrush(AnimationCanvas::channel_background()) : QBrush{});
            (*it)->setForeground(0, primary ? QBrush(AnimationCanvas::channel_accent()) : QBrush{});
            (*it)->setData(0, Qt::AccessibleDescriptionRole,
                           primary ? QStringLiteral("Active channel") : QString{});
        }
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
    AnimationTick nearest_frame(AnimationTick tick) const {
        if (!snap || !data) return tick;
        const auto frame = std::round(static_cast<double>(tick) * data->frames_per_second / animation_ticks_per_second);
        const auto snapped = animation_time(frame, data->frames_per_second);
        return snapped ? std::min(*snapped, data->duration) : tick;
    }
    void pause_playback() {
        const bool playing = timer.isActive();
        playback.pause();
        timer.stop();
        stop_audio();
        if (playing) change_playhead([&] { playback.seek(nearest_frame(playback.time())); });
        draw();
    }
    void choose(ObjectId next) {
        timeline->cancel_gesture();
        if (id != next) {
            timeline->selected_event.reset();
            viewport.cancel_animated_mesh_gesture();
            collapsed.clear();
            collapsed_pairs.clear();
            drop_pending();
            if (id) {
                std::erase(visited_clips, id);
                if (visited_clips.size() == 64) visited_clips.erase(visited_clips.begin());
                visited_clips.push_back(id);
            }
            selected_keys.clear();
            selected_tracks.clear();
            revealed_properties.clear();
        }
        const bool was_playing = timer.isActive();
        const auto previous = id == next ? playback.time() : 0;
        id = next;
        event_notice.clear();
        auto compiled_result = compile_animation(viewport.document(), id);
        compiled = compiled_result ? *compiled_result : nullptr;
        data = compiled ? std::optional{compiled->clip()} : std::nullopt;
        timeline->setAccessibleDescription(data ? QString{} :
            QStringLiteral("Select a rig, then select or create an animation clip."));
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
        playback.seek(was_playing ? nearest_frame(previous) : previous);
        timer.stop();
        draw();
    }
    void mode() {
        if (mode_changing) mode_changing();
        else viewport.cancel_input();
        end_setup_preview();
        actions.set_mode(animating() ? input::EditorMode::setup : input::EditorMode::animate);
        if (animating()) {
            viewport.enter_animate_mode();
            if (!mode_changed) panel.show();
        } else pause_playback();
        if (mode_changed) mode_changed(animating());
        draw();
        actions.refresh_availability();
    }
    void play(bool reverse) {
        if (!animating()) {
            if (preview_offered) begin_setup_preview();
            else mode();
        }
        if (!compiled)
            return;
        if (timer.isActive()) return pause_playback();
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
        if (setup_preview) draw();
    }
    bool mix_preview_available() const {
        return animating() && compiled && !timer.isActive() && !incoming;
    }
    /// The character shows a mix, so its pose must not be edited or keyed.
    bool mixing() const { return mix_bar && !mix_bar->isHidden(); }
    void preview_mix() {
        if (!mix_preview_available()) return;
        mix_choices.clear();
        QStringList names;
        for (const auto candidate : ids) {
            if (candidate == id) continue;
            const auto record = viewport.document().object(candidate);
            const auto* animation = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr;
            if (!animation || animation->rig != compiled->clip().rig) continue;
            const auto result = compile_animation(viewport.document(), candidate);
            if (!result) continue;
            mix_choices.push_back(*result);
            names.push_back(QString::fromStdString(record->name));
        }
        if (mix_choices.empty()) {
            mix_bar->close_bar();
            return reject_timing("No other animation of this rig to preview.");
        }
        mix_context = {viewport.project_session(), viewport.document().revision(), id};
        const auto fill = [&](const char* name, const QStringList& items) {
            auto* box = mix_bar->findChild<QComboBox*>(QString::fromLatin1(name));
            const QSignalBlocker blocked(box);
            const auto previous = box->currentText();
            box->clear();
            box->addItems(items);
            box->setCurrentIndex(std::max(0, box->findText(previous)));
        };
        fill("animation.mix.target", names);
        fill("animation.mix.second_target", QStringList{"None"} + names);
        close_bars(mix_bar);
        mix_bar->open();
        show_mix();
    }
    /// Shows the mix at the playhead, or closes the bar when its clips changed or playback runs.
    void show_mix() {
        if (!mixing()) return;
        if (!mix_preview_available() ||
            mix_context != std::tuple{viewport.project_session(), viewport.document().revision(), id})
            return mix_bar->hide();
        const auto choice = [&](const char* name) {
            return mix_bar->findChild<QComboBox*>(QString::fromLatin1(name))->currentIndex();
        };
        const auto percent = [&](const char* name) {
            return static_cast<double>(mix_bar->findChild<QSpinBox*>(QString::fromLatin1(name))->value());
        };
        const auto curve_weight = [&](double start, double middle, double end) {
            const double t = percent("animation.mix.phase") / 50;
            return (t <= 1 ? std::lerp(start, middle, t) : std::lerp(middle, end, t - 1)) / 100;
        };
        std::vector<ViewportScene::PreviewLayer> layers;
        const auto append = [&](int index, int blend, double amount) {
            if (index < 0) return;
            const auto& selected = mix_choices.at(static_cast<std::size_t>(index));
            layers.push_back({selected, std::clamp(playback.time(), AnimationTick{}, selected->clip().duration), amount,
                blend == 0 ? AnimationBlend::override_value : AnimationBlend::additive});
        };
        append(choice("animation.mix.target"), choice("animation.mix.mode"),
               curve_weight(percent("animation.mix.first_start"), percent("animation.mix.weight"),
                            percent("animation.mix.first_end")));
        append(choice("animation.mix.second_target") - 1, choice("animation.mix.second_mode"),
               curve_weight(percent("animation.mix.second_start"), percent("animation.mix.second_mid"),
                            percent("animation.mix.second_end")));
        viewport.preview_layers(std::move(layers));
    }
    bool reducing() const { return reduce_bar && !reduce_bar->isHidden(); }
    /// Why the pose on the character must not be edited, or an empty text.
    QString pose_blocker() const {
        if (mixing()) return QStringLiteral("Close the mix preview to edit the pose.");
        if (reducing()) return QStringLiteral("Close Reduce Keys to edit the pose.");
        return {};
    }
    /// One bar at a time belongs to the character.
    void close_bars(const SettingsBar* except) {
        for (auto* bar : {ghost_bar.data(), mix_bar.data(), reduce_bar.data()})
            if (bar && bar != except) bar->close_bar();
    }
#ifdef FOUNDATION_VIEWPORT_FORMAT
    bool reduce_available() const {
        return animating() && data && compiled && !incoming && !viewport.previewing_project() &&
            std::ranges::any_of(data->tracks, [](const auto& track) { return track.keys.size() > 2; });
    }
    void open_reduction() {
        if (!reduce_available()) return;
        if (reduce_rig != data->rig) {
            const auto size = suggested_key_movement(viewport.document(), data->rig);
            const QSignalBlocker blocked(reduce_limit);
            reduce_limit->setValue(size && *size > 0 ? *size : 1);
            reduce_rig = data->rig;
        }
        close_bars(reduce_bar);
        reduce_context = {};
        reduce_bar->open();
        draw();
    }
    void show_version(std::shared_ptr<const CompiledAnimation> version, std::set<std::uint64_t> leaving) {
        if (reduced == version && timeline->leaving == leaving) return;
        reduced = curve->reduced = std::move(version);
        timeline->leaving = curve->leaving = std::move(leaving);
        timeline->update();
        curve->update();
    }
    void drop_reduction() {
        reducer.cancel();
        reduce_delay->stop();
        reduce_context = {};
        reduce_apply->setEnabled(false);
        show_version(nullptr, {});
    }
    /// Follows the clip, the selected keys and the limit. Another clip or mode ends the operation.
    void sync_reduction() {
        if (!reducing()) return;
        const auto session = viewport.project_session();
        if (!animating() || !data || !compiled || incoming || viewport.previewing_project() ||
            (reduce_context.clip && (reduce_context.clip != id || reduce_context.session != session))) {
            drop_reduction();
            reduce_bar->hide();
            return;
        }
        ReduceContext next{session, id, viewport.document().revision(), selected_keys, reduce_limit->value()};
        if (next == reduce_context) return;
        if (next.revision != reduce_context.revision) show_version(nullptr, {});
        reduce_context = std::move(next);
        reduce_apply->setEnabled(false);
        // A short clip answers before the text could be read.
        reduce_delay->start();
        reducer.start(viewport.document(), *data, reduce_context.limit, selected_keys, [this](ProjectResult<ClipReduction> result) {
            reduce_delay->stop();
            show_reduction(std::move(result));
        });
    }
    void show_reduction(ProjectResult<ClipReduction> result) {
        if (!reducing() || !data) return;
        const auto version = result ? compile_animation(viewport.document(), id, result->clip) : std::unexpected(result.error());
        std::set<std::uint64_t> gone;
        if (result)
            for (std::size_t i = 0; i < data->tracks.size(); ++i)
                for (const auto& key : data->tracks[i].keys)
                    if (!std::ranges::contains(result->clip.tracks[i].keys, key.id, &AnimationKey::id)) gone.insert(key.id);
        reduce_apply->setEnabled(version && !gone.empty());
        const auto all = reduce_context.keys.empty() ? result ? result->before : 0 : reduce_context.keys.size();
        const auto scope = reduce_context.keys.empty() ? QStringLiteral("All keys") : QStringLiteral("Selected keys");
        reduce_bar->say(!version ? QString::fromStdString(version.error().detail)
            : gone.empty() ? scope + (reduce_context.keys.empty()
                ? QStringLiteral(": %1. Every key is needed for this movement.").arg(all)
                : QStringLiteral(": %1. None can go. Select the keys around them too, or allow more movement.").arg(all))
            : QStringLiteral("%1: %2 become %3. Largest change %4 units.").arg(scope).arg(all).arg(all - gone.size())
                  .arg(reduce_limit->locale().toString(result->largest_change, 'f', result->largest_change < 1 ? 2 : 1)));
        show_version(version ? *version : nullptr, std::move(gone));
        draw();
    }
    void apply_reduction() {
        if (!reducing() || !data || !reduced || !reduce_apply->isEnabled() ||
            reduce_context.revision != viewport.document().revision()) return;
        auto edits = key_changes(*data, reduced->clip());
        const auto count = timeline->leaving.size();
        reduce_bar->close_bar();
        const auto before = viewport.document().revision();
        edit(EditAnimationKeys{id, std::move(edits)});
        if (viewport.document().revision() != before)
            tell(count == 1 ? QStringLiteral("Removed 1 key.") : QStringLiteral("Removed %1 keys.").arg(count));
    }
    void create_reduce_bar(QWidget& owner) {
        reduce_bar = new SettingsBar(&owner, "dynamo.reduce-keys", "Reduce keys");
        reduce_limit = new QDoubleSpinBox(reduce_bar);
        reduce_limit->setRange(0.01, 100000);
        reduce_limit->setDecimals(2);
        reduce_limit->setStepType(QAbstractSpinBox::AdaptiveDecimalStepType);
        reduce_limit->setSuffix(QStringLiteral(" units"));
        reduce_limit->setToolTip(QStringLiteral("Largest distance between a point of the character and its place in the original animation"));
        reduce_bar->add("Points may move", reduce_limit, "animation.reduce.limit", "Largest movement of a point");
        reduce_bar->say(QStringLiteral("Comparing…"));
        reduce_apply = reduce_bar->add_apply([this] { apply_reduction(); });
        reduce_delay = new QTimer(reduce_bar);
        reduce_delay->setSingleShot(true);
        reduce_delay->setInterval(200);
        QObject::connect(reduce_delay, &QTimer::timeout, reduce_bar, [this] { reduce_bar->say(QStringLiteral("Comparing…")); });
        QObject::connect(reduce_limit, &QDoubleSpinBox::valueChanged, reduce_bar, [this] { sync_reduction(); });
        // Closing brings back the original animation.
        reduce_bar->closed = [this] {
            drop_reduction();
            draw();
        };
    }
#else
    void sync_reduction() {}
#endif
    void create_mix_bar(QWidget& owner) {
        mix_bar = new SettingsBar(&owner, "dynamo.mix", "Mix preview");
        const auto choice = [&](const QString& label, const char* name, const QString& accessible, const QStringList& items) {
            auto* box = new QComboBox(mix_bar);
            box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            box->setMinimumContentsLength(items.empty() ? 12 : 8);
            box->addItems(items);
            mix_bar->add(label, box, QString::fromLatin1(name), accessible);
            QObject::connect(box, &QComboBox::currentIndexChanged, &panel, [this] { show_mix(); });
        };
        const auto percent = [&](const QString& label, const char* name, const QString& accessible, int value) {
            auto* field = new QSpinBox(mix_bar);
            field->setRange(0, 100);
            field->setSuffix("%");
            field->setValue(value);
            mix_bar->add(label, field, QString::fromLatin1(name), accessible);
            QObject::connect(field, &QSpinBox::valueChanged, &panel, [this] { show_mix(); });
        };
        choice("with", "animation.mix.target", "Layer 1 animation", {});
        choice({}, "animation.mix.mode", "Layer 1 blend", {"Override", "Additive"});
        percent("Weight at start", "animation.mix.first_start", "Layer 1 start weight", 0);
        percent("middle", "animation.mix.weight", "Layer 1 midpoint weight", 50);
        percent("end", "animation.mix.first_end", "Layer 1 end weight", 100);
        mix_bar->add_row();
        choice("Layer 2", "animation.mix.second_target", "Layer 2 animation", {});
        choice({}, "animation.mix.second_mode", "Layer 2 blend", {"Override", "Additive"});
        percent("Weight at start", "animation.mix.second_start", "Layer 2 start weight", 0);
        percent("middle", "animation.mix.second_mid", "Layer 2 midpoint weight", 50);
        percent("end", "animation.mix.second_end", "Layer 2 end weight", 100);
        mix_bar->add_row();
        percent("Position between start and end", "animation.mix.phase", "Weight curve position", 50);
        // Closing brings back the pose of the open clip.
        mix_bar->closed = [this] { draw(); };
    }
    void open_ghost_settings() {
        close_bars(ghost_bar);
        // The settings show on the character, so the ghosts must be visible.
        if (!ghosting) static_cast<void>(actions.invoke("animation.ghosting"));
        ghost_bar->open();
    }
    void change_ghosts(const std::function<void(ViewportScene::GhostOptions&)>& change) {
        change(ghost_options);
        write_ghost_preferences();
        viewport.configure_ghosts(ghost_options);
    }
    void create_ghost_bar(QWidget& owner) {
        using Options = ViewportScene::GhostOptions;
        ghost_bar = new SettingsBar(&owner, "dynamo.ghosts", "Ghost poses");
        const auto number = [&](const QString& label, const char* name, const QString& accessible, int minimum,
                                int maximum, int Options::*value, const QString& suffix = {}) {
            auto* field = new QSpinBox(ghost_bar);
            field->setRange(minimum, maximum);
            field->setSuffix(suffix);
            field->setValue(ghost_options.*value);
            ghost_bar->add(label, field, QString::fromLatin1(name), accessible);
            QObject::connect(field, &QSpinBox::valueChanged, &panel, [this, value](int next) {
                change_ghosts([&](Options& options) { options.*value = next; });
            });
        };
        const auto color = [&](const QString& label, const char* name, const QString& accessible,
                               std::uint32_t Options::*value) {
            auto* button = new QToolButton(ghost_bar);
            const auto show = [this, button, value] {
                const auto text = QStringLiteral("#%1").arg(ghost_options.*value, 6, 16, QLatin1Char('0'));
                button->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid #56616f; border-radius: 3px;"
                                                     " min-width: 24px; min-height: 16px; }"
                                                     "QToolButton:focus { border-color: #9acbff; }").arg(text));
                button->setToolTip(text);
            };
            show();
            button->setFocusPolicy(Qt::StrongFocus);
            ghost_bar->add(label, button, QString::fromLatin1(name), accessible);
            QObject::connect(button, &QToolButton::clicked, &panel, [this, accessible, value, show] {
                const auto picked = QColorDialog::getColor(QColor::fromRgb(ghost_options.*value), panel.window(), accessible);
                if (!picked.isValid()) return;
                change_ghosts([&](Options& options) { options.*value = picked.rgb() & 0xffffffU; });
                show();
            });
        };
        number("Before", "ghost.previous", "Previous poses", 0, 4, &Options::previous);
        color({}, "ghost.past_color", "Past ghost color", &Options::past_rgb);
        number("After", "ghost.next", "Next poses", 0, 4, &Options::next);
        color({}, "ghost.future_color", "Future ghost color", &Options::future_rgb);
        number("Every", "ghost.spacing", "Spacing in frames", 1, 24, &Options::spacing, " fr");
        number("Opacity", "ghost.opacity", "Opacity", 10, 100, &Options::opacity, "%");
        auto* textured = new QCheckBox("With images", ghost_bar);
        textured->setChecked(ghost_options.textured);
        ghost_bar->add({}, textured, "ghost.textured", "Textured ghosts");
        QObject::connect(textured, &QCheckBox::toggled, &panel, [this](bool on) {
            change_ghosts([&](Options& options) { options.textured = on; });
        });
    }
    void crossfade() {
        if (!animating() || !compiled) return;
        std::vector<ObjectId> targets;
        QStringList names;
        for (const auto candidate : ids) {
            const auto record = viewport.document().object(candidate);
            const auto* animation = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr;
            if (candidate == id || !animation || animation->rig != compiled->clip().rig) continue;
            targets.push_back(candidate);
            names.push_back(QString::fromStdString(record->name));
        }
        if (targets.empty()) return reject_timing("No other animation of this rig to crossfade to.");
        ask({"Crossfade to", QString::number(0.3), "Seconds, from 0.01 to 60", names, "Play",
             [this, targets](const QString& text, int choice) -> QString {
                 const auto seconds = parse_number(text);
                 if (!seconds || *seconds < 0.01 || *seconds > 60) return "Enter a time from 0.01 to 60 seconds.";
                 if (choice < 0 || !animating() || !compiled) return "Choose an animation.";
                 const auto target = compile_animation(viewport.document(), targets[static_cast<std::size_t>(choice)]);
                 if (!target) return "This animation cannot be played.";
                 start_crossfade(*target, std::llround(*seconds * animation_ticks_per_second));
                 return {};
             }});
    }
    void start_crossfade(std::shared_ptr<const CompiledAnimation> target, AnimationTick length) {
        close_bars(ghost_bar);
        incoming = std::move(target);
        incoming_clock.bind(incoming);
        incoming_clock.repeat(looping);
        incoming_clock.play();
        transition_ticks = length;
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
            input->setText(value && data ? frame_text(
                static_cast<double>(*value) * data->frames_per_second / animation_ticks_per_second) : QString{});
            input->setCursorPosition(0);
        };
        show_tick(time_fields[0], playback.time());
        show_tick(time_fields[1], data && data->loop && data->loop->first != 0 ? std::optional(data->loop->first) : std::nullopt);
        show_tick(time_fields[2], data && data->loop && data->loop->second != data->duration ? std::optional(data->loop->second) : std::nullopt);
        show_tick(time_fields[3], data ? std::optional(data->duration) : std::nullopt);
        if (auto* rate = time_fields[4]; rate && !(rate->hasFocus() && rate->isModified())) {
            rate->setEnabled(animating() && data.has_value());
            rate->setText(data ? QString::number(data->frames_per_second) : QString{});
        }
    }
    void refresh_mode_state() {
        if (!mode_state) return;
        QStringList active;
        if (timing_shift) active << "Move Later Keys";
        if (timing_offset) active << "Offset Loop";
        if (timing_adjust) active << "Adjust Keys";
        if (!snap) active << "Snap Off";
        if (locked_channels) active << "Channels Locked";
        mode_state->setText(active.size() > 1 ? QStringLiteral("%1 modes on").arg(active.size()) : active.join(QString{}));
        mode_state->setToolTip("Active in Options: " + active.join(", "));
        mode_state->setAccessibleName(mode_state->toolTip());
        mode_state->setVisible(!active.isEmpty());
    }
    void toggle_timing(bool State::*mode) {
        const bool enabled = !(this->*mode);
        if (enabled && QSettings("DynaMo", "DynaMo").value(TimelineLayout::exclusive_timing_setting, true).toBool())
            timing_shift = timing_offset = timing_adjust = false;
        this->*mode = enabled;
        if (!timing_offset) offset_gesture.reset();
        refresh_mode_state();
        actions.refresh_availability();
    }
    void set_frame_rate(unsigned fps) {
        if (!animating() || !data || data->frames_per_second == fps) return;
        auto changed = *data;
        changed.frames_per_second = fps;
        edit(UpdateRig{id, std::move(changed)});
    }

    void set_loop_bound(bool end, std::optional<AnimationTick> tick) {
        if (!animating() || !data) return;
        auto changed = *data;
        const std::pair<AnimationTick, AnimationTick> full{0, changed.duration};
        auto range = changed.loop.value_or(full);
        if (end) range.second = tick.value_or(full.second);
        else range.first = tick.value_or(full.first);
        if (range.first < 0 || range.second > changed.duration || range.first >= range.second)
            return reject_timing("The loop needs a start before its end, inside the clip.");
        changed.loop = range == full && !tick ? std::nullopt : std::optional(range);
        if (changed.loop != data->loop) edit(UpdateRig{id, std::move(changed)});
    }

    void set_loop_marker(bool end) { set_loop_bound(end, playback.time()); }

    void apply_time_field(std::size_t field, const QString& text) {
        if (!animating() || !data) return;
        const auto number = parse_number(text);
        const auto tick = number ? animation_time(*number, data->frames_per_second) : std::nullopt;
        if (field == 0) {
            if (tick && *tick >= 0 && *tick <= data->duration) {
                seek(*tick);
                draw();
            } else reject_timing("Enter a frame inside the clip.");
        } else if (field == 3) {
            if (tick && *tick > 0) set_duration(*tick);
            else reject_timing("Enter a clip length above 0 frames.");
        } else if (field == 4) {
            if (number && *number >= 1 && *number <= 1000 && *number == std::floor(*number))
                set_frame_rate(static_cast<unsigned>(*number));
            else reject_timing("Enter a whole frame rate from 1 to 1000.");
        } else if (tick || text.trimmed().isEmpty()) {
            set_loop_bound(field == 2, tick);
        } else reject_timing("Enter a loop frame inside the clip.");
        // A full redraw would replace the refusal in the status bar.
        refresh_time_fields();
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

    /// The selected event for the Inspector.
    std::optional<inspector::EventView> event_view() const {
        if (!animating() || !data || !timeline->selected_event) return std::nullopt;
        const auto event = std::ranges::find(data->events, *timeline->selected_event, &AnimationEvent::id);
        if (event == data->events.end()) return std::nullopt;
        const auto frame = [this](AnimationTick time) {
            return frame_text(static_cast<double>(time) * data->frames_per_second / animation_ticks_per_second);
        };
        inspector::EventView view{event->id, QString::fromStdString(event->name), frame(event->time), event->payload, {}};
        for (const auto& row : data->events)
            view.events.emplace_back(row.id, QStringLiteral("%1 · frame %2").arg(QString::fromStdString(row.name), frame(row.time)));
        return view;
    }
    void select_event(std::uint64_t event) {
        selected_keys.clear();
        timeline->selected_event = event;
        timeline->selection_changed();
    }
    /// Changes the selected event as one undo step. Returns the problem, or an empty text.
    QString write_event(const std::function<void(AnimationEvent&)>& change) {
        if (!animating() || !data || !timeline->selected_event) return {};
        auto changed = *data;
        const auto event = std::ranges::find(changed.events, *timeline->selected_event, &AnimationEvent::id);
        if (event == changed.events.end()) return {};
        change(*event);
        return write_events(std::move(changed));
    }
    QString write_events(AnimationDefinition changed) {
        std::ranges::sort(changed.events, {}, [](const auto& entry) { return std::pair{entry.time, entry.id}; });
        if (changed.events == data->events) return {};
        auto& project = viewport.document();
        const auto result = project.execute(UpdateRig{id, std::move(changed)}, {project.id(), project.revision()});
        if (!result) return QString::fromStdString(result.error().detail);
        panel.refresh();
        return {};
    }
    QString set_event_name(const QString& text) {
        const auto name = text.trimmed().toStdString();
        if (name.empty()) return QStringLiteral("Enter a name.");
        return write_event([&](AnimationEvent& event) { event.name = name; });
    }
    QString set_event_frame(const QString& text) {
        const auto position = parse_number(text);
        const auto tick = position && data ? animation_time(*position, data->frames_per_second) : std::nullopt;
        if (!tick || *tick < 0 || *tick > data->duration) return QStringLiteral("Enter a frame within the clip.");
        return write_event([&](AnimationEvent& event) { event.time = *tick; });
    }
    /// Adds an event at the playhead, and shows its fields so that a name can be typed at once.
    void add_event() {
        if (!animating() || !data) return;
        viewport.cancel_input();
        pause_playback();
        incoming.reset();
        const auto watermark = viewport.document().animation_key_watermark(id);
        if (watermark == std::numeric_limits<std::uint64_t>::max())
            return reject_timing("The clip has no remaining event identities.");
        auto changed = *data;
        changed.events.push_back({watermark + 1, playback.time(), "Event", {}});
        if (const auto problem = write_events(std::move(changed)); !problem.isEmpty()) return reject_timing(problem);
        select_event(watermark + 1);
        edit_keys();
    }
    void key_edit(AnimationKey key) {
        const auto index = channel_index();
        if (!animating() || !data || index < 0)
            return;
        const auto& track = data->tracks[static_cast<std::size_t>(index)];
        edit(EditAnimationKeys{id, {{track.target, track.channel, key.id, std::move(key)}}});
    }
    /// Keys the active channel at the playhead with its current value, and focuses the value in the Inspector.
    void insert() {
        if (!animating() || !data || channel_index() < 0) return;
        // Pausing can move the playhead to a frame.
        pause_playback();
        const auto& track = data->tracks[static_cast<std::size_t>(channel_index())];
        if (track.channel == AnimationChannel::physics_reset)
            return reject_timing("Use Key Physics Reset for this channel.");
        const auto next = viewport.document().animation_key_watermark(id);
        const auto record = viewport.document().object(track.target);
        if (!record || next == std::numeric_limits<std::uint64_t>::max()) return;
        const auto existing = std::ranges::find(track.keys, playback.time(), &AnimationKey::time);
        const auto key = existing == track.keys.end() ? next + 1 : existing->id;
        if (existing == track.keys.end() &&
            !refused([&] { key_edit(sample_key(track, *record, key)); }).isEmpty()) return;
        selected_keys = {key};
        timeline->selected_event.reset();
        draw();
        edit_keys();
    }
    /// Creates an FFD binding for every vertex of the mesh that has none. The bindings come first in the transaction.
    std::map<MeshVertexId, ObjectId> add_missing_points(ObjectId mesh, std::vector<ProjectCommand>& commands) const {
        const auto& project = viewport.document();
        std::map<MeshVertexId, ObjectId> points;
        for (const auto child : project.children(mesh)) {
            const auto record = project.object(child);
            if (const auto* binding = std::get_if<FfdVertexDefinition>(&record->rig)) points.emplace(binding->vertex, child);
        }
        const auto geometry = project.object(mesh);
        for (const auto& vertex : std::get<MeshDefinition>(geometry->rig).vertices)
            if (!points.contains(vertex.id)) {
                points.emplace(vertex.id, rig_transaction_ref(commands.size()));
                commands.emplace_back(CreateObject{"FFD Vertex", mesh, {}, {}, FfdVertexDefinition{vertex.id, {}}});
            }
        return points;
    }
    /// Keys all points of a mesh at the playhead. Points without `offsets` keep their shown place. A point that was never
    /// keyed gets its setup place at the other keys of the shape, so it does not bend the rest of the clip.
    std::vector<TrackId> shape_keys(ObjectId mesh, const std::map<MeshVertexId, Vector2>& offsets,
                                    std::vector<ProjectCommand>& commands, EditAnimationKeys& edits,
                                    std::uint64_t& watermark) const {
        const auto points = add_missing_points(mesh, commands);
        std::map<TrackId, const AnimationTrack*> tracks;
        for (const auto& track : data->tracks)
            if (shape_channel(track.channel))
                tracks.emplace(track_id(track), &track);
        std::set<AnimationTick> times;
        for (const auto& [vertex, point] : points)
            for (const auto channel : {AnimationChannel::ffd_x, AnimationChannel::ffd_y})
                if (const auto track = tracks.find({point, channel}); track != tracks.end())
                    for (const auto& key : track->second->keys) times.insert(key.time);
        times.erase(playback.time());
        std::vector<TrackId> keyed;
        for (const auto& [vertex, point] : points) {
            const auto record = viewport.document().object(point);
            const auto setup = record ? std::get<FfdVertexDefinition>(record->rig).offset : Vector2{};
            const auto moved = offsets.find(vertex);
            for (const bool x : {true, false}) {
                const auto channel = x ? AnimationChannel::ffd_x : AnimationChannel::ffd_y;
                const auto neutral = x ? setup.x : setup.y;
                const auto value = moved != offsets.end() ? (x ? moved->second.x : moved->second.y)
                                                          : panel.deformation_value(point, channel, neutral);
                const auto found = tracks.find({point, channel});
                const auto* track = found == tracks.end() ? nullptr : found->second;
                keyed.emplace_back(point, channel);
                if (!track || track->keys.empty())
                    for (const auto time : times) {
                        ++watermark;
                        edits.edits.push_back({point, channel, watermark, AnimationKey{watermark, time, neutral}});
                    }
                const auto existing = track ? std::ranges::find(track->keys, playback.time(), &AnimationKey::time)
                                            : std::vector<AnimationKey>::const_iterator{};
                if (track && existing != track->keys.end()) {
                    if (existing->value == std::variant<double, std::string>{value}) continue;
                    auto key = *existing;
                    key.value = value;
                    edits.edits.push_back({point, channel, key.id, std::move(key)});
                } else {
                    ++watermark;
                    edits.edits.push_back({point, channel, watermark, AnimationKey{watermark, playback.time(), value}});
                }
            }
        }
        return keyed;
    }
    /// The key that an unkeyed value becomes at the playhead. It keeps the identity and curve of a key that is there.
    [[nodiscard]] AnimationKey pending_key(const TrackId& target, const std::variant<double, std::string>& value,
                                           std::uint64_t& watermark) const {
        const auto [bone, channel] = target;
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
        return key;
    }
    /// The open clip as it would be with the unkeyed pose and the running drag keyed. Nothing is written.
    [[nodiscard]] std::shared_ptr<const CompiledAnimation> posed_clip(const ViewportScene::PoseDrag& drag) {
        if (!animating() || !data || !compiled || reduced || timer.isActive() || !pose_blocker().isEmpty()) return nullptr;
        auto values = pending_time == playback.time() ? pending : decltype(pending){};
        if (const auto staged = staged_channels(drag.bones))
            for (const auto& [channel, value] : *staged) values.insert_or_assign(channel, value);
        if (drag.target) {
            values.insert_or_assign({drag.target->first, AnimationChannel::constraint_x}, drag.target->second.x);
            values.insert_or_assign({drag.target->first, AnimationChannel::constraint_y}, drag.target->second.y);
        }
        // Mesh and warp points do not move a bone.
        std::erase_if(values, [](const auto& entry) { return shape_channel(entry.first.second); });
        if (values.empty()) return nullptr;
        auto& last = posed_preview;
        if (last.clip && last.base == compiled && last.time == playback.time() && last.values == values) return last.clip;
        auto candidate = *data;
        auto watermark = std::uint64_t{};
        for (const auto& track : candidate.tracks)
            for (const auto& key : track.keys) watermark = std::max(watermark, key.id);
        for (const auto& [target, value] : values) {
            auto key = pending_key(target, value, watermark);
            auto track = std::ranges::find_if(candidate.tracks, [&](const auto& row) {
                return row.target == target.first && row.channel == target.second;
            });
            if (track == candidate.tracks.end())
                track = candidate.tracks.insert(track, AnimationTrack{target.first, target.second, {}});
            const auto place = std::ranges::lower_bound(track->keys, key.time, {}, &AnimationKey::time);
            if (place != track->keys.end() && place->time == key.time) *place = std::move(key);
            else track->keys.insert(place, std::move(key));
        }
        const auto result = compile_animation(viewport.document(), id, candidate);
        last = {compiled, playback.time(), std::move(values), result ? *result : nullptr};
        return last.clip;
    }
    bool key_pending(std::span<const AnimationPreviewValue> only = {}) {
        if (!animating() || !data || pending.empty())
            return false;
        EditAnimationKeys edits{id, {}};
        auto watermark = viewport.document().animation_key_watermark(id);
        if (pending.size() > std::numeric_limits<std::uint64_t>::max() - watermark)
            return false;
        std::set<ObjectId> shapes;
        for (const auto& [target, value] : pending) {
            const auto [bone, channel] = target;
            if (!only.empty() && !std::ranges::any_of(only, [&](const auto& entry) {
                    return entry.target == bone && entry.channel == channel;
                })) continue;
            if (shape_channel(channel)) {
                shapes.insert(viewport.document().object(bone)->parent);
                continue;
            }
            auto key = pending_key(target, value, watermark);
            edits.edits.push_back({bone, channel, key.id, std::move(key)});
        }
        auto& project = viewport.document();
        std::vector<ProjectCommand> commands;
        std::vector<TrackId> shape_channels;
        for (const auto mesh : shapes) shape_channels.append_range(shape_keys(mesh, {}, commands, edits, watermark));
        if (edits.edits.empty()) return false;
        commands.emplace_back(std::move(edits));
        const auto result = project.execute(commands, {project.id(), project.revision()});
        if (!result) {
            tell(QString::fromStdString(result.error().detail));
            return false;
        }
        if (only.empty()) {
            // The keys replace this pose. One that was set aside earlier can still return.
            auto kept = std::move(dropped_pose);
            discard_pending();
            dropped_pose = std::move(kept);
        }
        else {
            std::set<std::pair<ObjectId, AnimationChannel>> keyed;
            for (const auto& value : only) keyed.emplace(value.target, value.channel);
            keyed.insert(shape_channels.begin(), shape_channels.end());
            forget_pending(keyed);
        }
        viewport.clear_animation_edits();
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
    /// The clip values that a bone drag changes, or nothing when a transform cannot be keyed.
    [[nodiscard]] std::optional<std::map<TrackId, double>> staged_channels(
        std::span<const ViewportScene::BoneTransformEdit> edits) const {
        std::map<TrackId, double> staged;
        for (const auto& [bone, setup, original, value] : edits) {
            // Turning a bone under a turned parent moves it by a rounding error, which is no edit.
            const auto moved = [](double now, double before) {
                return std::abs(now - before) > 1e-9 * std::max(1.0, std::abs(before));
            };
            if (moved(value.translation.x, original.translation.x) || moved(value.translation.y, original.translation.y)) {
                staged[{bone, AnimationChannel::translation_x}] = value.translation.x - setup.translation.x;
                staged[{bone, AnimationChannel::translation_y}] = value.translation.y - setup.translation.y;
            }
            if (value.linear == original.linear) continue;
            const auto inverse = setup.linear.inverse();
            const auto components = inverse ? editable_linear_transform(*inverse * value.linear) : std::nullopt;
            if (!components) return std::nullopt;
            auto angle = components->rotation;
            const auto rotation = std::ranges::find_if(data->tracks, [&](const auto& track) {
                return track.target == bone && track.channel == AnimationChannel::rotation;
            });
            if (rotation != data->tracks.end()) {
                const auto previous = sample_animation_number(*rotation, playback.time()).value_or(0);
                const auto turn = 2 * std::numbers::pi;
                angle += std::round((previous - angle) / turn) * turn;
            }
            // Key only what the tool changed. A keyed Shear Y cannot be told apart from the other parts, so it needs all.
            const auto before = editable_linear_transform(*inverse * original.linear);
            const bool all = !before || std::ranges::any_of(data->tracks, [&](const auto& track) {
                return track.target == bone && track.channel == AnimationChannel::shear_y;
            });
            const auto differs = [](double a, double b) { return std::abs(a - b) > 1e-9; };
            if (all || differs(std::remainder(components->rotation - before->rotation, 2 * std::numbers::pi), 0))
                staged[{bone, AnimationChannel::rotation}] = angle;
            if (all || differs(components->scale.x, before->scale.x) || differs(components->scale.y, before->scale.y)) {
                staged[{bone, AnimationChannel::scale_x}] = components->scale.x;
                staged[{bone, AnimationChannel::scale_y}] = components->scale.y;
            }
            if (all || differs(components->shear, before->shear)) {
                staged[{bone, AnimationChannel::shear_x}] = components->shear;
                staged[{bone, AnimationChannel::shear_y}] = 0;
            }
        }
        return staged;
    }
    bool bone_edit(std::span<const ViewportScene::BoneTransformEdit> edits) {
        if (!animating() || !data) return false;
        if (const auto problem = pose_blocker(); !problem.isEmpty()) {
            reject_timing(problem);
            return false;
        }
        const auto staged = staged_channels(edits);
        if (!staged) {
            tell("Cannot key a singular bone transform");
            return false;
        }
        begin_pose_step();
        for (const auto& [key, value] : *staged) pending.insert_or_assign(key, value);
        posed_bones = viewport.animation_pose();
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
        if (mixing()) return "Close the mix preview.";
        if (reducing()) return "Close Reduce Keys.";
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
        if (!add_property_menu) return;
        const auto clip = viewport.document().object(id);
        const auto target = clip ? QString::fromStdString(clip->name) : QStringLiteral("No clip selected");
        const auto blocker = add_property_blocker();
        const auto scope = QStringLiteral("Clip: %1").arg(target);
        const auto detail = blocker.isEmpty() ? scope : scope + '\n' + blocker;
        if (add_property_menu->toolTip() != detail) {
            add_property_menu->setToolTip(detail);
            auto menu_detail = blocker.isEmpty() ? target : target + QStringLiteral(" · ") + blocker;
            menu_detail.replace(QStringLiteral("&"), QStringLiteral("&&"));
            add_property_menu->setText(QStringLiteral("Add Property (%1)").arg(menu_detail));
        }
        add_property_menu->setEnabled(blocker.isEmpty());
        if (property_picker && property_picker->isVisible()) {
            if (!animating() || !data || !master_clip_context() || (!picker_adds_empty_track && timer.isActive()))
                property_picker->hide();
            else if (auto rows = picker_rows(); rows.empty()) property_picker->hide();
            else property_picker->set(std::move(rows));
        }
    }

    /// Reads the properties of the selected objects that can be animated.
    std::vector<PropertyPicker::Row> picker_rows() {
        std::vector<PropertyPicker::Row> rows;
        picker_properties.clear();
        const auto& project = viewport.document();
        for (const auto object : viewport.selected_objects()) {
            const auto record = project.object(object);
            if (!record) continue;
            for (unsigned index = 0; index < static_cast<unsigned>(AnimationChannel::physics_reset); ++index) {
                const auto channel = static_cast<AnimationChannel>(index);
                if (picker_adds_empty_track ? !animation_target_matches(channel, record->rig)
                                            : !panel.can_edit_inspector_channel(object, channel)) continue;
                rows.push_back({QString::fromStdString(record->name) + " : " +
                                    QString::fromLatin1(animation_channel_info(channel).label),
                                std::ranges::any_of(data->tracks, [&](const auto& track) {
                                    return track_id(track) == TrackId{object, channel};
                                })});
                picker_properties.emplace_back(object, channel);
            }
        }
        return rows;
    }
    /// Opens the property list over the channel column.
    void open_property_picker(bool empty_track) {
        picker_adds_empty_track = empty_track;
        auto rows = picker_rows();
        if (rows.empty()) return reject_timing("Select an animatable object in the active clip's rig.");
        property_picker->open(empty_track ? QStringLiteral("Choose a property to add its empty track.")
                                          : QStringLiteral("Choose a property to add its first key at frame %1.")
                                                .arg(frame_text(static_cast<double>(playback.time()) *
                                                                data->frames_per_second / animation_ticks_per_second)),
                              std::move(rows));
    }
    void add_property() {
        if (const auto blocker = add_property_blocker(); !blocker.isEmpty())
            return reject_timing(blocker);
        open_property_picker(false);
    }
    /// Adds a property of the list with a key at the playhead, or as an empty track. Each one is one undo step.
    void add_picked_property(std::size_t row) {
        if (!animating() || !data || row >= picker_properties.size()) return;
        const auto property = picker_properties[row];
        const auto [object, channel] = property;
        if (std::ranges::any_of(data->tracks, [&](const auto& track) { return track_id(track) == property; })) return;
        if (picker_adds_empty_track) {
            auto changed = *data;
            changed.tracks.push_back({object, channel, {}});
            return edit(UpdateRig{id, std::move(changed)});
        }
        if (const auto blocker = add_property_blocker(); !blocker.isEmpty())
            return reject_timing(blocker);
        auto& project = viewport.document();
        const auto tick = playback.time();
        const auto identity = project.animation_key_watermark(id);
        const auto record = project.object(object);
        if (!record || !panel.can_edit_inspector_channel(object, channel) ||
            identity == std::numeric_limits<std::uint64_t>::max())
            return reject_timing("Add Property rejected: this channel cannot be keyed.");
        auto key = sample_key({object, channel, {}}, *record, identity + 1, true);
        const std::set<TrackId> tracks{property};
        const std::set<std::uint64_t> keys{key.id};
        EditAnimationKeys batch{id, {}};
        batch.edits.push_back({object, channel, key.id, std::move(key)});
        const auto result = project.execute(batch, {project.id(), project.revision()});
        if (!result) return reject_timing(QString::fromStdString(result.error().detail));
        if (pending_time == tick) forget_pending(tracks);
        revealed_properties = tracks;
        selected_tracks = tracks;
        selected_keys = keys;
        panel.refresh();
        filter->clear();
        property_type->setCurrentIndex(0);
        collapsed.clear();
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
        std::set<ObjectId> shapes;
        const auto selected_meshes = shape_meshes(viewport.selected_objects());
        for (const auto& [row, shape] : shape_rows) {
            const auto tracks = row_tracks(*row);
            if (scope == 0   ? hierarchy->currentItem() == row
                : scope == 1 ? selected_meshes.contains(shape.mesh)
                : scope == 2 ? timeline->isVisible() && std::ranges::any_of(tracks, [&](const auto* track) {
                                   return !hidden_tracks.contains(track_id(*track)); })
                             : std::ranges::all_of(tracks, [&](const auto* track) {
                                   return selected_tracks.contains(track_id(*track)); }))
                shapes.insert(shape.mesh);
        }
        for (int shown = 0; shown < channels->count(); ++shown) {
            if (scope == 0 && !shapes.empty()) break;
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
            if (shape_channel(track.channel)) {
                shapes.insert(viewport.document().object(track.target)->parent);
                continue;
            }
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
        std::vector<ProjectCommand> commands;
        std::vector<TrackId> keyed;
        for (const auto mesh : shapes) keyed.append_range(shape_keys(mesh, {}, commands, batch, watermark));
        if (batch.edits.empty())
            reject_timing("Nothing new to key at this frame. Edit a property or add a channel first.");
        else if (keyed.empty())
            edit(std::move(batch));
        else {
            commands.emplace_back(std::move(batch));
            auto& project = viewport.document();
            if (const auto result = project.execute(commands, {project.id(), project.revision()}); !result)
                return reject_timing(QString::fromStdString(result.error().detail));
            forget_pending(keyed);
            viewport.clear_animation_edits();
            panel.refresh();
            draw();
        }
    }
    /// The rig for a new clip: the selection first, then the open clip, then the only rig.
    std::optional<ObjectId> new_clip_rig() const {
        const auto& project = viewport.document();
        for (auto object = project.object(viewport.selected_object()); object; object = project.object(object->parent)) {
            if (std::holds_alternative<SkeletonDefinition>(object->rig)) return object->id;
            if (const auto* clip = std::get_if<AnimationDefinition>(&object->rig)) return clip->rig;
            if (const auto* actor = std::get_if<CharacterDefinition>(&object->rig); actor && !actor->external)
                if (const auto rig = project.object(actor->skeleton);
                    rig && std::holds_alternative<SkeletonDefinition>(rig->rig)) return rig->id;
        }
        if (data) return data->rig;
        std::optional<ObjectId> only;
        for (const auto candidate : project.children()) {
            const auto object = project.object(candidate);
            if (!object || !std::holds_alternative<SkeletonDefinition>(object->rig)) continue;
            if (only) return {};
            only = candidate;
        }
        return only;
    }
    void create() {
        for (auto object = viewport.document().object(viewport.selected_object()); object;
             object = viewport.document().object(object->parent))
            if (const auto* actor = std::get_if<CharacterDefinition>(&object->rig); actor && actor->external)
                return reject_timing("An external character uses the clips of its own project. Select a rig in this project.");
        const auto rig = new_clip_rig();
        if (!rig) return reject_timing("Select a rig, then create an animation.");
        const auto name = free_clip_name("Animation");
        // The pose belongs to the open clip. Undo removes the new clip first and then returns to the pose.
        const bool posed = !pending.empty();
        drop_pending();
        const auto result = viewport.document().execute(
            CreateObject{name.toStdString(), {}, {}, {}, AnimationDefinition{*rig, 48000, 24}});
        if (!result && posed) restore_pose();
        if (!result) return reject_timing(QString::fromStdString(result.error().detail));
        panel.refresh();
        open_clip(result->created_objects.front());
        if (!animating())
            mode();
        // The clip is ready. The name can be typed at once, or left as it is.
        rename_clip();
    }
    /// The name itself, or the first free number after it.
    QString free_clip_name(QString name) const {
        std::set<QString> used;
        for (const auto clip : ids)
            if (const auto record = viewport.document().object(clip)) used.insert(QString::fromStdString(record->name));
        if (!used.contains(name)) return name;
        static const QRegularExpression number("^(.*\\S) \\d{1,6}$");
        if (const auto match = number.match(name); match.hasMatch()) name = match.captured(1);
        int next = 2;
        while (used.contains(QStringLiteral("%1 %2").arg(name).arg(next))) ++next;
        return QStringLiteral("%1 %2").arg(name).arg(next);
    }
    void rename_clip() {
        const auto open = viewport.document().object(id);
        if (!open) return;
        ask({"Animation name", QString::fromStdString(open->name), {}, {}, "Rename",
             [this, clip = id](const QString& text, int) -> QString {
            const auto record = viewport.document().object(clip);
            const auto changed = text.trimmed().toStdString();
            if (changed.empty()) return "Enter a name.";
            if (!record || record->name == changed) return {};
            return refused([&] { edit(RenameObject{clip, changed}); });
        }});
    }
    /// Copies the open clip with its keys and events, opens the copy and offers its name.
    void duplicate_clip() {
        auto& project = viewport.document();
        const auto open = project.object(id);
        if (!open) return;
        pause_playback();
        const bool posed = !pending.empty();
        drop_pending();
        const auto result = project.execute(
            DuplicateAnimation{id, free_clip_name(QString::fromStdString(open->name)).toStdString()},
            {project.id(), project.revision()});
        if (!result && posed) restore_pose();
        if (!result) return reject_timing(QString::fromStdString(result.error().detail));
        panel.refresh();
        open_clip(result->created_objects.front());
        rename_clip();
    }
    /// Deletes the open clip. The clip that was open before it opens. Undo brings it back.
    void delete_clip() {
        auto& project = viewport.document();
        const auto open = project.object(id);
        if (!open) return;
        pause_playback();
        const auto name = QString::fromStdString(open->name);
        const bool posed = !pending.empty();
        drop_pending();
        const auto result = project.execute(DeleteObject{id}, {project.id(), project.revision()});
        if (!result && posed) restore_pose();
        if (!result) return reject_timing(QString::fromStdString(result.error().detail));
        panel.refresh();
        tell(QStringLiteral("Deleted the animation %1. Undo brings it back.").arg(name));
    }
    void track() {
        if (animating() && data) open_property_picker(true);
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
        if (!animating() || !data)
            return;
        const AnimationKey* original = nullptr;
        for (const auto& row : data->tracks)
            if (const auto found = std::ranges::find(row.keys, key.id, &AnimationKey::id); found != row.keys.end())
                original = &*found;
        if (!original)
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
    void paste_keys(bool hold = false, bool opposite = false, SideValues sides = SideValues::keep) {
        if (!animating() || !data || clipboard.empty())
            return;
        const auto reject = [this] { tell(QStringLiteral("The copied keys do not fit the current animation or FFD bindings.")); };
        if (clipboard_session != viewport.project_session()) return reject();
        if (clipboard_pose && clipboard_rig == data->rig && (!master_clip_context() || !pending.empty() ||
            clipboard_rig_revision != viewport.document().rig_revision(clipboard_rig))) return reject();
        const bool cross_rig = clipboard_rig != data->rig;
        std::optional<std::map<ObjectId, ObjectId>> mapping;
        if (cross_rig && opposite) {
            tell(QStringLiteral("Only keys copied from this rig can go to the opposite side."));
            return;
        }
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
        auto keys = clipboard;
        for (auto& item : keys) {
            if (mapping) item.target = mapping->at(item.target);
            if (hold) item.value->interpolation = Interpolation::stepped;
        }
        QString remark;
        if (opposite) {
            const bool mirrored = sides == SideValues::mirror;
            auto swapped = swap_sides(viewport.document(), data->rig, keys, sides);
            // Mirroring also turns parts without a side, such as a spine.
            if ((!mirrored || !swapped.unmatched.empty()) && std::ranges::equal(keys, swapped.keys, {}, &AnimationKeyEdit::target, &AnimationKeyEdit::target)) {
                tell(QStringLiteral(
                    "No copied part has an opposite side. Name the parts alike, for example Left arm and Right arm."));
                return;
            }
            QStringList names;
            for (const auto part : swapped.unmatched)
                if (const auto record = viewport.document().object(part)) names.append(QString::fromStdString(record->name));
            if (!names.empty()) remark += QStringLiteral(" No opposite side: %1.").arg(names.join(QStringLiteral(", ")));
            if (swapped.skipped)
                remark += QStringLiteral(" Left out %1 attachment, draw order or mesh keys.").arg(swapped.skipped);
            keys = std::move(swapped.keys);
        }
        auto plan = plan_key_paste(*data, keys, start - origin, watermark);
        if (plan.edits.empty()) {
            selected_keys = std::move(plan.keys);
            timeline->selected_event.reset();
            draw();
            tell(QStringLiteral("The same keys are already here.") + remark);
            return;
        }
        EditAnimationKeys edits{id, std::move(plan.edits)};
        const auto write_revision = viewport.document().revision();
        const auto scope = clipboard_ffd_sources.empty() ? QString{} :
            QStringLiteral("Deform key target · %1").arg(viewport.ffd_rig_scope(data->rig));
        if (!scope.isEmpty()) status->setText(scope);
        edit(std::move(edits));
        if (viewport.document().revision() != write_revision) {
            selected_keys = std::move(plan.keys);
            timeline->selected_event.reset();
            draw();
            if (opposite && !plan.replaced)
                tell((sides == SideValues::mirror ? QStringLiteral("Pasted %1 keys mirrored to the opposite side.")
                                                             : QStringLiteral("Pasted %1 keys to the opposite side."))
                                    .arg(selected_keys.size()) + remark);
            if (plan.replaced)
                tell((plan.replaced == 1 ? QStringLiteral("Pasted %1 keys. %2 existing key was replaced.")
                                                    : QStringLiteral("Pasted %1 keys. %2 existing keys were replaced."))
                                    .arg(selected_keys.size()).arg(plan.replaced) + remark);
        }
        if (!scope.isEmpty() && viewport.document().revision() != write_revision)
            tell(scope);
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
    /// Moves the selected keys. Returns the problem, or an empty text.
    QString offset_key_times(const QString& text) {
        auto edits = selected_timing_edits();
        if (edits.edits.empty()) return {};
        const auto frames = parse_number(text);
        const auto magnitude = frames ? animation_time(std::abs(*frames), data->frames_per_second) : std::nullopt;
        if (!magnitude) return QStringLiteral("Enter a number of frames.");
        if (*magnitude == 0) return {};
        for (auto& entry : edits.edits) {
            auto& time = entry.value->time;
            if (*magnitude > (*frames < 0 ? time : data->duration - time)) {
                reject_at("Offset keys would move outside the animation. No keys were moved.",
                          TrackId{entry.target, entry.channel}, time, true);
                return status->text();
            }
            time += *frames < 0 ? -*magnitude : *magnitude;
        }
        return retime_problem(std::move(edits));
    }
    QString retime_problem(EditAnimationKeys edits) {
        const auto before = viewport.document().revision();
        retime(std::move(edits));
        return viewport.document().revision() == before ? status->text() : QString{};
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
    /// Spreads the selected keys from the earliest one. Returns the problem, or an empty text.
    QString scale_key_times(const QString& text) {
        auto edits = selected_timing_edits();
        if (edits.edits.size() < 2) return {};
        const auto factor = parse_number(text);
        if (!factor || *factor < 0.01 || *factor > 10) return QStringLiteral("Enter a factor from 0.01 to 10.");
        const auto anchor = std::ranges::min_element(edits.edits, {}, [](const auto& entry) {
            return entry.value->time;
        })->value->time;
        // Millionths keep a third exact enough. Split the product to avoid overflowing a signed tick.
        constexpr AnimationTick precision = 1000000;
        const auto units = static_cast<AnimationTick>(std::llround(*factor * precision));
        if (units == precision) return {};
        const auto limit = data->duration - anchor;
        for (auto& entry : edits.edits) {
            const auto delta = entry.value->time - anchor;
            const auto whole = delta / precision;
            const auto fraction = ((delta % precision) * units + precision / 2) / precision;
            if (fraction > limit || whole > (limit - fraction) / units) {
                reject_at("Scaled keys would move outside the animation. No keys were moved.",
                          TrackId{entry.target, entry.channel}, entry.value->time, true);
                return status->text();
            }
            entry.value->time = anchor + whole * units + fraction;
        }
        return retime_problem(std::move(edits));
    }
    void set_duration(AnimationTick duration) {
        if (duration == data->duration) return;
        auto changed = *data;
        changed.duration = duration;
        // A loop over the whole clip keeps covering the whole clip.
        if (changed.loop == std::pair<AnimationTick, AnimationTick>{0, data->duration}) changed.loop->second = duration;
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
    /// The part of the clip that repeats, or nothing when the clip plays once.
    AnimationLoop played_loop() const {
        if (data->loop || !looping) return data->loop;
        return std::pair{AnimationTick{0}, data->duration};
    }
    void smooth_loop_ends() {
        if (!animating() || !data) return;
        auto smoothing = smooth_loop(*data);
        const auto count = [](std::size_t channels, const char* one, const char* several) {
            return channels ? QString::fromLatin1(channels == 1 ? one : several).arg(channels) : QString{};
        };
        const auto notes =
            count(smoothing.linear, " %1 channel has a Linear key at the ends. Set it to Bezier and repeat.",
                  " %1 channels have Linear keys at the ends. Set them to Bezier and repeat.") +
            count(smoothing.missing, " %1 channel has no key at an end of the loop.",
                  " %1 channels have no key at an end of the loop.") +
            count(smoothing.open, " %1 channel starts and ends differently.", " %1 channels start and end differently.");
        const auto changed = smoothing.edits.size();
        if (changed) {
            const auto before = viewport.document().revision();
            edit(EditAnimationKeys{id, std::move(smoothing.edits)});
            if (viewport.document().revision() == before) return;
            tell(QStringLiteral("Joined the curves at the ends of the loop.") + notes);
        } else {
            tell((notes.isEmpty() ? QStringLiteral("The ends of the loop join already.")
                                             : QStringLiteral("Nothing changed.")) + notes);
        }
    }
    /// Handles for a key that becomes Bezier. They follow the neighboring keys.
    std::array<double, 4> new_handles(const AnimationKeyEdit& entry) const {
        for (const auto& track : data->tracks) {
            if (track.target != entry.target || track.channel != entry.channel) continue;
            const auto key = std::ranges::find(track.keys, entry.id, &AnimationKey::id);
            if (key != track.keys.end()) return smooth_handles(track, static_cast<std::size_t>(key - track.keys.begin()), played_loop());
        }
        return AnimationKey{}.handles;
    }
    void apply_interpolation(Interpolation kind) {
        auto edits = selected_timing_edits();
        std::erase_if(edits.edits, [&](const auto& entry) { return entry.value->interpolation == kind; });
        if (edits.edits.empty()) return;
        for (auto& entry : edits.edits) {
            entry.value->interpolation = kind;
            if (kind == Interpolation::bezier)
                entry.value->handles = new_handles(entry);
        }
        edit(std::move(edits));
    }
    /// Whether keys of this channel always hold their value until the next key.
    bool stepped_channel(ObjectId target, AnimationChannel channel) const {
        const auto record = viewport.document().object(target);
        const auto* control = record ? std::get_if<ControlDefinition>(&record->rig) : nullptr;
        return channel == AnimationChannel::attachment || channel == AnimationChannel::draw_order ||
            channel == AnimationChannel::ik_bend ||
            (channel == AnimationChannel::control_value && control && control->kind != ControlValueKind::scalar);
    }
    /// The selected keys for the Inspector.
    std::optional<inspector::KeyView> key_view() const {
        const auto edits = selected_timing_edits().edits;
        if (edits.empty()) return std::nullopt;
        inspector::KeyView view;
        const auto& first = *edits.front().value;
        view.interpolation = first.interpolation;
        view.handles = first.handles;
        for (const auto& entry : edits) {
            view.keys.push_back(entry.id);
            view.stepped_only |= stepped_channel(entry.target, entry.channel);
            if (view.interpolation != entry.value->interpolation) view.interpolation.reset();
            view.handles_differ |= entry.value->handles != first.handles;
        }
        if (edits.size() > 1) {
            view.context = QStringLiteral("%1 keys selected").arg(edits.size());
            return view;
        }
        const auto& entry = edits.front();
        const auto object = viewport.document().object(entry.target);
        view.context = (object ? QString::fromStdString(object->name) + " / " : QString{}) +
            QString::fromLatin1(animation_channel_info(entry.channel).label);
        view.frame = QString::number(static_cast<double>(first.time) * data->frames_per_second / animation_ticks_per_second, 'g', 10);
        const auto* number = std::get_if<double>(&first.value);
        view.degrees = number && shows_degrees(entry.channel);
        view.value_editable = number && !view.stepped_only;
        view.value = number ? QString::number(*number * display_factor(entry.channel), 'g', 10)
                            : QString::fromStdString(std::get<std::string>(first.value));
        return view;
    }
    /// Writes changed keys as one undo step. Returns the problem, or an empty text.
    QString write_keys(EditAnimationKeys edits) {
        auto& project = viewport.document();
        const auto result = project.execute(std::move(edits), {project.id(), project.revision()});
        if (!result) return QString::fromStdString(result.error().detail);
        panel.refresh();
        return {};
    }
    QString set_key_frame(const QString& text) {
        auto edits = selected_timing_edits();
        if (edits.edits.size() != 1) return {};
        auto& entry = edits.edits.front();
        const auto position = parse_number(text);
        const auto tick = position ? animation_time(*position, data->frames_per_second) : std::nullopt;
        if (!tick || *tick < 0 || *tick > data->duration) return QStringLiteral("Enter a frame within the clip.");
        for (const auto& track : data->tracks)
            if (track.target == entry.target && track.channel == entry.channel)
                for (const auto& key : track.keys)
                    if (key.id != entry.id && key.time == *tick)
                        return QStringLiteral("This channel already has a key at that frame.");
        if (entry.value->time == *tick) return {};
        entry.value->time = *tick;
        return write_keys(std::move(edits));
    }
    QString set_key_value(const QString& text) {
        auto edits = selected_timing_edits();
        if (edits.edits.size() != 1) return {};
        auto& entry = edits.edits.front();
        const auto number = parse_number(QString(text).remove(QChar(0xb0)));
        if (!number) return QStringLiteral("Enter a number.");
        const auto value = *number / display_factor(entry.channel);
        if (entry.value->value == std::variant<double, std::string>{value}) return {};
        entry.value->value = value;
        return write_keys(std::move(edits));
    }
    QString set_key_handle(std::size_t index, double value) {
        auto edits = selected_timing_edits();
        std::erase_if(edits.edits, [&](const auto& entry) { return entry.value->handles[index] == value; });
        for (auto& entry : edits.edits) {
            entry.value->handles[index] = value;
            if (entry.value->handles[0] > entry.value->handles[2])
                return QStringLiteral("The first handle time must not exceed the second one.");
        }
        return edits.edits.empty() ? QString{} : write_keys(std::move(edits));
    }
    /// Shows the fields of the selected keys or event in the Inspector and gives them keyboard focus.
    void edit_keys(std::optional<inspector::KeySection::Timing> timing = {}) {
        refresh_key_details();
        const bool event = event_view().has_value();
        if (!animating() || (selected_keys.empty() && (!event || timing))) {
            tell("Select a key first.");
            return;
        }
        if (auto* inspector = panel.window()->findChild<QDockWidget*>("inspector")) {
            inspector->show();
            inspector->raise();
        }
        if (timing) key_section->reveal(*timing);
        else if (event) event_section->reveal();
        else key_section->reveal();
    }
};

void AnimationPanel::sync_shortcut_hints(const input::ShortcutManager& shortcuts) {
    const auto update = [&](auto* item) {
        const auto id = item->property("timelineBinding").toString();
        if (id.isEmpty()) return;
        if (!item->property("timelineHint").isValid()) item->setProperty("timelineHint", item->toolTip());
        const auto label = item->property("timelineHint").toString();
        const auto shortcut = shortcuts.binding_text(id);
        item->setToolTip(shortcut.isEmpty() ? label : label + " · " + shortcut);
    };
    for (auto* action : findChildren<QAction*>()) update(action);
    for (auto* button : findChildren<QToolButton*>()) update(button);
}

QWidget* AnimationPanel::key_section() const { return state_->key_section; }
QWidget* AnimationPanel::event_section() const { return state_->event_section; }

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
    viewport.set_posed_clip([&s](const ViewportScene::PoseDrag& drag) { return s.posed_clip(drag); });
    viewport.set_animation_target([&s](ObjectId constraint, Vector2 position) {
        const std::array values{AnimationPreviewValue{constraint, AnimationChannel::constraint_x, position.x},
                                AnimationPreviewValue{constraint, AnimationChannel::constraint_y, position.y}};
        s.panel.stage_inspector_values(values, true);
    });
    viewport.set_animation_adjust([&s](ViewportScene::AdjustPhase phase, char tool,
                                         std::span<const ViewportScene::BoneTransformEdit> edits) {
        return s.adjust_animation(phase, tool, edits);
    });
    auto* panel = new QWidget(this);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* header_bar = new QWidget(panel);
    header_bar->setObjectName("dynamo.timeline.header");
    header_bar->setProperty("timelineBar", true);
    header_bar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto* heading = new QHBoxLayout(header_bar);
    heading->setContentsMargins(4, 2, 4, 2);
    auto* view_tabs = new QTabBar(panel);
    view_tabs->setObjectName("dynamo.timeline.views");
    view_tabs->setAccessibleName("Animation view");
    view_tabs->setFocusPolicy(Qt::StrongFocus);
    connect(view_tabs, &QTabBar::tabBarClicked, view_tabs, [view_tabs](int index) {
        if (index >= 0) view_tabs->setFocus(Qt::MouseFocusReason);
    });
    // The open view is as clear as an active tool, also while the window is inactive.
    view_tabs->setDrawBase(false);
    view_tabs->setStyleSheet("QTabBar::tab { background: #262d38; border: 1px solid #343d49; border-radius: 4px; padding: 3px 9px; margin-right: 3px; }"
                             "QTabBar::tab:hover { background: #2e3642; }"
                             "QTabBar::tab:selected { background: #2b4560; border-color: #4f8fc9; }"
                             "QTabBar::tab:focus { border-color: #9acbff; }");
    for (const auto* name : TimelineLayout::views_order) view_tabs->addTab(QString::fromLatin1(name));
    view_tabs->setCurrentIndex(1);
    setTitleBarWidget(new DockTabHeader(owner, *this));
    auto* panel_menu = new QToolButton(panel);
    panel_menu->setText("Options");
    panel_menu->setObjectName("dynamo.timeline.panel_menu");
    panel_menu->setAccessibleName("Animation options");
    panel_menu->setToolTip("Playback, timing, key, clip and view options");
    panel_menu->setPopupMode(QToolButton::InstantPopup);
    view_tabs->setAccessibleDescription("Dopesheet active");
    s.key_section = new inspector::KeySection({
        [&s](const QString& text) { return s.set_key_frame(text); },
        [&s](const QString& text) { return s.set_key_value(text); },
        [&s](Interpolation kind) { s.apply_interpolation(kind); return QString{}; },
        [&s](std::size_t index, double value) { return s.set_key_handle(index, value); },
        [&s](const QString& text) { return s.offset_key_times(text); },
        [&s](const QString& text) { return s.scale_key_times(text); }});
    s.key_section->setParent(panel);
    s.event_section = new inspector::EventSection({
        [&s](std::uint64_t event) { s.select_event(event); },
        [&s](const QString& text) { return s.set_event_name(text); },
        [&s](const QString& text) { return s.set_event_frame(text); },
        [&s](inspector::EventView::Payload payload) {
            return s.write_event([&](AnimationEvent& event) { event.payload = payload; });
        },
        [&s] { if (s.timeline->selected_event) s.change_event(*s.timeline->selected_event, {}); }});
    s.event_section->setParent(panel);
    s.key_details = new KeyDetailsButton(panel);
    s.key_details->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    s.key_details->setObjectName("animation.key_details");
    s.key_details->setFocusPolicy(Qt::StrongFocus);
    s.key_details->hide();
    connect(s.key_details, &QToolButton::clicked, this, [&registry] {
        static_cast<void>(registry.invoke("animation.curve"));
    });
    s.pending_button = new QToolButton(panel);
    s.pending_button->setAccessibleName("Key edited channels");
    s.pending_button->setToolTip("Key edited channels at the current frame");
    s.pending_button->hide();
    connect(s.pending_button, &QToolButton::clicked, this, [&registry] {
        static_cast<void>(registry.invoke("animation.key_edited"));
    });
    s.auto_key_button = new QToolButton(panel);
    s.auto_key_button->setProperty("timelineBinding", "animation.auto_key");
    s.pending_button->setProperty("timelineBinding", "animation.key_edited");
    s.auto_key_button->setCheckable(true);
    s.auto_key_button->setAccessibleName("Auto Key");
    s.auto_key_button->setToolTip("Automatically key edited channels");
    connect(s.auto_key_button, &QToolButton::clicked, this, [&registry] {
        static_cast<void>(registry.invoke("animation.auto_key"));
    });
    auto* key_button = new QToolButton(panel);
    s.key_button = key_button;
    key_button->setText("Key");
    key_button->setObjectName("dynamo.timeline.key");
    key_button->setAccessibleName("Key selected objects");
    key_button->setToolTip("Key the channels of the selected objects at the current frame");
    key_button->setProperty("timelineBinding", "animation.key_selected");
    key_button->setPopupMode(QToolButton::MenuButtonPopup);
    connect(key_button, &QToolButton::clicked, this, [&registry] {
        static_cast<void>(registry.invoke("animation.key_selected"));
    });
    auto* toolbar = new TimelineTools(panel);
    toolbar->setObjectName("dynamo.timeline.tools");
    toolbar->setProperty("timelineControls", true);
    heading->setSpacing(TimelineLayout::transport_spacing);
    heading->addWidget(s.auto_key_button);
    heading->addWidget(key_button);
    heading->addWidget(s.pending_button);
    heading->addWidget(toolbar, 1);
    heading->addWidget(s.key_details);
    layout->addWidget(header_bar);
    auto* transport_bar = new TimelineTransport(panel);
    transport_bar->setObjectName("dynamo.timeline.transport");
    transport_bar->setProperty("timelineControls", true);
    auto* transport = new QHBoxLayout(transport_bar);
    transport->setContentsMargins(0, 0, 0, 0);
    transport->setSpacing(TimelineLayout::compact_transport_spacing);
    transport_bar->setFixedHeight(TimelineLayout::ruler_height);
    transport_bar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    s.clips = new QComboBox(panel);
    s.clips->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    s.channels = new QComboBox(panel);
    s.filter = new QLineEdit(panel);
    s.filter->setPlaceholderText(QStringLiteral("Filter"));
    s.selected_only = new QCheckBox("Selected", panel);
    s.animated_only = new QCheckBox("Animated", panel);
    auto* channel_tree = new DopesheetChannels(panel);
    s.hierarchy = channel_tree;
    channel_tree->setItemDelegate(new ChannelPathDelegate(channel_tree));
    s.hierarchy->setObjectName("dynamo.timeline.channels");
    s.hierarchy->setAccessibleName("Dopesheet channels");
    s.hierarchy->setHeaderHidden(true);
    s.hierarchy->setIndentation(TimelineLayout::tree_indentation);
    s.hierarchy->setTextElideMode(Qt::ElideRight);
    s.hierarchy->setFrameShape(QFrame::NoFrame);
    s.hierarchy->setUniformRowHeights(true);
    s.hierarchy->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    s.hierarchy->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    s.hierarchy->setSelectionMode(QAbstractItemView::ExtendedSelection);
    channel_tree->row_state = [&s](const QTreeWidgetItem& item) { return s.row_state(item); };
    channel_tree->activated = [&s](QTreeWidgetItem& item, DopesheetChannels::Part part) {
        if (part == DopesheetChannels::Part::key) s.toggle_row_key(item);
        else s.begin_value_edit(State::track_id(*s.row_tracks(item).front()));
    };
    channel_tree->drag_start = [&s](QTreeWidgetItem& item) {
        return s.begin_value_drag(State::track_id(*s.row_tracks(item).front()));
    };
    channel_tree->drag_move = [&s](double distance) { return s.move_value_drag(distance); };
    channel_tree->drag_finish = [&s](bool commit) { s.finish_value_drag(commit); };
    channel_tree->viewport()->setMouseTracking(true);
    s.value_field = new ChannelValueField(s.hierarchy->viewport());
    s.value_field->setObjectName("dynamo.timeline.row_value");
    s.value_field->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    s.value_field->setStyleSheet("QLineEdit { background: #11151c; border: 1px solid #4f8fc9; border-radius: 3px; padding: 0px 3px; }");
    s.value_field->finished = [&s](bool accept, int step) { s.finish_value_edit(accept, step); };
    s.value_field->hide();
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
    s.dope_scroll->setMinimumHeight(TimelineLayout::header_height + TimelineLayout::minimum_rows * TimelineLayout::row_height);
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
    auto* channel_pane = new ChannelPane(sheet);
    channel_pane->setMinimumWidth(TimelineLayout::channel_min_width);
    s.timeline->setMinimumWidth(TimelineLayout::timeline_min_width);
    auto* channel_column = new QVBoxLayout(channel_pane);
    channel_column->setContentsMargins(0, 0, 0, 0);
    channel_column->setSpacing(0);
    // The bars lie above the list, so they can stay in view while the rows scroll.
    channel_column->addSpacing(TimelineLayout::header_height);
    auto* channel_header = new QWidget(channel_pane);
    channel_header->setAutoFillBackground(true);
    channel_pane->header = channel_header;
    auto* header_column = new QVBoxLayout(channel_header);
    header_column->setContentsMargins(0, 0, 0, 0);
    header_column->setSpacing(0);
    header_column->addWidget(transport_bar);
    // A fixed bar keeps the channel rows level with their keys.
    auto* overview_bar = new QWidget(channel_header);
    overview_bar->setFixedHeight(TimelineLayout::row_height);
    auto* overview_row = new QHBoxLayout(overview_bar);
    overview_row->setContentsMargins(0, 0, 0, 0);
    overview_row->setSpacing(0);
    s.overview = new QPushButton("All Keys", channel_pane);
    s.overview->setObjectName("dynamo.timeline.overview");
    s.overview->setAccessibleName("Select active animation");
    s.overview->setFlat(true);
    s.overview->setStyleSheet("padding: 0px;");
    s.overview->setFixedHeight(TimelineLayout::row_height);
    s.overview->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    overview_row->addWidget(s.overview, 1);
    const auto channel_tool = [&](const char* label, const char* tip, const char* symbol) {
        auto* tool = new QToolButton(channel_pane);
        tool->setAutoRaise(true);
        tool->setIcon(timeline_icon(*tool, QString::fromUtf8(symbol)));
        tool->setFixedSize(TimelineLayout::tool_icon_width, TimelineLayout::row_height);
        tool->setAccessibleName(QString::fromLatin1(label));
        tool->setToolTip(QString::fromLatin1(tip));
        overview_row->addWidget(tool);
        return tool;
    };
    auto* expand_tool = channel_tool("Expand all tracks", "Expand every object group in the channel list", "⌄");
    connect(expand_tool, &QToolButton::clicked, this, [&registry] {
        static_cast<void>(registry.invoke("animation.expand_all"));
    });
    auto* filter_tool = channel_tool("Filter channels", "Show only matching channels", "filter");
    filter_tool->setObjectName("dynamo.timeline.filter");
    filter_tool->setMenu(filters);
    filter_tool->setPopupMode(QToolButton::InstantPopup);
    overview_bar->setProperty("timelineControls", true);
    header_column->addWidget(overview_bar);
    connect(s.overview, &QPushButton::clicked, this, [&s] {
        if (s.data) s.viewport.select_object(s.id);
    });
    channel_column->addWidget(s.hierarchy, 1);
    s.hierarchy->setMinimumSize(0, 0);
    s.hierarchy->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    sheet->addWidget(channel_pane);
    sheet->addWidget(s.timeline);
    s.dope_scroll->setWidget(sheet);
    auto* pinned_ruler = new PinnedRuler(*s.timeline);
    const auto pin_header = [&s, channel_pane, pinned_ruler] {
        const int scrolled = s.graph_channels ? 0 : s.dope_scroll->verticalScrollBar()->value();
        channel_pane->pin(scrolled);
        pinned_ruler->pin(scrolled);
    };
    connect(s.dope_scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, pin_header);
    s.timeline->resized = pin_header;
    connect(s.hierarchy, &QTreeWidget::currentItemChanged, this, [&s](auto* item) {
        if (!item || !s.hierarchy->hasFocus() || !s.dope_scroll->isVisible()) return;
        const auto rect = s.hierarchy->visualItemRect(item);
        if (rect.isEmpty()) return;
        s.scroll_to(rect.top(), rect.bottom() + 1);
    });
    auto* graph_split = new TimelineSplit(tabs);
    s.graph_page = graph_split;
    s.curve = new AnimationCanvas(true, graph_split, s.selected_keys);
    s.curve->setMinimumWidth(TimelineLayout::timeline_min_width);
    graph_split->addWidget(s.curve);
    const auto place_channels = [graph_split, channel_pane, sheet](bool graph) {
        auto* target = graph ? graph_split : sheet;
        target->insertWidget(0, channel_pane);
        channel_pane->show();
        target->restore_channel_width();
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
        channel_tree->setAccessibleName(graph ? "Graph channels" : "Dopesheet channels");
        view_tabs->setAccessibleDescription(graph ? "Graph active" : "Dopesheet active");
        s.graph_channels = graph;
        channel_tree->setRootIsDecorated(!graph);
        channel_tree->setTextElideMode(graph ? Qt::ElideNone : Qt::ElideRight);
        channel_tree->shared_scroll = !graph;
        channel_tree->setVerticalScrollBarPolicy(graph ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
        if (!graph) channel_tree->verticalScrollBar()->setValue(0);
        pin_header();
        s.refresh_channels();
        s.draw();
        s.show_selection_later();
    });
    s.channels->hide();
    layout->addWidget(tabs, 1);
    s.prompt = new InlinePrompt(panel);
    s.prompt->closed = [&s] {
        (s.timeline->isVisible() ? s.timeline : s.curve)->setFocus(Qt::OtherFocusReason);
    };
    layout->addWidget(s.prompt);
    s.property_picker = new PropertyPicker(panel, {
        [&s](std::size_t row) { s.add_picked_property(row); },
        [&s, panel, tabs, channel_pane] {
            // The list covers the channel rows, below the transport and above the footer.
            const int top = std::max(s.hierarchy->mapTo(panel, QPoint{}).y(), tabs->mapTo(panel, QPoint{}).y());
            const int left = std::max(0, channel_pane->mapTo(panel, QPoint{}).x());
            const int bottom = tabs->mapTo(panel, QPoint(0, tabs->height())).y();
            const int width = std::min(std::max(channel_pane->width(), TimelineLayout::picker_width), panel->width() - left);
            return QRect(left, top, width, std::max(0, bottom - top));
        },
        [&s] { s.hierarchy->setFocus(Qt::OtherFocusReason); }});
    auto* footer_bar = new TimelineFooter(panel);
    footer_bar->setObjectName("dynamo.timeline.footer");
    footer_bar->setProperty("timelineBar", true);
    footer_bar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto* footer = new QHBoxLayout(footer_bar);
    footer->setContentsMargins(4, 2, 4, 2);
    footer->setSpacing(TimelineLayout::transport_spacing);

    auto* zoom_slider = new QSlider(Qt::Horizontal, panel);
    zoom_slider->setObjectName("dynamo.timeline.zoom");
    zoom_slider->setAccessibleName("Timeline zoom");
    zoom_slider->setRange(0, TimelineLayout::zoom_steps);
    zoom_slider->setFixedWidth(TimelineLayout::zoom_slider_width);
    const auto zoom_button = [&](const QString& text, const QString& label) {
        auto* button = new QToolButton(panel);
        button->setText(text);
        button->setAccessibleName(label);
        button->setToolTip(label);
        button->setFixedWidth(TimelineLayout::zoom_control_width);
        return button;
    };
    auto* zoom_out = zoom_button("−", "Zoom Out");
    auto* zoom_in = zoom_button("+", "Zoom In");
    auto* zoom_fit = zoom_button("↔", "Fit Clip");
    auto* time_scroll = new QScrollBar(Qt::Horizontal, panel);
    time_scroll->setObjectName("dynamo.timeline.time_scroll");
    time_scroll->setAccessibleName("Animation time range");
    footer->addWidget(view_tabs);
    for (const auto& control : TimelineLayout::curves) {
        const auto id = QString::fromLatin1(control.action);
        auto* button = new QToolButton(footer_bar);
        auto* item = new QAction(QString::fromLatin1(control.label), button);
        item->setIcon(timeline_icon(*button, QString::fromUtf8(control.symbol)));
        item->setToolTip(QStringLiteral("%1 between the selected keys and the next ones").arg(item->text()));
        // Both timeline contexts share the same profile category and command name.
        item->setProperty("timelineBinding", id + ".dopesheet");
        item->setEnabled(false);
        item->setCheckable(true);
        button->setStyleSheet("QToolButton { border: 1px solid transparent; border-radius: 4px; padding: 2px 7px; }"
                              "QToolButton:hover:enabled { background: #2e3642; }"
                              "QToolButton:checked { background: #2b4560; border-color: #4f8fc9; }"
                              "QToolButton:disabled { color: #66717f; }"
                              "QToolButton:focus { border-color: #9acbff; }");
        s.curve_actions.emplace_back(static_cast<Interpolation>(s.curve_actions.size()), item);
        connect(item, &QAction::triggered, this, [&registry, &s, id] {
            static_cast<void>(registry.invoke(id));
            s.refresh_key_details();
        });
        button->setDefaultAction(item);
        button->setAccessibleName(item->text());
        button->setObjectName(id);
        footer->addWidget(button);
        footer_bar->curves.append(button);
        s.key_toolbar_actions.push_back(item);
    }
    footer_bar->wide_only = {zoom_slider, zoom_out, zoom_in};
    footer->addWidget(zoom_out);
    footer->addWidget(zoom_slider);
    footer->addWidget(zoom_in);
    footer->addWidget(zoom_fit);
    footer->addWidget(time_scroll, 1);
    s.mode_state = new QToolButton(footer_bar);
    s.mode_state->setObjectName("dynamo.timeline.mode_state");
    s.mode_state->hide();
    connect(s.mode_state, &QToolButton::clicked, panel_menu, &QToolButton::showMenu);
    footer->addWidget(s.mode_state);
    footer->addWidget(panel_menu);
    layout->addWidget(footer_bar);
    connect(view_tabs, &QTabBar::currentChanged, this, [tabs, view_tabs](int index) {
        const bool keep_focus = view_tabs->hasFocus();
        tabs->setCurrentIndex(1 - index);
        if (keep_focus) view_tabs->setFocus(Qt::TabFocusReason);
    });
    connect(tabs, &QTabWidget::currentChanged, this, [view_tabs](int index) { view_tabs->setCurrentIndex(1 - index); });
    const auto active_canvas = [tabs, &s] { return tabs->currentIndex() == 0 ? s.timeline : s.curve; };
    constexpr int scroll_units = TimelineLayout::time_scroll_units;
    const double log_range = std::log(TimelineLayout::maximum_zoom);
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
            std::log(canvas->zoom) * TimelineLayout::zoom_steps / log_range)));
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
        canvas->zoom = std::exp(value * log_range / TimelineLayout::zoom_steps);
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
    hide();
    auto* menu = owner.menuBar()->addMenu("Animation");
    menu->setObjectName("dynamo.animation-menu");
    const auto add = [&](QString id, QString label, QString category, QString reference, auto fn,
                         std::optional<input::EditorMode> required_mode = {}, bool menu_item = true,
                         std::function<bool()> checked = {}) {
        input::Action action{std::move(id), std::move(label), std::move(category), std::move(reference),
                             input::InputContext::global, false, false, [fn](input::Trigger) { fn(); }, {},
                             required_mode, std::move(checked)};
        if (menu_item) registry.menu(*menu, std::move(action));
        else registry.add(std::move(action));
    };
    auto* panel_commands = new QMenu(panel_menu);
    panel_commands->setToolTipsVisible(true);
    auto* expanded_group_keys = new QAction("Group Rows Show Keys When Expanded", panel_commands);
    expanded_group_keys->setObjectName("dynamo.timeline.expanded_group_keys");
    expanded_group_keys->setCheckable(true);
    constexpr auto group_keys_setting = "timeline/spineExpandedGroupKeys";
    s.show_expanded_group_keys = QSettings("DynaMo", "DynaMo").value(group_keys_setting, false).toBool();
    expanded_group_keys->setChecked(s.show_expanded_group_keys);
    connect(expanded_group_keys, &QAction::toggled, this, [&s, group_keys_setting](bool checked) {
        s.show_expanded_group_keys = checked;
        QSettings("DynaMo", "DynaMo").setValue(group_keys_setting, checked);
        s.refresh_channels();
        s.draw();
    });
    panel_menu->setMenu(panel_commands);
    static_cast<void>(registry.add({"animation.frame_rate", "Frames Per Second", {}, {},
        input::InputContext::global, false, false, [&s](input::Trigger) {
            s.edit_time_field(4, "Frame rate", "Frames per second, from 1 to 1000");
        }, [&s] { return s.data.has_value(); }, input::EditorMode::animate}));
    connect(panel_commands, &QMenu::aboutToShow, this, [&registry] { registry.refresh_availability(); });
    add("animation.focus_playhead", "Center Playhead", {}, {}, [&s] {
        auto* canvas = s.timeline->isVisible() ? s.timeline : s.curve;
        const auto position = static_cast<double>(s.playback.time()) / static_cast<double>(canvas->duration);
        canvas->offset = std::clamp(position * canvas->zoom - 0.5, 0.0, canvas->zoom - 1);
        canvas->time_view_changed();
        canvas->update();
    });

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
            if (s.remembers_auto_key) QSettings("DynaMo", "DynaMo").setValue("timeline/autoKey", s.auto_key);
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
    add("animation.key_transform", "Key Transform Values", "Keying", {}, [&s] { if (s.key_transform) s.key_transform(); },
        input::EditorMode::animate);
    add("animation.key_tracks", "Key Selected Channels", {}, {}, [&s] { s.key_scope(3); });
    add("animation.key_pose", "Key Whole Pose", "Keying", {}, [&s] { s.key_whole_pose(); }, input::EditorMode::animate);
    add("animation.key_shown", "Key Shown", "Keying", "Key Shown", [&s] { s.key_scope(2); });
    add("animation.create", "New Animation", "New", "New Animation", [&s] { s.create(); });
    const auto clip_open = [&s] { return s.animating() && s.data.has_value() && !s.incoming; };
    registry.menu(*menu, {"animation.rename_clip", "Rename Animation…", {}, {}, input::InputContext::global,
        false, false, [&s](input::Trigger) { s.rename_clip(); }, clip_open, input::EditorMode::animate});
    registry.menu(*menu, {"animation.duplicate_clip", "Duplicate Animation", {}, {}, input::InputContext::global,
        false, false, [&s](input::Trigger) { s.duplicate_clip(); }, clip_open, input::EditorMode::animate});
    registry.menu(*menu, {"animation.delete_clip", "Delete Animation", {}, {}, input::InputContext::global,
        false, false, [&s](input::Trigger) { s.delete_clip(); }, clip_open, input::EditorMode::animate});
    registry.menu(*menu, {"animation.events", "New Event", {}, {}, input::InputContext::global,
        false, false, [&s](input::Trigger) { s.add_event(); }, [&s] { return s.data.has_value(); },
        input::EditorMode::animate});
    add("animation.audio_import", "Import Audio Reference…", {}, {}, [&s] { s.import_audio(); });
    add("animation.audio_offset", "Audio Timing", {}, {}, [&s] { s.offset_audio(); });
    add("animation.audio_remove", "Remove Audio Reference", {}, {}, [&s] { s.set_audio_reference({}, 0); });
    add("animation.audio_export", "Export Timeline Audio…", {}, {}, [&s] { s.export_audio(); });
    add("animation.track", "New Empty Track", {}, {}, [&s] { s.track(); });
    add("animation.key", "Insert or Update Key", {}, {}, [&s] { s.insert(); });
    add("animation.curve", "Key Properties", {}, {}, [&s] { s.edit_keys(); });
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
    add("animation.offset_time", "Offset Selected Key Times", {}, {},
        [&s] { s.edit_keys(inspector::KeySection::Timing::offset); }, input::EditorMode::animate);
    add("animation.reverse_time", "Reverse Selected Key Times", {}, {}, [&s] { s.reverse_key_times(); }, input::EditorMode::animate);
    add("animation.paste_hold", "Paste Keys at Playhead as Stepped", {}, {}, [&s] { s.paste_keys(true); }, input::EditorMode::animate);
    add("animation.paste_mirrored", "Paste Keys Mirrored", {}, {}, [&s] { s.paste_keys(false, true, SideValues::mirror); },
        input::EditorMode::animate);
    add("animation.paste_opposite", "Paste Keys to Opposite Side", {}, {}, [&s] { s.paste_keys(false, true); },
        input::EditorMode::animate);
    add("animation.smooth_loop", "Smooth Loop Start and End", {}, {}, [&s] { s.smooth_loop_ends(); },
        input::EditorMode::animate);
#ifdef FOUNDATION_VIEWPORT_FORMAT
    registry.menu(*menu, {"animation.reduce_keys", "Reduce Keys", {}, {}, input::InputContext::global,
        false, false, [&s](input::Trigger) { s.open_reduction(); }, [&s] { return s.reduce_available(); },
        input::EditorMode::animate});
#endif
    add("animation.scale_time", "Scale Selected Key Times", {}, {},
        [&s] { s.edit_keys(inspector::KeySection::Timing::scale); });
    add("animation.snap", "Snap to Frames", {}, {}, [&s] {
        s.snap = !s.snap;
        s.refresh_mode_state();
        s.actions.refresh_availability();
    }, std::nullopt, true, [&s] { return s.snap; });
    add("animation.duration", "Set Duration", {}, {}, [&s] { s.edit_time_field(3, "Clip length", "Frames"); });
    add("animation.remove_track", "Remove Track", {}, {}, [&s] { s.remove_track(); });
    add("animation.play_forward", "Play Forward", "Playback", "Play Forward", [&s] {
        if (s.animating() || s.preview_offered)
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
            // The key and the options bar switch the ghosts too, and the button beside View shows the state.
            s.actions.refresh_availability();
        }, {}, input::EditorMode::animate, [&s] { return s.ghosting; }});
    add("animation.ghost_options", "Ghost Skeleton Options", {}, {}, [&s] { s.open_ghost_settings(); },
        input::EditorMode::animate);
    add("animation.mix_preview", "Preview Animation Mix", {}, {}, [&s] { s.preview_mix(); }, input::EditorMode::animate);
    add("animation.transition", "Crossfade to Clip", {}, {}, [&s] { s.crossfade(); });
    add("animation.loop_start", "Set Loop Start", "Dopesheet", "Set Loop Start",
        [&s] { s.set_loop_marker(false); });
    add("animation.loop_end", "Set Loop End", "Dopesheet", "Set Loop End", [&s] { s.set_loop_marker(true); });
    add("animation.repeat", "Repeat", "Playback", "Repeat", [&s] {
        if (s.animating() || s.preview_offered) {
            s.looping = !s.looping;
            s.playback.repeat(s.looping);
            if (s.repeat_button) s.repeat_button->setChecked(s.looping);
            s.actions.refresh_availability();
            if (!s.animating()) s.draw();
        }
    }, std::nullopt, true, [&s] { return s.looping; });
    add("animation.pause", "Pause", "Playback", "Pause", [&s] { s.pause_playback(); });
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
    add("animation.playback_speed", "Playback Speed", "Playback", "Playback Speed", [&s] {
        s.ask({"Playback speed", QString::number(s.playback_speed), "1 is normal speed. From 0.05 to 8", {}, "Apply",
               [&s](const QString& text, int) -> QString {
                   const auto speed = parse_number(text);
                   if (!speed || *speed < 0.05 || *speed > 8) return "Enter a speed from 0.05 to 8.";
                   s.save_playback_speed(*speed);
                   return {};
               }});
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
        // Drawing fits the value axis to the visible curves.
        tabs->setCurrentIndex(1);
        s.draw();
    });
    add("animation.stop", "Stop", "Playback", "Stop", [&s] {
        s.timer.stop();
        s.stop_audio();
        s.change_playhead([&] { s.playback.stop(); });
        s.incoming.reset();
        s.end_setup_preview();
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
                                     canvas.group_drag ||
                                     canvas.scale_left.has_value();
                          };
                          const bool active = interacting(*s.timeline) || interacting(*s.curve) || s.value_drag;
                          s.finish_value_drag(false);
                          s.timeline->cancel_gesture();
                          s.curve->cancel_gesture();
                          if (!active) {
                              s.selected_tracks.clear();
                              s.selected_keys.clear();
                              s.timeline->selected_event.reset();
                              const QSignalBlocker block(s.hierarchy);
                              s.hierarchy->clearSelection();
                              s.refresh_key_details();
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
        s.collapsed_pairs.clear();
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
        if (group) {
            if (expanded) s.collapsed.erase(group);
            else s.collapsed.insert(group);
        } else if (item->data(0, ChannelRole::pair_x).isValid()) {
            const auto pair = State::track_id(*s.row_tracks(*item).front());
            if (expanded) s.collapsed_pairs.erase(pair);
            else s.collapsed_pairs.insert(pair);
        } else return;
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
        for (const auto* item : s.hierarchy->selectedItems())
            for (const auto* track : s.row_tracks(*item)) s.selected_tracks.insert(State::track_id(*track));
        if (const auto* primary = s.hierarchy->currentItem()) {
            auto index = primary->data(0, ChannelRole::track);
            if (!index.isValid()) index = primary->data(0, ChannelRole::pair_x);
            if (index.isValid() && s.channels->findData(index) >= 0)
                s.channels->setCurrentIndex(s.channels->findData(index));
        }
    });
    // A click on an object row selects the object on the character. With Selected Only the list follows the
    // character, so a click there must not remove the other rows.
    connect(s.hierarchy, &QTreeWidget::itemClicked, this, [&s] {
        if (!s.animating() || s.selected_only->isChecked()) return;
        const auto objects = s.selected_row_objects();
        if (objects.empty()) return;
        s.viewport.select_objects(objects);
        // The clicked row is already in view, so the list stays where it is.
        const auto selected = s.viewport.selected_objects();
        s.inspected_selection.assign(selected.begin(), selected.end());
        s.mark_selection();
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
        item->setProperty("timelineBinding", action);
        item->setToolTip(title);
        item->setAccessibleName(title);
        item->setFixedSize(TimelineLayout::transport_button_width, TimelineLayout::ruler_height - 1);
        if (action == "animation.play_forward") item->setObjectName("dynamo.play");
        else item->setObjectName(action);
        if (action == "animation.play_reverse" || action == "animation.next_key") {
            auto* gap = new QWidget(transport_bar);
            gap->setFixedWidth(TimelineLayout::playback_group_gap);
            transport_bar->gaps.append(gap);
            transport->addWidget(gap);
        }
        transport_bar->controls.append(item);
        transport->addWidget(item);
        connect(item, &QToolButton::clicked, this,
                [&registry, action, &s] {
                    static_cast<void>(registry.invoke(action));
                    if (s.repeat_button) s.repeat_button->setChecked(s.looping);
                });
        return item;
    };
    for (const auto& control : TimelineLayout::transport) {
        auto* item = button(QString::fromLatin1(control.label), QString::fromLatin1(control.action),
                            QString::fromUtf8(control.symbol));
        if (item->objectName() == "animation.repeat") s.repeat_button = item;
    }
    s.repeat_button->setCheckable(true);
    s.repeat_button->setChecked(s.looping);
    auto* more = new QToolButton(transport_bar);
    transport_bar->more = more;
    more->setText("…");
    more->setAccessibleName("More playback controls");
    more->setToolTip(more->accessibleName());
    more->setFixedSize(TimelineLayout::transport_button_width, TimelineLayout::ruler_height - 1);
    auto* playback_menu = new QMenu(more);
    more->setMenu(playback_menu);
    more->setPopupMode(QToolButton::InstantPopup);
    connect(playback_menu, &QMenu::aboutToShow, this, [transport_bar, playback_menu] {
        playback_menu->clear();
        for (auto* control : transport_bar->controls) {
            if (!control->isHidden()) continue;
            auto* action = playback_menu->addAction(control->accessibleName(), control, &QToolButton::click);
            action->setEnabled(control->isEnabled());
            action->setCheckable(control->isCheckable());
            action->setChecked(control->isChecked());
        }
    });
    transport->addWidget(more);
    transport->addStretch();
    add("animation.refresh_tracks", "Refresh Tracks", {}, {}, [&s] {
        s.refresh_channels();
        s.draw();
    });
    add("animation.timing_shift", "Move Later Keys Too", {}, {}, [&s] { s.toggle_timing(&State::timing_shift); },
        std::nullopt, true, [&s] { return s.timing_shift; });
    add("animation.timing_adjust", "Adjust Selected Keys While Posing", {}, {},
        [&s] { s.toggle_timing(&State::timing_adjust); }, std::nullopt, true, [&s] { return s.timing_adjust; });
    add("animation.timing_offset", "Offset Keys Around the Loop", {}, {},
        [&s] { s.toggle_timing(&State::timing_offset); }, std::nullopt, true, [&s] { return s.timing_offset; });
    add("animation.select_channel_target", "Select Channel Objects", {}, {}, [&s] {
        if (!s.animating() || !s.data) return;
        auto targets = s.selected_row_objects();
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
        if (s.sync_time_views) update_time_view(active_canvas());
        s.actions.refresh_availability();
    }, std::nullopt, true, [&s] { return s.sync_time_views; });
    add("animation.lock_channels", "Lock Channel Selection", {}, {}, [&s] {
        if (s.locked_channels) s.locked_channels.reset();
        else {
            const auto selection = s.viewport.selected_objects();
            s.locked_channels.emplace(selection.begin(), selection.end());
        }
        s.refresh_channels();
        s.draw();
        s.actions.refresh_availability();
    }, std::nullopt, true, [&s] { return s.locked_channels.has_value(); });
    static constexpr const char* animation_root[] = {"animation.create"};
    static constexpr const char* playback[] = {
        "animation.play_reverse", "animation.pause", "animation.restart", "animation.stop", "animation.repeat", nullptr,
        "animation.focus_playhead", "animation.seek_start", "animation.seek_end", nullptr,
        "animation.first_key", "animation.previous_key", "animation.next_key", "animation.last_key", nullptr,
        "animation.previous_frame", "animation.next_frame", "animation.back_10", "animation.forward_10", nullptr,
        "animation.snap", "animation.loop_start", "animation.loop_end", nullptr,
        "animation.playback_speed"};
    static constexpr const char* keying[] = {
        "animation.auto_key", "animation.key_edited", "animation.key_pose", "animation.key", nullptr,
        "animation.key_active", "animation.key_selected", "animation.key_transform", "animation.key_tracks",
        "animation.key_shown", nullptr,
        "animation.physics_reset", "animation.add_property", "animation.copy_bone_pose"};
    static constexpr const char* keys[] = {
        "animation.copy_keys", "animation.cut_keys", "animation.paste_keys", "animation.paste_opposite", "animation.paste_mirrored", "animation.paste_hold",
        "animation.duplicate_keys", "animation.delete_keys", nullptr,
        "animation.offset_time", "animation.scale_time", "animation.reverse_time", nullptr,
        "animation.curve", "animation.interpolation.stepped", "animation.interpolation.linear",
        "animation.interpolation.bezier", "animation.smooth_loop", "animation.reduce_keys"};
    static constexpr const char* clip[] = {
        "animation.rename_clip", "animation.duplicate_clip", "animation.delete_clip", nullptr,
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
    s.clip_picker = new ClipPicker(toolbar);
    s.clip_picker->setObjectName("dynamo.timeline.clip");
    s.clip_picker->setAccessibleName("Open animation");
    s.clip_picker->setPlaceholderText("No animation");
    s.clip_picker->setFocusPolicy(Qt::StrongFocus);
    s.clip_picker->setModel(s.clips->model());
    s.clip_picker->setFixedWidth(TimelineLayout::clip_picker_width);
    connect(s.clip_picker, &QComboBox::activated, s.clips, &QComboBox::setCurrentIndex);
    // MSVC cannot deduce a list of pairs that stands inside the lambda.
    static constexpr std::pair<const char*, const char*> clip_commands[] = {
        {"animation.create", "New Animation"}, {"animation.rename_clip", "Rename Animation…"},
        {"animation.duplicate_clip", "Duplicate Animation"}, {"animation.delete_clip", "Delete Animation"}};
    for (auto* picker : {s.clips, s.clip_picker}) {
        picker->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(picker, &QWidget::customContextMenuRequested, this, [&registry, picker](const QPoint& point) {
            auto* choices = new QMenu(picker);
            choices->setAttribute(Qt::WA_DeleteOnClose);
            for (const auto& command : clip_commands) {
                const QString id = command.first;
                auto* choice = choices->addAction(QString::fromUtf8(command.second));
                choice->setEnabled(registry.available(id));
                QObject::connect(choice, &QAction::triggered, picker,
                                 [&registry, id] { static_cast<void>(registry.invoke(id)); });
            }
            choices->popup(picker->mapToGlobal(point));
        });
    }
    auto* clip_item = toolbar->append(TimelineLayout::clip_group, "Animation…");
    toolbar->replace_control(clip_item, s.clip_picker);
    connect(clip_item, &QAction::triggered, this, [&s] {
        s.animations_panel->show();
        s.clips->setFocus();
    });
    auto* new_item = toolbar->append(TimelineLayout::clip_group, "New");
    new_item->setToolTip("Create an animation for the current rig");
    connect(new_item, &QAction::triggered, this, [&registry] { static_cast<void>(registry.invoke("animation.create")); });
    const auto number_field = [&](std::size_t field, const char* label, const char* tip, QWidget* parent) {
        auto* box = new QWidget(parent);
        auto* fields = new QHBoxLayout(box);
        // Keep each pair together. The toolbar's trailing stretch takes surplus width.
        box->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        fields->setContentsMargins(6, 0, 0, 0);
        fields->setSpacing(4);
        auto* number = new TimelineNumber(box);
        number->setObjectName(QStringLiteral("dynamo.timeline.time.%1").arg(field));
        number->setAccessibleName(QString::fromLatin1(label));
        number->setToolTip(QString::fromLatin1(tip));
        number->setFixedWidth(TimelineLayout::time_field_width);
        number->setAlignment(Qt::AlignRight);
        auto* caption = new QLabel(QString::fromLatin1(label), box);
        caption->setBuddy(number);
        fields->addWidget(caption);
        fields->addWidget(number);
        s.time_fields[field] = number;
        number->revert = [&s] { s.refresh_time_fields(); };
        connect(number, &QLineEdit::editingFinished, this, [&s, field, number] {
            if (!number->isModified()) return;
            number->setModified(false);
            s.apply_time_field(field, number->text());
        });
        return box;
    };
    const auto header_number = [&](std::size_t group, std::size_t field, const char* label, const char* tip) {
        auto* item = toolbar->append(group, QString::fromLatin1(label));
        toolbar->replace_control(item, number_field(field, label, tip, toolbar));
        // Return hands the keyboard back to the timeline, so Paste and Delete act on keys.
        connect(s.time_fields[field], &QLineEdit::returnPressed, this, [active_canvas] {
            active_canvas()->setFocus(Qt::OtherFocusReason);
        });
        return item;
    };
    auto* frame_item = header_number(TimelineLayout::frame_group, 0, "Frame", "Current frame");
    connect(frame_item, &QAction::triggered, this, [&s] { s.edit_time_field(0, "Current frame", "Frame"); });
    connect(header_number(TimelineLayout::settings_group, 3, "Length", "Clip length in frames"), &QAction::triggered,
            this, [&registry] { static_cast<void>(registry.invoke("animation.duration")); });
    connect(header_number(TimelineLayout::settings_group, 4, "FPS", "Frames per second"), &QAction::triggered,
            this, [&registry] { static_cast<void>(registry.invoke("animation.frame_rate")); });

    // Options projects registered commands. Identity, availability and shortcuts stay with the registry.
    const auto project_items = [&registry](QMenu* target, std::span<const char* const> ids) {
        for (const auto* id : ids) {
            if (!id) {
                target->addSeparator();
                continue;
            }
            const auto key = QString::fromLatin1(id);
            auto* item = target->addAction(registry.actions().at(key).label);
            item->setProperty("timelineBinding", key);
            registry.bind(*item, key);
        }
    };
    const auto option_group = [&](const char* title, std::span<const char* const> ids) {
        auto* group = panel_commands->addMenu(QString::fromLatin1(title));
        group->setObjectName(QStringLiteral("dynamo.timeline.options.%1").arg(QString::fromLatin1(title).section(' ', -1).toLower()));
        group->setToolTipsVisible(true);
        project_items(group, ids);
        return group;
    };
    static constexpr const char* option_playback[] = {"animation.repeat", "animation.playback_speed"};
    static constexpr const char* option_timing[] = {
        "animation.snap", "animation.timing_shift", "animation.timing_offset", "animation.timing_adjust", nullptr,
        "animation.lock_channels", "animation.sync_time_views", nullptr};
    static constexpr const char* option_keys[] = {
        "animation.copy_keys", "animation.cut_keys", "animation.paste_keys", "animation.paste_opposite", "animation.paste_mirrored", "animation.paste_hold",
        "animation.duplicate_keys", "animation.delete_keys", nullptr,
        "animation.offset_time", "animation.scale_time", "animation.reverse_time", nullptr, "animation.curve"};
    static constexpr const char* option_keying[] = {
        "animation.key_edited", "animation.key_pose", "animation.key", "animation.key_active", "animation.key_selected",
        "animation.key_tracks", "animation.key_shown", nullptr,
        "animation.add_property", "animation.track", "animation.remove_track", "animation.physics_reset"};
    static constexpr const char* option_clip[] = {
        "animation.duration", "animation.frame_rate", "animation.events", nullptr,
        "animation.loop_start", "animation.loop_end", "animation.smooth_loop", "animation.reduce_keys", nullptr,
        "animation.transition", "animation.mix_preview"};
    static constexpr const char* option_audio[] = {
        "animation.audio_import", "animation.audio_offset", "animation.audio_remove", "animation.audio_export"};
    static constexpr const char* option_view[] = {
        "animation.focus_playhead", "animation.curve_frame", nullptr,
        "animation.expand_all", "animation.collapse_all", "animation.refresh_tracks",
        "animation.select_channel_target", nullptr,
        "animation.key_visibility", "animation.key_display_options", "animation.curve_visibility"};
    project_items(panel_commands, option_playback);
    s.speed_option = panel_commands->actions().back();
    auto* loop_box = new QWidget(panel_commands);
    auto* loop_row = new QHBoxLayout(loop_box);
    loop_row->setContentsMargins(16, 2, 12, 2);
    for (const auto field : {std::size_t{1}, std::size_t{2}}) {
        loop_row->addWidget(number_field(field, field == 1 ? "Loop Start" : "End",
            "Loop boundary in frames. Double-click or clear to restore the clip boundary", loop_box));
        auto* number = s.time_fields[field];
        number->setPlaceholderText("—");
        number->reset = [&s, field, number] {
            number->setModified(false);
            s.apply_time_field(field, {});
        };
    }
    loop_row->addStretch();
    auto* loop_item = new QWidgetAction(panel_commands);
    loop_item->setDefaultWidget(loop_box);
    panel_commands->addAction(loop_item);
    panel_commands->addSeparator();
    project_items(panel_commands, option_timing);
    option_group("Selected Keys", option_keys);
    option_group("Add Keys", option_keying)->setObjectName("dynamo.timeline.options.keying");
    option_group("Clip", option_clip);
    option_group("Audio", option_audio);
    auto* view_options = option_group("View", option_view);
    view_options->addSeparator();
    view_options->addAction(expanded_group_keys);
    panel_commands->addSeparator();
    panel_commands->addAction("Show Animations List", &owner, [&s] {
        s.animations_panel->show();
        s.clips->setFocus();
    });
    panel_commands->addAction("Float / Dock", this, [this] { setFloating(!isFloating()); });
    auto* key_menu = new QMenu(key_button);
    static constexpr const char* key_choices[] = {
        "animation.key_selected", "animation.key_active", "animation.key_tracks", "animation.key_shown"};
    project_items(key_menu, key_choices);
    key_button->setMenu(key_menu);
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
            s.refresh_key_details();
            if (s.offset_gesture && s.offset_gesture->selection != s.selected_keys)
                s.offset_gesture.reset();
            for (auto* item : s.key_toolbar_actions) item->setEnabled(s.animating() && !s.selected_keys.empty());
            s.timeline->update();
            s.curve->update();
            s.sync_reduction();
        };
        canvas->edit = [&s](AnimationKey key, const std::set<std::uint64_t>& selected, bool graph,
                             bool duplicate, bool unsnapped) {
            s.drag(std::move(key), selected, graph, duplicate, unsnapped);
        };
        canvas->snap_tick = [&s](AnimationTick tick) { return s.nearest_frame(tick); };
        // Leave the mouse handler before the keyboard focus moves.
        canvas->edit_selected = [this, &s] { QTimer::singleShot(0, this, [&s] { s.edit_keys(); }); };
    }
    connect(s.filter, &QLineEdit::textChanged, this, [&s] {
        s.refresh_channels();
        s.draw();
    });
    connect(s.channels, &QComboBox::currentIndexChanged, this, [&s] {
        s.highlight_channel();
        s.draw();
    });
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
    s.load_preferences();
    s.create_ghost_bar(owner);
    s.create_mix_bar(owner);
#ifdef FOUNDATION_VIEWPORT_FORMAT
    s.create_reduce_bar(owner);
#endif
    QWidget::setTabOrder(view_tabs, s.timeline);
    QWidget::setTabOrder(s.timeline, s.curve);
    place_channels(tabs->currentWidget() == s.graph_page);
    refresh();
}
void AnimationPanel::register_views(QMenu& menu, input::ActionRegistry& registry) {
    using namespace input;
    auto& s = *state_;
    auto* tabs = findChild<QTabWidget*>();
    auto* animations = registry.menu(menu, {"view.animations", "Animations", "Views", {},
        InputContext::global, false, false, [&s](Trigger) {
            s.animations_panel->setVisible(s.animations_panel->isHidden());
            if (!s.animations_panel->isHidden()) s.clips->setFocus();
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
    for (auto* item : {animations, dopesheet, timeline, graph}) item->setCheckable(true);
    const auto sync = [this, &s, tabs, animations, dopesheet, timeline, graph, playback] {
        animations->setVisible(s.animating());
        playback->setVisible(s.animating());
        animations->setChecked(!s.animations_panel->isHidden());
        dopesheet->setChecked(!isHidden() && tabs->currentIndex() == 0);
        timeline->setChecked(dopesheet->isChecked());
        graph->setChecked(!isHidden() && tabs->currentIndex() == 1);
    };
    connect(&menu, &QMenu::aboutToShow, this, sync);
    connect(this, &QDockWidget::visibilityChanged, &menu, sync);
    connect(s.animations_panel, &QDockWidget::visibilityChanged, &menu, sync);
    connect(tabs, &QTabWidget::currentChanged, &menu, sync);
    for (auto* item : {animations, dopesheet, timeline, graph}) connect(item, &QAction::triggered, &menu, sync);
    sync();
}

AnimationPanel::~AnimationPanel() {
    // The Inspector can outlive this panel, and a field that loses the focus would still write.
    if (state_->key_section) state_->key_section->set(std::nullopt);
    if (state_->event_section) state_->event_section->set(std::nullopt);
    for (auto* bar : {state_->ghost_bar.data(), state_->mix_bar.data(), state_->reduce_bar.data()})
        if (bar) bar->closed = {};
}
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

void AnimationPanel::on_key_transform(std::function<void()> callback) { state_->key_transform = std::move(callback); }

bool AnimationPanel::key_channels(std::span<const std::pair<ObjectId, AnimationChannel>> channels) {
    auto& s = *state_;
    if (!s.animating() || !s.data) return false;
    auto& project = s.viewport.document();
    EditAnimationKeys batch{s.id, {}};
    auto identity = project.animation_key_watermark(s.id);
    const bool staged = s.pending_time == s.playback.time();
    std::set<ObjectId> shapes;
    for (const auto& [target, channel] : channels) {
        const auto record = project.object(target);
        if (!record || !can_edit_inspector_channel(target, channel)) {
            s.reject_timing("Key rejected: a selected object does not belong to the open clip.");
            return false;
        }
        if (State::shape_channel(channel)) {
            shapes.insert(record->parent);
            continue;
        }
        const auto edit = s.pending.find({target, channel});
        const bool edited = staged && edit != s.pending.end();
        const auto track = std::ranges::find_if(s.data->tracks, [&](const auto& row) {
            return row.target == target && row.channel == channel;
        });
        if (track != s.data->tracks.end()) {
            const auto existing = std::ranges::find(track->keys, s.playback.time(), &AnimationKey::time);
            if (existing != track->keys.end()) {
                if (!edited) continue;
                auto key = *existing;
                key.value = edit->second;
                batch.edits.push_back({target, channel, key.id, std::move(key)});
                continue;
            }
        }
        if (identity == std::numeric_limits<std::uint64_t>::max()) return false;
        auto key = track == s.data->tracks.end() ? s.sample_key({target, channel, {}}, *record, ++identity, true)
                                                 : s.sample_key(*track, *record, ++identity, true);
        batch.edits.push_back({target, channel, key.id, std::move(key)});
    }
    std::vector<ProjectCommand> commands;
    std::vector<std::pair<ObjectId, AnimationChannel>> keyed(channels.begin(), channels.end());
    for (const auto mesh : shapes) keyed.append_range(s.shape_keys(mesh, {}, commands, batch, identity));
    if (batch.edits.empty()) {
        s.reject_timing("The shown values already have a key at this frame.");
        return false;
    }
    commands.emplace_back(std::move(batch));
    const auto result = project.execute(commands, {project.id(), project.revision()});
    if (!result) {
        s.reject_timing(QString::fromStdString(result.error().detail));
        return false;
    }
    if (staged)
        s.forget_pending(keyed);
    s.viewport.clear_animation_edits();
    refresh();
    s.draw();
    return true;
}

bool AnimationPanel::can_step_pose(bool redo) const {
    const auto& s = *state_;
    if (!redo && s.can_restore_pose()) return true;
    if (!s.animating() || !s.data || s.pending_time != s.playback.time()) return false;
    const auto& steps = redo ? s.pose_redo : s.pose_undo;
    if (steps.empty()) return false;
    const auto& project = s.viewport.document();
    if (redo && project.revision() != s.pose_redo_revision) return false;
    // Project edits made after the pose change are undone before it and redone after it.
    const auto edits = project.history_usage().position;
    return redo ? edits >= steps.back().project_edits : edits <= steps.back().project_edits;
}

bool AnimationPanel::pose_added_points(bool redo) const {
    const auto& s = *state_;
    if (!can_step_pose(redo) || (!redo && s.can_restore_pose())) return false;
    const auto& step = (redo ? s.pose_redo : s.pose_undo).back();
    return step.added_points && step.project_edits == s.viewport.document().history_usage().position;
}

bool AnimationPanel::step_pose(bool redo) {
    if (!can_step_pose(redo)) return false;
    auto& s = *state_;
    if (!redo && s.can_restore_pose()) {
        s.restore_pose();
        return true;
    }
    auto& from = redo ? s.pose_redo : s.pose_undo;
    auto& to = redo ? s.pose_undo : s.pose_redo;
    auto step = std::move(from.back());
    from.pop_back();
    to.push_back({std::move(s.pending), std::move(s.posed_bones), step.project_edits, step.added_points});
    s.pending = std::move(step.values);
    s.posed_bones = std::move(step.bones);
    s.pose_redo_revision = s.viewport.document().revision();
    s.viewport.restore_animation_pose(s.posed_bones);
    s.draw();
    return true;
}

void AnimationPanel::remember_auto_key() {
    state_->remembers_auto_key = true;
    state_->auto_key = QSettings("DynaMo", "DynaMo").value("timeline/autoKey", false).toBool();
    state_->draw();
}

void AnimationPanel::follow_history(Revision before) {
    auto& s = *state_;
    if (s.pose_redo_revision == before) s.pose_redo_revision = s.viewport.document().revision();
    refresh();
    // The compiled clip is new after a project edit, which drops the shown pose.
    if (s.animating() && !s.pending.empty()) s.viewport.restore_animation_pose(s.posed_bones);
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

bool AnimationPanel::can_edit_mesh_shape(ObjectId mesh) const {
    const auto& s = *state_;
    if (!s.animating() || !s.data || !s.compiled) return false;
    const auto record = s.viewport.document().object(mesh);
    return record && std::holds_alternative<MeshDefinition>(record->rig) && record->parent == s.data->rig;
}

bool AnimationPanel::stage_mesh_shape(ObjectId mesh, const std::map<MeshVertexId, Vector2>& offsets, bool whole) {
    auto& s = *state_;
    if (!can_edit_mesh_shape(mesh) || offsets.empty() || std::ranges::any_of(offsets, [](const auto& entry) {
            return !std::isfinite(entry.second.x) || !std::isfinite(entry.second.y);
        })) return false;
    if (const auto problem = s.pose_blocker(); !problem.isEmpty()) {
        s.reject_timing(problem);
        return false;
    }
    auto& project = s.viewport.document();
    if (s.pending_time != s.playback.time()) s.drop_pending();
    std::vector<ProjectCommand> commands;
    if (s.auto_key) {
        EditAnimationKeys edits{s.id, {}};
        auto watermark = project.animation_key_watermark(s.id);
        const auto keyed = s.shape_keys(mesh, offsets, commands, edits, watermark);
        if (edits.edits.empty()) {
            s.reject_timing(QStringLiteral("This shape has a key at this frame already."));
            return false;
        }
        commands.emplace_back(std::move(edits));
        const auto result = project.execute(commands, {project.id(), project.revision(), "Key Mesh Shape"});
        if (!result) {
            s.tell(QString::fromStdString(result.error().detail));
            return false;
        }
        s.forget_pending(keyed);
        s.viewport.clear_animation_edits();
        const auto listed = [&] {
            return std::ranges::any_of(s.shape_rows, [&](const auto& row) { return row.second.mesh == mesh; });
        };
        const bool known = listed();
        refresh();
        s.draw();
        // The first key of a mesh adds a row that can be far below. The list grows first, so the row can come into view.
        if (!known && listed())
            QTimer::singleShot(0, s.hierarchy, [&s] {
                QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
                s.show_selection();
            });
        return true;
    }
    s.add_missing_points(mesh, commands);
    const bool added = !commands.empty();
    if (added) {
        const auto kept = s.pending;
        if (const auto result = project.execute(commands, {project.id(), project.revision(), "Add Mesh Points"}); !result) {
            s.tell(QString::fromStdString(result.error().detail));
            return false;
        }
        refresh();
        s.pending = kept;
    }
    std::vector<std::pair<std::pair<ObjectId, AnimationChannel>, double>> values;
    for (const auto child : project.children(mesh)) {
        const auto record = project.object(child);
        const auto* binding = std::get_if<FfdVertexDefinition>(&record->rig);
        const auto offset = binding ? offsets.find(binding->vertex) : offsets.end();
        if (offset == offsets.end()) continue;
        for (const auto& [channel, value, setup] : {std::tuple{AnimationChannel::ffd_x, offset->second.x, binding->offset.x},
                                                    std::tuple{AnimationChannel::ffd_y, offset->second.y, binding->offset.y}})
            if (whole ? !s.unkeyed_here({child, channel}) || s.pending.at({child, channel}) != std::variant<double, std::string>{value}
                      : deformation_value(child, channel, setup) != value)
                values.push_back({{child, channel}, value});
    }
    if (values.empty()) return added;
    s.begin_pose_step();
    s.pose_undo.back().added_points = added;
    for (const auto& [channel, value] : values) s.pending.insert_or_assign(channel, value);
    s.draw();
    return true;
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
    if (const auto problem = s.pose_blocker(); !problem.isEmpty()) return s.reject_timing(problem);
    for (const auto& value : values) {
        if (!can_edit_inspector_channel(value.target, value.channel) || !std::isfinite(value.value) ||
            (value.channel == AnimationChannel::attachment) != value.attachment.has_value())
            return;
    }
    auto prior_pending = isolate_auto_key && s.auto_key ? s.pending : decltype(s.pending){};
    const auto prior_tick = s.pending_time;
    if (!values.empty()) s.begin_pose_step();
    for (const auto& value : values) {
        auto& pending = s.pending[{value.target, value.channel}];
        if (value.attachment) pending = *value.attachment;
        else pending = value.value;
    }
    if (s.auto_key && (!isolate_auto_key || !values.empty())) {
        if (!s.key_pending(isolate_auto_key ? values : std::span<const AnimationPreviewValue>{}) && isolate_auto_key) {
            s.pending = std::move(prior_pending);
            s.pending_time = prior_tick;
            if (!s.pose_undo.empty()) s.pose_undo.pop_back();
        }
    } else {
        s.draw();
    }
}

void AnimationPanel::on_mode_change(std::function<void()> before, std::function<void(bool)> after) {
    state_->mode_changing = std::move(before);
    state_->mode_changed = std::move(after);
}

void AnimationPanel::on_setup_preview(std::function<void(SetupPreview)> callback) {
    state_->setup_preview_changed = std::move(callback);
    state_->draw();
}

void AnimationPanel::offer_setup_preview(bool offered) {
    auto& s = *state_;
    if (s.preview_offered == offered) return;
    s.end_setup_preview();
    s.preview_offered = offered;
    s.draw();
}

bool AnimationPanel::exercise_setup_preview() {
    const auto fail = [](int line) { qWarning() << "Clip preview workflow failed" << line; return false; };
    auto& s = *state_;
    s.viewport.new_project();
    auto& project = s.viewport.document();
    const auto rig = project.execute(std::array<ProjectCommand, 2>{
        CreateObject{"Preview rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Preview bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}}});
    if (!rig) return fail(__LINE__);
    const auto bone = rig->created_objects[1];
    AnimationDefinition clip{rig->created_objects[0], animation_ticks_per_second, 24};
    clip.tracks.push_back({bone, AnimationChannel::translation_x,
                           {{1, 0, 0.0}, {2, animation_ticks_per_second, 100.0}}});
    const auto created = project.execute(CreateObject{"Preview clip", {}, {}, {}, std::move(clip)});
    if (!created) return fail(__LINE__);
    refresh();
    const auto x = [&] {
        const auto pose = s.viewport.authoring_transform(bone);
        return pose ? pose->translation.x : 0;
    };
    // Rig and Mesh do not offer the preview, so Play leaves them alone.
    if (!s.actions.invoke("workspace.rigging") || s.animating() || !s.compiled) return fail(__LINE__);
    if (!s.actions.invoke("animation.play_forward") || s.setup_preview || s.timer.isActive()) return fail(__LINE__);
    if (!s.actions.invoke("workspace.weight_painting")) return fail(__LINE__);
    auto* play = window()->findChild<QToolButton*>("dynamo.animation-bar.play");
    auto* stop = window()->findChild<QToolButton*>("dynamo.animation-bar.stop");
    if (!play || !stop || play->isHidden() || !play->isEnabled() || !stop->isHidden()) return fail(__LINE__);
    const auto revision = project.revision();
    play->click();
    if (!s.setup_preview || !s.timer.isActive() || s.animating() || play->text() != "Pause" || stop->isHidden())
        return fail(__LINE__);
    s.seek(animation_ticks_per_second / 2);
    s.draw();
    if (std::abs(x() - 50) > 0.001) return fail(__LINE__);
    // The clip only shows its pose. A transform tool cannot write a key or change the setup.
    s.viewport.select_object(bone);
    const std::array edit{UpdateTransform{bone, Transform2D{{7, 0}}}};
    static_cast<void>(s.viewport.apply_authoring_transforms(edit));
    if (project.revision() != revision || !s.pending.empty()) return fail(__LINE__);
    // A project edit such as a weight stroke keeps the clip running.
    if (!project.execute(RenameObject{bone, "Painted bone"})) return fail(__LINE__);
    refresh();
    if (!s.setup_preview || !s.timer.isActive() || s.playback.time() != animation_ticks_per_second / 2) return fail(__LINE__);
    // Repeat keeps the clip running for longer strokes.
    auto* repeat = window()->findChild<QToolButton*>("dynamo.animation-bar.repeat");
    if (!repeat || repeat->isHidden() || !repeat->isEnabled() || repeat->isChecked() != s.looping) return fail(__LINE__);
    const bool looping = s.looping;
    repeat->click();
    if (s.looping == looping || repeat->isChecked() != s.looping || !s.setup_preview) return fail(__LINE__);
    repeat->click();
    if (s.looping != looping || repeat->isChecked() != looping) return fail(__LINE__);
    // Pause holds the frame for painting. Stop returns to the setup pose.
    play->click();
    if (!s.setup_preview || s.timer.isActive() || std::abs(x() - 50) > 0.001 || play->text() != "Play") return fail(__LINE__);
    stop->click();
    if (s.setup_preview || !stop->isHidden() || s.viewport.previews_clip_in_setup() || s.viewport.authoring_transform(bone))
        return fail(__LINE__);
    // Leaving the tab ends the preview.
    play->click();
    if (!s.actions.invoke("workspace.rigging") || s.setup_preview || s.timer.isActive() || !play->isHidden())
        return fail(__LINE__);
    if (!s.actions.invoke("workspace.weight_painting")) return fail(__LINE__);
    play->click();
    if (!s.actions.invoke("workspace.animation") || s.setup_preview || s.timer.isActive() || !s.animating() ||
        s.viewport.previews_clip_in_setup()) return fail(__LINE__);
    // A turn stages rotation only, and a move leaves the other channels alone.
    s.auto_key = false;
    const auto setup = Transform2D{};
    const auto stage = [&](Transform2D value) {
        s.discard_pending();
        const std::array posed{ViewportScene::BoneTransformEdit{bone, setup, setup, value}};
        return s.bone_edit(posed);
    };
    if (!stage(Transform2D::from_components({}, 0.4, {1, 1})) || s.pending.size() != 1 ||
        !s.pending.contains({bone, AnimationChannel::rotation}) || s.pending_button->text() != "1 unkeyed")
        return fail(__LINE__);
    if (!stage(Transform2D{{}, {5, 0}}) || s.pending.size() != 2 ||
        !s.pending.contains({bone, AnimationChannel::translation_x})) return fail(__LINE__);
    // A turned parent leaves a rounding error in the position, which must not become a key. A tiny real move does.
    const auto drifted = Transform2D::from_components({4e-14, -7e-15}, 0.4, {1, 1});
    if (!stage(drifted) || s.pending.size() != 1 || !s.pending.contains({bone, AnimationChannel::rotation}) ||
        !stage(Transform2D{{}, {1e-6, 0}}) || s.pending.size() != 2) return fail(__LINE__);
    if (!stage(Transform2D::from_components({}, 0, {2, 1})) || s.pending.size() != 2 ||
        !s.pending.contains({bone, AnimationChannel::scale_x})) return fail(__LINE__);
    s.discard_pending();
    s.draw();
    // Undo takes back the unkeyed pose before the project below it, and Redo returns both in order.
    const auto pose_x = [&](double value) {
        const std::array posed{UpdateTransform{bone, Transform2D{{}, {value, 0}}}};
        return s.viewport.apply_authoring_transforms(posed);
    };
    const auto shown = [&](double value) { return std::abs(x() - value) < 0.001; };
    const auto rest = x();
    const auto before_pose = project.revision();
    if (!pose_x(rest + 5) || !shown(rest + 5) || !pose_x(rest + 9) || !shown(rest + 9) || project.revision() != before_pose)
        return fail(__LINE__);
    if (!project.execute(RenameObject{bone, "Later edit"})) return fail(__LINE__);
    refresh();
    // The edit compiles the clip anew, and the pose stays on the character.
    if (!shown(rest + 9) || s.pending.empty()) return fail(__LINE__);
    const auto named = [&](const char* name) { return project.object(bone)->name == name; };
    if (!s.actions.invoke("history.undo") || !named("Painted bone") || !shown(rest + 9)) return fail(__LINE__);
    if (!s.actions.invoke("history.undo") || !shown(rest + 5) || s.pending.empty()) return fail(__LINE__);
    if (!s.actions.invoke("history.undo") || !shown(rest) || !s.pending.empty() || !named("Painted bone")) return fail(__LINE__);
    if (!s.actions.invoke("history.redo") || !shown(rest + 5) || !s.actions.invoke("history.redo") || !shown(rest + 9) ||
        !named("Painted bone")) return fail(__LINE__);
    if (!s.actions.invoke("history.redo") || !named("Later edit") || !shown(rest + 9)) return fail(__LINE__);
    // Another frame drops the pose. Undo returns to it until the project changes.
    const auto posed_at = s.playback.time();
    const auto elsewhere = posed_at == 0 ? animation_ticks_per_second / 4 : AnimationTick{0};
    s.seek(elsewhere);
    s.draw();
    const auto* pose_window = qobject_cast<QMainWindow*>(window());
    if (!pose_window || !pose_window->statusBar()->currentMessage().contains("was dropped")) return fail(__LINE__);
    if (!s.pending.empty() || !s.status->text().contains("was dropped") || !can_step_pose(false) ||
        !s.actions.invoke("history.undo") || s.playback.time() != posed_at || s.pending.empty() || !shown(rest + 9) ||
        !named("Later edit")) return fail(__LINE__);
    // A new clip leaves the pose behind. Undo removes the clip, opens the earlier one and then returns to the pose.
    const auto posed_clip = s.id;
    if (!s.actions.invoke("animation.duplicate_clip") || s.id == posed_clip || !s.pending.empty() ||
        !s.actions.invoke("history.undo") || s.id != posed_clip || !s.pending.empty() ||
        !s.actions.invoke("history.undo") || s.playback.time() != posed_at || !shown(rest + 9) || !named("Later edit"))
        return fail(__LINE__);
    // A key on another frame does not lose the forgotten pose. Undo removes the key first.
    s.seek(elsewhere);
    s.draw();
    const auto before_key = project.revision();
    if (!pose_x(rest + 3) || !s.key_pending() || project.revision() != before_key + 1 ||
        !s.actions.invoke("history.undo") || s.playback.time() != elsewhere || !s.pending.empty() ||
        !s.actions.invoke("history.undo") || s.playback.time() != posed_at || !shown(rest + 9)) return fail(__LINE__);
    s.seek(elsewhere);
    s.draw();
    s.discard_pending();
    s.draw();
    if (can_step_pose(false) || !s.actions.invoke("history.undo") || !named("Painted bone")) return fail(__LINE__);
    const auto after_pose = project.revision();
    // The footer shows the interpolation of the selected keys.
    const auto lit = [&](Interpolation kind) {
        return std::ranges::all_of(s.curve_actions, [&](const auto& entry) {
            return entry.second->isChecked() == (entry.first == kind);
        });
    };
    s.selected_keys = {1};
    s.refresh_key_details();
    if (s.curve_actions.size() != 3 || !lit(s.data->tracks.front().keys.front().interpolation)) return fail(__LINE__);
    s.selected_keys.clear();
    s.refresh_key_details();
    if (std::ranges::any_of(s.curve_actions, [](const auto& entry) { return entry.second->isChecked(); })) return fail(__LINE__);
    if (!s.actions.invoke("workspace.rigging") || project.revision() != after_pose) return fail(__LINE__);
    // The next checks share this project and expect their own clip to become current.
    if (!project.execute(DeleteObject{created->created_objects.front()})) return fail(__LINE__);
    refresh();
    qInfo("Clip preview verified play, pause, stop, tab changes and an unchanged setup");
    return true;
}

bool AnimationPanel::exercise_target_turn() {
    const auto fail = [](int line) { qWarning() << "IK target rotation failed" << line; return false; };
    auto& s = *state_;
    auto& view = s.viewport;
    const auto ref = rig_transaction_ref;
    ConstraintDefinition reach{.kind = ConstraintKind::two_bone, .bone = ref(2), .child = ref(3), .position = {60, 40}};
    ConstraintDefinition look{.bone = ref(5), .position = {-90, 110}};
    // A turned and mirrored root checks that the pointer and the bend side agree in any frame.
    for (const bool mirrored : {false, true}) {
        view.new_project();
        auto& project = view.document();
        const auto root = Transform2D::from_components({5, 5}, 0.4, {1, mirrored ? -1. : 1.});
        const auto made = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", ref(0), root, {}, BoneDefinition{10}},
            CreateObject{"Upper", ref(1), {}, {}, BoneDefinition{50}},
            CreateObject{"Lower", ref(2), {{}, {50, 0}}, {}, BoneDefinition{45}},
            CreateObject{"Reach", ref(0), {}, {}, reach},
            CreateObject{"Eye", ref(1), {{}, {-40, 0}}, {}, BoneDefinition{60}},
            CreateObject{"Look", ref(0), {}, {}, look},
            CreateObject{"Clip", {}, {}, {}, AnimationDefinition{ref(0), animation_ticks_per_second, 24}}});
        if (!made) { qWarning() << made.error().detail.c_str(); return fail(__LINE__); }
        const auto ids = made->created_objects;
        const auto upper = ids[2], lower = ids[3], ik = ids[4], eye = ids[5], aim = ids[6], clip = ids[7];
        const auto direction = [&](ObjectId bone) {
            const auto shown = view.exercise_bone(bone);
            return shown ? std::atan2(shown->tip.y - shown->origin.y, shown->tip.x - shown->origin.x) : 0;
        };
        const auto apart = [](double a, double b) { return std::abs(std::remainder(a - b, 2 * std::numbers::pi)); };
        const auto position = [&](ObjectId id) { return std::get<ConstraintDefinition>(project.object(id)->rig).position; };
        // Drags a point on the bone around its joint in small steps, as a pointer would.
        const auto rotate = [&](ObjectId bone, double angle, bool release = true) {
            const auto shown = view.exercise_bone(bone);
            if (!shown) return;
            view.select_object(bone);
            static_cast<void>(s.actions.invoke("tool.rotate"));
            const auto arm = (shown->tip - shown->origin) * 0.5;
            std::vector<Vector2> path;
            for (int step = 0; step <= 12; ++step)
                path.push_back(shown->origin + Transform2D::from_components({}, angle * step / 12).linear * arm);
            view.exercise_drag(path, release);
        };
        const auto verify = [&](bool animate) {
            const auto edits = [&] { return project.history_usage().undo_entries; };
            const auto key_count = [&] {
                std::size_t count = 0;
                for (const auto& track : std::get<AnimationDefinition>(project.object(clip)->rig).tracks) count += track.keys.size();
                return count;
            };
            const auto undo = [&] { return s.actions.invoke("history.undo"); };
            const auto a = direction(upper), b = direction(lower), e = direction(eye);
            const auto before = edits();
            // The whole chain turns with its first bone, and only the second bone turns with the second.
            rotate(upper, 0.6);
            if (apart(direction(upper), a + 0.6) > 1e-3 || apart(direction(lower), b + 0.6) > 1e-3) return fail(__LINE__);
            if (edits() != before + 1 || (animate ? key_count() != 2 : position(ik) == reach.position)) return fail(__LINE__);
            if (!undo() || apart(direction(upper), a) > 1e-9 || apart(direction(lower), b) > 1e-9) return fail(__LINE__);
            // The joint opens and closes on its own side, and stops when it is straight.
            const auto closing = std::remainder(b - a, 2 * std::numbers::pi) > 0 ? 1.0 : -1.0;
            rotate(lower, 0.8 * closing);
            if (apart(direction(upper), a) > 1e-3 || apart(direction(lower), b + 0.8 * closing) > 1e-3) return fail(__LINE__);
            if (edits() != before + 1 || !undo()) return fail(__LINE__);
            rotate(lower, -2.8 * closing);
            if (apart(direction(upper), a) > 1e-3 || apart(direction(lower), a) > 1e-3 || !undo()) return fail(__LINE__);
            // An aim bone takes its point along.
            rotate(eye, -0.8);
            if (apart(direction(eye), e - 0.8) > 1e-3 || edits() != before + 1 || !undo() ||
                apart(direction(eye), e) > 1e-9) return fail(__LINE__);
            // Escape restores the pose and changes nothing.
            rotate(upper, 0.6, false);
            if (apart(direction(upper), a + 0.6) > 1e-3) return fail(__LINE__);
            view.cancel_input();
            if (apart(direction(upper), a) > 1e-9 || edits() != before) return fail(__LINE__);
            // The target itself can be dragged.
            const std::array path{reach.position, reach.position + Vector2{-12, 6}, reach.position + Vector2{-25, 10}};
            view.exercise_drag(path);
            const auto hand = view.exercise_bone(lower);
            if (!hand || std::hypot(hand->tip.x - path[2].x, hand->tip.y - path[2].y) > 1e-3 || edits() != before + 1 ||
                (animate && key_count() != 2) || !undo()) return fail(__LINE__);
            return apart(direction(upper), a) < 1e-9;
        };
        if (!s.actions.invoke("workspace.rigging") || s.animating() || !verify(false)) return fail(__LINE__);
        view.select_object(clip);
        refresh();
        if (!s.actions.invoke("workspace.animation") || !s.animating() || s.id != clip) return fail(__LINE__);
        s.auto_key = true;
        if (!verify(true) || position(ik) != reach.position || position(aim) != look.position) return fail(__LINE__);
        // Without Auto Key the new target stays an unkeyed change.
        s.auto_key = false;
        const auto a = direction(upper);
        const auto revision = project.revision();
        rotate(upper, 0.6);
        if (apart(direction(upper), a + 0.6) > 1e-3 || project.revision() != revision || s.pending.size() != 2 ||
            !s.pending.contains({ik, AnimationChannel::constraint_x}) || !step_pose(false) ||
            apart(direction(upper), a) > 1e-9) return fail(__LINE__);
        // An IK that is only partly on, or that follows a bone, keeps its target in place.
        for (const bool follows : {false, true}) {
            auto changed = std::get<ConstraintDefinition>(project.object(ik)->rig);
            changed.target = follows ? eye : ObjectId{};
            changed.mix = follows ? 1 : 0.5;
            // The aim that turns the followed bone runs first.
            changed.order = 1;
            if (!project.execute(UpdateRig{ik, changed})) return fail(__LINE__);
            refresh();
            rotate(upper, 0.6);
            if (s.pending.contains({ik, AnimationChannel::constraint_x})) return fail(__LINE__);
            s.discard_pending();
            view.clear_animation_edits();
            if (!project.undo()) return fail(__LINE__);
            refresh();
        }
        if (!s.actions.invoke("workspace.rigging")) return fail(__LINE__);
    }
    if (!s.actions.invoke("tool.translate")) return fail(__LINE__);
    qInfo("IK and aim targets follow a rotated bone in Setup and Animate");
    return true;
}

bool AnimationPanel::exercise_selection_rows() {
    const auto fail = [](int line) { qWarning() << "Selection rows failed" << line; return false; };
    auto& s = *state_;
    s.viewport.new_project();
    auto& project = s.viewport.document();
    const auto picture = project.execute(RegisterAsset{"follow.png", {}});
    if (!picture) return fail(__LINE__);
    // Many animated bones, one with a slot and artwork, and one bone without keys.
    constexpr std::size_t bones = 30;
    std::vector<ProjectCommand> commands{CreateObject{"Follow rig", {}, {}, {}, SkeletonDefinition{}}};
    for (std::size_t i = 0; i < bones; ++i)
        commands.emplace_back(CreateObject{"Follow " + std::to_string(i), rig_transaction_ref(0), {}, {}, BoneDefinition{}});
    commands.emplace_back(CreateObject{"Still", rig_transaction_ref(0), {}, {}, BoneDefinition{}});
    commands.emplace_back(CreateObject{"Follow child", rig_transaction_ref(bones), {}, {}, BoneDefinition{}});
    commands.emplace_back(CreateObject{"Follow slot", rig_transaction_ref(bones), {}, {}, SlotDefinition{}});
    commands.emplace_back(CreateObject{"Follow art", rig_transaction_ref(bones + 3), {}, picture->created_assets.front(),
                                       RegionDefinition{.dimensions = {4, 4}}});
    const auto made = project.execute(commands);
    if (!made) return fail(__LINE__);
    const auto& ids = made->created_objects;
    const auto still = ids[bones + 1], child = ids[bones + 2], slot = ids[bones + 3], art = ids[bones + 4], last = ids[bones];
    constexpr auto end = animation_ticks_per_second;
    AnimationDefinition clip{ids[0], end, 24};
    std::uint64_t key = 0;
    const auto animate = [&](ObjectId bone) {
        clip.tracks.push_back({bone, AnimationChannel::translation_x, {{++key, 0, 0.0}}});
        clip.tracks.push_back({bone, AnimationChannel::rotation, {{++key, 0, 0.0}, {++key, end, 1.0}}});
    };
    for (std::size_t i = 1; i <= bones; ++i) animate(ids[i]);
    animate(child);
    if (!project.execute(CreateObject{"Follow clip", {}, {}, {}, std::move(clip)})) return fail(__LINE__);
    auto* tabs = findChild<QTabWidget*>();
    tabs->setCurrentWidget(s.dope_scroll);
    const auto settle = [&] {
        refresh();
        for (int pass = 0; pass < 3; ++pass) QCoreApplication::processEvents();
    };
    // Opening Animate shows the object that was selected before.
    s.viewport.select_object(last);
    settle();
    if (!s.actions.invoke("workspace.animation") || !s.animating() || !s.actions.invoke("animation.expand_all")) return fail(__LINE__);
    settle();
    auto& tree = static_cast<DopesheetChannels&>(*s.hierarchy);
    auto* bar = s.dope_scroll->verticalScrollBar();
    const auto row_of = [&](ObjectId object) {
        const auto rows = s.rows_of(object);
        return rows.size() == 1 ? tree.visualItemRect(rows[0]).top() / TimelineLayout::row_height : -1;
    };
    const auto marked = [&](std::vector<int> rows) { return tree.selection_rows == rows && s.timeline->selection_rows == rows; };
    // The object row and its two channels are below the pinned bars.
    const auto in_view = [&](ObjectId object) {
        const auto top = row_of(object) * TimelineLayout::row_height;
        return bar->value() <= top &&
            top + 3 * TimelineLayout::row_height <= bar->value() + s.dope_scroll->viewport()->height() - TimelineLayout::header_height;
    };
    if (bar->maximum() <= 0 || !in_view(last) || !marked({row_of(last)}) || row_of(last) < 0) return fail(__LINE__);
    const auto select = [&](ObjectId object) { s.viewport.select_object(object); settle(); };
    const auto revision = project.revision();
    const auto channel = s.selected_tracks;
    select(ids[1]);
    if (!in_view(ids[1]) || !marked({row_of(ids[1])}) || s.selected_tracks != channel) return fail(__LINE__);
    if (bar->value() % TimelineLayout::row_height != 0) return fail(__LINE__);
    // A visible row does not move the list, and a bone without keys marks nothing.
    const auto place = bar->value();
    select(ids[2]);
    if (bar->value() != place || !marked({row_of(ids[2])})) return fail(__LINE__);
    select(still);
    if (bar->value() != place || !marked({})) return fail(__LINE__);
    // Artwork and slots without keys show their bone. Several objects are all marked.
    for (const auto object : {art, slot}) {
        select(ids[1]);
        select(object);
        if (!in_view(last) || !marked({row_of(last)})) return fail(__LINE__);
    }
    s.viewport.select_objects({ids[1], ids[3]});
    settle();
    if (!marked({row_of(ids[1]), row_of(ids[3])})) return fail(__LINE__);
    // A folded group stands for the parts inside it and stays folded.
    s.rows_of(last).front()->setExpanded(false);
    select(child);
    if (row_of(child) != row_of(last) || !marked({row_of(last)}) || s.rows_of(last).front()->isExpanded()) return fail(__LINE__);
    s.rows_of(last).front()->setExpanded(true);
    settle();
    if (row_of(child) == row_of(last) || !marked({row_of(child)})) return fail(__LINE__);
    // Locked channels keep their place.
    select(ids[1]);
    if (!s.actions.invoke("animation.lock_channels")) return fail(__LINE__);
    settle();
    const auto locked_place = bar->value();
    select(last);
    if (bar->value() != locked_place || !marked({row_of(last)}) || !s.actions.invoke("animation.lock_channels")) return fail(__LINE__);
    // The ruler and the buttons stay at the top of a scrolled list, and the ruler still moves the playhead.
    settle();
    select(ids[1]);
    select(last);
    auto* pinned = s.timeline->findChild<QWidget*>("dynamo.timeline.pinned_ruler");
    auto* transport = findChild<QWidget*>("dynamo.timeline.transport");
    const auto view_top = s.dope_scroll->viewport()->mapToGlobal(QPoint()).y();
    if (bar->value() <= 0 || !pinned || pinned->isHidden() || pinned->width() != s.timeline->width() || !transport ||
        pinned->mapToGlobal(QPoint()).y() != view_top || transport->mapToGlobal(QPoint()).y() != view_top) return fail(__LINE__);
    QImage ruler(pinned->size(), QImage::Format_RGB32), sheet(s.timeline->size(), QImage::Format_RGB32);
    pinned->render(&ruler);
    bar->setValue(0);
    QCoreApplication::processEvents();
    if (!pinned->isHidden()) return fail(__LINE__);
    s.timeline->render(&sheet);
    if (ruler != sheet.copy(ruler.rect())) return fail(__LINE__);
    select(ids[1]);
    select(last);
    const QPointF at(s.timeline->x(end / 2), 10);
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, at, pinned->mapToGlobal(at), Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, {});
        QCoreApplication::sendEvent(pinned, &event);
    }
    if (s.playback.time() != end / 2) return fail(__LINE__);
    // Graph has no object rows, so the channels of the object are marked.
    tabs->setCurrentWidget(s.graph_page);
    settle();
    if (tree.selection_rows.size() != 2 || transport->mapToGlobal(QPoint()).y() != s.graph_page->mapToGlobal(QPoint()).y() ||
        !tree.viewport()->rect().contains(tree.visualItemRect(s.rows_of(last).front()))) return fail(__LINE__);
    tabs->setCurrentWidget(s.dope_scroll);
    settle();
    if (!in_view(last) || project.revision() != revision) return fail(__LINE__);
    s.seek(0);
    if (!s.actions.invoke("workspace.rigging")) return fail(__LINE__);
    settle();
    qInfo("Selection rows verified marks, scrolling, folded groups, artwork, the lock, the pinned ruler and Graph");
    return true;
}

/// Reduce Keys shows a clip with fewer keys on the character and changes the project only with Apply.
bool AnimationPanel::exercise_reduce_keys() {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto fail = [](int line) { qWarning() << "Reduce Keys failed" << line; return false; };
    auto& s = *state_;
    s.viewport.new_project();
    auto& project = s.viewport.document();
    const auto rig = project.execute(std::array<ProjectCommand, 2>{
        CreateObject{"Reduce rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Reduce bone", rig_transaction_ref(0), {}, {}, BoneDefinition{.length = 100}}});
    if (!rig) return fail(__LINE__);
    const auto bone = rig->created_objects[1];
    constexpr AnimationTick frame = animation_ticks_per_second / 24;
    AnimationDefinition clip{rig->created_objects[0], 24 * frame, 24};
    AnimationTrack turn{bone, AnimationChannel::rotation, {}};
    for (int at = 0; at <= 24; ++at)
        turn.keys.push_back({static_cast<std::uint64_t>(at + 1), at * frame, std::sin(at / 24.0 * std::numbers::pi), Interpolation::linear});
    clip.tracks.push_back(std::move(turn));
    clip.tracks.push_back({bone, AnimationChannel::translation_x, {{26, 0, 0.0}, {27, 24 * frame, 10.0}}});
    if (!project.execute(CreateObject{"Reduce clip", {}, {}, {}, std::move(clip)})) return fail(__LINE__);
    refresh();
    if (!s.actions.invoke("workspace.animation") || !s.animating() || !s.data) return fail(__LINE__);
    s.auto_key = false;
    s.selected_keys.clear();
    s.seek(5 * frame);
    s.draw();
    const auto bone_tip = [&] {
        s.viewport.prepare_authoring_frame();
        return s.viewport.inspector_bone_tip(bone);
    };
    const auto wait = [&](const std::function<bool()>& ready) {
        QElapsedTimer time;
        time.start();
        while (!ready() && time.elapsed() < 5000) QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 20);
        return ready();
    };
    const auto settled = [&] { return s.reduce_context.clip && !s.reduce_delay->isActive() && s.reduced; };
    auto* bar = s.reduce_bar.data();
    const auto message = [&] {
        const auto* label = bar->findChild<QLabel*>("dynamo.reduce-keys.message");
        return label ? label->text() : QString{};
    };
    const auto revision = project.revision();
    const auto undo = project.history_usage().undo_entries;
    const auto original = *s.data;
    const auto before = bone_tip();
    if (!before || bar->isVisible()) return fail(__LINE__);
    if (!s.actions.invoke("animation.reduce_keys") || QApplication::activeModalWidget() || !s.reducing() || !wait(settled))
        return fail(__LINE__);
    // Half a percent of the size of the rig is the first suggestion.
    if (s.reduce_limit->value() != 0.5 || !s.reduce_apply->isEnabled() || !message().startsWith("All keys: 27 become ")) return fail(__LINE__);
    const auto gone = s.timeline->leaving;
    if (gone.empty() || s.curve->leaving != gone || s.curve->reduced != s.reduced || gone.contains(1) || gone.contains(25)) return fail(__LINE__);
    const auto tip = bone_tip();
    if (!tip || std::hypot(tip->x - before->x, tip->y - before->y) > 0.5 || project.revision() != revision) return fail(__LINE__);
    const std::array pose{ViewportScene::BoneTransformEdit{bone, {}, {}, {{}, {3, 5}}}};
    if (s.bone_edit(pose) || !s.pending.empty()) return fail(__LINE__);
    // More room moves the character further away and needs no more keys.
    s.reduce_limit->setValue(20);
    if (s.reduce_apply->isEnabled() || !wait(settled) || s.timeline->leaving.size() < gone.size()) return fail(__LINE__);
    // Selected keys limit the operation to them.
    s.selected_keys = {3, 4, 5, 6, 7};
    s.timeline->selection_changed();
    if (!wait(settled) || !message().startsWith("Selected keys: 5 become ") ||
        !std::ranges::includes(s.selected_keys, s.timeline->leaving)) return fail(__LINE__);
    s.selected_keys = {26};
    s.timeline->selection_changed();
    if (!wait(settled) || s.reduce_apply->isEnabled() || !message().contains("None can go")) return fail(__LINE__);
    // Cancel leaves everything as it was.
    bar->findChild<QPushButton*>("dynamo.reduce-keys.close")->click();
    const auto back = bone_tip();
    if (s.reducing() || s.reduced || s.curve->reduced || !s.timeline->leaving.empty() || !back || back->x != before->x || back->y != before->y ||
        project.revision() != revision) return fail(__LINE__);
    // Another change of the clip during the preview is compared again.
    s.selected_keys.clear();
    s.reduce_limit->setValue(0.5);
    if (!s.actions.invoke("animation.reduce_keys") || !wait(settled)) return fail(__LINE__);
    if (!project.execute(EditAnimationKeys{s.id, {{bone, AnimationChannel::translation_x, 27, std::nullopt}}})) return fail(__LINE__);
    refresh();
    if (!s.reducing() || !wait(settled) || !message().startsWith("All keys: 26 become ") || !project.undo()) return fail(__LINE__);
    refresh();
    if (!wait(settled)) return fail(__LINE__);
    // Apply is one undo step.
    const auto count = s.timeline->leaving.size();
    s.reduce_apply->click();
    const auto* main_window = qobject_cast<QMainWindow*>(window());
    if (!main_window || !main_window->statusBar()->currentMessage().startsWith("Removed ")) return fail(__LINE__);
    const auto keys = [&] {
        std::size_t sum = 0;
        for (const auto& track : s.data->tracks) sum += track.keys.size();
        return sum;
    };
    if (s.reducing() || keys() != 27 - count || project.history_usage().undo_entries != undo + 1 || !project.undo()) return fail(__LINE__);
    refresh();
    if (s.data->tracks != original.tracks) return fail(__LINE__);
    // Leaving Animate ends the preview.
    if (!s.actions.invoke("animation.reduce_keys") || !wait(settled) || !s.actions.invoke("animation.mode") || s.reducing() || s.reduced)
        return fail(__LINE__);
    qInfo("Reduce Keys verified the preview, dim keys, the selection, Cancel, other changes, Apply with undo and another tab");
#endif
    return true;
}

bool AnimationPanel::exercise_row_controls() {
    const auto fail = [](int line) { qWarning() << "Channel row controls failed" << line; return false; };
    if (!exercise_selection_rows() || !exercise_reduce_keys()) return fail(__LINE__);
    auto& s = *state_;
    using Key = ChannelRowState::Key;
    s.viewport.new_project();
    auto& project = s.viewport.document();
    const auto setup = Transform2D::from_components({40, 20}, std::numbers::pi / 2, {1, 1});
    const auto rig = project.execute(std::array<ProjectCommand, 3>{
        CreateObject{"Row rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Row bone", rig_transaction_ref(0), setup, {}, BoneDefinition{}},
        CreateObject{"Row slot", rig_transaction_ref(1), {}, {}, SlotDefinition{}}});
    if (!rig) return fail(__LINE__);
    const auto bone = rig->created_objects[1], slot = rig->created_objects[2];
    constexpr auto end = animation_ticks_per_second;
    AnimationDefinition clip{rig->created_objects[0], end, 24};
    clip.tracks.push_back({bone, AnimationChannel::translation_x, {{1, 0, 0.0}, {2, end, 10.0}}});
    clip.tracks.push_back({bone, AnimationChannel::rotation, {{3, 0, 0.0}, {4, end, std::numbers::pi / 2}}});
    clip.tracks.push_back({bone, AnimationChannel::translation_y, {{5, 0, 0.0}}});
    clip.tracks.push_back({slot, AnimationChannel::tint_a, {{6, 0, 1.0}}});
    clip.tracks.push_back({slot, AnimationChannel::attachment, {{7, 0, std::string{}, Interpolation::stepped}}});
    clip.tracks.push_back({slot, AnimationChannel::draw_order, {{8, 0, 0.0, Interpolation::stepped}}});
    if (!project.execute(CreateObject{"Row clip", {}, {}, {}, std::move(clip)})) return fail(__LINE__);
    refresh();
    if (!s.actions.invoke("workspace.animation") || !s.animating() || !s.data) return fail(__LINE__);
    s.auto_key = false;
    auto* tabs = findChild<QTabWidget*>();
    tabs->setCurrentWidget(s.dope_scroll);
    if (!s.actions.invoke("animation.expand_all")) return fail(__LINE__);
    s.seek(end / 2);
    s.draw();
    QCoreApplication::processEvents();
    auto& tree = static_cast<DopesheetChannels&>(*s.hierarchy);
    using Part = DopesheetChannels::Part;
    const auto pair_row = [&]() -> QTreeWidgetItem* {
        for (auto* item = tree.topLevelItem(0); item; item = tree.itemBelow(item))
            if (item->data(0, ChannelRole::pair_x).isValid()) return item;
        return nullptr;
    };
    const auto click = [&](QTreeWidgetItem* item, Part part) {
        if (!item) return false;
        const auto row = tree.visualItemRect(item);
        const QPointF at((part == Part::key ? tree.key_rect(row) : tree.value_rect(row)).center());
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, at, tree.viewport()->mapToGlobal(at), Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, {});
            QCoreApplication::sendEvent(tree.viewport(), &event);
        }
        return true;
    };
    const auto state = [&](const State::TrackId& channel) {
        const auto* item = s.track_row(channel);
        return item ? s.row_state(*item) : ChannelRowState{};
    };
    const auto type = [&](const State::TrackId& channel, const QString& text, int key = Qt::Key_Return) {
        if (!click(s.track_row(channel), Part::value) || !s.value_edit || s.value_field->isHidden()) return false;
        s.value_field->setText(text);
        QKeyEvent press(QEvent::KeyPress, key, {});
        QCoreApplication::sendEvent(s.value_field, &press);
        return true;
    };
    const auto local = [&] { return s.viewport.authoring_transform(bone).value_or(Transform2D{}); };
    const auto close_to = [](double a, double b) { return std::abs(a - b) < 1e-6; };
    const State::TrackId x{bone, AnimationChannel::translation_x}, y{bone, AnimationChannel::translation_y},
        turn{bone, AnimationChannel::rotation}, alpha{slot, AnimationChannel::tint_a}, image{slot, AnimationChannel::attachment},
        order{slot, AnimationChannel::draw_order};

    // X and Y share one row, the rows stay level with their keys and each shows its value at the playhead.
    auto* pair = pair_row();
    if (!pair || pair->text(0) != "Translate" || pair->childCount() != 2 || pair->child(0)->text(0) != "X" ||
        pair->child(1)->text(0) != "Y" || pair->child(1)->toolTip(0) != "Row rig / Row bone / Translate Y") return fail(__LINE__);
    const auto text = [&](AnimationChannel channel, double value) { return State::channel_text(channel, value); };
    if (state(x).value != text(x.second, 5) || state(turn).value != text(turn.second, std::numbers::pi / 4) ||
        !state(turn).value.endsWith(QChar(0xb0)) || state(x).key != Key::none || !state(image).value.isEmpty() ||
        !state(image).controls || !s.row_state(*pair).value.isEmpty() ||
        !pair->child(0)->data(0, Qt::AccessibleDescriptionRole).toString().contains("Value " + state(x).value)) return fail(__LINE__);
    for (std::size_t i = 0; i < s.timeline->lanes.size(); ++i) {
        const auto* item = s.track_row(State::track_id(*s.timeline->lanes[i].track));
        if (!item || tree.viewport()->mapToGlobal(tree.visualItemRect(item).center()).y() !=
                s.timeline->mapToGlobal(QPoint(0, s.timeline->lane_center(i))).y()) return fail(__LINE__);
    }
    // Every second row has the lighter background, in the list and beside its keys.
    s.viewport.select_object({});
    refresh();
    s.dope_scroll->verticalScrollBar()->setValue(0);
    QImage list(tree.viewport()->size(), QImage::Format_RGB32), keys(s.timeline->size(), QImage::Format_RGB32);
    tree.viewport()->render(&list);
    s.timeline->render(&keys);
    for (int row = 0; row < s.timeline->hierarchy_rows; ++row) {
        const auto* lane = s.track_row(State::track_id(*s.active_track()));
        const auto top = row * TimelineLayout::row_height;
        if (lane && tree.visualItemRect(lane).top() == top) continue;
        const auto beside = keys.pixelColor(1, s.timeline->header_height() + top + 2);
        if ((beside == stripe_color()) != striped_row(row) ||
            (list.pixelColor(1, top + 2) == stripe_color()) != striped_row(row)) return fail(__LINE__);
    }

    // Without Auto Key a typed value is an unkeyed pose of that channel only, in the clip's own units.
    const auto revision = project.revision();
    if (!type(turn, "400") || project.revision() != revision || s.pending.size() != 1 || state(turn).key != Key::changed ||
        state(turn).value != text(turn.second, 400 * std::numbers::pi / 180) ||
        !close_to(local().linear.m00, setup.linear.m00 * std::cos(400 * std::numbers::pi / 180) +
                                  setup.linear.m01 * std::sin(400 * std::numbers::pi / 180))) return fail(__LINE__);
    if (!type(x, "7,5") || s.pending.size() != 2 || !close_to(local().translation.x, 47.5) || state(y).key != Key::none)
        return fail(__LINE__);
    if (!s.actions.invoke("history.undo") || !close_to(local().translation.x, 45) || s.pending.size() != 1) return fail(__LINE__);
    if (!s.actions.invoke("history.redo") || !close_to(local().translation.x, 47.5)) return fail(__LINE__);
    // Text that is no number, a value outside its range, Escape and an unchanged field all keep the value.
    if (!type(x, "abc") || !close_to(local().translation.x, 47.5) || !type(order, "1.5") || s.pending.contains(order) || state(order).value != "0" ||
        !type(x, "99", Qt::Key_Escape) || !close_to(local().translation.x, 47.5) || s.value_edit || !s.value_field->isHidden() ||
        !type(alpha, "1") || s.pending.contains(alpha)) return fail(__LINE__);
    // Another application leaves the open field alone. Leaving it for another control accepts the value.
    if (!click(s.track_row(x), Part::value)) return fail(__LINE__);
    s.value_field->setText("6");
    QFocusEvent away(QEvent::FocusOut, Qt::ActiveWindowFocusReason), left(QEvent::FocusOut, Qt::MouseFocusReason);
    QCoreApplication::sendEvent(s.value_field, &away);
    if (!s.value_edit || !close_to(local().translation.x, 47.5)) return fail(__LINE__);
    QCoreApplication::sendEvent(s.value_field, &left);
    if (s.value_edit || !close_to(local().translation.x, 46)) return fail(__LINE__);
    // Tab accepts the value and opens the next row.
    if (!type(x, "8", Qt::Key_Tab) || !close_to(local().translation.x, 48) || !s.value_edit || s.value_edit->track != y)
        return fail(__LINE__);
    s.finish_value_edit(false);
    // A frame change drops the unkeyed values as before.
    s.seek(0);
    s.draw();
    if (!s.pending.empty() || state(x).key != Key::all || s.row_state(*pair_row()).key != Key::all) return fail(__LINE__);
    s.seek(end / 2);
    s.draw();

    // The key button adds one key, removes it again, and each step is one Undo.
    const auto original = project.object(s.id);
    if (!click(s.track_row(x), Part::key) || state(x).key != Key::all || state(y).key != Key::none ||
        s.row_state(*pair_row()).key != Key::some || project.revision() != revision + 1) return fail(__LINE__);
    if (!click(pair_row(), Part::key) || s.row_state(*pair_row()).key != Key::all || state(y).key != Key::all) return fail(__LINE__);
    if (!click(pair_row(), Part::key) || state(x).key != Key::none || state(y).key != Key::none ||
        project.object(s.id) != original) {
        // Key identities advance, so only the keys have to match.
        const auto current = project.object(s.id);
        if (std::get<AnimationDefinition>(current->rig).tracks != std::get<AnimationDefinition>(original->rig).tracks)
            return fail(__LINE__);
    }
    if (!s.actions.invoke("history.undo") || state(x).key != Key::all || state(y).key != Key::all ||
        !s.actions.invoke("history.undo") || state(y).key != Key::none || !s.actions.invoke("history.undo") ||
        state(x).key != Key::none || project.object(s.id) != original) return fail(__LINE__);
    if (!click(s.track_row(image), Part::key) || state(image).key != Key::all || !s.actions.invoke("history.undo"))
        return fail(__LINE__);
    // The button keys an unkeyed value. With Auto Key typing writes the key itself, for that channel only.
    if (!type(x, "-3") || state(x).key != Key::changed || !click(s.track_row(x), Part::key) || state(x).key != Key::all ||
        state(x).value != text(x.second, -3) || !s.pending.empty() || !s.actions.invoke("history.undo")) return fail(__LINE__);
    s.auto_key = true;
    const auto before_auto = project.revision();
    if (!type(x, "12") || project.revision() != before_auto + 1 || state(x).key != Key::all || state(y).key != Key::none ||
        !close_to(local().translation.x, 52) || !s.actions.invoke("history.undo") || !type(alpha, "0.5") ||
        state(alpha).key != Key::all || !close_to(s.channel_number(alpha).value_or(0), 0.5) || !s.actions.invoke("history.undo"))
        return fail(__LINE__);
    s.auto_key = false;

    // Dragging a row right raises its value and dragging left lowers it. The whole drag is one change.
    const auto reach = QApplication::startDragDistance();
    const auto pointer = [&](const State::TrackId& channel, QEvent::Type type, double dx, bool on_value = false) {
        const auto row = tree.visualItemRect(s.track_row(channel));
        const QPointF at(on_value ? tree.value_rect(row).center().x() + dx : tree.value_rect(row).left() - 12 + dx, row.center().y());
        QMouseEvent event(type, at, tree.viewport()->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
        QCoreApplication::sendEvent(tree.viewport(), &event);
    };
    const auto drag = [&](const State::TrackId& channel, double dx, bool on_value = false) {
        pointer(channel, QEvent::MouseButtonPress, 0, on_value);
        pointer(channel, QEvent::MouseMove, dx / 2, on_value);
        pointer(channel, QEvent::MouseMove, dx, on_value);
    };
    const auto before_drag = project.revision();
    drag(x, reach + 20);
    if (!s.value_drag || !close_to(local().translation.x, 65) || project.revision() != before_drag) return fail(__LINE__);
    pointer(x, QEvent::MouseMove, -reach);
    if (!close_to(local().translation.x, 45 - 2 * reach)) return fail(__LINE__);
    pointer(x, QEvent::MouseMove, reach - 30);
    pointer(x, QEvent::MouseButtonRelease, reach - 30);
    if (s.value_drag || !close_to(local().translation.x, 15) || state(x).key != Key::changed || s.pending.size() != 1 ||
        s.pose_undo.size() != 1 || project.revision() != before_drag || !s.track_row(x)->isSelected() ||
        !s.actions.invoke("history.undo") || !close_to(local().translation.x, 45) || !s.pending.empty()) return fail(__LINE__);
    // A click with a small movement changes nothing, Escape returns the value and a drag on the value does not open it.
    drag(x, reach - 1);
    pointer(x, QEvent::MouseButtonRelease, reach - 1);
    if (!close_to(local().translation.x, 45) || !s.pending.empty()) return fail(__LINE__);
    drag(turn, reach + 15);
    QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, {});
    if (!close_to(s.channel_number(turn).value_or(0), std::numbers::pi / 3)) return fail(__LINE__);
    QCoreApplication::sendEvent(&tree, &cancel);
    pointer(turn, QEvent::MouseMove, reach + 40);
    pointer(turn, QEvent::MouseButtonRelease, reach + 40);
    if (s.value_drag || !s.pending.empty() || !close_to(s.channel_number(turn).value_or(0), std::numbers::pi / 4)) return fail(__LINE__);
    drag(alpha, -reach - 40, true);
    pointer(alpha, QEvent::MouseButtonRelease, -reach - 40, true);
    if (s.value_edit || !close_to(s.channel_number(alpha).value_or(0), 0.6) || !s.actions.invoke("history.undo") ||
        !close_to(s.channel_number(alpha).value_or(0), 1)) return fail(__LINE__);

    // A click on an object row selects the object on the character. Selected Only leaves the selection alone.
    const auto object_row = [&](ObjectId object) -> QTreeWidgetItem* {
        for (auto* item = tree.topLevelItem(0); item; item = tree.itemBelow(item))
            if (item->data(0, Qt::UserRole).toULongLong() == object.scope &&
                item->data(0, Qt::UserRole + 1).toULongLong() == object.sequence) return item;
        return nullptr;
    };
    const auto click_at = [](QWidget& target, QPointF at, Qt::KeyboardModifiers modifiers = {}) {
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, at, target.mapToGlobal(at), Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, modifiers);
            QCoreApplication::sendEvent(&target, &event);
        }
    };
    const auto click_row = [&](ObjectId object, Qt::KeyboardModifiers modifiers = {}) {
        auto* item = object_row(object);
        if (item) click_at(*tree.viewport(), tree.visualItemRect(item).center(), modifiers);
        return item != nullptr;
    };
    const auto before_rows = project.revision();
    s.viewport.select_object({});
    if (!click_row(bone) || s.viewport.selected_object() != bone || !click_row(slot) ||
        s.viewport.selected_object() != slot || !click_row(bone, input::primary_modifier()) ||
        s.viewport.selected_objects().size() != 2 || project.revision() != before_rows) return fail(__LINE__);
    s.viewport.select_object(slot);
    refresh();
    s.selected_only->setChecked(true);
    if (!click_row(bone) || s.viewport.selected_object() != slot) return fail(__LINE__);
    s.selected_only->setChecked(false);

    // A click inside several selected keys leaves the clicked one. A drag still moves them all.
    s.selected_tracks = {x};
    s.refresh_channels();
    s.draw();
    const auto x_lane = std::ranges::find_if(s.timeline->lanes, [&](const auto& row) { return State::track_id(*row.track) == x; });
    if (x_lane == s.timeline->lanes.end()) return fail(__LINE__);
    const auto key_at = [&](AnimationTick tick) {
        return QPointF(s.timeline->x(tick), s.timeline->lane_center(static_cast<std::size_t>(x_lane - s.timeline->lanes.begin())));
    };
    s.selected_keys = {1, 2, 3};
    click_at(*s.timeline, key_at(end));
    if (s.selected_keys != std::set<std::uint64_t>{2} || project.revision() != before_rows) return fail(__LINE__);
    click_at(*s.timeline, key_at(0), Qt::ShiftModifier);
    if (!s.selected_keys.contains(1) || !s.selected_keys.contains(2)) return fail(__LINE__);

    // The value axis fits the visible curve, also when it is flat or far from zero.
    const auto fits = [&](const State::TrackId& channel, double low, double high) {
        s.selected_tracks = {channel};
        const auto index = std::ranges::find_if(s.data->tracks, [&](const auto& track) { return State::track_id(track) == channel; });
        s.channels->setCurrentIndex(s.channels->findData(static_cast<int>(index - s.data->tracks.begin())));
        s.draw();
        return s.curve->low < low && s.curve->high > high && s.curve->high - s.curve->low < (high - low) * 1.2 + 0.3;
    };
    if (!fits(x, 0, 10) || !fits(turn, 0, 90) || !fits(alpha, 1, 1)) return fail(__LINE__);
    s.seek(end / 2);
    s.draw();
    drag(order, reach + 25);
    pointer(order, QEvent::MouseButtonRelease, reach + 25);
    if (state(order).value != "2" || !s.actions.invoke("history.undo") || !s.pending.empty()) return fail(__LINE__);
    // With Auto Key the release writes one key.
    s.auto_key = true;
    drag(x, reach + 20);
    if (project.revision() != before_drag) return fail(__LINE__);
    pointer(x, QEvent::MouseButtonRelease, reach + 20);
    if (project.revision() != before_drag + 1 || state(x).key != Key::all || !close_to(local().translation.x, 65) ||
        !s.actions.invoke("history.undo") || state(x).key != Key::none || !close_to(local().translation.x, 45)) return fail(__LINE__);
    s.auto_key = false;

    // A closed pair hides its rows and keeps their keys on its own row.
    pair_row()->setExpanded(false);
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    if (s.track_row(x) || pair_row()->isExpanded() || s.collapsed_pairs.size() != 1 ||
        std::ranges::none_of(s.timeline->bone_keys, [&](const auto& row) {
            return !row.bone && row.times == std::vector<AnimationTick>{0, end};
        })) return fail(__LINE__);
    if (!s.actions.invoke("animation.expand_all")) return fail(__LINE__);
    if (!s.track_row(x)) return fail(__LINE__);
    // Graph lists every numeric channel with the same controls.
    tabs->setCurrentWidget(s.graph_page);
    QCoreApplication::processEvents();
    if (pair_row() || !s.track_row(x) || state(x).value != text(x.second, 5) ||
        !click(s.track_row(x), Part::key) || state(x).key != Key::all || !s.actions.invoke("history.undo")) return fail(__LINE__);
    tabs->setCurrentWidget(s.dope_scroll);
    // Setup shows the rows without editing them.
    const auto last = project.revision();
    if (!s.actions.invoke("workspace.rigging") || state(x).enabled) return fail(__LINE__);
    s.begin_value_edit(x);
    s.toggle_row_key(*s.track_row(x));
    if (s.value_edit || project.revision() != last) return fail(__LINE__);
    // The next checks share this project and expect their own clip to become current.
    if (!project.execute(DeleteObject{s.id})) return fail(__LINE__);
    refresh();
    qInfo("Channel row values, key buttons and X and Y groups verified");
    return true;
}

void AnimationPanel::on_clip_change(std::function<void(const QString&)> callback) {
    state_->clip_changed = std::move(callback);
    if (state_->clip_changed) state_->clip_changed(state_->clips->currentText());
}

void AnimationPanel::pause() {
    if (state_->timer.isActive()) state_->pause_playback();
}

AnimationPanel::View AnimationPanel::view() const { return {state_->id, state_->playback.time()}; }

bool AnimationPanel::show_clip(ObjectId clip, AnimationTick time) {
    auto& s = *state_;
    if (!std::ranges::contains(s.ids, clip)) return false;
    pause();
    s.open_clip(clip);
    if (s.compiled) s.seek(std::min(time, s.compiled->clip().duration));
    s.draw();
    return true;
}

void AnimationPanel::hold_view() {
    auto& s = *state_;
    pause();
    s.end_setup_preview();
    const bool shown = !s.pending.empty();
    s.drop_pending();
    s.held_view = State::HeldView{view(), std::move(s.dropped_pose), shown};
    s.dropped_pose.reset();
}

void AnimationPanel::show_held_view(bool pose) {
    auto& s = *state_;
    if (!s.held_view) return;
    static_cast<void>(show_clip(s.held_view->view.clip, s.held_view->view.time));
    if (!pose) return;
    auto held = std::move(*s.held_view);
    s.held_view.reset();
    if (!held.pose) return;
    s.dropped_pose = std::move(held.pose);
    if (held.shown && s.can_restore_pose()) s.restore_pose();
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
        s.actions.refresh_availability();
        s.id = {};
        s.viewport_session = session;
        s.selected_tracks.clear();
        s.selected_keys.clear();
        s.discard_pending();
        s.visited_clips.clear();
        s.removed_clip = {};
    }
    if (!source_changed && s.revision == project.revision()) {
        s.refresh_add_property();
        if (selection_changed) {
            if (s.selected_only->isChecked()) {
                s.refresh_channels();
                s.draw();
            } else {
                // An object row that was clicked before no longer stands for the selection.
                const QSignalBlocker block(s.hierarchy);
                for (auto* item : s.hierarchy->selectedItems())
                    if (item->data(0, Qt::UserRole).isValid()) item->setSelected(false);
                s.mark_selection();
            }
            s.show_selection();
        }
        return;
    }
    s.document = project.id();
    s.revision = project.revision();
    s.follow_history_down();
    const QSignalBlocker blocker(s.clips);
    s.ids.clear();
    s.clips->clear();
    int selected = 0;
    for (const auto id : project.children()) {
        const auto record = project.object(id);
        if (!record || !std::holds_alternative<AnimationDefinition>(record->rig))
            continue;
        s.ids.push_back(id);
        s.clips->addItem(QString::fromStdString(record->name));
    }
    // A clip that left the project gives way to the one that was open before it. It opens again when it returns.
    auto open = s.id;
    if (s.removed_clip && std::ranges::contains(s.ids, s.removed_clip)) open = std::exchange(s.removed_clip, {});
    else if (open && !std::ranges::contains(s.ids, open)) {
        s.removed_clip = open;
        const auto before = std::ranges::find_if(s.visited_clips.rbegin(), s.visited_clips.rend(),
                                                 [&](ObjectId id) { return std::ranges::contains(s.ids, id); });
        if (before != s.visited_clips.rend()) open = *before;
    }
    if (const auto found = std::ranges::find(s.ids, open); found != s.ids.end())
        selected = static_cast<int>(found - s.ids.begin());
    s.clips->setCurrentIndex(s.ids.empty() ? -1 : selected);
    if (source_changed) s.end_setup_preview();
    // A weight stroke edits the project, but the preview clip keeps playing from the same time.
    const bool keep_playing = s.setup_preview && s.timer.isActive();
    const auto resume = s.playback.time();
    s.choose(s.ids.empty() ? ObjectId{} : s.ids[static_cast<std::size_t>(selected)]);
    if (keep_playing && s.compiled) {
        s.playback.seek(std::min(resume, s.compiled->clip().duration));
        s.playback.play();
        s.clock.restart();
        s.clock_ticks = 0;
        s.timer.start(16);
        s.draw();
    }
    if (selection_changed) s.show_selection_later();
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
    if (!s.actions.invoke("animation.audio_offset") || QApplication::activeModalWidget() || s.prompt->isHidden())
        return fail(__LINE__);
    type_key_field(*s.prompt->findChild<QLineEdit*>("dynamo.timeline.prompt.text"), "0,25");
    if (!s.prompt->isHidden() || !s.data || s.data->audio_offset != 12000 ||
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
        if (s.pending_button->isHidden() || s.pending_button->text() != "4 unkeyed" ||
            s.auto_key_button->isChecked() != s.auto_key) return fail(__LINE__);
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
            // The points share the row of their mesh.
            const auto listed = std::ranges::count_if(s.shape_rows, [&](const auto& row) {
                return std::ranges::any_of(row.second.tracks, [&](std::size_t index) {
                    return s.data->tracks[index].target == binding && s.data->tracks[index].channel == channel &&
                        (track == expected.tracks.end() || s.data->tracks[index] == *track);
                });
            });
            if (listed != (track == expected.tracks.end() ? 0 : 1) || s.shape_rows.size() > 1) return fail(__LINE__);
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
            return State::shape_channel(track.channel);
        };
        auto previous_other = previous;
        std::erase_if(other_tracks.tracks, affected);
        std::erase_if(previous_other.tracks, affected);
        other_tracks.last_identity = previous_other.last_identity;
        const auto& authored = std::get<AnimationDefinition>(current->rig);
        // One key holds the shape of the whole mesh, so every point has a key here.
        const auto points = std::ranges::count_if(authored.tracks, [&](const AnimationTrack& track) {
            return affected(track) && std::ranges::contains(track.keys, s.playback.time(), &AnimationKey::time);
        });
        if (points != 6) return fail(__LINE__);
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

bool AnimationPanel::exercise_mesh_shape(ObjectId mesh, const std::function<bool(std::uint32_t, QPointF)>& drag) {
    auto& s = *state_;
    auto& project = s.viewport.document();
    const auto fail = [&](int line) {
        qWarning() << "Mesh shape keys failed" << line << s.status->text() << s.viewport.status();
        return false;
    };
    const auto depth = [&] { return project.history_usage().undo_entries; };
    const auto start = depth();
    const auto shape = project.object(mesh);
    if (!shape || !project.execute(CreateObject{"Shape clip", {}, {}, {}, AnimationDefinition{shape->parent, 96000, 24}})) return fail(__LINE__);
    const auto clip = project.children().back();
    refresh();
    const auto vertices = std::get<MeshDefinition>(shape->rig).vertices.size();
    const auto bound = project.children(mesh);
    const auto points = [&] {
        std::map<MeshVertexId, ObjectId> result;
        for (const auto child : project.children(mesh)) {
            const auto record = project.object(child);
            if (const auto* binding = std::get_if<FfdVertexDefinition>(&record->rig)) result.emplace(binding->vertex, child);
        }
        return result;
    };
    const auto tracks = [&] { return std::get<AnimationDefinition>(project.object(clip)->rig).tracks; };
    // Every point has both channels, with keys at these times only.
    const auto keyed = [&](std::vector<AnimationTick> times) {
        const auto all = tracks();
        return all.size() == 2 * vertices && points().size() == vertices && std::ranges::all_of(all, [&](const auto& track) {
            return State::shape_channel(track.channel) && std::ranges::equal(track.keys, times, {}, &AnimationKey::time);
        });
    };
    const auto value = [&](std::size_t row, AnimationTick time) {
        const auto point = points().at(std::get<MeshDefinition>(project.object(mesh)->rig).vertices[row].id);
        Vector2 result;
        for (const auto& track : tracks())
            if (track.target == point)
                (track.channel == AnimationChannel::ffd_x ? result.x : result.y) = sample_animation_number(track, time).value_or(0);
        return result;
    };
    const auto setup = [&](std::size_t row) {
        const auto point = points().at(std::get<MeshDefinition>(project.object(mesh)->rig).vertices[row].id);
        return std::get<FfdVertexDefinition>(project.object(point)->rig).offset;
    };
    const bool auto_key = s.auto_key;
    if (vertices < 3 || points().size() == vertices || !exercise_ffd_reopened_clip(clip, 24000)) return fail(__LINE__);
    // Without Auto Key the shape stays unkeyed. One Undo takes back the pose with the points that the drag added.
    s.auto_key = false;
    if (!drag(1, {24, 12}) || s.pending.size() != 2 || !tracks().empty() || points().size() != vertices ||
        depth() != start + 2) return fail(__LINE__);
    const auto pose = s.pending;
    const auto added = project.children(mesh);
    if (!s.actions.invoke("history.undo") || !s.pending.empty() || project.children(mesh) != bound || depth() != start + 1)
        return fail(__LINE__);
    refresh();
    if (!s.actions.invoke("history.redo") || s.pending != pose || project.children(mesh) != added || depth() != start + 2)
        return fail(__LINE__);
    // The next drag adds no points, so its Undo leaves them.
    if (!drag(2, {10, 16}) || s.pending.size() != 4 || depth() != start + 2 || !s.actions.invoke("history.undo") ||
        s.pending != pose || project.children(mesh) != added || !s.actions.invoke("history.undo") ||
        project.children(mesh) != bound || !s.pending.empty()) return fail(__LINE__);
    refresh();
    // With Auto Key one drag is one step, and its key holds the whole mesh.
    s.auto_key = true;
    if (!drag(1, {24, 12}) || depth() != start + 2 || !keyed({24000}) || !s.actions.invoke("history.undo") ||
        project.children(mesh) != bound || !tracks().empty() || !s.actions.invoke("history.redo") || !keyed({24000})) return fail(__LINE__);
    refresh();
    // The mesh rests before its first key and keeps the shape after its last one.
    if (value(1, 0) != setup(1) || value(1, 24000) == setup(1) || value(1, 96000) != value(1, 24000) || value(0, 24000) != setup(0))
        return fail(__LINE__);
    s.seek(0);
    s.draw();
    if (!s.actions.invoke("ffd.reset_to_setup") || !keyed({0, 24000}) || value(1, 0) != setup(1)) return fail(__LINE__);
    s.seek(48000);
    s.draw();
    const auto first = value(1, 24000);
    if (!drag(2, {10, 16}) || !keyed({0, 24000, 48000}) || value(1, 48000) != first || value(2, 24000) != setup(2) ||
        value(2, 48000) == setup(2) || value(2, 0) != setup(2)) return fail(__LINE__);
    // A clip that was keyed point by point keeps its other frames when a new point moves.
    const auto complete = project.object(clip);
    auto partial = std::get<AnimationDefinition>(complete->rig);
    const auto third = points().at(std::get<MeshDefinition>(project.object(mesh)->rig).vertices[2].id);
    std::erase_if(partial.tracks, [&](const auto& track) { return track.target == third; });
    if (!project.execute(UpdateRig{clip, partial}) || !exercise_ffd_reopened_clip(clip, 72000) || !drag(2, {-12, 14}) ||
        !keyed({0, 24000, 48000, 72000}) || value(2, 48000) != setup(2) || value(2, 72000) == setup(2) || value(1, 24000) != first)
        return fail(__LINE__);
    refresh();
    // The mesh has one row. Its keys are picked, copied, moved and deleted together.
    if (s.shape_rows.size() != 1 || !s.timeline->lanes.empty()) return fail(__LINE__);
    const auto* row = s.shape_rows.begin()->first;
    if (row->text(0) != "Mesh points" || row->childCount() != 0 || s.row_state(*row).key != ChannelRowState::Key::all ||
        s.rows_of(mesh).empty() || s.rows_of(third) != std::vector<QTreeWidgetItem*>(2, const_cast<QTreeWidgetItem*>(row)))
        return fail(__LINE__);
    const auto marks = std::ranges::find(s.timeline->bone_keys, true, &AnimationCanvas::BoneKeys::alone);
    if (marks == s.timeline->bone_keys.end() || marks->times != std::vector<AnimationTick>{0, 24000, 48000, 72000} ||
        marks->keys.at(24000).size() != 2 * vertices) return fail(__LINE__);
    const auto held = marks->keys.at(24000);
    s.selected_keys = {held.begin(), held.end()};
    if (!s.actions.invoke("animation.copy_keys")) return fail(__LINE__);
    s.seek(36000);
    s.draw();
    if (!s.actions.invoke("animation.paste_keys") || !keyed({0, 24000, 36000, 48000, 72000}) || value(1, 36000) != first ||
        !s.actions.invoke("history.undo")) return fail(__LINE__);
    refresh();
    s.selected_keys = {held.begin(), held.end()};
    s.delete_keys();
    if (!keyed({0, 48000, 72000}) || !s.actions.invoke("history.undo") || !keyed({0, 24000, 48000, 72000})) return fail(__LINE__);
    refresh();
    // Each ghost shows the mesh as it is at its own time.
    s.viewport.ghosting(true);
    auto ghosts = s.ghost_options;
    ghosts.previous = 1;
    ghosts.next = 2;
    ghosts.spacing = 12;
    ghosts.textured = true;
    s.viewport.configure_ghosts(ghosts);
    s.seek(24000);
    s.draw();
    static_cast<void>(s.viewport.exercise_mesh_points(mesh));
    std::vector<std::tuple<AnimationTick, ObjectId, std::vector<Vector2>>> ghost_meshes;
    for (const auto& sample : s.viewport.ghost_samples())
        for (const auto& item : sample.items)
            if (item.mesh_attachment) {
                std::vector<Vector2> positions;
                for (const auto& vertex : item.mesh->vertices) positions.push_back({vertex.x, vertex.y});
                ghost_meshes.emplace_back(sample.time, item.id, std::move(positions));
            }
    s.viewport.ghosting(s.ghosting);
    s.viewport.configure_ghosts(s.ghost_options);
    std::set<AnimationTick> ghost_times;
    for (const auto& [time, attachment, positions] : ghost_meshes) {
        s.seek(time);
        s.draw();
        if (positions.empty() || positions != s.viewport.exercise_mesh_points(attachment)) return fail(__LINE__);
        ghost_times.insert(time);
    }
    if (ghost_times != std::set<AnimationTick>{0, 48000, 72000}) return fail(__LINE__);
    // The key button of the row keys or clears the whole shape at the playhead.
    s.seek(12000);
    s.draw();
    const auto toggled = depth();
    s.toggle_row_key(*s.shape_rows.begin()->first);
    if (!keyed({0, 12000, 24000, 48000, 72000}) || depth() != toggled + 1) return fail(__LINE__);
    s.toggle_row_key(*s.shape_rows.begin()->first);
    if (!keyed({0, 24000, 48000, 72000}) || depth() != toggled + 2) return fail(__LINE__);
    s.auto_key = auto_key;
    s.selected_keys.clear();
    if (!s.actions.invoke("animation.mode")) return fail(__LINE__);
    while (depth() > start)
        if (!project.undo()) return fail(__LINE__);
    refresh();
    qInfo("Mesh points verified the first drag, whole-shape keys, one row, its keys and undo");
    return project.children(mesh) == bound && !project.object(clip);
}

bool AnimationPanel::exercise_deformation(const std::function<bool(ObjectId)>& direct_edit) {
    auto& s = *state_;
    auto& project = s.viewport.document();
    // An earlier check replaced the project. The panel takes that in before a clip is chosen.
    refresh();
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
                // The point tool stays on and follows the mesh that is selected again.
                s.viewport.selected_object() == selected && s.viewport.vertex_tool_active() &&
                s.viewport.exercise_bind_overlay_frame(true) &&
                s.viewport.exercise_visible_mesh(selected) && !s.viewport.exercise_visible_mesh(peer_attachment);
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
    if (!s.viewport.exercise_posing_from_images() || project.revision() != revision || !s.pending.empty())
        return fail("posing from images");
    const auto pose = s.viewport.inspector_bone_tip(bone);
    // A button that is bound to the command follows its key.
    QAction bound;
    s.actions.bind(bound, "animation.ghosting");
    if (bound.isChecked()) return fail("button off");
    if (!pose || !s.actions.invoke("animation.ghosting")) return fail("enable");
    if (!bound.isChecked()) return fail("button on");
    // The test leaves the ghost settings of the user as they were.
    struct KeepGhosts {
        State& state;
        ViewportScene::GhostOptions options = state.ghost_options;
        ~KeepGhosts() {
            state.ghost_options = options;
            state.write_ghost_preferences();
        }
    };
    const KeepGhosts keep{s};
    if (!s.actions.invoke("animation.ghost_options") || QApplication::activeModalWidget() || !s.ghosting ||
        s.ghost_bar->isHidden()) return fail("open options");
    for (const auto& [name, value] : std::array{std::pair{"ghost.previous", 2}, std::pair{"ghost.next", 1},
                                                std::pair{"ghost.spacing", 1}, std::pair{"ghost.opacity", 64}}) {
        auto* field = s.ghost_bar->findChild<QSpinBox*>(QString::fromLatin1(name));
        if (!field) return fail("option fields");
        field->setValue(value);
    }
    // Each change shows at once, without a button to confirm it.
    if (s.viewport.ghost_opacity() != 64 || project.revision() != revision) return fail("options");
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
    if (!s.viewport.exercise_ghost_images()) return fail("images behind the character");
    if (!exercise_motion_path()) return false;
    s.mode();
    if (!s.viewport.ghost_bones().empty() || !s.ghost_bar->isHidden()) return fail("Setup clears ghosts");
    qInfo("Native configurable skeleton ghost sampling verified during playback and pending edits");
    return true;
}

bool AnimationPanel::exercise_motion_path() {
    auto& s = *state_;
    auto& project = s.viewport.document();
    const auto fail = [](const char* step) {
        qWarning() << "Native motion path failed at" << step;
        return false;
    };
    if (!s.active_track() || !s.animating()) return fail("fixture");
    s.seek(0);
    s.draw();
    const auto bone = s.active_track()->target;
    const auto selection = s.viewport.selected_objects();
    const std::vector previous(selection.begin(), selection.end());
    const auto preferences = s.viewport.display_preferences();
    const auto revision = project.revision();
    const auto time = s.playback.time();
    const auto same_place = [](Vector2 a, Vector2 b) { return std::hypot(a.x - b.x, a.y - b.y) < 1e-6; };
    s.viewport.select_object(bone);
    if (!s.viewport.motion_path().points.empty()) return fail("off at first");
    QAction bound;
    s.actions.bind(bound, "viewport.motion_path");
    if (!s.actions.invoke("viewport.motion_path") || !s.viewport.display_preferences().motion_path) return fail("switch");
    if (!bound.isChecked()) return fail("button on");
    const auto path = s.viewport.motion_path();
    const auto frames = s.data->duration * s.data->frames_per_second / animation_ticks_per_second;
    if (path.bone != bone || path.points.size() < static_cast<std::size_t>(frames) || path.points.front().time != 0 ||
        path.points.back().time != s.data->duration) return fail("one point per frame");
    std::set<AnimationTick> keys;
    for (const auto& track : s.data->tracks)
        if (track.target == bone)
            for (const auto& key : track.keys) keys.insert(key.time);
    if (keys.empty() || !std::ranges::equal(path.keys, keys)) return fail("keys");
    // The character passes through every point.
    bool moves = false;
    for (const auto& point : path.points) {
        s.seek(point.time);
        s.draw();
        const auto tip = s.viewport.inspector_bone_tip(bone);
        if (!tip || !same_place(*tip, point.position)) return fail("the pose is on the path");
        if (!same_place(path.at(point.time), point.position)) return fail("place at a time");
        moves = moves || !same_place(point.position, path.points.front().position);
    }
    if (!moves) return fail("moving fixture");
    // Frame Selection brings the whole path into view.
    if (!s.actions.invoke("viewport.zoom_100") || !s.actions.invoke("viewport.frame_selection")) return fail("frame");
    for (const auto& point : path.points) {
        const auto place = s.viewport.screen_position(point.position);
        if (place.x < 0 || place.y < 0 || place.x > s.viewport.width() || place.y > s.viewport.height())
            return fail("the path is in view");
    }
    s.seek(path.points[1].time);
    s.draw();
    if (s.viewport.motion_path().points != path.points) return fail("the playhead keeps the path");
    // An unkeyed pose shows the path that its keys would make. The large dots stay at the keys of the clip.
    const std::array edit{ViewportScene::BoneTransformEdit{bone, {}, {}, {{}, {30, 50}}}};
    if (!s.bone_edit(edit) || project.revision() != revision) return fail("unkeyed pose");
    const auto unkeyed = s.viewport.motion_path();
    const auto held = s.viewport.inspector_bone_tip(bone);
    if (unkeyed.points == path.points || unkeyed.keys != path.keys || !held ||
        !same_place(*held, unkeyed.at(s.playback.time()))) return fail("the path follows an unkeyed pose");
    if (!s.actions.invoke("history.undo") || s.viewport.motion_path().points != path.points || !s.bone_edit(edit) ||
        s.viewport.motion_path().points != unkeyed.points) return fail("undo the unkeyed pose");
    // Its key keeps that path, and Undo brings the old one back.
    if (!s.actions.invoke("animation.key_edited") || project.revision() == revision) return fail("key the pose");
    s.draw();
    const auto keyed = s.viewport.motion_path();
    if (keyed.points != unkeyed.points) return fail("the path follows a key");
    const auto tip = s.viewport.inspector_bone_tip(bone);
    if (!tip || !same_place(*tip, s.viewport.motion_path().at(s.playback.time()))) return fail("the new key is on the path");
    if (!s.actions.invoke("history.undo")) return fail("undo");
    s.draw();
    if (s.viewport.motion_path().points != path.points) return fail("undo the key");
    // Of several parts the active one shows its path.
    const auto other = std::ranges::find_if(s.data->tracks, [&](const auto& track) {
        const auto record = project.object(track.target);
        return track.target != bone && record && std::holds_alternative<BoneDefinition>(record->rig);
    });
    const auto shown = s.viewport.motion_path().bone;
    if (other != s.data->tracks.end()) s.viewport.select_objects({bone, other->target});
    if (shown != bone || s.viewport.motion_path().bone != bone) return fail("active part");
    s.viewport.select_objects({});
    if (!s.viewport.motion_path().points.empty()) return fail("nothing selected");
    // The path of a hidden bone comes into view without zooming in.
    const auto zoom = [&] {
        const auto a = s.viewport.screen_position({}), b = s.viewport.screen_position({1, 0});
        return std::hypot(b.x - a.x, b.y - a.y);
    };
    const auto frame = [&] { return s.actions.invoke("viewport.zoom_100") && s.actions.invoke("viewport.frame_selection"); };
    const auto guide = project.execute(CreateObject{"Hidden guide", bone, {}, {}, BoneDefinition{.length = 1, .visible = false}});
    if (!guide) return fail("hidden bone");
    s.panel.refresh();
    s.draw();
    s.viewport.select_object(guide->created_objects.front());
    if (s.viewport.motion_path().points.empty() || !s.actions.invoke("viewport.zoom_100")) return fail("path of a hidden bone");
    const auto plain = zoom();
    if (!s.actions.invoke("viewport.frame_selection") || zoom() > plain * 1.000001) return fail("frame a hidden bone");
    s.viewport.select_objects({});
    if (!project.undo()) return fail("remove the hidden bone");
    s.panel.refresh();
    s.draw();
    // The shown character is framed as a whole.
    const auto actor = project.execute(CreateObject{"Framed", {}, {}, {}, CharacterDefinition{s.data->rig, {}, {}}});
    if (!actor) return fail("character");
    s.viewport.preview_character(actor->created_objects.front());
    s.viewport.select_object(actor->created_objects.front());
    s.draw();
    if (!s.actions.invoke("viewport.frame_all")) return fail("zoom to fit");
    const auto whole = zoom();
    if (!frame() || std::abs(zoom() - whole) > whole * 1e-6) return fail("frame the shown character");
    s.viewport.preview_character({});
    if (!project.undo()) return fail("remove the character");
    s.panel.refresh();
    s.viewport.set_display_preferences(preferences);
    s.viewport.select_objects(previous);
    s.seek(time);
    s.draw();
    // The scene takes over the changes of the project before the next check.
    static_cast<void>(s.viewport.motion_path());
    qInfo("Native motion path verified points, keys, an unkeyed pose, Undo and the switch");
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
    if (!s.actions.invoke("animation.mix_preview") || QApplication::activeModalWidget() || !s.mixing())
        return fail("open bar");
    {
        auto* bar = s.mix_bar.data();
        auto* target = bar->findChild<QComboBox*>("animation.mix.target");
        auto* weight = bar->findChild<QSpinBox*>("animation.mix.weight");
        if (!target || !weight || target->findText("Locomotion") < 0) {
            return fail("bar fields");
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
        auto* mode = bar->findChild<QComboBox*>("animation.mix.mode");
        auto* second = bar->findChild<QComboBox*>("animation.mix.second_target");
        auto* second_mode = bar->findChild<QComboBox*>("animation.mix.second_mode");
        auto* phase = bar->findChild<QSpinBox*>("animation.mix.phase");
        auto* first_start = bar->findChild<QSpinBox*>("animation.mix.first_start");
        auto* first_end = bar->findChild<QSpinBox*>("animation.mix.first_end");
        auto* second_mid = bar->findChild<QSpinBox*>("animation.mix.second_mid");
        if (!mode || !second || !second_mode || !phase || !first_start || !first_end || !second_mid) {
            return fail("layer fields");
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
        // The mix is only a preview, so the pose cannot be edited or keyed from it.
        const std::array edit{ViewportScene::BoneTransformEdit{root_id, {}, {}, {{}, {3, 5}}}};
        if (s.bone_edit(edit) || !s.pending.empty() || !s.mixing() || !delta_matches(13)) return fail("edit during preview");
        auto* close = bar->findChild<QPushButton*>("dynamo.mix.close");
        if (!close) return fail("Close button");
        close->click();
    }
    if (!observed || s.mixing()) return fail("numeric blend weights");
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
    auto* offset_field = s.key_section->findChild<QLineEdit*>("animation.key.offset");
    auto* scale_field = s.key_section->findChild<QLineEdit*>("animation.key.scale");
    if (!offset_field || !scale_field) return fail("key time fields");
    // The command opens the field in the Inspector, and no window covers the character.
    const auto open_field = [&](const char* command, const QLineEdit* field) {
        return s.actions.invoke(QString::fromLatin1(command)) && !QApplication::activeModalWidget() &&
            !s.key_section->isHidden() && !field->isHidden() && field->text().isEmpty();
    };
    // A refused text stays in its field for a correction. Start each entry without it.
    const auto scale = [&](const QString& factor) {
        s.key_section->set(std::nullopt);
        if (!open_field("animation.scale_time", scale_field)) return false;
        type_key_field(*scale_field, factor);
        return true;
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
    if (!open_field("animation.scale_time", scale_field)) return fail("open scale field");
    scale_field->setText("0.5");
    scale_field->setModified(true);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(scale_field, &escape);
    if (!scale_field->text().isEmpty() || !unchanged()) return fail("Escape");
    if (!scale("half") || !unchanged() || !s.key_section->problem().contains("0.01 to 10")) return fail("factor text");
    s.key_section->set(std::nullopt);
    auto* main_window = qobject_cast<QMainWindow*>(this->window());
    const auto reports = [&](const QString& reason, const QString& location) {
        return main_window && s.status->text().contains(reason) && s.status->text().endsWith(location) &&
            main_window->statusBar()->currentMessage() == s.status->text();
    };
    if (!scale("3") || !unchanged() ||
        !reports("outside the animation", "Torso : Translate Y · Source frame 24")) return fail("range rejection");
    if (scale_field->text() != "3") return fail("kept factor");
    if (!scale("2") || !unchanged() ||
        !reports("collide", "Torso : Translate Y · Frame 48")) return fail("collision rejection");
    qInfo("Native retiming rejection identifies the first channel and frame, preserving clip, dirty state and history");
    auto expected = *before;
    for (auto& track : std::get<AnimationDefinition>(expected.rig).tracks) track.keys[1].time = 24000;
    const auto selected = s.selected_keys;
    s.filter->setText("No matching animation channel");
    if (s.channels->count() != 0 || s.selected_keys != selected || !scale("0,5") ||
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
    const auto offset = [&](const QString& frames) {
        s.key_section->set(std::nullopt);
        if (!open_field("animation.offset_time", offset_field)) return false;
        type_key_field(*offset_field, frames);
        return true;
    };
    s.selected_keys = selected;
    const auto before_rejection = project.revision();
    if (!offset("-1") || project.revision() != before_rejection || project.object(s.id) != expected)
        return fail("negative offset before clip start");
    auto shifted = expected;
    for (auto& row : std::get<AnimationDefinition>(shifted.rig).tracks) {
        row.keys[0].time = 2000;
        row.keys[1].time = 26000;
    }
    if (!clean_roundtrip(expected, shifted, [&] { return offset("1"); })) return fail("offset and history");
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
    auto* property_menu = window()->findChild<QAction*>("dynamo.timeline.add_property_menu");
    if (!property_menu || !property_menu->isVisible() ||
        !qobject_cast<QMenu*>(property_menu->parent())) return fail("Add Property menu entry point");
    const auto open_picker = [&] {
        property_menu->trigger();
    };
    auto* picker = s.property_picker;
    auto* rows = picker->findChild<QTreeWidget*>("dynamo.timeline.property_choices");
    auto* search = picker->findChild<QLineEdit*>("dynamo.timeline.property_search");
    if (!rows || !search) return fail("Add Property list");
    const auto property_row = [&]() -> QTreeWidgetItem* {
        const auto label = " : " + QString::fromLatin1(animation_channel_info(property).label);
        for (int index = 0; index < rows->topLevelItemCount(); ++index)
            if (rows->topLevelItem(index)->text(0).endsWith(label)) return rows->topLevelItem(index);
        return nullptr;
    };
    const auto choose_property = [&](bool duplicate) {
        open_picker();
        if (QApplication::activeModalWidget() || picker->isHidden()) return false;
        auto* item = property_row();
        if (!item || item->flags().testFlag(Qt::ItemIsEnabled) == duplicate) return false;
        const auto screenshot = qEnvironmentVariable("DYNAMO_ADD_PROPERTY_SCREENSHOT");
        if (!duplicate && !screenshot.isEmpty() && !write_timeline_capture(screenshot, picker->grab().toImage()))
            return false;
        rows->itemClicked(item, 0);
        // The list stays open for the next property, and shows this one as added.
        return !picker->isHidden() && property_row() == item && item->text(1) == "Added" &&
            !item->flags().testFlag(Qt::ItemIsEnabled);
    };
    const auto press = [](QWidget* target, int key) {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &event);
    };
    if (!property_menu || !property_menu->isEnabled() ||
        property_menu->toolTip() != "Clip: Idle" || !property_menu->text().contains("Idle"))
        return fail("Add Property shows the exact writable clip before invocation");
    s.viewport.select_object({});
    s.panel.refresh();
    if (property_menu->isEnabled() ||
        !property_menu->toolTip().contains("Select an animatable object"))
        return fail("Add Property explains missing selection before invocation");
    s.viewport.select_object(target_object);
    s.panel.refresh();
    // Search narrows the list, Escape closes it, and neither changes the project.
    open_picker();
    search->setText("no such property");
    press(search, Qt::Key_Return);
    if (picker->isHidden() || rows->currentItem()) return fail("Add Property search without a match");
    search->setText(QString::fromLatin1(animation_channel_info(property).label));
    if (!rows->currentItem() || property_row()->isHidden()) return fail("Add Property search");
    press(search, Qt::Key_Escape);
    if (!picker->isHidden() || project.revision() != first_key_revision) return fail("Add Property Escape");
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
    if (property_menu->isEnabled() ||
        !property_menu->toolTip().contains("Pinned source") || !property_menu->text().contains("Pinned source"))
        return fail("Add Property explains the pin before invocation");
    open_picker();
    QCoreApplication::processEvents();
    if (!picker->isHidden() || project.revision() != pin_revision || project.object(source_id) != added_record ||
        project.history_usage().undo_entries != pin_history.undo_entries ||
        project.history_usage().redo_entries != pin_history.redo_entries ||
        !property_menu->toolTip().contains("Clip: Idle"))
        return fail("Add Property pinned write is rejected");
    qInfo("Native Add Property clip and blockers are visible before invocation");
    qInfo("Native Add Property first key, exact Undo/Redo, duplicate and external pin rejection verified");
    qInfo("Native Timeline box edge scaling, fractional reversal and atomic collision verified");
    qInfo("Native key offset, reversal, stepped cross-clip paste and exact history verified");
    qInfo("Native Dopesheet multi-channel scale, filtering, atomic rejection and history verified");
    return true;
}

bool AnimationPanel::exercise_timeline_header() {
    auto& s = *state_;
    auto& project = s.viewport.document();
    const auto fail = [&](int line) {
        qWarning() << "Timeline header failed at" << line << s.status->text() << s.playback.time();
        return false;
    };
    if (!s.data || s.data->tracks.size() < 2 || !s.snap) return fail(__LINE__);
    const auto original = *s.data;
    const auto clip = s.id;
    const auto mouse = [&](QEvent::Type type, QPointF at, Qt::KeyboardModifiers modifiers = {}) {
        QMouseEvent event(type, at, at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, modifiers);
        QCoreApplication::sendEvent(s.timeline, &event);
    };
    const auto click = [&](QPointF at, Qt::KeyboardModifiers modifiers = {}) {
        mouse(QEvent::MouseButtonPress, at, modifiers);
        mouse(QEvent::MouseButtonRelease, at, modifiers);
    };
    const auto frame = [&](double number) { return *animation_time(number, s.data->frames_per_second); };
    const auto undone = [&] { return s.actions.invoke("history.undo") && *s.data == original; };

    // The ruler lands on frames. Shift or turning Snap to Frames off keeps the exact position.
    click({s.timeline->x(frame(6.3)), 10});
    if (s.playback.time() != frame(6)) return fail(__LINE__);
    click({s.timeline->x(frame(6.4)), 10}, Qt::ShiftModifier);
    if (s.playback.time() == frame(6)) return fail(__LINE__);
    auto* mode_state = findChild<QToolButton*>("dynamo.timeline.mode_state");
    if (!mode_state || !mode_state->isHidden() || !s.actions.invoke("animation.snap") || mode_state->isHidden() ||
        mode_state->text() != "Snap Off") return fail(__LINE__);
    click({s.timeline->x(frame(9.4)), 10});
    if (s.playback.time() == frame(9) || !s.actions.invoke("animation.snap") || !mode_state->isHidden())
        return fail(__LINE__);
    if (!s.actions.invoke("animation.play_forward")) return fail(__LINE__);
    s.playback.seek(frame(7.4));
    if (!s.actions.invoke("animation.pause") || s.playback.time() != frame(7)) return fail(__LINE__);

    // Summary diamonds select and move every key on that frame as one step.
    const auto middle = original.tracks[0].keys[1].time;
    std::set<std::uint64_t> column;
    for (const auto& track : original.tracks)
        for (const auto& key : track.keys)
            if (key.time == middle) column.insert(key.id);
    const double summary_y = TimelineLayout::summary_center;
    const QPointF summary{s.timeline->x(middle), summary_y};
    if (column.size() < 2) return fail(__LINE__);
    click(summary);
    if (s.selected_keys != column || s.playback.time() != middle || *s.data != original) return fail(__LINE__);
    click(summary, input::primary_modifier());
    if (!s.selected_keys.empty()) return fail(__LINE__);
    const auto drag_group = [&](QPointF from, AnimationTick target, Qt::KeyboardModifiers modifiers = {}) {
        const QPointF to{s.timeline->x(target), from.y()};
        mouse(QEvent::MouseButtonPress, from, modifiers);
        mouse(QEvent::MouseMove, to, modifiers);
        mouse(QEvent::MouseButtonRelease, to, modifiers);
    };
    const auto column_at = [&](AnimationTick tick) {
        std::size_t moved = 0;
        for (const auto& track : s.data->tracks)
            for (const auto& key : track.keys) moved += column.contains(key.id) && key.time == tick;
        return moved == column.size();
    };
    const auto destination = middle - frame(4);
    auto history = project.history_usage().undo_entries;
    drag_group(summary, destination);
    if (!column_at(destination) || project.history_usage().undo_entries != history + 1 || !undone()) return fail(__LINE__);
    s.selected_keys.clear();
    drag_group(summary, destination, input::primary_modifier() | Qt::ShiftModifier);
    if (!column_at(middle) || s.selected_keys.size() != column.size() || s.selected_keys == column || !undone())
        return fail(__LINE__);
    const auto group = std::ranges::find_if(s.timeline->bone_keys, [&](const auto& row) { return row.keys.contains(middle); });
    if (group == s.timeline->bone_keys.end()) return fail(__LINE__);
    const QPointF bone{s.timeline->x(middle), double(TimelineLayout::header_height +
        group->row * TimelineLayout::row_height + TimelineLayout::row_height / 2)};
    s.selected_keys.clear();
    drag_group(bone, destination);
    if (*s.data == original || !undone()) return fail(__LINE__);
    mouse(QEvent::MouseButtonPress, summary);
    mouse(QEvent::MouseMove, {s.timeline->x(destination), summary_y});
    s.timeline->cancel_gesture();
    mouse(QEvent::MouseButtonRelease, {s.timeline->x(destination), summary_y});
    if (*s.data != original) return fail(__LINE__);

    // Hand tremor on a click never retimes a pose, and a toggle never drags or scrubs.
    s.selected_keys.clear();
    s.seek(0);
    mouse(QEvent::MouseButtonPress, summary);
    mouse(QEvent::MouseMove, summary + QPointF(2, 0));
    if (s.timeline->drag_delta != 0) return fail(__LINE__);
    mouse(QEvent::MouseButtonRelease, summary + QPointF(2, 0));
    drag_group(summary, 0, input::primary_modifier());
    if (*s.data != original || !s.selected_keys.empty() || s.playback.time() != middle) return fail(__LINE__);
    // Keys inside collapsed groups move with their pose. Filtered channels stay, and the row says so.
    s.collapsed.insert(s.data->rig);
    s.refresh_channels();
    if (!s.timeline->lanes.empty() || s.overview->text() != "All Keys") return fail(__LINE__);
    drag_group(summary, destination);
    if (!column_at(destination) || !undone()) return fail(__LINE__);
    s.collapsed.clear();
    s.filter->setText("Translate Y");
    if (s.overview->text() != "Filtered Keys" || s.timeline->summary_tracks.size() != 1) return fail(__LINE__);
    s.filter->clear();
    if (s.overview->text() != "All Keys") return fail(__LINE__);
    // Double-click also opens settings while a timing mode owns the drag.
    s.channels->setCurrentIndex(0);
    s.draw();
    for (const auto* timing : {"animation.timing_shift", "animation.timing_offset"}) {
        if (!s.actions.invoke(timing) || mode_state->isHidden()) return fail(__LINE__);
        const QPointF key{s.timeline->x(s.active_track()->keys.front().time), s.timeline->track_center()};
        mouse(QEvent::MouseButtonDblClick, key);
        mouse(QEvent::MouseButtonRelease, key);
        QCoreApplication::processEvents();
        auto* position = s.key_section->findChild<QLineEdit*>("animation.key.frame");
        if (QApplication::activeModalWidget() || !position->isVisible() || *s.data != original) return fail(__LINE__);
        type_key_field(*position, "5,5");
        s.timeline->setFocus(Qt::OtherFocusReason);
        if (s.active_track()->keys.front().time != animation_time(5.5, s.data->frames_per_second) ||
            !s.actions.invoke("history.undo") || *s.data != original || !s.actions.invoke(timing) || !mode_state->isHidden()) return fail(__LINE__);
    }
    // Playback that stops because of an edit also leaves the playhead on a frame.
    if (!s.actions.invoke("animation.play_forward")) return fail(__LINE__);
    s.playback.seek(frame(7.4));
    s.choose(clip);
    if (s.timer.isActive() || s.playback.time() != frame(7)) return fail(__LINE__);

    // Header fields accept both decimal marks and edit through one undo step.
    const auto enter = [&](std::size_t field, const QString& text) {
        auto* input = s.time_fields[field];
        input->setFocus();
        input->setText(text);
        input->setModified(true);
        QKeyEvent commit(QEvent::KeyPress, Qt::Key_Return, {});
        QApplication::sendEvent(input, &commit);
    };
    for (const auto* text : {"1.5", "1,5"}) {
        s.seek(0);
        enter(0, text);
        if (s.playback.time() != frame(1.5)) return fail(__LINE__);
    }
    if (QApplication::focusWidget() != s.timeline) return fail(__LINE__);
    history = project.history_usage().undo_entries;
    enter(3, "72");
    if (s.data->duration != frame(72) || project.history_usage().undo_entries != history + 1 || !undone())
        return fail(__LINE__);
    enter(4, "30");
    if (s.data->frames_per_second != 30 || !undone()) return fail(__LINE__);
    for (const auto& [field, text] : {std::pair{std::size_t{3}, "0"}, {std::size_t{3}, "word"}, {std::size_t{4}, "0"},
                                      {std::size_t{4}, "12.5"}, {std::size_t{0}, "99999"}}) {
        enter(field, text);
        const auto* bar = qobject_cast<QMainWindow*>(window())->statusBar();
        if (*s.data != original || s.time_fields[field]->text() == QLatin1String(text) ||
            !bar->currentMessage().startsWith("Enter a")) return fail(__LINE__);
        s.draw();
        QCoreApplication::processEvents();
        if (!bar->currentMessage().startsWith("Enter a")) return fail(__LINE__);
    }
    auto* length = s.time_fields[3];
    const auto shown_length = length->text();
    length->setFocus();
    length->setText("60");
    length->setModified(true);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, {});
    QApplication::sendEvent(length, &escape);
    s.timeline->setFocus();
    if (*s.data != original || length->text() != shown_length) return fail(__LINE__);
    // Return in the loop fields belongs to the field, not to the menu around it.
    QKeyEvent commit(QEvent::KeyPress, Qt::Key_Return, {});
    commit.ignore();
    QApplication::sendEvent(s.time_fields[1], &commit);
    if (!commit.isAccepted()) return fail(__LINE__);

    // A typed point is the decimal mark in number dialogs, also where the system uses a comma.
    QDoubleSpinBox spin(this);
    spin.setLocale(QLocale(QLocale::German, QLocale::Germany));
    spin.setRange(0, 100);
    spin.setProperty("dynamo.localInput", true);
    spin.selectAll();
    for (const auto& [code, text] : {std::pair{Qt::Key_1, "1"}, {Qt::Key_Period, "."}, {Qt::Key_5, "5"}}) {
        QKeyEvent typed(QEvent::KeyPress, code, {}, QString::fromLatin1(text));
        QCoreApplication::sendEvent(&spin, &typed);
    }
    if (spin.value() != 1.5) {
        qWarning() << "Decimal input" << spin.text() << spin.value();
        return fail(__LINE__);
    }

    // Pasted keys become the selection, also with keyboard focus in the channel list.
    s.selected_keys = column;
    s.copy_keys();
    s.seek(destination);
    s.draw();
    s.hierarchy->setFocus();
    QKeyEvent paste(QEvent::KeyPress, Qt::Key_V, input::primary_modifier(), "v");
    QCoreApplication::sendEvent(s.hierarchy, &paste);
    if (*s.data == original || s.selected_keys.size() != column.size() || s.selected_keys == column || !undone())
        return fail(__LINE__);

    // The header opens clips, and New works while a clip is selected.
    if (s.clip_picker->count() < 2 || s.clip_picker->currentIndex() != s.clips->currentIndex()) return fail(__LINE__);
    const int active = s.clip_picker->currentIndex();
    const int other = active == 0 ? 1 : 0;
    s.clip_picker->setCurrentIndex(other);
    s.clip_picker->activated(other);
    if (s.id == clip || s.id != s.ids[static_cast<std::size_t>(other)]) return fail(__LINE__);
    s.viewport.select_object(s.id);
    const auto rig = s.data->rig;
    const auto count = s.ids.size();
    // A new clip opens at once. Its name is asked in the panel, and an empty one is refused.
    if (!s.actions.invoke("animation.create") || QApplication::activeModalWidget() || s.ids.size() != count + 1 ||
        !s.data || s.data->rig != rig || !s.clip_picker->currentText().startsWith("Animation") || s.prompt->isHidden())
        return fail(__LINE__);
    auto* prompt_text = s.prompt->findChild<QLineEdit*>("dynamo.timeline.prompt.text");
    auto* prompt_note = s.prompt->findChild<QLabel*>("dynamo.timeline.prompt.note");
    if (!prompt_text || !prompt_note) return fail(__LINE__);
    type_key_field(*prompt_text, " ");
    if (s.prompt->isHidden() || prompt_note->text() != "Enter a name.") return fail(__LINE__);
    type_key_field(*prompt_text, "Wave");
    if (!s.prompt->isHidden() || s.clip_picker->currentText() != "Wave" || !s.actions.invoke("history.undo") ||
        s.ids.size() != count + 1 || !s.actions.invoke("history.undo") || s.ids.size() != count) return fail(__LINE__);
    // A copy opens with the keys of its source. Deleting a clip opens the one before it, and Undo brings it back.
    const auto copied = s.id;
    const auto source_name = project.object(copied)->name;
    const auto source_keys = *s.data;
    if (!s.actions.invoke("animation.duplicate_clip") || s.id == copied || !s.data || *s.data != source_keys ||
        s.ids.size() != count + 1 || project.object(s.id)->name == source_name || s.prompt->isHidden())
        return fail(__LINE__);
    type_key_field(*prompt_text, "Wave copy");
    if (project.object(s.id)->name != "Wave copy" || !s.actions.invoke("animation.rename_clip") || s.prompt->isHidden())
        return fail(__LINE__);
    type_key_field(*prompt_text, "Run");
    const auto removed = s.id;
    if (project.object(removed)->name != "Run" || !s.actions.invoke("animation.delete_clip") || project.object(removed) ||
        s.ids.size() != count || s.id != copied || !s.actions.invoke("history.undo") || !project.object(removed) || s.id != removed)
        return fail(__LINE__);
    for (int step = 0; step < 3; ++step)
        if (!s.actions.invoke("history.undo")) return fail(__LINE__);
    if (s.ids.size() != count || project.object(removed) || s.id != copied) return fail(__LINE__);
    // Escape drops the text, and a refused speed keeps the line open.
    const auto speed = s.playback_speed;
    if (!s.actions.invoke("animation.playback_speed") || s.prompt->isHidden()) return fail(__LINE__);
    type_key_field(*prompt_text, "9");
    if (s.prompt->isHidden() || s.playback_speed != speed) return fail(__LINE__);
    QKeyEvent drop(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(prompt_text, &drop);
    if (!s.prompt->isHidden() || s.playback_speed != speed) return fail(__LINE__);
    s.clips->setCurrentIndex(active);
    s.selected_keys.clear();
    s.seek(0);
    s.draw();
    if (s.id != clip || *s.data != original) return fail(__LINE__);

    // Rotation reads and edits in degrees everywhere, while keys keep radians.
    auto turned = original;
    const auto turned_track = std::ranges::find(turned.tracks, AnimationChannel::translation_x, &AnimationTrack::channel);
    if (turned_track == turned.tracks.end() || turned_track->keys.size() < 2) return fail(__LINE__);
    turned_track->channel = AnimationChannel::rotation;
    const double stored = std::numbers::pi / 7;
    for (auto& key : turned_track->keys) key.value = stored;
    turned_track->keys.back().value = -std::numbers::pi;
    const auto turning = turned_track->target;
    const auto first_key = turned_track->keys.front().id;
    const auto last_key = turned_track->keys.back().id;
    s.edit(UpdateRig{clip, turned});
    if (*s.data == original) return fail(__LINE__);
    const auto turned_data = *s.data;
    for (int i = 0; i < s.channels->count(); ++i) {
        s.channels->setCurrentIndex(i);
        if (s.active_track() && s.active_track()->target == turning &&
            s.active_track()->channel == AnimationChannel::rotation) break;
    }
    s.selected_keys = {last_key};
    s.draw();
    if (!s.key_details->toolTip().contains("Value -180°") ||
        !s.curve->accessibleDescription().contains("Value -180°") || s.curve->low > -179.9 || s.curve->high < 25.7 ||
        std::abs(s.curve->y(-std::numbers::pi) - s.curve->axis_y(-180)) > 1e-9 ||
        std::abs(s.curve->value(s.curve->axis_y(-90)) + std::numbers::pi / 2) > 1e-9) return fail(__LINE__);
    const auto edit_value = [&](const QString& shown, const QString& typed) {
        s.edit_keys();
        auto* field = s.key_section->findChild<QLineEdit*>("animation.key.value");
        if (!field->isVisible() || !field->text().startsWith(shown)) return false;
        if (typed.isEmpty()) type_key_field(*s.key_section->findChild<QLineEdit*>("animation.key.frame"), "1");
        else type_key_field(*field, typed);
        s.timeline->setFocus(Qt::OtherFocusReason);
        return s.key_section->problem().isEmpty();
    };
    const auto value_of = [&](std::uint64_t key) {
        return std::get<double>(std::ranges::find(s.active_track()->keys, key, &AnimationKey::id)->value);
    };
    if (!edit_value("-180", "90") || std::abs(value_of(last_key) - std::numbers::pi / 2) > 1e-12 ||
        !s.actions.invoke("history.undo") || *s.data != turned_data) return fail(__LINE__);
    // Moving a key without touching its value keeps the stored number exactly.
    s.selected_keys = {first_key};
    s.draw();
    if (!edit_value("25.714", {}) || value_of(first_key) != stored || *s.data == turned_data ||
        !s.actions.invoke("history.undo") || *s.data != turned_data) return fail(__LINE__);
    s.selected_keys.clear();
    if (!undone()) return fail(__LINE__);
    s.channels->setCurrentIndex(0);
    s.seek(0);
    s.draw();
    qInfo("Native Timeline frame snapping, group diamonds, header fields and clip switching verified");
    return true;
}

bool AnimationPanel::exercise_timeline_layout() {
    auto& s = *state_;
    const auto fail = [](int line) { qWarning() << "Timeline layout failed at" << line; return false; };
    if (!s.animating()) s.mode();
    if (!s.animating()) return fail(__LINE__);
    QSettings settings("DynaMo", "DynaMo");
    const auto saved_width = settings.value(TimelineLayout::channel_width_setting);
    const auto restore_settings = qScopeGuard([&] {
        if (saved_width.isValid()) settings.setValue(TimelineLayout::channel_width_setting, saved_width);
        else settings.remove(TimelineLayout::channel_width_setting);
    });
    const auto panel_minimum = widget()->minimumWidth();
    const auto panel_maximum = widget()->maximumWidth();
    auto* view_tabs = findChild<QTabBar*>("dynamo.timeline.views");
    if (!view_tabs || !view_tabs->isVisible() || view_tabs->count() != 2 ||
        view_tabs->tabText(0) != "Graph" || view_tabs->tabText(1) != "Dopesheet")
        return fail(__LINE__);
    if (AnimationCanvas::grid_interval(10, 120, 20) != 2 ||
        AnimationCanvas::grid_interval(10, 80, 20) != 2.5 ||
        AnimationCanvas::grid_interval(2000, 100, 20) != 500) return fail(__LINE__);
    if (s.curve->axis_y(s.curve->high) < s.curve->ruler_height() + 8 ||
        std::abs(s.curve->value(s.curve->y(0.75)) - 0.75) > 1e-8) return fail(__LINE__);
    if (!s.active_track() || s.curve->active_channel.isEmpty() ||
        s.curve->active_channel != s.channels->currentText()) return fail(__LINE__);
    if (qEnvironmentVariableIsSet("DYNAMO_TIMELINE_KEYBOARD")) {
        const auto revision = s.viewport.document().revision();
        const auto clip = s.id;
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
        for (const int width : {480, 1200}) {
            widget()->setFixedWidth(width);
            s.seek(0);
            s.draw();
            QCoreApplication::processEvents();
            s.timeline->window()->activateWindow();
            QCoreApplication::processEvents();
            view_tabs->setFocus(Qt::TabFocusReason);
            const auto on_sheet = [&] { return QApplication::focusWidget() == s.timeline; };
            const auto on_curve = [&] { return QApplication::focusWidget() == s.curve; };
            if (!send_key(Qt::Key_Left) || view_tabs->currentIndex() != 0 || !view_tabs->hasFocus() ||
                !send_key(Qt::Key_Tab) || !on_curve() || !s.curve->show_keyboard_focus) return fail(__LINE__);
            view_tabs->setFocus(Qt::TabFocusReason);
            if (!send_key(Qt::Key_Right) || view_tabs->currentIndex() != 1 || !view_tabs->hasFocus() ||
                !send_key(Qt::Key_Tab) || !on_sheet() || !s.timeline->show_keyboard_focus) return fail(__LINE__);
            if (!send_key(Qt::Key_D, Qt::AltModifier) || !on_sheet()) return fail(__LINE__);
            view_tabs->setFocus(Qt::TabFocusReason);
            s.selected_keys.clear();
            if (!tab_to(s.timeline)) return fail(__LINE__);
            if (!send_key(Qt::Key_A, input::primary_modifier()) || s.selected_keys.empty()) return fail(__LINE__);
            if (!send_key(Qt::Key_R) || s.playback.time() != animation_time(1, s.data->frames_per_second))
                return fail(__LINE__);
            if (!send_key(Qt::Key_G, Qt::AltModifier) || !on_curve()) return fail(__LINE__);
            view_tabs->setFocus(Qt::TabFocusReason);
            s.selected_keys.clear();
            if (!tab_to(s.curve) || !send_key(Qt::Key_A, input::primary_modifier()) ||
                s.selected_keys.empty() || !send_key(Qt::Key_R) ||
                s.playback.time() != animation_time(2, s.data->frames_per_second) ||
                !send_key(Qt::Key_D, Qt::AltModifier) || !on_sheet()) return fail(__LINE__);
        }
        if (s.id != clip || s.viewport.document().revision() != revision) return fail(__LINE__);
        auto& project = s.viewport.document();
        const auto original = project.object(clip);
        const auto& row = s.data->tracks.front();
        if (row.keys.size() < 2) return fail(__LINE__);
        s.selected_keys = {row.keys.front().id};
        s.timeline->selection_changed();
        if (!s.key_details->isVisible() || !s.timeline->accessibleDescription().contains("Key frame") ||
            !s.curve->accessibleDescription().contains("Value")) return fail(__LINE__);
        const auto object_count = s.viewport.selected_objects().size();
        const auto objects = object_count == 1 ? QStringLiteral("1 object selected")
            : QStringLiteral("%1 objects selected").arg(static_cast<qulonglong>(object_count));
        if (!s.viewport.status().contains(objects)) return fail(__LINE__);
        const auto label = QString::fromLatin1(animation_channel_info(row.channel).label);
        const auto taken = QString::number(double(row.keys[1].time) * s.data->frames_per_second / animation_ticks_per_second);
        s.key_details->setFocus(Qt::TabFocusReason);
        if (!send_key(Qt::Key_Space)) return fail(__LINE__);
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, {});
        QApplication::sendEvent(s.key_details, &release);
        auto* context = s.key_section->findChild<QLabel*>("animation.key.context");
        auto* frame = s.key_section->findChild<QLineEdit*>("animation.key.frame");
        auto* value = s.key_section->findChild<QLineEdit*>("animation.key.value");
        auto* mode = s.key_section->findChild<QComboBox*>("animation.interpolation.mode");
        auto* first = s.key_section->findChild<QDoubleSpinBox*>("animation.interpolation.handle.0");
        if (QApplication::activeModalWidget() || !context->isVisible() || !context->text().endsWith(" / " + label) ||
            !value->hasFocus()) return fail(__LINE__);
        const auto key_revision = project.revision();
        // A used frame, a wrong number and Escape change nothing.
        type_key_field(*frame, taken);
        if (!s.key_section->problem().contains("already has a key")) return fail(__LINE__);
        const auto shown_frame = [&] { return s.key_view()->frame.value(); };
        if (!send_key(Qt::Key_Escape) || frame->text() != shown_frame() || !s.key_section->problem().isEmpty()) return fail(__LINE__);
        type_key_field(*value, "1..2");
        if (!s.key_section->problem().contains("Enter a number") || project.revision() != key_revision) return fail(__LINE__);
        value->setText(s.key_view()->value.value());
        // Tab goes through every field and back, also over the list.
        mode->setCurrentIndex(static_cast<int>(Interpolation::bezier));
        mode->activated(static_cast<int>(Interpolation::bezier));
        if (!first->isVisible()) return fail(__LINE__);
        frame->setFocus(Qt::TabFocusReason);
        if (!send_key(Qt::Key_Tab) || !value->hasFocus() || !send_key(Qt::Key_Tab) || !mode->hasFocus() ||
            !send_key(Qt::Key_Tab) || !first->hasFocus() || !send_key(Qt::Key_Backtab, Qt::ShiftModifier) ||
            !mode->hasFocus() || !send_key(Qt::Key_Backtab, Qt::ShiftModifier) || !value->hasFocus()) {
            qWarning() << "Key section focus path interrupted at" << QApplication::focusWidget();
            return fail(__LINE__);
        }
        type_key_field(*frame, "1");
        type_key_field(*value, "3.25");
        const auto& edited = s.data->tracks.front().keys.front();
        if (edited.time != animation_time(1, s.data->frames_per_second) || std::get<double>(edited.value) != 3.25)
            return fail(__LINE__);
        s.timeline->setFocus(Qt::OtherFocusReason);
        // Each change is one undo step.
        for (auto steps = project.revision() - key_revision; steps > 0; --steps)
            if (!s.actions.invoke("history.undo")) return fail(__LINE__);
        if (project.object(clip) != original) return fail(__LINE__);
        const int fps = s.data->frames_per_second == 30 ? 24 : 30;
        if (!s.actions.invoke("animation.frame_rate") || QApplication::activeModalWidget()) return fail(__LINE__);
        // The header shows the rate when it has room for it.
        type_key_field(s.prompt->isHidden() ? static_cast<QLineEdit&>(*s.time_fields[4])
                                            : *s.prompt->findChild<QLineEdit*>("dynamo.timeline.prompt.text"),
                       QString::number(fps));
        if (!s.data ||
            s.data->frames_per_second != static_cast<unsigned>(fps)) return fail(__LINE__);
        const auto changed = project.object(clip);
        if (changed == original || !project.undo() || project.object(clip) != original ||
            !project.redo() || project.object(clip) != changed) return fail(__LINE__);
        qInfo("Native Timeline frame rate edit, undo and redo verified");
        qInfo("Native Timeline keyboard focus and view shortcuts verified");
        return true;
    }
    const auto golden_dir = qEnvironmentVariable("DYNAMO_TIMELINE_GOLDEN_DIR");
    if (!golden_dir.isEmpty()) {
        const bool update = qEnvironmentVariableIsSet("DYNAMO_UPDATE_TIMELINE_GOLDENS");
        const QDir directory(golden_dir);
        if (!directory.exists()) return fail(__LINE__);
        constexpr int height = 260;
        widget()->setFixedHeight(height);
        auto* split = static_cast<TimelineSplit*>(s.dope_scroll->widget());
        for (const auto width : {480, 850, 1200, 1600}) {
            widget()->setFixedWidth(width);
            QCoreApplication::processEvents();
            constexpr int left = TimelineLayout::channel_default_width;
            split->setSizes({left, width - left - split->handleWidth()});
            QCoreApplication::processEvents();
            const auto* bar = static_cast<TimelineTransport*>(findChild<QWidget*>("dynamo.timeline.transport"));
            if (!bar || bar->more->isVisible() || !bar->gaps.front()->isVisible() ||
                bar->gaps.front()->width() < 7 || bar->gaps.back()->width() < 7 ||
                bar->controls.back()->geometry().right() >= bar->width()) return fail(__LINE__);
            if (s.timeline->event_row < 0 || s.timeline->header_height() +
                (s.timeline->event_row + 1) * TimelineLayout::row_height > s.dope_scroll->viewport()->height())
                return fail(__LINE__);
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
    auto* views = view_tabs;
    auto* transport = findChild<QWidget*>("dynamo.timeline.transport");
    auto* zoom = findChild<QSlider*>("dynamo.timeline.zoom");
    auto* time_scroll = findChild<QScrollBar*>("dynamo.timeline.time_scroll");
    auto* split = static_cast<TimelineSplit*>(s.dope_scroll->widget());
    if (!toolbar || !views || !transport || !zoom || !time_scroll || !split ||
        views->tabText(0) != "Graph" || views->tabText(1) != "Dopesheet" ||
        views->mapToGlobal(QPoint()).y() <= s.timeline->mapToGlobal(QPoint()).y() ||
        toolbar->mapToGlobal(QPoint()).y() >= transport->mapToGlobal(QPoint()).y() ||
        zoom->mapToGlobal(QPoint()).y() <= s.timeline->mapToGlobal(QPoint()).y())
        return fail(__LINE__);
    if (split->sizes().front() < TimelineLayout::channel_min_width || s.timeline->summary_keys().empty() ||
        !split->widget(0)->isAncestorOf(transport) ||
        transport->mapToGlobal(QPoint()).y() != s.timeline->mapToGlobal(QPoint()).y() ||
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
    widget()->setFixedWidth(TimelineLayout::normal_smoke_width);
    QCoreApplication::processEvents();
    if (!toolbar->findChild<QToolButton*>("dynamo.timeline.overflow")->isHidden())
        return fail(__LINE__);
    widget()->setFixedWidth(TimelineLayout::wide_smoke_width);
    QCoreApplication::processEvents();
    const auto header_shows = [&](std::initializer_list<std::size_t> groups) {
        return std::ranges::all_of(groups, [&](auto group) { return toolbar->group_visible(group); });
    };
    if (toolbar->width() <= TimelineLayout::wide_smoke_width / 2 ||
        !header_shows({TimelineLayout::clip_group, TimelineLayout::frame_group, TimelineLayout::settings_group}))
        return fail(__LINE__);
    drag_divider(-split->width());
    QCoreApplication::processEvents();
    auto* playback = static_cast<TimelineTransport*>(transport);
    if (playback->gaps.size() != 2 || playback->gaps.front()->isVisible()) return fail(__LINE__);
    if (!playback->more->isVisible() || !findChild<QToolButton*>("dynamo.play")->isVisible() ||
        playback->more->geometry().right() >= playback->width()) return fail(__LINE__);
    if (split->sizes().front() != TimelineLayout::channel_min_width ||
        settings.value(TimelineLayout::channel_width_setting).toInt() != TimelineLayout::channel_min_width)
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
    if (dragged_width <= TimelineLayout::channel_min_width ||
        settings.value(TimelineLayout::channel_width_setting).toInt() != dragged_width)
        return fail(__LINE__);
    widget()->setFixedWidth(TimelineLayout::max_smoke_width);
    QCoreApplication::processEvents();
    if (split->sizes().front() != dragged_width || !header_shows({TimelineLayout::clip_group, TimelineLayout::settings_group}))
        return fail(__LINE__);
    widget()->setFixedWidth(TimelineLayout::narrow_smoke_width);
    QCoreApplication::processEvents();
    auto* overflow = toolbar->findChild<QToolButton*>("dynamo.timeline.overflow");
    if (!overflow || !overflow->isVisible() || !toolbar->rect().contains(overflow->geometry()) ||
        header_shows({TimelineLayout::settings_group}) || !header_shows({TimelineLayout::frame_group}))
        return fail(__LINE__);
    // Every footer control stays inside the narrow panel.
    auto* footer = findChild<QWidget*>("dynamo.timeline.footer");
    auto* options = findChild<QToolButton*>("dynamo.timeline.panel_menu");
    if (!footer || !options || footer->width() != TimelineLayout::narrow_smoke_width) return fail(__LINE__);
    for (auto* control : footer->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        if (control->isVisible() && !footer->rect().contains(control->geometry())) {
            qWarning() << "Footer control is clipped" << control << control->geometry();
            return fail(__LINE__);
        }
    const auto overflow_actions = overflow->menu()->actions();
    const auto present = [&](const QString& label) {
        return std::ranges::any_of(overflow_actions, [&](auto* action) { return action->text() == label; });
    };
    if (!present("Length") || !present("FPS") || present("Frame")) return fail(__LINE__);
    for (const auto* id : {"animation.repeat", "animation.playback_speed", "animation.snap", "animation.lock_channels",
                           "animation.sync_time_views", "animation.timing_shift", "animation.timing_offset",
                           "animation.timing_adjust", "animation.copy_keys", "animation.cut_keys", "animation.paste_keys",
                           "animation.delete_keys", "animation.curve", "animation.key_visibility",
                           "animation.key_display_options", "animation.key_shown", "animation.refresh_tracks",
                           "animation.select_channel_target", "animation.expand_all", "animation.collapse_all",
                           "animation.duration", "animation.frame_rate", "animation.transition", "animation.audio_offset"})
        if (!ui::find_menu_action(*options->menu(), id)) {
            qWarning() << "Options is missing" << id;
            return fail(__LINE__);
        }
    const auto zero_x = static_cast<int>(s.timeline->x(0));
    const auto summary_y = TimelineLayout::summary_center;
    QImage frame(s.timeline->size(), QImage::Format_ARGB32_Premultiplied);
    s.timeline->render(&frame);
    if (frame.pixelColor(2, qRound(s.timeline->track_center())) != AnimationCanvas::channel_background())
        return fail(__LINE__);
    const QColor summary_color(134, 219, 220);
    if (frame.pixelColor(zero_x - 2, summary_y) != summary_color ||
        frame.pixelColor(zero_x + 2, summary_y) != summary_color)
        return fail(__LINE__);
    if (s.timeline->markers.empty()) return fail(__LINE__);
    const auto saved_time = s.timeline->playhead;
    s.timeline->playhead = s.timeline->markers.front().time;
    s.timeline->render(&frame);
    const int marker_x = qRound(s.timeline->x(s.timeline->playhead));
    s.timeline->playhead = saved_time;
    if (frame.pixelColor(marker_x, 15) != QColor(110, 228, 190) ||
        frame.pixelColor(marker_x, 24) != QColor(201, 163, 255) ||
        frame.pixelColor(marker_x + 5, 21) != QColor(201, 163, 255) ||
        frame.pixelColor(marker_x - 2, 21) == QColor(201, 163, 255)) return fail(__LINE__);
    const auto frame_positions = [](AnimationCanvas* canvas) {
        const int origin = canvas->mapToGlobal(QPoint()).x();
        return std::array{origin + canvas->x(0), origin + canvas->x(canvas->duration / 2),
                          origin + canvas->x(canvas->duration)};
    };
    const auto sheet_positions = frame_positions(s.timeline);
    const auto revision = s.viewport.document().revision();
    zoom->setValue(zoom->maximum() / 2);
    if (s.timeline->zoom <= 1 || time_scroll->maximum() <= 0) return fail(__LINE__);
    time_scroll->setValue(time_scroll->maximum());
    if (s.timeline->offset <= 0) return fail(__LINE__);
    views->setCurrentIndex(0);
    if (!s.graph_page->isAncestorOf(transport) || zoom->value() != 0) return fail(__LINE__);
    QCoreApplication::processEvents();
    if (frame_positions(s.curve) != sheet_positions) {
        qWarning() << "Timeline geometry" << sheet_positions.front() << sheet_positions.back()
                   << frame_positions(s.curve).front() << frame_positions(s.curve).back();
        return fail(__LINE__);
    }
    const auto metrics = s.hierarchy->fontMetrics();
    const auto path = QStringLiteral("Beacon / Root / Torso / Translate Y");
    for (const auto& expected : {path, QStringLiteral("… / Torso / Translate Y"), QStringLiteral("… / Translate Y"),
                                 QStringLiteral("Translate Y"), QStringLiteral("…")})
        if (graph_path_label(path, metrics, metrics.horizontalAdvance(expected)) != expected) return fail(__LINE__);
    auto* accessible = QAccessible::queryAccessibleInterface(s.hierarchy);
    auto* table = accessible ? accessible->tableInterface() : nullptr;
    if (!table || !s.graph_channels || s.timeline->event_row >= 0 ||
        table->rowCount() != s.channels->count() || table->rowCount() != 2) return fail(__LINE__);
    for (int row = 0; row < table->rowCount(); ++row) {
        auto* cell = table->cellAt(row, 0);
        const auto* item = s.hierarchy->topLevelItem(row);
        if (item && item->text(0) == s.curve->active_channel &&
            item->background(0).color() != AnimationCanvas::channel_background()) return fail(__LINE__);
        if (!cell || !item || item->toolTip(0) != item->text(0) ||
            cell->text(QAccessible::Name) != item->text(0) ||
            cell->state().invisible || !s.hierarchy->viewport()->rect().contains(s.hierarchy->visualItemRect(item)))
            return fail(__LINE__);
    }
    QImage graph_image(s.curve->size(), QImage::Format_RGB32);
    s.curve->render(&graph_image);
    int baseline_pixels = 0;
    for (int x = s.curve->gutter(); x < graph_image.width(); ++x)
        if (graph_image.pixelColor(x, qRound(s.curve->y(0))) == QColor(126, 151, 176)) ++baseline_pixels;
    if (baseline_pixels < 10) return fail(__LINE__);
    views->setCurrentIndex(1);
    if (s.graph_channels || s.timeline->event_row < 0 || s.hierarchy->topLevelItemCount() < 2)
        return fail(__LINE__);
    if (!split->isAncestorOf(transport) || time_scroll->value() == 0 ||
        s.viewport.document().revision() != revision)
        return fail(__LINE__);
    zoom->setValue(0);
    widget()->setFixedWidth(TimelineLayout::normal_smoke_width);
    QCoreApplication::processEvents();
    if (!s.timeline->accessibleDescription().startsWith("Dopesheet.")) return fail(__LINE__);
    for (auto* field : s.time_fields) {
        const auto* box = field->parentWidget();
        if (field->isVisible() && box->width() != box->sizeHint().width()) return fail(__LINE__);
        if (const auto* label = box->findChild<QLabel*>())
            if (label->buddy() != field || field->x() - label->geometry().right() - 1 != 4)
                return fail(__LINE__);
    }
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
    change_field(2, "10,25");
    if (!s.data->loop || s.data->loop->first != animation_time(2.5, s.data->frames_per_second) ||
        s.data->loop->second != animation_time(10.25, s.data->frames_per_second))
        return fail(__LINE__);
    change_field(1, "");
    auto* end_field = s.time_fields[2];
    QMouseEvent reset_end(QEvent::MouseButtonDblClick, QPointF(5, 5), QPointF(5, 5), Qt::LeftButton,
                          Qt::LeftButton, {});
    QApplication::sendEvent(end_field, &reset_end);
    if (s.data->loop || !s.overview->isEnabled() || !s.overview->toolTip().contains("Idle"))
        return fail(__LINE__);
    s.overview->click();
    if (s.viewport.selected_object() != s.id) return fail(__LINE__);

    const auto initial_clip = *s.data;
    if (initial_clip.events.empty() || s.timeline->event_row < 0) return fail(__LINE__);
    const auto marker = initial_clip.events.front();
    const auto y = TimelineLayout::header_height +
        s.timeline->event_row * TimelineLayout::row_height + TimelineLayout::row_height / 2.0;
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
    // Expanding or collapsing a row rebuilds the list, so the row is looked up again each time.
    const auto expand_root = [&](bool expanded) {
        for (auto* row = s.hierarchy->topLevelItem(0); row; row = s.hierarchy->itemBelow(row)) {
            if (row->data(0, Qt::UserRole).toULongLong() != root.scope ||
                row->data(0, Qt::UserRole + 1).toULongLong() != root.sequence) continue;
            row->setExpanded(expanded);
            QCoreApplication::processEvents();
            return true;
        }
        return false;
    };
    if (!expand_root(false)) return fail(__LINE__);
    if (root_ticks() != std::vector<AnimationTick>{0, single, 48000, 96000}) return fail(__LINE__);
    if (!expand_root(true)) return fail(__LINE__);
    // Last, because pasted keys advance the clip's identity counter even after Undo.
    if (!s.actions.invoke("history.undo") || !exercise_timeline_header()) return fail(__LINE__);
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
    if (!s.actions.invoke("animation.curve") || QApplication::activeModalWidget()) return failed(__LINE__);
    auto* key_mode = s.key_section->findChild<QComboBox*>("animation.interpolation.mode");
    std::array<QDoubleSpinBox*, 4> handle_fields{};
    for (std::size_t index = 0; index < handle_fields.size(); ++index)
        handle_fields[index] = s.key_section->findChild<QDoubleSpinBox*>(QStringLiteral("animation.interpolation.handle.%1").arg(index));
    if (!key_mode->isVisible() || s.key_section->findChild<QLineEdit*>("animation.key.frame")->isVisible() ||
        !handle_fields[0]->accessibleDescription().contains("elapsed time") ||
        !handle_fields[1]->toolTip().contains("value change")) return failed(__LINE__);
    key_mode->activated(static_cast<int>(Interpolation::bezier));
    const auto set_handle = [&](std::size_t index, double number) {
        handle_fields[index]->setValue(number);
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(handle_fields[index], &press);
    };
    set_handle(2, values[2]);
    // The first handle cannot pass the second one.
    const auto before_invalid = s.viewport.document().revision();
    set_handle(0, 1);
    if (!s.key_section->problem().contains("must not exceed") || s.viewport.document().revision() != before_invalid ||
        handle_fields[0]->value() > values[2]) return failed(__LINE__);
    for (const std::size_t index : {0u, 1u, 3u}) set_handle(index, values[index]);
    const auto batch_steps = s.viewport.document().revision() - batch_revision;
    if (s.viewport.document().object(s.id) != expected || !batch_steps || batch_steps > 5 ||
        s.viewport.document().history_usage().undo_entries != batch_history.undo_entries + batch_steps)
        return failed(__LINE__);
    for (const auto& [command, state] : {std::pair{"history.undo", batch_before},
                                         {"history.redo", std::optional{expected}}, {"history.undo", batch_before}}) {
        for (auto step = batch_steps; step > 0; --step)
            if (!s.actions.invoke(command)) return failed(__LINE__);
        if (s.viewport.document().object(s.id) != state) return failed(__LINE__);
    }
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
    const auto copied_clip = *s.data;
    gesture(QEvent::MouseButtonDblClick, 4000, Qt::LeftButton, Qt::LeftButton, {});
    gesture(QEvent::MouseButtonRelease, 4000, Qt::LeftButton, {}, {});
    // The fields get the focus from a queued call after the release.
    QCoreApplication::processEvents();
    const bool settings_opened = !QApplication::activeModalWidget() &&
        s.key_section->findChild<QLineEdit*>("animation.key.frame")->isVisible() &&
        s.key_section->isAncestorOf(QApplication::focusWidget());
    s.timeline->setFocus(Qt::OtherFocusReason);
    if (!settings_opened || *s.data != copied_clip || s.selected_keys.size() != 1 ||
        !s.actions.invoke("history.undo") || *s.data != original_clip)
        return failed(__LINE__);
    // A drag that starts with the second press moves the key and opens nothing.
    gesture(QEvent::MouseButtonDblClick, first_key.time, Qt::LeftButton, Qt::LeftButton, {});
    gesture(QEvent::MouseMove, 4000, Qt::NoButton, Qt::LeftButton, {});
    gesture(QEvent::MouseButtonRelease, 4000, Qt::LeftButton, {}, {});
    if (std::ranges::find(s.active_track()->keys, first_key.id, &AnimationKey::id)->time != 4000 ||
        QApplication::activeModalWidget() || !s.actions.invoke("history.undo") || *s.data != original_clip)
        return failed(__LINE__);
    s.selected_keys.clear();
    s.seek(0);
    s.draw();
    qInfo("Native Timeline row and clip selection, copy drag and double-click settings verified");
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
    if (s.active_track()->keys.front().handles != smooth_handles(*s.active_track(), 0)) return failed(__LINE__);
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
            if (bounds.height() != TimelineLayout::row_height ||
                lane.track != &s.data->tracks[static_cast<std::size_t>(item->data(0, Qt::UserRole + 2).toInt())] ||
                center != s.timeline->mapToGlobal(QPoint(0, s.timeline->lane_center(index))).y())
                return false;
            ++index;
        }
        return index == s.timeline->lanes.size();
    };
    const auto original_height = s.timeline->minimumHeight();
    s.timeline->setMinimumHeight(std::max(original_height, s.dope_scroll->viewport()->height() + 69));
    // The scroll range follows one layout pass after the new height.
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    auto* scroll = s.dope_scroll->verticalScrollBar();
    const auto scroll_end = scroll->maximum();
    const auto origin = s.timeline->mapToGlobal(QPoint()).y();
    if (scroll_end < TimelineLayout::row_height || !aligned_rows())
        return failed(__LINE__);
    scroll->setValue(TimelineLayout::row_height);
    if (s.timeline->mapToGlobal(QPoint()).y() != origin - TimelineLayout::row_height || !aligned_rows())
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
    s.paste_keys(); // The same keys are already there, so nothing is written.
    if (s.viewport.document().revision() != phase + 1)
        return failed(__LINE__);
    s.playback.seek(destination * 3);
    s.paste_keys();
    if (s.viewport.document().revision() != phase + 2)
        return failed(__LINE__);
    // A paste onto occupied frames replaces those keys and keeps their identity.
    const auto occupied = *s.data;
    const auto copied = std::exchange(s.clipboard.front().value->value, 7.5);
    s.playback.seek(destination * 3);
    s.paste_keys();
    const auto& replaced = s.data->tracks[0].keys;
    const auto& previous = occupied.tracks[0].keys;
    if (s.viewport.document().revision() != phase + 3 || replaced.size() != previous.size() ||
        !std::ranges::equal(replaced, previous, {}, &AnimationKey::id, &AnimationKey::id) ||
        !s.status->text().contains("replaced") || !s.viewport.document().undo()) return failed(__LINE__);
    s.clipboard.front().value->value = copied;
    refresh();
    if (*s.data != occupied) return failed(__LINE__);
    s.playback.seek(destination * 3);
    s.paste_keys();
    const auto deleting = s.viewport.document().revision();
    s.delete_keys();
    if (s.viewport.document().revision() != deleting + 1 || !s.viewport.document().undo())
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
    auto* section = s.event_section.data();
    auto* name = section->findChild<QLineEdit*>("animation.event.name");
    auto* frame = section->findChild<QLineEdit*>("animation.event.frame");
    auto* value = section->findChild<QLineEdit*>("animation.event.value");
    auto* type = section->findChild<QComboBox*>("animation.event.type");
    auto* flag = section->findChild<QComboBox*>("animation.event.flag");
    auto* choice = section->findChild<QComboBox*>("animation.event.choice");
    auto* remove = section->findChild<QToolButton*>("animation.event.remove");
    if (!name || !frame || !value || !type || !flag || !choice || !remove) return fail(__LINE__);
    const auto pick = [](QComboBox& box, int index) {
        box.setCurrentIndex(index);
        box.activated(index);
    };
    const auto add = [&](AnimationTick at) {
        s.seek(at);
        s.draw();
        return s.actions.invoke("animation.events") && !QApplication::activeModalWidget() && !section->isHidden();
    };

    auto expected = read();
    if (!expected.events.empty() || !section->isHidden()) return fail(__LINE__);
    const auto revision = project.revision();
    const auto history = project.history_usage();
    // A new event stands at the playhead, and its name is ready for typing.
    if (!add(24000) || project.revision() != revision + 1 || name->text() != "Event" || frame->text() != "12" ||
        name->selectedText() != "Event" || !choice->isHidden() || !value->isHidden() || !flag->isHidden()) return fail(__LINE__);
    type_key_field(*name, "Flag");
    pick(*type, 1);
    if (flag->isHidden() || !value->isHidden()) return fail(__LINE__);
    pick(*flag, 1);
    // Refused text changes nothing. Escape brings the old text back.
    const auto refused = project.revision();
    type_key_field(*name, "  ");
    if (!section->problem().contains("Enter a name") || project.revision() != refused) return fail(__LINE__);
    type_key_field(*frame, "25");
    if (!section->problem().contains("within the clip") || project.revision() != refused) return fail(__LINE__);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    frame->setModified(true);
    QCoreApplication::sendEvent(frame, &escape);
    if (frame->text() != "12" || name->text() != "Flag" || !section->problem().isEmpty()) return fail(__LINE__);
    if (!add(24000)) return fail(__LINE__);
    type_key_field(*name, "Amount");
    pick(*type, 2);
    type_key_field(*value, "a lot");
    if (!section->problem().contains("Enter a number") || value->isHidden()) return fail(__LINE__);
    type_key_field(*value, "2,5");
    // The number stays when it becomes text, and comes back.
    pick(*type, 3);
    if (value->text() != "2.5") return fail(__LINE__);
    pick(*type, 2);
    if (!add(48000)) return fail(__LINE__);
    type_key_field(*name, "End");
    pick(*type, 3);
    type_key_field(*value, "done");
    if (!add(24000)) return fail(__LINE__);
    type_key_field(*name, "Start");
    type_key_field(*frame, "0");
    expected.events = {{4, 0, "Start", {}}, {1, 24000, "Flag", true},
                       {2, 24000, "Amount", 2.5}, {3, 48000, "End", std::string("done")}};
    expected.last_identity = 4;
    if (read() != expected || project.revision() != revision + 17 ||
        project.history_usage().undo_entries != history.undo_entries + 17) return fail(__LINE__);
    // The list reaches events that share a frame, and choosing one changes nothing.
    const auto events_revision = project.revision();
    if (choice->isHidden() || choice->count() != 4 || choice->itemText(2) != "Amount · frame 12") return fail(__LINE__);
    pick(*choice, 2);
    if (s.timeline->selected_event != 2 || name->text() != "Amount" || project.revision() != events_revision) return fail(__LINE__);
    type_key_field(*name, "Amount");
    if (project.revision() != events_revision) return fail(__LINE__);
    type_key_field(*frame, "6");
    auto edited = expected;
    edited.events[2].time = 12000;
    std::swap(edited.events[1], edited.events[2]);
    if (read() != edited || project.revision() != events_revision + 1 || name->text() != "Amount" ||
        !s.actions.invoke("history.undo") || read() != expected || frame->text() != "12" ||
        !s.actions.invoke("history.redo") || read() != edited ||
        !s.actions.invoke("history.undo") || read() != expected) return fail(__LINE__);
    remove->click();
    auto removed = expected;
    removed.events.erase(removed.events.begin() + 2);
    if (read() != removed || !section->isHidden() || !s.actions.invoke("history.undo") || read() != expected)
        return fail(__LINE__);
    // A selected key replaces the event in the Inspector.
    s.select_event(1);
    if (section->isHidden() || !s.key_section->isHidden()) return fail(__LINE__);
    s.timeline->selected_event.reset();
    s.timeline->selection_changed();
    if (!section->isHidden()) return fail(__LINE__);

    s.timeline->zoom = 1;
    s.timeline->offset = 0;
    s.draw();
    QImage timeline(s.timeline->size(), QImage::Format_ARGB32_Premultiplied);
    if (timeline.isNull()) return fail(__LINE__);
    s.timeline->render(&timeline);
    const auto marker_x = static_cast<int>(std::lround(s.timeline->x(24000)));
    if (timeline.pixelColor(marker_x, 21) != QColor(201, 163, 255)) return fail(__LINE__);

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
        sheet->resize(870, TimelineLayout::ruler_height + static_cast<int>(rows.size()) * TimelineLayout::row_height);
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
