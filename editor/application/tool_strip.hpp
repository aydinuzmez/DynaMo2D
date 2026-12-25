#pragma once

#include "../input/tool_layout.hpp"

#include <QString>
#include <QWidget>
#include <array>
#include <functional>
#include <vector>

class QComboBox;
class QLabel;
class QDoubleSpinBox;
class QMenu;
class QToolButton;

namespace foundation::input { class ActionRegistry; class ShortcutManager; }

namespace foundation {

class TransformValues;

/// Returns focus to the viewport after a mouse click on a control, so tool shortcuts keep working.
/// Keyboard focus is unaffected.
void keep_viewport_focus(QWidget& control);

/// Tools for the active workspace tab, directly below the viewport. Rows wrap when space is short.
class ToolStrip final : public QWidget {
  public:
    ToolStrip(QWidget* parent, input::ActionRegistry& actions);

    void show_tab(input::EditorTab tab);
    [[nodiscard]] input::EditorTab tab() const noexcept { return tab_; }
    /// The kind of element that the active tool of Animate edits.
    [[nodiscard]] input::ToolContext context() const;
    /// Hides the tools and leaves the Tools and View buttons.
    void set_collapsed(bool collapsed);
    [[nodiscard]] bool collapsed() const noexcept { return collapsed_; }
    void on_collapsed_changed(std::function<void(bool)> callback) { collapsed_changed_ = std::move(callback); }

    /// Called before the strip takes another height, so that the viewport can keep the artwork in place.
    void on_height_change(std::function<void()> callback) { height_change_ = std::move(callback); }

    void sync_shortcut_hints(const input::ShortcutManager& shortcuts);
    /// Explains why the first disabled tool of the tab cannot run. Empty when none needs a hint.
    [[nodiscard]] QString guidance() const;
    void open_view_menu();

    [[nodiscard]] QMenu& view_menu() const { return *view_menu_; }
    [[nodiscard]] QDoubleSpinBox& brush_size() const { return *brush_size_; }
    [[nodiscard]] QDoubleSpinBox& brush_strength() const { return *brush_strength_; }
    /// Bones that the selected mesh is bound to. The current one receives painted weights.
    [[nodiscard]] QComboBox& paint_bone() const { return *paint_bone_; }
    /// Says that a plain image has no weights, in place of the kinds of brush.
    void show_plain_image(bool plain);
    /// Chosen mesh points change what the hint in Weights says.
    void show_weight_points(bool chosen) { weight_points_chosen_ = chosen; }
    /// Transform values of the Rig tab, then of the Animate tab.
    [[nodiscard]] const std::array<TransformValues*, 2>& transform_values() const { return transform_values_; }
    /// The visible button for an action in the active tab, or null.
    [[nodiscard]] QToolButton* button(const QString& id) const;
    /// The icon buttons beside View that belong to the active tab, from left to right.
    [[nodiscard]] std::vector<QToolButton*> view_switches() const;
    /// Visible controls in keyboard order.
    [[nodiscard]] std::vector<QWidget*> focus_order() const;
    /// True when every visible control lies inside the strip at its full label width.
    [[nodiscard]] bool fits() const;

    [[nodiscard]] bool hasHeightForWidth() const override { return true; }
    [[nodiscard]] int heightForWidth(int width) const override;
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

  protected:
    void resizeEvent(QResizeEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

  private:
    struct Cell {
        QWidget* widget;
        input::EditorTab tab;
        input::ToolContext context;
        std::size_t group;
        bool choice = false;
    };
    [[nodiscard]] static int gap_between(const Cell& left, const Cell& right);
    [[nodiscard]] bool shown(const Cell& cell, input::ToolContext context) const;
    int arrange(int width, input::ToolContext context, bool apply);
    void refresh();

    input::ActionRegistry& actions_;
    std::vector<Cell> cells_;
    std::vector<QLine> dividers_;
    QMenu* view_menu_{};
    QToolButton* view_button_{};
    std::vector<QToolButton*> view_switches_;
    QToolButton* toggle_{};
    QDoubleSpinBox* brush_size_{};
    QDoubleSpinBox* brush_strength_{};
    QComboBox* paint_bone_{};
    QLabel* plain_image_{};
    bool shows_plain_image_{};
    bool weight_points_chosen_{};
    std::array<TransformValues*, 2> transform_values_{};
    input::EditorTab tab_ = input::EditorTab::rig;
    bool collapsed_{};
    std::function<void(bool)> collapsed_changed_;
    std::function<void()> height_change_;
    int height_{};
};

} // namespace foundation
