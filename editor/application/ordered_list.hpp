#pragma once

#include "inspector_properties.hpp"

#include <QString>
#include <QWidget>
#include <functional>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

class QListWidget;
class QPushButton;
class QToolButton;

namespace foundation::inspector {

/// Edits a list of project references, such as the bones on a path, the frames of a sequence or the images of a skin.
/// The owner writes the project. The list reports each complete new content.
class OrderedList final : public QWidget {
  public:
    using Entry = std::pair<QString, Value>;
    using Commit = std::function<void(std::vector<Value>)>;
    struct Options {
        QString title;
        /// Text of the add button.
        QString add;
        /// One entry, as named by button hints.
        QString item;
        QString hint;
        std::size_t minimum = 0;
        std::size_t maximum = std::numeric_limits<std::size_t>::max();
        /// Offers each choice only once.
        bool unique = false;
        /// Numbers the entries and offers to move them. Turn off where the order has no meaning.
        bool ordered = true;
        /// The entries are given and only their order changes, also by dragging. Hides the add and remove buttons.
        /// Several entries can be selected and move together. The entries have no numbers.
        bool arrange_only = false;
        /// Adds an entry behind the current one in place of a menu of choices. The owner writes the project.
        std::function<void()> create{};
        /// Whether the entry at a row may move by a distance or be removed. Without a rule every entry may.
        std::function<bool(int, int)> movable{};
        std::function<bool(int)> removable{};
    };
    OrderedList(const QString& name, Options options, Commit commit, QWidget* parent);

    /// Shows `items` and offers `choices` for adding.
    void set(std::vector<Entry> choices, std::vector<Entry> items);
    /// Opens the section and gives the list, or the add button of an empty list, keyboard focus.
    void reveal();
    /// Adds a widget below the buttons, such as fields for the current entry.
    void append(QWidget& widget);
    /// Selects these entries and shows the first of them.
    void select(const std::vector<Value>& entries);
    /// Changes how many entries must remain.
    void set_minimum(std::size_t minimum);
    /// Applies the rules again after something other than the entries changed.
    void refresh_buttons() { update_buttons(); }

    [[nodiscard]] QListWidget& list() const { return *list_; }
    [[nodiscard]] QPushButton& add() const { return *add_; }
    [[nodiscard]] QToolButton& up() const { return *up_; }
    [[nodiscard]] QToolButton& down() const { return *down_; }
    [[nodiscard]] QToolButton& remove() const { return *remove_; }

  private:
    [[nodiscard]] std::vector<Value> values() const;
    void move(int distance);
    /// Fills the list from the entries.
    void show_items();
    /// The selected rows, or the current one without a selection.
    [[nodiscard]] std::vector<bool> chosen_rows() const;
    /// The entries behind the selected rows, the current one first.
    [[nodiscard]] std::vector<Value> chosen_entries() const;
    /// Reports the order that a drag left in the list.
    void take_dragged_order();
    void update_buttons();
    /// Reports `values` and makes `row` current when they are accepted.
    void submit(std::vector<Value> values, int row);

    Options options_;
    Commit commit_;
    std::vector<Entry> choices_, items_;
    std::optional<int> next_row_;
    QToolButton* toggle_{};
    QWidget* body_{};
    QListWidget* list_{};
    QPushButton* add_{};
    QToolButton *up_{}, *down_{}, *remove_{};
};

} // namespace foundation::inspector
