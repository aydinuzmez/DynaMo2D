#pragma once

#include <QKeyEvent>
#include <QPointer>
#include <QStringList>
#include <QtCore/QObject>
#include <functional>
#include <map>
#include <optional>
#include <vector>

class QMenu;
class QAction;

namespace foundation::input {

enum class InputContext {
    global,
    setup,
    animate,
    viewport,
    tree,
    inspector,
    dopesheet,
    timeline,
    graph,
    mesh,
    weights,
    text,
    search,
    modal,
    drag
};
enum class Trigger { press, release };
enum class EditorMode { setup, animate };
struct Binding {
    int key = 0;
    QString text;
    Qt::KeyboardModifiers modifiers;
    friend bool operator==(const Binding&, const Binding&) = default;
    [[nodiscard]] bool matches(const QKeyEvent& event) const;
};
struct ReferenceAction {
    QString category, name;
    QStringList original;
    std::vector<Binding> bindings;
};
struct Diagnostic {
    qsizetype line;
    QString detail;
};

struct ShortcutProfile {
    QString name;
    std::vector<ReferenceAction> actions;
    std::vector<Diagnostic> diagnostics;
    [[nodiscard]] static ShortcutProfile import_text(const QString& text, QString name = "Imported");
    [[nodiscard]] QByteArray serialize() const;
    [[nodiscard]] static std::optional<ShortcutProfile> deserialize(const QByteArray& json);
};

struct Action {
    QString id, label, category, reference;
    InputContext context = InputContext::global;
    bool repeat = false;
    bool momentary = false;
    std::function<void(Trigger)> run;
    std::function<bool()> available{};
    std::optional<EditorMode> required_mode{};
    // Optional authoritative toggle state for actions projected onto Qt controls.
    std::function<bool()> checked{};
};
class ActionRegistry {
  public:
    bool add(Action action);
    /// Runs an available action. After an action with a `checked` state all bound controls show the current states.
    [[nodiscard]] bool invoke(const QString& id, Trigger trigger = Trigger::press) const;
    QAction* menu(QMenu& menu, Action action);
    void bind(QAction& item, const QString& id);
    void set_mode(EditorMode mode);
    void refresh_availability() const;
    [[nodiscard]] EditorMode mode() const noexcept { return mode_; }
    [[nodiscard]] bool available(const Action& action) const;
    [[nodiscard]] bool available(const QString& id) const;
    [[nodiscard]] const std::map<QString, Action>& actions() const { return actions_; }

  private:
    [[nodiscard]] bool mode_allows(const Action& action) const;
    EditorMode mode_ = EditorMode::setup;
    std::map<QString, Action> actions_;
    std::vector<std::pair<QPointer<QAction>, const Action*>> mode_items_;
};

class ConflictResolver {
  public:
    [[nodiscard]] static int priority(InputContext context, InputContext active);
};
class ShortcutManager {
  public:
    ShortcutManager(const ActionRegistry& registry, ShortcutProfile defaults);
    void use_profile(ShortcutProfile profile);
    void reset();
    [[nodiscard]] const ShortcutProfile& profile() const noexcept { return active_; }
    [[nodiscard]] const ShortcutProfile& defaults() const noexcept { return defaults_; }
    [[nodiscard]] QString binding_text(const QString& action_id) const;
    [[nodiscard]] QStringList conflicts() const;
    [[nodiscard]] const Action* match(const QKeyEvent& event, InputContext context) const;

  private:
    struct RegisteredBinding {
        Binding binding;
        const Action* action;
    };
    void rebuild();
    const ActionRegistry& registry_;
    ShortcutProfile defaults_, active_;
    std::map<int, std::vector<RegisteredBinding>> keys_;
};

class InputRouter final : public QObject {
  public:
    /// cancel_on_escape opts an owned event receiver into plain Escape interruption, including in protected fields.
    InputRouter(const ActionRegistry& registry, const ShortcutManager& shortcuts, QObject& root,
                QObject& viewport, std::function<void()> cancel, std::function<bool(QEvent&)> pointer = {},
                std::function<bool(QObject*)> cancel_on_escape = {});
    bool eventFilter(QObject* target, QEvent* event) override;
    void interrupt();
    /// Enables standard standalone Alt and F10 navigation where the OS expects a window menu.
    void enable_menu_navigation(bool enabled) { menu_navigation_ = enabled; alt_pending_ = false; }

  private:
    const ActionRegistry& registry_;
    const ShortcutManager& shortcuts_;
    QObject& root_;
    QObject& viewport_;
    std::function<void()> cancel_;
    std::function<bool(QEvent&)> pointer_;
    std::function<bool(QObject*)> cancel_on_escape_;
    std::map<int, QString> held_;
    bool menu_navigation_{};
    bool alt_pending_{};
};

enum class GestureBinding { none, select, box, pan, zoom, last_tool };
[[nodiscard]] GestureBinding gesture(Qt::MouseButton button, bool command, bool pan, bool zoom, bool moved,
                                     bool empty);
[[nodiscard]] Qt::KeyboardModifier primary_modifier();

} // namespace foundation::input
