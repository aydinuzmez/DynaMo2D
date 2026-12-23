#pragma once

#include "foundation/project.hpp"

#include <QString>
#include <QWidget>
#include <array>
#include <functional>
#include <optional>
#include <vector>

class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QToolButton;

namespace foundation::inspector {

class PropertySpinBox;

/// What the Inspector shows for the selected animation keys.
struct KeyView {
    std::vector<std::uint64_t> keys;
    /// The object and channel of one key, or the number of keys.
    QString context;
    /// Frame and value as text. Set for one key only.
    std::optional<QString> frame, value;
    bool degrees = false;
    bool value_editable = false;
    /// Whether one of the keys belongs to a channel that cannot be interpolated.
    bool stepped_only = false;
    /// Unset when the keys differ.
    std::optional<Interpolation> interpolation;
    /// Bézier handles of the first key.
    std::array<double, 4> handles{};
    bool handles_differ = false;
    bool operator==(const KeyView&) const = default;
};

/// Fields of the selected animation keys. Each change is one undo step. The owner writes the project and calls `set`
/// with the result.
class KeySection final : public QWidget {
  public:
    /// Every callback returns the problem, or an empty text when the change was written.
    struct Callbacks {
        std::function<QString(const QString&)> set_frame, set_value;
        std::function<QString(Interpolation)> set_interpolation;
        std::function<QString(std::size_t, double)> set_handle;
        /// Moves several keys by frames, and spreads them from the earliest one by a factor.
        std::function<QString(const QString&)> offset, scale;
    };
    explicit KeySection(Callbacks callbacks);

    /// Shows keys, or hides the section. Text that is being typed stays until the keys change.
    void set(std::optional<KeyView> view);
    /// Opens the section and gives its main field keyboard focus.
    void reveal();
    enum class Timing { offset, scale };
    /// Opens the section at the field that moves or spreads the keys. One key has only its frame.
    void reveal(Timing timing);
    [[nodiscard]] QString problem() const;

  protected:
    bool focusNextPrevChild(bool next) override;

  private:
    void show_view();
    void open(QWidget& field);
    void show_problem(const QString& text);
    void commit_text(QLineEdit& field, const std::function<QString(const QString&)>& write);
    void commit_handle(std::size_t index);

    Callbacks callbacks_;
    std::optional<KeyView> view_;
    QToolButton* toggle_{};
    QWidget* body_{};
    QFormLayout* form_{};
    QLabel *context_{}, *value_label_{}, *hint_{}, *problem_{};
    QLineEdit *frame_{}, *value_{}, *offset_{}, *scale_{};
    QComboBox* interpolation_{};
    std::array<PropertySpinBox*, 4> handles_{};
    std::array<double, 4> shown_handles_{};
};

} // namespace foundation::inspector
