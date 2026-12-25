#include "input.hpp"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMenu>
#include <QOperatingSystemVersion>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QTreeView>
#include <array>
#include <set>

namespace foundation::input {
Qt::KeyboardModifier primary_modifier() {
    // Qt maps the macOS Command key to ControlModifier.
    return Qt::ControlModifier;
}
namespace {
std::optional<Binding> parse_binding(QString remaining) {
    Binding result;
    while (true) {
        const auto split = remaining.indexOf(QStringLiteral(" + "));
        if (split < 0)
            break;
        const auto token = remaining.left(split).trimmed();
        if (token == "cmd" || token == "ctrl") {
            const auto physical_control =
                QOperatingSystemVersion::currentType() == QOperatingSystemVersion::MacOS
                    ? Qt::MetaModifier
                    : Qt::ControlModifier;
            result.modifiers |= token == "cmd" ? primary_modifier() : physical_control;
        } else if (token == "shift")
            result.modifiers |= Qt::ShiftModifier;
        else if (token == "opt" || token == "alt")
            result.modifiers |= Qt::AltModifier;
        else
            return {};
        remaining = remaining.mid(split + 3);
    }
    remaining = remaining.trimmed();
    if (remaining.size() == 3 && remaining.front() == '\'' && remaining.back() == '\'') {
        result.text = remaining.mid(1, 1);
        return result;
    }
    if (remaining.startsWith("NUMPAD_")) {
        remaining.remove(0, 7);
        result.modifiers |= Qt::KeypadModifier;
    }
    static const std::map<QString, int> names{{"TAB", Qt::Key_Tab},
                                              {"SPACE", Qt::Key_Space},
                                              {"ESCAPE", Qt::Key_Escape},
                                              {"HOME", Qt::Key_Home},
                                              {"END", Qt::Key_End},
                                              {"PAGE_DOWN", Qt::Key_PageDown},
                                              {"PAGE_UP", Qt::Key_PageUp},
                                              {"LEFT", Qt::Key_Left},
                                              {"RIGHT", Qt::Key_Right},
                                              {"UP", Qt::Key_Up},
                                              {"DOWN", Qt::Key_Down},
                                              {"BACKSPACE", Qt::Key_Backspace},
                                              {"DELETE", Qt::Key_Delete},
                                              {"INSERT", Qt::Key_Insert},
                                              {"ENTER", Qt::Key_Return},
                                              {"PERIOD", Qt::Key_Period},
                                              {"COMMA", Qt::Key_Comma},
                                              {"SLASH", Qt::Key_Slash},
                                              {"MINUS", Qt::Key_Minus},
                                              {"PLUS", Qt::Key_Plus},
                                              {"EQUALS", Qt::Key_Equal},
                                              {"LEFT_BRACKET", Qt::Key_BracketLeft},
                                              {"RIGHT_BRACKET", Qt::Key_BracketRight}};
    if (const auto named = names.find(remaining); named != names.end())
        result.key = named->second;
    else if (remaining.size() == 1 && remaining.front().isLetterOrNumber())
        result.key = remaining.front().toUpper().unicode();
    else if (remaining.startsWith('F')) {
        bool ok = false;
        const auto number = remaining.mid(1).toInt(&ok);
        if (ok && number >= 1 && number <= 35)
            result.key = Qt::Key_F1 + number - 1;
    }
    if (!result.key)
        return {};
    return result;
}

bool protected_input(QObject* target) {
    for (auto* widget = target; widget; widget = widget->parent())
        if (qobject_cast<QLineEdit*>(widget) || qobject_cast<QTextEdit*>(widget) ||
            qobject_cast<QPlainTextEdit*>(widget) || qobject_cast<QComboBox*>(widget) ||
            qobject_cast<QMenu*>(widget) || widget->property("dynamo.localInput").toBool())
            return true;
    return false;
}
} // namespace

bool Binding::matches(const QKeyEvent& event) const {
    auto mods = event.modifiers();
    auto actual = event.key();
    if (actual == Qt::Key_Enter) {
        actual = Qt::Key_Return;
        mods |= Qt::KeypadModifier;
    }
    if (actual == Qt::Key_Backtab)
        actual = Qt::Key_Tab;
    if ((!text.isEmpty() || key == Qt::Key_Plus) && !modifiers.testFlag(Qt::ShiftModifier))
        mods &= ~Qt::ShiftModifier;
    return mods == modifiers && (text.isEmpty() ? key == actual : text == event.text());
}

ShortcutProfile ShortcutProfile::import_text(const QString& text, QString name) {
    ShortcutProfile profile{std::move(name), {}, {}};
    QString section;
    qsizetype line_no = 0;
    std::map<std::pair<QString, QString>, std::size_t> positions;
    for (const auto& raw : text.split('\n')) {
        ++line_no;
        const auto line = raw.trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith("//"))
            continue;
        if (line.startsWith("---") && line.endsWith("---") && line.size() > 6) {
            section = line.mid(3, line.size() - 6).trimmed();
            continue;
        }
        const auto colon = line.indexOf(':');
        if (colon <= 0 || section.isEmpty()) {
            profile.diagnostics.push_back({line_no, "Expected a section and an action followed by ':'"});
            continue;
        }
        const auto label = line.left(colon).trimmed();
        const auto chord = line.mid(colon + 1).trimmed();
        const auto [it, inserted] = positions.emplace(std::pair{section, label}, profile.actions.size());
        if (inserted)
            profile.actions.push_back({section, label, {}, {}});
        auto& entry = profile.actions[it->second];
        entry.original.push_back(chord);
        if (chord.isEmpty())
            continue;
        if (auto binding = parse_binding(chord))
            entry.bindings.push_back(std::move(*binding));
        else
            profile.diagnostics.push_back({line_no, "Invalid binding: " + chord});
    }
    return profile;
}

QByteArray ShortcutProfile::serialize() const {
    QJsonArray rows;
    for (const auto& entry : actions)
        rows.append(QJsonObject{{"category", entry.category},
                                {"action", entry.name},
                                {"bindings", QJsonArray::fromStringList(entry.original)}});
    return QJsonDocument(QJsonObject{{"version", 1}, {"name", name}, {"actions", rows}}).toJson();
}

std::optional<ShortcutProfile> ShortcutProfile::deserialize(const QByteArray& json) {
    const auto root = QJsonDocument::fromJson(json).object();
    if (root["version"].toInt() != 1 || !root["name"].isString() || !root["actions"].isArray())
        return {};
    ShortcutProfile profile{root["name"].toString(), {}, {}};
    std::set<std::pair<QString, QString>> identities;
    for (const auto& row : root["actions"].toArray()) {
        const auto object = row.toObject();
        const auto section = object["category"].toString();
        const auto name = object["action"].toString();
        if (section.trimmed().isEmpty() || section.contains('\n') || section.contains('\r') ||
            name.trimmed().isEmpty() || name.contains('\n') || name.contains('\r') ||
            !object["bindings"].isArray() || !identities.emplace(section, name).second)
            return {};
        auto& entry = profile.actions.emplace_back(ReferenceAction{section, name, {}, {}});
        for (const auto& value : object["bindings"].toArray()) {
            const auto chord = value.toString();
            if (!value.isString() || chord.contains('\n') || chord.contains('\r'))
                return {};
            entry.original.push_back(chord);
            if (chord.isEmpty()) continue;
            if (auto binding = parse_binding(chord))
                entry.bindings.push_back(std::move(*binding));
            else
                profile.diagnostics.push_back({0, "Invalid binding: " + chord});
        }
    }
    return profile;
}

bool ActionRegistry::add(Action action) {
    const auto id = action.id;
    return !id.isEmpty() && action.run && actions_.try_emplace(id, std::move(action)).second;
}
bool ActionRegistry::mode_allows(const Action& action) const {
    return !action.required_mode || *action.required_mode == mode_;
}
bool ActionRegistry::available(const Action& action) const {
    return mode_allows(action) && (!action.available || action.available());
}
bool ActionRegistry::available(const QString& id) const {
    const auto found = actions_.find(id);
    return found != actions_.end() && available(found->second);
}
void ActionRegistry::set_mode(EditorMode mode) {
    if (mode == mode_) return;
    mode_ = mode;
    refresh_availability();
}
void ActionRegistry::refresh_availability() const {
    for (const auto& [item, action] : mode_items_)
        if (item) {
            item->setEnabled(available(*action));
            if (action->checked) item->setChecked(action->checked());
        }
}
bool ActionRegistry::invoke(const QString& id, Trigger trigger) const {
    const auto found = actions_.find(id);
    if (found == actions_.end() ||
        (!(trigger == Trigger::release && found->second.momentary) && !available(found->second)))
        return false;
    const bool has_state = static_cast<bool>(found->second.checked);
    found->second.run(trigger);
    // Buttons and menus that show this state follow a key, the search and other actions at once.
    if (has_state) refresh_availability();
    return true;
}
QAction* ActionRegistry::menu(QMenu& menu, Action action) {
    const auto id = action.id;
    const auto label = action.label;
    if (!add(std::move(action)))
        return nullptr;
    auto* item = menu.addAction(label);
    bind(*item, id);
    return item;
}
void ActionRegistry::bind(QAction& item, const QString& id) {
    const auto& action = actions_.at(id);
    item.setData(id);
    if (action.checked) {
        item.setCheckable(true);
        item.setChecked(action.checked());
    }
    if (action.required_mode || action.available || action.checked) {
        item.setEnabled(available(action));
        std::erase_if(mode_items_, [](const auto& bound) { return bound.first.isNull(); });
        mode_items_.emplace_back(&item, &action);
    }
    QObject::connect(&item, &QAction::triggered, &item, [this, id] { static_cast<void>(invoke(id)); });
}
int ConflictResolver::priority(InputContext context, InputContext active) {
    if (active == InputContext::text || active == InputContext::search || active == InputContext::modal)
        return -1;
    if (context == active)
        return 1;
    return context == InputContext::global ? 0 : -1;
}
ShortcutManager::ShortcutManager(const ActionRegistry& registry, ShortcutProfile defaults)
    : registry_(registry), defaults_(std::move(defaults)), active_(defaults_) {
    rebuild();
}

void ShortcutManager::use_profile(ShortcutProfile profile) {
    active_ = std::move(profile);
    rebuild();
}
void ShortcutManager::reset() { use_profile(defaults_); }
QString ShortcutManager::binding_text(const QString& action_id) const {
    const auto found = registry_.actions().find(action_id);
    if (found == registry_.actions().end()) return {};
    const auto& action = found->second;
    const auto category = action.reference.isEmpty() ? QStringLiteral("DynaMo") : action.category;
    const auto name = action.reference.isEmpty() ? action.id : action.reference;
    for (const auto& row : active_.actions) {
        if (row.category != category || row.name != name) continue;
        for (const auto& chord : row.original) {
            const auto text = chord.trimmed();
            if (!text.isEmpty()) return text;
        }
        return {};
    }
    return {};
}
void ShortcutManager::rebuild() {
    keys_.clear();
    for (const auto& [id, action] : registry_.actions()) {
        const auto category = action.reference.isEmpty() ? QStringLiteral("DynaMo") : action.category;
        const auto name = action.reference.isEmpty() ? action.id : action.reference;
        for (const auto& row : active_.actions) {
            if (row.name != name || row.category != category)
                continue;
            for (const auto& binding : row.bindings)
                keys_[binding.key].push_back({binding, &action});
        }
    }
}
QStringList ShortcutManager::conflicts() const {
    constexpr std::array contexts{"Global", "Setup", "Animate", "Viewport", "Hierarchy", "Inspector",
                                  "Dopesheet", "Timeline", "Graph", "Mesh", "Weights", "Text",
                                  "Search", "Modal", "Drag"};
    QStringList result;
    const auto check = [&](const RegisteredBinding& left, const RegisteredBinding& right) {
        if (left.action == right.action || left.action->context != right.action->context)
            return;
        if (left.action->required_mode && right.action->required_mode &&
            left.action->required_mode != right.action->required_mode)
            return;
        const auto& a = left.binding;
        const auto& b = right.binding;
        const auto text = a.text.isEmpty() ? b.text : a.text;
        if (!a.text.isEmpty() && !b.text.isEmpty() && a.text != b.text)
            return;
        const auto key = a.key != 0 ? a.key : b.key;
        if (key != 0 && !text.isEmpty() && text.size() == 1 && text.front().toUpper().unicode() != key)
            return;
        const QKeyEvent event(QEvent::KeyPress, key, a.modifiers | b.modifiers, text);
        if (a.matches(event) && b.matches(event) && a.modifiers == b.modifiers)
            result.push_back(QStringLiteral("%1: %2 / %3")
                .arg(QString::fromLatin1(contexts.at(static_cast<std::size_t>(left.action->context))),
                     left.action->id, right.action->id));
    };
    const auto literals = keys_.find(0);
    for (const auto& [key, entries] : keys_) {
        for (std::size_t i = 0; i < entries.size(); ++i) {
            for (std::size_t j = i + 1; j < entries.size(); ++j)
                check(entries[i], entries[j]);
            if (key != 0 && literals != keys_.end())
                for (const auto& literal : literals->second)
                    check(entries[i], literal);
        }
    }
    result.removeDuplicates();
    return result;
}
const Action* ShortcutManager::match(const QKeyEvent& event, InputContext context) const {
    const Action* chosen = nullptr;
    int best = -1;
    bool ambiguous = false;
    const int key = event.key() == Qt::Key_Enter     ? Qt::Key_Return
                    : event.key() == Qt::Key_Backtab ? Qt::Key_Tab
                                                     : event.key();
    for (const int candidate : {key, 0}) {
        if (const auto group = keys_.find(candidate); group != keys_.end())
            for (const auto& option : group->second) {
                const auto& action = *option.action;
                const int priority = ConflictResolver::priority(action.context, context);
                const auto modifiers = event.key() == Qt::Key_Enter
                    ? event.modifiers() | Qt::KeypadModifier : event.modifiers();
                const int score = priority * 2 + (option.binding.modifiers == modifiers ? 1 : 0);
                if (priority < 0 || score < best || !option.binding.matches(event) ||
                    !registry_.available(action))
                    continue;
                if (score > best) {
                    chosen = &action;
                    best = score;
                    ambiguous = false;
                } else if (chosen != &action)
                    ambiguous = true;
            }
    }
    return ambiguous ? nullptr : chosen;
}

InputRouter::InputRouter(const ActionRegistry& registry, const ShortcutManager& shortcuts, QObject& root,
                         QObject& viewport, std::function<void()> cancel,
                         std::function<bool(QEvent&)> pointer, std::function<bool(QObject*)> cancel_on_escape)
    : registry_(registry), shortcuts_(shortcuts), root_(root), viewport_(viewport),
      cancel_(std::move(cancel)), pointer_(std::move(pointer)), cancel_on_escape_(std::move(cancel_on_escape)) {
    qApp->installEventFilter(this);
}
void InputRouter::interrupt() {
    alt_pending_ = false;
    auto interrupted = std::move(held_);
    held_.clear();
    for (const auto& [key, id] : interrupted)
        static_cast<void>(registry_.invoke(id, Trigger::release));
    cancel_();
}
bool InputRouter::eventFilter(QObject* target, QEvent* event) {
    const auto type = event->type();
    if (type == QEvent::MouseButtonPress || type == QEvent::WindowDeactivate) alt_pending_ = false;
    // A press on a button or list ends an entry in the viewport before it acts, whatever happens to the focus.
    if (type == QEvent::MouseButtonPress && target != &viewport_ && target->isWidgetType() &&
        viewport_.property("dynamo.localInput").toBool()) interrupt();
    if (target == &viewport_ && pointer_ && !QApplication::activeModalWidget() && !QApplication::activePopupWidget()) {
        switch (type) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove:
        case QEvent::Wheel:
            return pointer_(*event);
        default:
            break;
        }
    }
    if (type == QEvent::ApplicationDeactivate || (type == QEvent::WindowDeactivate && target == &root_) ||
        (target == &viewport_ && (type == QEvent::FocusOut || type == QEvent::UngrabMouse))) {
        interrupt();
        return false;
    }
    if (type != QEvent::KeyPress && type != QEvent::KeyRelease && type != QEvent::ShortcutOverride)
        return false;
    auto& key = *static_cast<QKeyEvent*>(event);
    if (type == QEvent::KeyRelease) {
        if (key.isAutoRepeat())
            return false;
        if (key.key() == Qt::Key_Alt && alt_pending_) {
            alt_pending_ = false;
            if (!QApplication::activePopupWidget() && !QApplication::activeModalWidget())
                return registry_.invoke("editor.main_menu");
        }
        if (const auto found = held_.find(key.key()); found != held_.end()) {
            const auto id = found->second;
            held_.erase(found);
            static_cast<void>(registry_.invoke(id, Trigger::release));
            return true;
        }
        return false;
    }
    bool owned = target == &viewport_;
    for (auto* parent = target; !owned && parent; parent = parent->parent())
        owned = parent == &root_;
    if (type == QEvent::KeyPress && key.key() != Qt::Key_Alt) alt_pending_ = false;
    if (!owned || QApplication::activeModalWidget() || QApplication::activePopupWidget()) return false;
    if (target->property("dynamo.menuTrigger").toBool() && key.modifiers() == Qt::NoModifier &&
        (key.key() == Qt::Key_Space || key.key() == Qt::Key_Return ||
         key.key() == Qt::Key_Enter || key.key() == Qt::Key_Down)) return false;
    if (key.key() == Qt::Key_Escape && key.modifiers() == Qt::NoModifier &&
        cancel_on_escape_ && cancel_on_escape_(target)) {
        if (type == QEvent::ShortcutOverride) event->accept();
        else if (!key.isAutoRepeat()) interrupt();
        return true;
    }
    const bool hierarchy_search = target == QApplication::focusWidget() &&
        target->objectName() == QStringLiteral("dynamo.hierarchy.search");
    // Escape empties a search first. In an empty field it keeps its usual meaning.
    if (const auto* field = qobject_cast<const QLineEdit*>(target); hierarchy_search && field && !field->text().isEmpty() &&
        key.key() == Qt::Key_Escape && key.modifiers() == Qt::NoModifier) return false;
    if (!hierarchy_search && (protected_input(target) || protected_input(QApplication::focusWidget())))
        return false;
    auto context = target == &viewport_ ? InputContext::viewport : InputContext::global;
    if (hierarchy_search || qobject_cast<QTreeView*>(target))
        context = InputContext::tree;
    // The channel list belongs to the Dopesheet, so Copy, Paste and Delete act on keys there too.
    if (target->objectName() == QStringLiteral("dynamo.dopesheet") ||
        target->objectName() == QStringLiteral("dynamo.timeline.channels"))
        context = InputContext::dopesheet;
    if (target->objectName() == QStringLiteral("dynamo.graph"))
        context = InputContext::graph;
    const auto* action = shortcuts_.match(key, context);
    if (menu_navigation_ && !action && registry_.available("editor.main_menu")) {
        if (key.key() == Qt::Key_Alt && type == QEvent::KeyPress && !key.isAutoRepeat() &&
            (key.modifiers() & ~Qt::AltModifier) == Qt::NoModifier) alt_pending_ = true;
        if (key.key() == Qt::Key_F10 && key.modifiers() == Qt::NoModifier) {
            if (type == QEvent::ShortcutOverride) event->accept();
            else if (!key.isAutoRepeat()) static_cast<void>(registry_.invoke("editor.main_menu"));
            return true;
        }
    }
    if (!action || (hierarchy_search && action->id != QStringLiteral("editor.tree.search_next") &&
                    action->id != QStringLiteral("editor.tree.search_previous") &&
                    action->id != QStringLiteral("editor.tree.search_select_all")))
        return false;
    if (type == QEvent::ShortcutOverride) {
        event->accept();
        return true;
    }
    if (!key.isAutoRepeat() || action->repeat) {
        if (action->momentary)
            held_.insert_or_assign(key.key(), action->id);
        static_cast<void>(registry_.invoke(action->id));
    }
    return true;
}

GestureBinding gesture(Qt::MouseButton button, bool command, bool pan, bool zoom, bool moved, bool empty) {
    if (button == Qt::RightButton)
        return moved ? (command ? GestureBinding::zoom : GestureBinding::pan) : GestureBinding::last_tool;
    if (button == Qt::MiddleButton)
        return moved ? GestureBinding::box : GestureBinding::none;
    if (button != Qt::LeftButton)
        return GestureBinding::none;
    if (zoom || pan)
        return moved ? (zoom ? GestureBinding::zoom : GestureBinding::pan) : GestureBinding::none;
    return moved && (command || empty) ? GestureBinding::box : GestureBinding::select;
}

} // namespace foundation::input
