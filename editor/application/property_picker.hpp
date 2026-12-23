#pragma once

#include <QString>
#include <QWidget>
#include <functional>
#include <vector>

class QLabel;
class QLineEdit;
class QTreeWidget;

namespace foundation {

/// A searchable list over the channel column of the Animation panel. It adds one property at a time and stays open for
/// the next one. Escape, or keyboard focus elsewhere, closes it.
class PropertyPicker final : public QWidget {
  public:
    struct Row {
        QString label;
        bool added = false;
        bool operator==(const Row&) const = default;
    };
    struct Callbacks {
        /// Adds the property of a row.
        std::function<void(std::size_t)> add;
        /// The area to cover, in coordinates of the parent.
        std::function<QRect()> area;
        /// Takes keyboard focus back after Escape.
        std::function<void()> closed;
    };
    PropertyPicker(QWidget* parent, Callbacks callbacks);

    /// Shows the list and focuses its search field.
    void open(const QString& hint, std::vector<Row> rows);
    /// Updates an open list. Search text and the current row stay.
    void set(std::vector<Row> rows);
    /// Adds a row that is not added yet.
    void choose(int row);

  protected:
    bool eventFilter(QObject* object, QEvent* event) override;

  private:
    void filter();
    /// Makes the next row that can be added current, starting at `row`.
    void select_from(int row);

    Callbacks callbacks_;
    std::vector<Row> rows_;
    QLabel* hint_{};
    QLineEdit* search_{};
    QTreeWidget* list_{};
};

} // namespace foundation
