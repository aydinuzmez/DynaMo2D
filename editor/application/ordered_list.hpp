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

/// Edits an ordered list of project references, such as the bones on a path or the frames of a sequence.
/// The owner writes the project. The list reports each complete new order.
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
    };
    OrderedList(const QString& name, Options options, Commit commit, QWidget* parent);

    /// Shows `items` and offers `choices` for adding.
    void set(std::vector<Entry> choices, std::vector<Entry> items);
    /// Opens the section and gives the list, or the add button of an empty list, keyboard focus.
    void reveal();

    [[nodiscard]] QListWidget& list() const { return *list_; }
    [[nodiscard]] QPushButton& add() const { return *add_; }
    [[nodiscard]] QToolButton& up() const { return *up_; }
    [[nodiscard]] QToolButton& down() const { return *down_; }
    [[nodiscard]] QToolButton& remove() const { return *remove_; }

  private:
    [[nodiscard]] std::vector<Value> values() const;
    void move(int distance);
    void update_buttons();
    /// Reports `values` and makes `row` current when they are accepted.
    void submit(std::vector<Value> values, int row);

    Options options_;
    Commit commit_;
    std::vector<Entry> choices_, items_;
    std::optional<int> next_row_;
    QToolButton* toggle_{};
    QListWidget* list_{};
    QPushButton* add_{};
    QToolButton *up_{}, *down_{}, *remove_{};
};

} // namespace foundation::inspector
