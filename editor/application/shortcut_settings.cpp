#include "shortcut_settings.hpp"
#include "../input/input.hpp"

#include <QDialog>
#include <QDir>
#include <QComboBox>
#include <QInputDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QApplication>
#include <QKeyEvent>
#include <QTimer>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSettings>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

namespace foundation {
namespace {

void edit_shortcuts(QMainWindow& window, const input::ActionRegistry& registry,
                    input::ShortcutManager& manager, QSettings& settings) {
    QDialog dialog(&window);
    dialog.setWindowTitle(QStringLiteral("Keyboard Shortcuts"));
    dialog.resize(650, 560);
    auto* layout = new QVBoxLayout(&dialog);
    auto* profile_choice = new QComboBox;
    profile_choice->setObjectName("shortcutProfiles");
    profile_choice->setAccessibleName("Saved shortcut profiles");
    auto* name = new QLineEdit(manager.profile().name);
    name->setObjectName("shortcutProfileName");
    name->setAccessibleName("Shortcut profile name");
    auto* search = new QLineEdit;
    search->setObjectName("shortcutSearch");
    search->setAccessibleName("Search shortcut actions");
    search->setPlaceholderText("Search categories and actions");
    auto* rows = new QListWidget;
    rows->setObjectName("shortcutRows");
    rows->setAccessibleName("Shortcut actions");
    auto* bindings = new QPlainTextEdit;
    bindings->setObjectName("shortcutBindings");
    bindings->setAccessibleName("Bindings, one per line");
    bindings->setPlaceholderText("One binding per line. Leave empty to unassign.");
    bindings->setMaximumHeight(92);
    auto* detail = new QLabel;
    detail->setObjectName("shortcutConflict");
    detail->setWordWrap(true);
    auto* form = new QFormLayout;
    form->addRow("Saved profiles", profile_choice);
    form->addRow("Profile name", name);
    layout->addLayout(form);
    layout->addWidget(search);
    layout->addWidget(rows, 1);
    layout->addWidget(bindings);
    layout->addWidget(detail);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* apply = buttons->addButton("Update Binding", QDialogButtonBox::ActionRole);
    auto* reset = buttons->addButton("Reset Binding", QDialogButtonBox::ActionRole);
    auto* defaults = buttons->addButton("Restore DynaMo Default", QDialogButtonBox::ActionRole);
    auto* import = buttons->addButton("Import…", QDialogButtonBox::ActionRole);
    auto* export_button = buttons->addButton("Export…", QDialogButtonBox::ActionRole);
    auto* save_copy = buttons->addButton("Save as Profile", QDialogButtonBox::ActionRole);
    apply->setObjectName("shortcutApply");
    reset->setObjectName("shortcutReset");
    defaults->setObjectName("shortcutDefaults");
    import->setObjectName("shortcutImport");
    export_button->setObjectName("shortcutExport");
    save_copy->setObjectName("shortcutSaveCopy");
    layout->addWidget(buttons);

    auto pending = manager.profile();
    const auto default_name = manager.defaults().name;
    QMap<QString, QByteArray> library;
    auto reference = manager.defaults();
    reference.name = "Spine Animation";
    auto cut = std::ranges::find_if(reference.actions, [](const auto& entry) {
        return entry.category == "Selection" && entry.name == "Cut";
    });
    auto reference_cut = input::ShortcutProfile::import_text(
        "--- Selection ---\nCut: cmd + X\nCut: shift + DELETE\n");
    if (cut != reference.actions.end() && reference_cut.diagnostics.empty() && reference_cut.actions.size() == 1) {
        *cut = std::move(reference_cut.actions.front());
        library.insert(reference.name, reference.serialize());
    }
    const auto stored = settings.value("input/v1/profiles").toMap();
    for (auto entry = stored.cbegin(); entry != stored.cend(); ++entry) {
        const auto profile = input::ShortcutProfile::deserialize(entry.value().toByteArray());
        if (profile && profile->diagnostics.empty() && profile->name == entry.key() && entry.key() != default_name)
            library.insert(entry.key(), entry.value().toByteArray());
    }
    if (pending.name != default_name && !library.contains(pending.name))
        library.insert(pending.name, pending.serialize());
    const auto refresh_profiles = [&] {
        const QSignalBlocker block(profile_choice);
        profile_choice->clear();
        profile_choice->addItem(default_name);
        profile_choice->addItems(library.keys());
        profile_choice->setCurrentIndex(profile_choice->findText(pending.name, Qt::MatchFixedString | Qt::MatchCaseSensitive));
    };
    const auto find = [](const auto& profile, const QString& category, const QString& action) {
        return std::ranges::find_if(profile.actions, [&](const auto& item) {
            return item.category == category && item.name == action;
        });
    };
    const auto conflicts = [&] {
        input::ShortcutManager preview(registry, manager.defaults());
        preview.use_profile(pending);
        const auto ties = preview.conflicts();
        detail->setText(ties.isEmpty() ? QStringLiteral("No bindings tie in the same context.")
                                      : QStringLiteral("Conflicts block dispatch at equal context precedence. %1").arg(ties.join(", ")));
    };
    const auto fill = [&] {
        rows->clear();
        for (auto index = std::size_t{}; index < pending.actions.size(); ++index) {
            const auto& action = pending.actions[index];
            const auto label = action.category + "  /  " + action.name;
            if (!label.contains(search->text(), Qt::CaseInsensitive)) continue;
            auto* row = new QListWidgetItem(label, rows);
            row->setData(Qt::UserRole, QVariant::fromValue(static_cast<qulonglong>(index)));
        }
        if (rows->count()) rows->setCurrentRow(0);
        conflicts();
    };
    const auto include_actions = [&] {
        const auto ensure = [&](const QString& category, const QString& action) {
            if (find(pending, category, action) == pending.actions.end())
                pending.actions.push_back({category, action, {}, {}});
        };
        for (const auto& entry : manager.defaults().actions) ensure(entry.category, entry.name);
        for (const auto& [id, action] : registry.actions())
            if (action.reference.isEmpty()) ensure(QStringLiteral("DynaMo"), id);
    };
    const auto selected = [&]() -> input::ReferenceAction* {
        const auto* row = rows->currentItem();
        if (!row) return nullptr;
        return &pending.actions[static_cast<std::size_t>(row->data(Qt::UserRole).toULongLong())];
    };
    QObject::connect(rows, &QListWidget::currentItemChanged, &dialog, [&] {
        const auto* action = selected();
        bindings->setPlainText(action ? action->original.join('\n') : QString{});
    });
    QObject::connect(search, &QLineEdit::textChanged, &dialog, fill);
    const auto update = [&] {
        auto* action = selected();
        if (!action) return true;
        const auto typed = bindings->toPlainText();
        if (typed == action->original.join('\n')) return true;
        QString source = "--- " + action->category + " ---\n";
        for (const auto& line : typed.split('\n'))
            source += action->name + ": " + line + '\n';
        auto parsed = input::ShortcutProfile::import_text(source);
        if (!parsed.diagnostics.empty() || parsed.actions.size() != 1) {
            detail->setText(parsed.diagnostics.empty() ? QStringLiteral("Invalid binding.")
                                                      : parsed.diagnostics.front().detail);
            return false;
        }
        if (name->text() == default_name)
            name->setText(QStringLiteral("Custom"));
        if (pending.name == default_name) pending.name = name->text();
        *action = std::move(parsed.actions.front());
        conflicts();
        return true;
    };
    QObject::connect(apply, &QPushButton::clicked, &dialog, [&] { update(); });
    QObject::connect(reset, &QPushButton::clicked, &dialog, [&] {
        auto* action = selected();
        if (!action) return;
        const auto original = find(manager.defaults(), action->category, action->name);
        if (original == manager.defaults().actions.end()) {
            action->bindings.clear();
            action->original.clear();
        } else {
            *action = *original;
        }
        bindings->setPlainText(action->original.join('\n'));
        conflicts();
    });
    const auto load = [&](input::ShortcutProfile profile) {
        pending = std::move(profile);
        name->setText(pending.name);
        include_actions();
        refresh_profiles();
        fill();
    };
    QObject::connect(defaults, &QPushButton::clicked, &dialog, [&] { load(manager.defaults()); });
    QObject::connect(import, &QPushButton::clicked, &dialog, [&] {
        QFile file(QFileDialog::getOpenFileName(&dialog, "Import Shortcut Profile"));
        if (file.fileName().isEmpty()) return;
        if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) {
            detail->setText(QStringLiteral("Could not read the selected profile."));
            return;
        }
        const auto data = file.readAll();
        auto profile = data.trimmed().startsWith('{') ? input::ShortcutProfile::deserialize(data)
            : std::optional{input::ShortcutProfile::import_text(QString::fromUtf8(data))};
        if (!profile || profile->actions.empty() || !profile->diagnostics.empty()) {
            detail->setText(QStringLiteral("The profile contains invalid bindings or has no actions."));
            return;
        }
        if (profile->name == default_name) profile->name = QStringLiteral("Imported");
        load(std::move(*profile));
    });
    const auto update_profile = [&] {
        if (!update()) return false;
        const auto requested = name->text().trimmed();
        if (requested.isEmpty()) {
            detail->setText(QStringLiteral("Enter a profile name."));
            return false;
        }
        if (requested == default_name && pending.name != default_name) {
            detail->setText(QStringLiteral("The built-in profile name is reserved."));
            return false;
        }
        pending.name = requested;
        return true;
    };
    const auto remember = [&] {
        if (pending.name != default_name)
            library.insert(pending.name, pending.serialize());
    };
    QObject::connect(profile_choice, &QComboBox::textActivated, &dialog, [&](const QString& selected_name) {
        if (!update_profile()) {
            refresh_profiles();
            return;
        }
        remember();
        if (selected_name == default_name) load(manager.defaults());
        else if (auto profile = input::ShortcutProfile::deserialize(library.value(selected_name))) load(std::move(*profile));
    });
    QObject::connect(save_copy, &QPushButton::clicked, &dialog, [&] {
        if (!update_profile()) return;
        bool confirmed = false;
        const auto copy = QInputDialog::getText(&dialog, "Save Shortcut Profile", "New profile name",
                                               QLineEdit::Normal, {}, &confirmed).trimmed();
        if (!confirmed) return;
        if (copy.isEmpty() || copy == default_name || library.contains(copy)) {
            detail->setText(QStringLiteral("Enter a new, unique custom profile name."));
            return;
        }
        remember();
        pending.name = copy;
        name->setText(copy);
        remember();
        refresh_profiles();
    });
    QObject::connect(export_button, &QPushButton::clicked, &dialog, [&] {
        if (!update_profile()) return;
        const auto path = QFileDialog::getSaveFileName(&dialog, "Export Shortcut Profile", "Shortcuts.json");
        if (path.isEmpty()) return;
        QSaveFile file(path);
        const auto bytes = pending.serialize();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            detail->setText(QStringLiteral("Could not save the selected profile."));
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (update_profile()) dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    include_actions();
    refresh_profiles();
    fill();
    if (dialog.exec() == QDialog::Accepted) {
        remember();
        QVariantMap saved;
        for (auto entry = library.cbegin(); entry != library.cend(); ++entry)
            saved.insert(entry.key(), entry.value());
        settings.setValue("input/v1/profiles", saved);
        if (pending.name == default_name) {
            settings.remove("input/v1/profile");
            manager.reset();
        } else {
            settings.setValue("input/v1/profile", pending.serialize());
            manager.use_profile(std::move(pending));
        }
    }
}

} // namespace

bool exercise_shortcut_settings(const input::ActionRegistry& actions, const input::ShortcutManager& manager,
                                const QSettings& settings) {
    const auto open = [&](const auto& workflow) {
        bool completed = false;
        QTimer::singleShot(0, qApp, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            completed = workflow(*dialog);
            if (dialog->isVisible()) dialog->reject();
        });
        return actions.invoke(QStringLiteral("settings.shortcuts")) && completed;
    };
    const auto select = [](QDialog& dialog, const QString& label) {
        auto* rows = dialog.findChild<QListWidget*>("shortcutRows");
        const auto matches = rows->findItems(label, Qt::MatchExactly);
        if (matches.size() != 1) return false;
        rows->setCurrentItem(matches.front());
        return true;
    };
    const auto button = [](QDialog& dialog, const char* name) {
        dialog.findChild<QPushButton*>(name)->click();
    };
    const auto accept = [](QDialog& dialog) {
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        return dialog.result() == QDialog::Accepted;
    };
    const auto switch_to = [](QDialog& dialog, const QString& name) {
        auto* profiles = dialog.findChild<QComboBox*>("shortcutProfiles");
        const auto row = profiles->findText(name);
        if (row < 0) return false;
        profiles->setCurrentIndex(row);
        return QMetaObject::invokeMethod(profiles, "textActivated", Qt::DirectConnection, Q_ARG(QString, name));
    };
    const auto choose_file = [&](QDialog& dialog, const char* operation, const QString& file) {
        bool chosen = false;
        QTimer::singleShot(0, qApp, [&] {
            auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if (!picker) return;
            const QFileInfo target(file);
            picker->setDirectory(target.absolutePath());
            auto* path = picker->findChild<QLineEdit*>("fileNameEdit");
            if (path) path->setText(target.fileName());
            else picker->selectFile(target.fileName());
            QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
            chosen = picker->result() == QDialog::Accepted;
            if (picker->isVisible()) picker->reject();
        });
        button(dialog, operation);
        return chosen;
    };
    const auto check_key = [&](Qt::Key code, const char* id) {
        const QKeyEvent key(QEvent::KeyPress, code, input::primary_modifier());
        const auto* action = manager.match(key, input::InputContext::viewport);
        return id ? action && action->id == QString::fromLatin1(id) : action == nullptr;
    };
    const auto default_bytes = manager.defaults().serialize();
    const auto fail = [](const char* step) { qWarning("Shortcut settings workflow failed at %s", step); return false; };
    const auto file = QFileInfo(settings.fileName()).absolutePath() + "/Exported.json";
    if (!open([&](QDialog& dialog) {
            dialog.findChild<QLineEdit*>("shortcutSearch")->setText("General  /  Undo");
            if (!select(dialog, "General  /  Undo")) return fail("select Undo");
            auto* bindings = dialog.findChild<QPlainTextEdit*>("shortcutBindings");
            bindings->setPlainText("cmd + F11\ncmd + F12");
            button(dialog, "shortcutApply");
            dialog.findChild<QLineEdit*>("shortcutSearch")->clear();
            if (!select(dialog, "General  /  Redo")) return fail("select Redo");
            bindings->setPlainText("cmd + F11");
            button(dialog, "shortcutApply");
            auto* detail = dialog.findChild<QLabel*>("shortcutConflict");
            if (!detail->text().contains("Global: ") || !detail->text().contains("history.undo")) return fail("conflict explanation");
            const auto proof = qEnvironmentVariable("DYNAMO_PHASE07_PROOF");
            if (!proof.isEmpty() && !dialog.grab().save(QDir(proof).filePath("shortcut-conflict.bmp"), "BMP"))
                return fail("shortcut capture");
            button(dialog, "shortcutReset");
            if (detail->text().contains("history.undo")) return fail("conflict reset");
            if (!select(dialog, "General  /  Undo")) return fail("select Undo");
            if (!choose_file(dialog, "shortcutExport", file)) return fail("export chooser");
            return accept(dialog);
        }) || !check_key(Qt::Key_F11, "history.undo") || !check_key(Qt::Key_F12, "history.undo"))
        return fail("custom dispatch or selection");
    QFile exported(file);
    if (!exported.open(QIODevice::ReadOnly)) return fail("exported file");
    const auto roundtrip = input::ShortcutProfile::deserialize(exported.readAll());
    if (!roundtrip || roundtrip->serialize() != manager.profile().serialize()) return fail("export roundtrip");
    const auto imported = QFileInfo(settings.fileName()).absolutePath() + "/Future.txt";
    QFile source(imported);
    if (!source.open(QIODevice::WriteOnly) ||
        source.write("--- General ---\nUndo:\n--- Future ---\nNew Action: NUMPAD_7\n") < 0)
        return false;
    source.close();
    if (!open([&](QDialog& dialog) {
            return choose_file(dialog, "shortcutImport", imported) && select(dialog, "Future  /  New Action")
                && accept(dialog);
        }) || !check_key(Qt::Key_Z, nullptr) || manager.profile().name != "Imported")
        return fail("import or unassignment");
    if (!open([&](QDialog& dialog) { return switch_to(dialog, "Custom") && accept(dialog); }) ||
        !check_key(Qt::Key_F12, "history.undo"))
        return fail("custom dispatch or selection");
    if (!open([&](QDialog& dialog) {
            button(dialog, "shortcutDefaults");
            return accept(dialog);
        }) || !check_key(Qt::Key_Z, "history.undo") || !check_key(Qt::Key_F11, nullptr))
        return fail("restore default");
    if (!open([&](QDialog& dialog) {
            return switch_to(dialog, "Spine Animation") && accept(dialog);
        })) return fail("activate Spine Animation preset");
    const QKeyEvent cut_key(QEvent::KeyPress, Qt::Key_Delete, Qt::ShiftModifier);
    const auto* cut_action = manager.match(cut_key, input::InputContext::dopesheet);
    if (!cut_action || cut_action->id != "animation.cut.dopesheet") return fail("preset alternate Cut");
    if (!open([&](QDialog& dialog) {
            return switch_to(dialog, manager.defaults().name) && accept(dialog);
        })) return fail("restore DynaMo after preset");
    const QSettings reopened(settings.fileName(), QSettings::IniFormat);
    const auto library = reopened.value("input/v1/profiles").toMap();
    const auto preserved = input::ShortcutProfile::deserialize(library.value("Imported").toByteArray());
    const bool verified = library.contains("Custom") && preserved &&
        std::ranges::any_of(preserved->actions, [](const auto& entry) {
            return entry.category == "Future" && entry.name == "New Action" &&
                   entry.original == QStringList{"NUMPAD_7"};
        }) && manager.defaults().serialize() == default_bytes && !reopened.contains("input/v1/profile");
    if (verified) qInfo("Shortcut workflow verified conflicts, reset, import, export, profile switching and persistence");
    return verified;
}

QMenu& register_shortcut_settings(QMainWindow& window, input::ActionRegistry& actions,
                                input::ShortcutManager& manager, QSettings& settings,
                                std::function<void()> profile_changed) {
    QMenu* menu = nullptr;
    for (auto* item : window.menuBar()->actions())
        if (auto* existing = item->menu(); existing && existing->title() == QStringLiteral("Settings")) {
            menu = existing;
            break;
        }
    if (!menu) menu = window.menuBar()->addMenu(QStringLiteral("Settings"));
    actions.menu(*menu, {"settings.shortcuts", "Keyboard Shortcuts…", "Settings", {},
                         input::InputContext::global, false, false, [&, profile_changed](input::Trigger) {
                             edit_shortcuts(window, actions, manager, settings);
                             if (profile_changed) profile_changed();
                         }});
    return *menu;
}

} // namespace foundation
