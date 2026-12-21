#pragma once

#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <functional>
#include <tuple>

namespace foundation {

struct EditorPreferences {
    int ghost_previous = 1;
    int ghost_next = 1;
    int ghost_spacing = 2;
    int ghost_opacity = 38;
    int ghost_past_rgb = 0xff664d;
    int ghost_future_rgb = 0x4db2ff;
    bool ghost_textured = false;
    double playback_speed = 1.0;
    int key_display_mode = 0;
};

/// Central editor preferences shared with the existing animation and viewport stores.
inline EditorPreferences read_editor_preferences(const QSettings& settings) {
    EditorPreferences result;
    result.ghost_previous = std::clamp(settings.value("ghost/v1/previous", result.ghost_previous).toInt(), 0, 8);
    result.ghost_next = std::clamp(settings.value("ghost/v1/next", result.ghost_next).toInt(), 0, 8);
    result.ghost_spacing = std::clamp(settings.value("ghost/v1/spacing", result.ghost_spacing).toInt(), 1, 30);
    result.ghost_opacity = std::clamp(settings.value("ghost/v1/opacity", result.ghost_opacity).toInt(), 0, 100);
    auto color = [](const QString& value, int fallback) {
        bool ok = false;
        const auto parsed = value.toUInt(&ok, 16);
        return ok && parsed <= 0xffffffu ? static_cast<int>(parsed) : fallback;
    };
    result.ghost_past_rgb = color(settings.value("ghost/v1/past_rgb").toString(), result.ghost_past_rgb);
    result.ghost_future_rgb = color(settings.value("ghost/v1/future_rgb").toString(), result.ghost_future_rgb);
    result.ghost_textured = settings.value("ghost/v1/textured", result.ghost_textured).toBool();
    result.playback_speed = std::clamp(settings.value("playback/v1/speed", result.playback_speed).toDouble(), 0.05, 8.0);
    result.key_display_mode = std::clamp(settings.value("timeline/keyDisplay", result.key_display_mode).toInt(), 0, 1);
    return result;
}

inline void write_editor_preferences(QSettings& settings, const EditorPreferences& preferences) {
    const auto bounded = [](int value, int low, int high) { return std::clamp(value, low, high); };
    settings.setValue("ghost/v1/previous", bounded(preferences.ghost_previous, 0, 8));
    settings.setValue("ghost/v1/next", bounded(preferences.ghost_next, 0, 8));
    settings.setValue("ghost/v1/spacing", bounded(preferences.ghost_spacing, 1, 30));
    settings.setValue("ghost/v1/opacity", bounded(preferences.ghost_opacity, 0, 100));
    settings.setValue("ghost/v1/past_rgb", QStringLiteral("%1").arg(bounded(preferences.ghost_past_rgb, 0, 0xffffff), 6, 16, QLatin1Char('0')));
    settings.setValue("ghost/v1/future_rgb", QStringLiteral("%1").arg(bounded(preferences.ghost_future_rgb, 0, 0xffffff), 6, 16, QLatin1Char('0')));
    settings.setValue("ghost/v1/textured", preferences.ghost_textured);
    settings.setValue("playback/v1/speed", std::clamp(preferences.playback_speed, 0.05, 8.0));
    settings.setValue("timeline/keyDisplay", bounded(preferences.key_display_mode, 0, 1));
    settings.sync();
}

struct EditorPreferencesControls {
    QSpinBox* previous{};
    QSpinBox* next{};
    QSpinBox* spacing{};
    QSpinBox* opacity{};
    QLineEdit* past_color{};
    QLineEdit* future_color{};
    QSpinBox* key_display{};
};

/// Opens the shared editor preferences dialog. Live changes apply immediately with a merge that keeps
/// display and shortcut settings owned by their dedicated panels.
inline bool edit_editor_preferences(QWidget* parent, QSettings& settings, const EditorPreferences& initial,
                                   std::function<void(const EditorPreferences&)> applied = {}) {
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("settings.editor.dialog"));
    dialog.setWindowTitle(QStringLiteral("Editor Preferences"));
    dialog.resize(390, 340);
    auto* layout = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout;
    layout->addLayout(form);
    const auto spin = [&](const QString& key, const QString& label, int low, int high) {
        auto* field = new QSpinBox(&dialog);
        field->setObjectName(key);
        field->setAccessibleName(label);
        field->setRange(low, high);
        form->addRow(label, field);
        return field;
    };
    EditorPreferencesControls controls{
        spin(QStringLiteral("editor.preferences.ghost_previous"), QStringLiteral("Past ghosts"), 0, 8),
        spin(QStringLiteral("editor.preferences.ghost_next"), QStringLiteral("Future ghosts"), 0, 8),
        spin(QStringLiteral("editor.preferences.ghost_spacing"), QStringLiteral("Ghost frame spacing"), 1, 30),
        spin(QStringLiteral("editor.preferences.ghost_opacity"), QStringLiteral("Ghost opacity (%)"), 0, 100),
        new QLineEdit(&dialog), new QLineEdit(&dialog),
        spin(QStringLiteral("editor.preferences.key_display"), QStringLiteral("Key display (0 all, 1 keyed)"), 0, 1)};
    for (const auto& [field, key, label] : std::array{
             std::tuple{controls.past_color, QStringLiteral("editor.preferences.ghost_past_color"), QStringLiteral("Past ghost color")},
             std::tuple{controls.future_color, QStringLiteral("editor.preferences.ghost_future_color"), QStringLiteral("Future ghost color")}}) {
        field->setObjectName(key);
        field->setAccessibleName(label);
        field->setMaxLength(7);
        form->addRow(label, field);
    }
    auto* playback = new QDoubleSpinBox(&dialog);
    playback->setObjectName(QStringLiteral("editor.preferences.playback_speed"));
    playback->setAccessibleName(QStringLiteral("Playback speed"));
    playback->setRange(0.05, 8.0);
    playback->setSingleStep(0.05);
    playback->setDecimals(3);
    form->addRow(QStringLiteral("Playback speed"), playback);
    auto* feedback = new QLabel(&dialog);
    feedback->setObjectName(QStringLiteral("editor.preferences.feedback"));
    feedback->setAccessibleName(QStringLiteral("Preferences validation"));
    feedback->setWordWrap(true);
    feedback->setTextFormat(Qt::PlainText);
    layout->addWidget(feedback);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, &dialog);
    layout->addWidget(buttons);
    const auto colors = [](int value) { return QStringLiteral("%1").arg(value, 6, 16, QLatin1Char('0')); };
    const auto load = [&](const EditorPreferences& value) {
        controls.previous->setValue(value.ghost_previous);
        controls.next->setValue(value.ghost_next);
        controls.spacing->setValue(value.ghost_spacing);
        controls.opacity->setValue(value.ghost_opacity);
        controls.past_color->setText(colors(value.ghost_past_rgb));
        controls.future_color->setText(colors(value.ghost_future_rgb));
        playback->setValue(value.playback_speed);
        controls.key_display->setValue(value.key_display_mode);
    };
    load(initial);
    const auto parse = [&](EditorPreferences& out) {
        const auto parse_color = [](const QString& text, int& color) {
            const auto cleaned = text.trimmed().remove(QLatin1Char('#'));
            bool ok = false;
            const auto value = cleaned.toUInt(&ok, 16);
            if (!ok || cleaned.size() != 6 || value > 0xffffffu) return false;
            color = static_cast<int>(value);
            return true;
        };
        out.ghost_previous = controls.previous->value();
        out.ghost_next = controls.next->value();
        out.ghost_spacing = controls.spacing->value();
        out.ghost_opacity = controls.opacity->value();
        out.playback_speed = playback->value();
        out.key_display_mode = controls.key_display->value();
        return parse_color(controls.past_color->text(), out.ghost_past_rgb) &&
               parse_color(controls.future_color->text(), out.ghost_future_rgb);
    };
    const auto validate = [&] {
        EditorPreferences candidate;
        const bool valid = parse(candidate);
        feedback->setText(valid ? QString{} : QStringLiteral("Use 6-digit RGB hex colors (for example 6644ff)."));
        if (auto* ok = buttons->button(QDialogButtonBox::Ok)) ok->setEnabled(valid);
        return valid;
    };
    for (auto* field : {controls.past_color, controls.future_color})
        QObject::connect(field, &QLineEdit::textChanged, &dialog, [&] { validate(); });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dialog, [&] {
        load(EditorPreferences{});
        validate();
    });

    QObject::connect(buttons->button(QDialogButtonBox::Ok), &QPushButton::clicked, &dialog, [&] {
        if (!validate()) return;
        EditorPreferences changed;
        if (!parse(changed)) return;
        write_editor_preferences(settings, changed);
        if (applied) applied(changed);
        dialog.accept();
    });
    QObject::connect(&dialog, &QDialog::rejected, &dialog, [&] { load(initial); });
    validate();
    return dialog.exec() == QDialog::Accepted;
}

} // namespace foundation
