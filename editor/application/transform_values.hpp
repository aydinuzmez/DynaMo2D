#pragma once

#include <QWidget>
#include <array>
#include <cstddef>
#include <functional>
#include <span>
#include <vector>

class QLabel;
class QToolButton;

namespace foundation {

/// Transform values that the tool strip can show, in Inspector order.
enum class TransformField : std::size_t { x, y, rotation, scale_x, scale_y, shear };
inline constexpr std::size_t transform_field_count = 6;

/// One transform value of the selection, as the Inspector shows it. TransformState::world changes X and Y.
struct TransformValue {
    enum class Keys { none, some, all };
    double value = 0;
    bool enabled = false;
    bool mixed = false;
    Keys keys = Keys::none;
    bool operator==(const TransformValue&) const = default;
};

struct TransformState {
    std::array<TransformValue, transform_field_count> values{};
    /// X and Y are the position in the world instead of the position in the parent.
    bool world = false;
    /// The selection has only a position, such as a constraint target, so every tool shows X and Y.
    bool position_only = false;
    bool operator==(const TransformState&) const = default;
};

/// Values of the active transform tool in the tool strip. The Inspector owns the values and every edit.
class TransformValues final : public QWidget {
  public:
    /// `keyable` adds the button that keys the shown values.
    TransformValues(QWidget* parent, bool keyable);
    /// Shows the values of a registered transform tool. Other tools leave the current values in place.
    void show_tool(const QString& action);
    void show_state(const TransformState& state);
    void on_edit(std::function<void(TransformField, double)> callback) { edited_ = std::move(callback); }
    void on_key(std::function<void()> callback) { keyed_ = std::move(callback); }
    /// Visible, enabled controls in keyboard order.
    [[nodiscard]] std::vector<QWidget*> focus_order() const;
    [[nodiscard]] std::span<const TransformField> fields() const noexcept { return fields_; }

  private:
    class Field;
    void refresh();
    TransformState state_;
    void show_fields();
    std::vector<TransformField> fields_, tool_fields_;
    std::array<QLabel*, 2> labels_{};
    std::array<Field*, 2> inputs_{};
    QToolButton* key_{};
    std::function<void(TransformField, double)> edited_;
    std::function<void()> keyed_;
};

} // namespace foundation
