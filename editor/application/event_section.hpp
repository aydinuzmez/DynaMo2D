#pragma once

#include "foundation/project.hpp"

#include <QString>
#include <QWidget>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

class QComboBox;
class QFormLayout;
class QLabel;
class QToolButton;

namespace foundation::inspector {

class TextField;

/// What the Inspector shows for the selected animation event.
struct EventView {
    using Payload = decltype(AnimationEvent::payload);
    std::uint64_t id{};
    QString name, frame;
    Payload payload;
    /// Every event of the clip with its label, in order of time.
    std::vector<std::pair<std::uint64_t, QString>> events;
    bool operator==(const EventView&) const = default;
};

/// Fields of the selected animation event. Each change is one undo step. The owner writes the project and calls `set`
/// with the result.
class EventSection final : public QWidget {
  public:
    /// The setters return the problem, or an empty text when the change was written.
    struct Callbacks {
        std::function<void(std::uint64_t)> choose;
        std::function<QString(const QString&)> set_name, set_frame;
        std::function<QString(EventView::Payload)> set_payload;
        std::function<void()> remove;
    };
    explicit EventSection(Callbacks callbacks);

    /// Shows an event, or hides the section. Text that is being typed stays until the event changes.
    void set(std::optional<EventView> view);
    /// Opens the section and gives the name keyboard focus.
    void reveal();
    [[nodiscard]] QString problem() const;

  protected:
    bool focusNextPrevChild(bool next) override;

  private:
    void show_view();
    void show_problem(const QString& text);
    void commit_text(TextField& field, const std::function<QString(const QString&)>& write);
    [[nodiscard]] QString write_value(const QString& text);

    Callbacks callbacks_;
    std::optional<EventView> view_;
    QToolButton *toggle_{}, *remove_{};
    QWidget* body_{};
    QFormLayout* form_{};
    QComboBox *choice_{}, *type_{}, *flag_{};
    TextField *name_{}, *frame_{}, *value_{};
    QLabel* problem_{};
};

} // namespace foundation::inspector
