#pragma once

#include "inspector_properties.hpp"

#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QWidget>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

class QAbstractButton;
class QCheckBox;
class QComboBox;
class QFormLayout;
class QSlider;
class QToolButton;

namespace foundation::inspector {

class PropertySpinBox final : public QDoubleSpinBox {
  public:
    using QDoubleSpinBox::QDoubleSpinBox;
    bool modified() const { return lineEdit()->isModified(); }
    void clear_modified() { lineEdit()->setModified(false); }
    /// Shows only the decimals that the value needs.
    QString textFromValue(double value) const override;
};

/// Accepts both decimal marks, so a typed point never turns 1.5 into 15.
[[nodiscard]] std::optional<double> parse_number(QString text);

/// A text field of a section. Escape drops the typed text through `revert`.
class TextField final : public QLineEdit {
  public:
    using QLineEdit::QLineEdit;
    std::function<void()> revert;

  protected:
    void keyPressEvent(QKeyEvent* event) override;
};

/// Drag a label to preview a value. Release applies it and Escape cancels it.
class ScrubLabel final : public QLabel {
  public:
    using QLabel::QLabel;
    std::function<bool()> start;
    std::function<void(double)> move;
    std::function<void(bool)> finish;

  protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    bool event(QEvent* event) override;

  private:
    void end(bool commit);
    double origin_ = 0;
    bool active_ = false;
};

/// The value of one field across the current selection.
struct FieldState {
    Value value;
    bool mixed = false;
    bool writable = false;
    bool resettable = false;
    /// Set when a linked character replaces the master value. Reset then returns to the master value.
    bool overridden = false;
    std::size_t keys = 0;
    std::size_t objects = 1;
    /// Choices that depend on the project, such as the bones of a rig.
    std::vector<std::pair<QString, Value>> options;
};

/// A header button that shows or hides `body`. It stays reachable with Tab.
QToolButton* section_toggle(const QString& title, QWidget& body, QWidget& parent);
/// Lets the wheel scroll the panel instead of changing an editor that does not have keyboard focus.
void guard_wheel(QWidget& editor);

struct RowSpec {
    const char* field;
    const char* label;
    /// Adds a slider beside a number that runs from 0 to 1.
    bool slider = false;
};
struct SectionSpec {
    const char* title;
    std::span<const RowSpec> rows;
    /// Whether the section starts open.
    bool open = true;
};

/// Editable rows for fields of the property table, grouped into collapsible sections.
/// The owner reads and writes the project. Rows only present values and report edits.
class PropertyRows final : public QWidget {
  public:
    struct Callbacks {
        /// An empty result hides the row.
        std::function<std::optional<FieldState>(const Property&)> state;
        std::function<void(const Property&, const Value&)> commit;
        std::function<void(const Property&)> reset;
        std::function<void(const Property&)> pick_color;
        std::function<bool(const Property&)> scrub_start;
        /// Returns the previewed value.
        std::function<std::optional<double>(double)> scrub_move;
        std::function<void(bool)> scrub_finish;
    };

    PropertyRows(QString name, std::span<const SectionSpec> sections, Callbacks callbacks, QWidget* parent);

    /// Reads every field again. Returns false when no row applies.
    bool refresh();
    /// Opens the section of a visible field and gives its editor keyboard focus.
    bool reveal(const QString& field);
    void set_problem(const QString& text);

    [[nodiscard]] QString problem() const;
    [[nodiscard]] QWidget* editor(const QString& field) const;
    [[nodiscard]] QSlider* slider(const QString& field) const;
    [[nodiscard]] QLabel* label(const QString& field) const;
    [[nodiscard]] QToolButton* toggle(const QString& section) const;
    [[nodiscard]] QAbstractButton* reset_button(const QString& field) const;
    /// Visible section toggles, editors and reset buttons in keyboard order.
    [[nodiscard]] std::vector<QWidget*> focus_order() const;

  private:
    struct Section {
        QToolButton* toggle{};
        QWidget* body{};
        QFormLayout* form{};
        bool shown = false;
    };
    struct Row {
        const Property* field{};
        std::size_t section{};
        QString title;
        ScrubLabel* label{};
        QWidget* holder{};
        QWidget* editor{};
        QSlider* slider{};
        QToolButton* reset{};
        std::vector<Value> values;
        std::optional<FieldState> state;
        double displayed{};
    };
    void build(Row& row);
    void show(Row& row);
    void commit(const Row& row, const Value& value);
    [[nodiscard]] const Row* find(const QString& field) const;

    Callbacks callbacks_;
    std::vector<Section> sections_;
    std::vector<Row> rows_;
    QLabel* problem_{};
};

} // namespace foundation::inspector
