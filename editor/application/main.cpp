#include "../input/input.hpp"
#include "../viewport/viewport.hpp"
#include "animation_bar.hpp"
#include "animation_panel.hpp"
#ifdef FOUNDATION_VIEWPORT_FORMAT
#include "agent_panel.hpp"
#include "local_socket.hpp"
#include "mcp_server.hpp"
#endif
#include "mesh_editor.hpp"
#include "image_trace_bar.hpp"
#include "../viewport/surface.hpp"
#include "uv_panel.hpp"
#include "pick_bar.hpp"
#include "settings_bar.hpp"
#include "weight_fix_bar.hpp"
#include "foundation/core.hpp"
#include "rig_controls.hpp"
#include "workspaces.hpp"
#include "display_settings.hpp"
#include "editor_preferences.hpp"
#include "diagnostics_model.hpp"
#include "editor_style.hpp"
#ifdef Q_OS_MACOS
#include "dock_reopen_macos.hpp"
#endif
#include "shortcut_settings.hpp"
#include "renderer/png.hpp"
#include "renderer/scene_renderer.hpp"
#include "atlas_export.hpp"
#include "runtime_export.hpp"
#include "animated_export.hpp"
#include "psd_import.hpp"
#ifdef FOUNDATION_VIEWPORT_FORMAT
#include "batch_pipeline.hpp"
#include "runtime_preview.hpp"
#endif
#ifdef FOUNDATION_PYTHON
#include "python_console.hpp"
#endif
#include "menu_organizer.hpp"
#include "project_bar.hpp"
#include "command_search.hpp"
#include "../input/command_catalog.hpp"
#include <QSettings>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QStandardPaths>
#include <QUuid>
#include <QSaveFile>

#include <QApplication>
#include <QAbstractButton>
#include <QDateTime>
#include <QCloseEvent>
#include <QDebug>
#include <QDockWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QPushButton>
#include <set>
#include <QLineEdit>
#include <QCheckBox>
#include <QEventLoop>
#include <QPointer>
#include <QLabel>
#include <QToolButton>
#include <QInputDialog>
#include <QImage>
#include <QPixmap>
#include <QListWidget>
#include <QVBoxLayout>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLocale>
#include <QFileDialog>
#include <QComboBox>
#include <QScrollArea>
#include <QFormLayout>
#include <QFileInfo>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>
#include <QTimer>
#include <algorithm>
#include <functional>

namespace {

// A native popup can remain above other applications after its owner loses focus.
class MenuActivationGuard final : public QObject {
  public:
    explicit MenuActivationGuard(QApplication& app) {
        connect(&app, &QGuiApplication::applicationStateChanged, this, [](Qt::ApplicationState state) {
            if (state != Qt::ApplicationActive) dismiss_menus();
        });
        app.installEventFilter(this);
    }

  private:
    static void dismiss_menus() {
        while (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
            menu->close();
            if (QApplication::activePopupWidget() == menu) break;
        }
    }

    bool eventFilter(QObject* target, QEvent* event) override {
        if (event->type() == QEvent::Show && QGuiApplication::applicationState() != Qt::ApplicationActive) {
            // A delayed click or accessibility action can arrive after deactivation.
            // Let the native show and any pending application activation finish first.
            if (auto* menu = qobject_cast<QMenu*>(target))
                QTimer::singleShot(0, menu, [menu] {
                    if (menu->isVisible() && QGuiApplication::applicationState() != Qt::ApplicationActive)
                        dismiss_menus();
                });
        }
        return false;
    }
};

// Some systems use a decimal comma. Qt reads a typed point there as a group separator and turns 1.5 into 15.
class DecimalPointInput final : public QObject {
  public:
    explicit DecimalPointInput(QApplication& app) {
        auto locale = QLocale();
        // Pasted text with a point is refused instead of misread.
        locale.setNumberOptions(locale.numberOptions() | QLocale::RejectGroupSeparator);
        QLocale::setDefault(locale);
        app.installEventFilter(this);
    }

  private:
    bool eventFilter(QObject* target, QEvent* event) override {
        if (event->type() != QEvent::KeyPress) return false;
        const auto& key = *static_cast<QKeyEvent*>(event);
        if (key.text() != QLatin1String(".") || !target->isWidgetType()) return false;
        const auto* field = qobject_cast<QDoubleSpinBox*>(target);
        if (!field) field = qobject_cast<QDoubleSpinBox*>(target->parent());
        if (!field) return false;
        const auto point = field->locale().decimalPoint();
        if (point == key.text()) return false;
        QKeyEvent typed(QEvent::KeyPress, key.key(), key.modifiers(), point, key.isAutoRepeat());
        QCoreApplication::sendEvent(target, &typed);
        return true;
    }
};

// Installed only for traced native smoke runs. Each run has one host, container and viewport.
class MeshWindowTrace final : public QObject {
  public:
    MeshWindowTrace(QWidget& host, QWidget& container, foundation::Viewport& viewport)
        : host_(host), container_(container), viewport_(viewport) {
        host_.installEventFilter(this);
        container_.installEventFilter(this);
        viewport_.installEventFilter(this);
    }

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        switch (event->type()) {
        case QEvent::Expose:
        case QEvent::Show:
        case QEvent::Hide:
        case QEvent::Resize:
        case QEvent::WindowActivate:
        case QEvent::WindowDeactivate:
        case QEvent::WindowStateChange:
        case QEvent::PlatformSurface:
            if (remaining_ > 0) {
                --remaining_;
                qInfo() << "Mesh window trace" << event->type()
                        << (watched == &host_ ? "host" : watched == &container_ ? "container" : "viewport")
                        << "host" << static_cast<const void*>(&host_) << "viewport" << static_cast<const void*>(&viewport_)
                        << "session" << viewport_.project_session() << "app" << QGuiApplication::applicationState()
                        << "host visible" << host_.isVisible() << "active" << host_.isActiveWindow()
                        << "container visible" << container_.isVisible()
                        << "viewport visible" << viewport_.isVisible() << "exposed" << viewport_.isExposed()
                        << "size" << viewport_.size();
            }
            break;
        default:
            break;
        }
        return false;
    }

  private:
    QWidget& host_;
    QWidget& container_;
    foundation::Viewport& viewport_;
    int remaining_ = 64;
};

using foundation::DisplayOption;
using foundation::DisplayPreferences;
using foundation::display_options;
using foundation::read_display_preferences;

void register_editor_preferences(QMenu& menu, foundation::input::ActionRegistry& actions,
                                 QSettings& settings, QWidget& owner,
                                 std::function<void(const foundation::EditorPreferences&)> on_applied = {}) {
    using namespace foundation;
    using namespace input;
    actions.menu(menu, {"settings.editor", "Editor Preferences…", "Settings", {},
        InputContext::global, false, false, [&, on_applied](Trigger) {
            edit_editor_preferences(&owner, settings, foundation::read_editor_preferences(settings),
                                    [&](const foundation::EditorPreferences& changed) {
                if (on_applied) on_applied(changed);
            });
        }});
}

void register_display_settings(QMenu& menu, foundation::input::ActionRegistry& actions,
                               foundation::Viewport& viewport, QSettings& settings,
                               std::function<void()> on_changed = {}) {
    using namespace foundation::input;
    viewport.set_display_preferences(read_display_preferences(settings));
    actions.menu(menu, {"settings.viewport", "Viewport Preferences…", "Settings", {},
        InputContext::global, false, false, [&, on_changed](Trigger) {
            QDialog dialog(&menu);
            dialog.setWindowTitle("Viewport Preferences");
            dialog.setObjectName("settings.viewport.dialog");
            QVBoxLayout layout(&dialog);
            std::array<QCheckBox*, display_options.size()> fields{};
            const auto load = [&](DisplayPreferences preferences) {
                for (std::size_t i = 0; i < fields.size(); ++i)
                    fields[i]->setChecked(preferences.*display_options[i].field);
            };
            for (std::size_t i = 0; i < fields.size(); ++i) {
                const auto& option = display_options[i];
                fields[i] = new QCheckBox(QString::fromLatin1(option.label), &dialog);
                fields[i]->setObjectName(QString::fromLatin1(option.key));
                fields[i]->setAccessibleName(fields[i]->text());
                layout.addWidget(fields[i]);
            }
            load(viewport.display_preferences());
            QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, &dialog);
            layout.addWidget(&buttons);
            QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            QObject::connect(buttons.button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dialog,
                             [&] { load(DisplayPreferences{}); });
            if (dialog.exec() != QDialog::Accepted) return;
            DisplayPreferences preferences;
            for (std::size_t i = 0; i < fields.size(); ++i)
                preferences.*display_options[i].field = fields[i]->isChecked();
            foundation::write_display_preferences(settings, preferences);
            viewport.set_display_preferences(preferences);
            if (on_changed) on_changed();
        }});
}

class EditorWindow final : public QMainWindow {
  public:
    foundation::ui::ProjectBar* project_bar = nullptr;
    foundation::Viewport* viewport = nullptr;
    QSettings* editor_settings = nullptr;
    foundation::Workspaces* workspace_controller = nullptr;
#ifdef FOUNDATION_VIEWPORT_FORMAT
    foundation::AgentPanel* agent_panel = nullptr;
#endif

#ifdef FOUNDATION_VIEWPORT_FORMAT
    void export_png_frames() {
        using namespace foundation;
        QDialog dialog(this);
        dialog.setWindowTitle("Export Frames or Animation");
        QFormLayout form(&dialog);
        QLineEdit destination(QFileInfo(viewport->project_path()).absoluteDir().filePath("Frames"), &dialog);
        QComboBox clips(&dialog);
        std::vector<ObjectId> ids{{}};
        clips.addItem("Setup still");
        for (const auto id : viewport->document().children()) {
            const auto record = viewport->document().object(id);
            if (record && std::holds_alternative<AnimationDefinition>(record->rig)) {
                ids.push_back(id);
                clips.addItem(QString::fromStdString(record->name));
            }
        }
        QSpinBox width(&dialog), height(&dialog), fps(&dialog), first(&dialog), last(&dialog);
        for (auto* size : {&width, &height}) size->setRange(1, 4096);
        width.setValue(1920); height.setValue(1080);
        fps.setRange(1, 240); fps.setValue(24);
        for (auto* frame : {&first, &last}) frame->setRange(0, 1000000);
        QCheckBox transparent("Transparent background", &dialog);
        transparent.setChecked(true);
        QComboBox format(&dialog);
        format.addItems({"PNG frames", "Transparent APNG", "WebM (VP9 / Opus)", "OpenRaster layered frame"});
        QLineEdit encoder(&dialog);
        encoder.setPlaceholderText("Absolute path to an installed FFmpeg executable");
        form.addRow("Format", &format);
        form.addRow("Output path", &destination);
        form.addRow("FFmpeg executable", &encoder);
        form.setRowVisible(&encoder, false);
        connect(&format, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
            form.setRowVisible(&encoder, index == 1 || index == 2);
            last.setEnabled(index != 3);
            transparent.setEnabled(index == 0);
            destination.setText(QFileInfo(viewport->project_path()).absoluteDir().filePath(
                index == 0 ? "Frames" : index == 1 ? "Animation.png" : index == 2 ? "Animation.webm" : "Frame.ora"));
        });
        form.addRow("Clip", &clips);
        form.addRow("Width", &width);
        form.addRow("Height", &height);
        form.addRow("Frames per second", &fps);
        form.addRow("First frame (inclusive)", &first);
        form.addRow("Last frame (inclusive)", &last);
        form.addRow(&transparent);
        QLabel feedback(&dialog);
        feedback.setTextFormat(Qt::PlainText);
        feedback.setWordWrap(true);
        form.addRow(&feedback);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        buttons.button(QDialogButtonBox::Ok)->setText("Export");
        form.addRow(&buttons);
        const auto session = viewport->project_session();
        const auto stamp = viewport->document().revision();
        connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            if (session != viewport->project_session() || stamp != viewport->document().revision()) {
                feedback.setText("The project changed. Reopen the export dialog.");
                return;
            }
            const auto clip = ids.at(static_cast<std::size_t>(clips.currentIndex()));
            const auto kind = format.currentIndex();
            const auto error = kind == 0 ? viewport->export_png_frames(destination.text(), clip,
                width.value(), height.value(), fps.value(), first.value(), last.value(), transparent.isChecked()) :
                kind == 3 ? viewport->export_openraster(destination.text(), clip, width.value(), height.value(), fps.value(), first.value()) :
                foundation::editor::export_animated(*viewport, destination.text(), encoder.text(), clip,
                    width.value(), height.value(), fps.value(), first.value(), last.value(), kind == 2);
            if (error.isEmpty()) dialog.accept();
            else feedback.setText(error);
        });
        dialog.exec();
    }

    bool exercise_png_export() {
        using namespace foundation;
        const auto fail = [](int line) { qWarning() << "PNG/OpenRaster export smoke failed at" << line; return false; };
        QTemporaryDir directory;
        if (!directory.isValid()) return fail(__LINE__);
        viewport->new_project();
        auto& project = viewport->document();
        const auto project_file = directory.filePath("Export.dynamo");
        const auto texture = render::encode_png(render::Image{1, 1, {200, 80, 40, 128}});
        QFile source(directory.filePath("Sprite.png"));
        if (texture.empty() || !source.open(QIODevice::WriteOnly) ||
            source.write(reinterpret_cast<const char*>(texture.data()), static_cast<qint64>(texture.size())) !=
                static_cast<qint64>(texture.size())) return fail(__LINE__);
        source.close();
        RegionDefinition region;
        region.dimensions = {12, 12};
        const auto fixture = project.execute(std::vector<ProjectCommand>{
            RegisterAsset{"Sprite.png", {}},
            CreateObject{"Export rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Bone", rig_transaction_ref(1), {}, {}, BoneDefinition{}},
            CreateObject{"Slot", rig_transaction_ref(2), {}, {}, SlotDefinition{0, "Sprite"}},
            CreateObject{"Sprite", rig_transaction_ref(3), {}, {}, region, {}, 0},
            CreateObject{"Skin", rig_transaction_ref(1), {}, {}, SkinDefinition{true, {
                {rig_transaction_ref(3), "Sprite", rig_transaction_ref(4)}}}},
            CreateObject{"Clip", {}, {}, {}, AnimationDefinition{rig_transaction_ref(1), 48000, 24, {}, {
                {rig_transaction_ref(2), AnimationChannel::translation_x, {{1, 4000, -20.}, {2, 6000, 20.}}}}}}});
        if (!fixture || !viewport->save_project(project_file)) return fail(__LINE__);
        const auto stamp = project.revision();
        const auto path = directory.filePath("frames");
        const auto error = viewport->export_png_frames(path, fixture->created_objects.back(), 64, 32, 24, 2, 3, true);
        if (!error.isEmpty()) { qWarning() << error; return fail(__LINE__); }
        std::array<double, 2> centers{};
        for (std::size_t frame = 0; frame < centers.size(); ++frame) {
            const auto name = frame == 0 ? "frame-000002.png" : "frame-000003.png";
            QFile png(QDir(path).filePath(QString::fromLatin1(name)));
            if (!png.open(QIODevice::ReadOnly)) return fail(__LINE__);
            const auto bytes = png.readAll();
            const auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                                  static_cast<std::size_t>(bytes.size())});
            if (!image || image->width != 64 || image->height != 32 || image->rgba[3] != 0) return fail(__LINE__);
            unsigned visible = 0;
            for (std::size_t i = 0; i < image->rgba.size(); i += 4) {
                if (image->rgba[i + 3] == 0) continue;
                if (std::abs(static_cast<int>(image->rgba[i + 3]) - 128) > 1 ||
                    std::abs(static_cast<int>(image->rgba[i]) - 200) > 3) return fail(__LINE__);
                centers[frame] += static_cast<double>((i / 4) % image->width);
                ++visible;
            }
            if (!visible) return fail(__LINE__);
            centers[frame] /= visible;
        }
        if (!(centers[0] < centers[1]) || project.revision() != stamp || QDir(path).entryList(QDir::Files).size() != 2) return fail(__LINE__);
        if (const auto encoder = qEnvironmentVariable("DYNAMO_TEST_FFMPEG"); !encoder.isEmpty()) {
            const auto clip = fixture->created_objects.back();
            const PcmWave wave{48000, 1, std::vector<std::int16_t>(48000, 4096)};
            const auto samples = encode_timeline_wav(wave, 0, 48000);
            QFile audio(directory.filePath("Audio.wav"));
            if (!samples || !audio.open(QIODevice::WriteOnly) ||
                audio.write(reinterpret_cast<const char*>(samples->data()), static_cast<qint64>(samples->size())) !=
                    static_cast<qint64>(samples->size())) return fail(__LINE__);
            audio.close();
            if (!project.execute(std::vector<ProjectCommand>{RegisterAsset{"Audio.wav", {}}, AssignAsset{clip, {}, 0}}))
                return fail(__LINE__);
            for (const bool webm : {false, true}) {
                const auto output = directory.filePath(webm ? "Animation.webm" : "Animation.png");
                const auto problem = editor::export_animated(*viewport, output, encoder, clip, 64, 32, 24, 2, 4, webm);
                if (!problem.isEmpty()) { qWarning() << problem; return fail(__LINE__); }
                QProcess decoder;
                decoder.start(encoder, webm ? QStringList{"-v", "info", "-i", output, "-map", "0:v", "-map", "0:a", "-f", "null", "-"}
                                            : QStringList{"-v", "info", "-i", output, "-f", "rawvideo", "-pix_fmt", "rgba", "-"});
                if (!decoder.waitForFinished(5000) || decoder.exitStatus() != QProcess::NormalExit || decoder.exitCode() != 0)
                    return fail(__LINE__);
                const auto report = decoder.readAllStandardError();
                if (webm) {
                    if (!report.contains("Video: vp9") || !report.contains("Audio: opus")) return fail(__LINE__);
                } else {
                    const auto pixels = decoder.readAllStandardOutput();
                    if (!report.contains("Video: apng") || pixels.size() != 3 * 64 * 32 * 4 || pixels.at(3) != 0)
                        return fail(__LINE__);
                    bool partial_alpha = false;
                    for (qsizetype i = 3; i < pixels.size(); i += 4)
                        partial_alpha |= static_cast<unsigned char>(pixels.at(i)) == 128;
                    if (!partial_alpha) return fail(__LINE__);
                }
            }
            qInfo("Native transparent APNG and VP9/Opus WebM export verified");
        }
        const auto rig_id = fixture->created_objects[0];
        const auto clip_id = fixture->created_objects.back();
        const auto asset_id = fixture->created_assets.front();
        const auto skin_id = fixture->created_objects[4];
        auto skin = std::get<SkinDefinition>(project.object(skin_id)->rig);
        skin.entries.push_back({rig_transaction_ref(1), "Mask", rig_transaction_ref(3)});
        skin.entries.push_back({rig_transaction_ref(2), "Top", rig_transaction_ref(4)});
        const auto layers = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Mask bone", rig_id, {}, {}, BoneDefinition{}},
            CreateObject{"Mask slot", rig_transaction_ref(0), {}, {}, SlotDefinition{1, "Mask"}},
            CreateObject{"Top slot", fixture->created_objects[1], {}, {}, SlotDefinition{2, "Top"}},
            CreateObject{"Mask", rig_transaction_ref(1), {}, {}, ClippingAttachmentDefinition{
                {{-100, -100}, {-20, -100}, {-20, 100}, {-100, 100}}, rig_transaction_ref(2)}},
            CreateObject{"Top artwork", rig_transaction_ref(2), {}, asset_id, region},
            UpdateRig{skin_id, skin}});
        if (!layers) { qWarning() << QString::fromStdString(layers.error().detail); return fail(__LINE__); }
        const auto ora_revision = project.revision();
        const auto ora = directory.filePath("Frame.ora");
        if (const auto problem = viewport->export_openraster(ora, clip_id, 512, 256, 24, 2);
            !problem.isEmpty()) { qWarning() << problem; return fail(__LINE__); }
        QFile archive(ora);
        if (!archive.open(QIODevice::ReadOnly)) return fail(__LINE__);
        const auto entries = archive.readAll();
        if (!entries.startsWith("PK") || !entries.contains("image/openraster") ||
            !entries.contains("mergedimage.png") || !entries.contains("stack.xml") ||
            !entries.contains("Sprite") || !entries.contains("svg:src-over") ||
            entries.indexOf("Top artwork") < 0 || entries.indexOf("Top artwork") > entries.indexOf("Sprite") ||
            project.revision() != ora_revision) return fail(__LINE__);
#ifdef __APPLE__
        QProcess unzip;
        unzip.start("/usr/bin/unzip", {"-t", ora});
        if (!unzip.waitForFinished(3000) || unzip.exitStatus() != QProcess::NormalExit || unzip.exitCode() != 0)
            return fail(__LINE__);
        unzip.start("/usr/bin/unzip", {"-p", ora, "data/layer0.png"});
        if (!unzip.waitForFinished(3000) || unzip.exitStatus() != QProcess::NormalExit || unzip.exitCode() != 0)
            return fail(__LINE__);
        const auto png = unzip.readAllStandardOutput();
        const auto layer = render::decode_png({reinterpret_cast<const std::uint8_t*>(png.constData()),
                                               static_cast<std::size_t>(png.size())});
        if (!layer || layer->width != 512 || layer->height != 256 || layer->rgba[3] != 0) return fail(__LINE__);
        const auto alpha_count = [](const render::Image& image) {
            unsigned count = 0;
            for (std::size_t pixel = 3; pixel < image.rgba.size(); pixel += 4)
                count += image.rgba[pixel] == 128;
            return count;
        };
        unzip.start("/usr/bin/unzip", {"-p", ora, "data/layer1.png"});
        if (!unzip.waitForFinished(3000) || unzip.exitStatus() != QProcess::NormalExit || unzip.exitCode() != 0)
            return fail(__LINE__);
        const auto full_png = unzip.readAllStandardOutput();
        const auto full = render::decode_png({reinterpret_cast<const std::uint8_t*>(full_png.constData()),
                                              static_cast<std::size_t>(full_png.size())});
        if (!full || alpha_count(*layer) == 0 || alpha_count(*layer) >= alpha_count(*full)) {
            qWarning() << "OpenRaster clipped and unclipped pixel counts" << alpha_count(*layer) << (full ? alpha_count(*full) : 0);
            return fail(__LINE__);
        }
#endif
        const auto top_slot = layers->created_objects[2];
        auto blend = std::get<SlotDefinition>(project.object(top_slot)->rig);
        blend.blend = RigBlend::multiply;
        const auto unsupported = directory.filePath("Unsupported.ora");
        if (!project.execute(UpdateRig{top_slot, blend}) ||
            !viewport->export_openraster(unsupported, clip_id, 64, 32, 24, 2).contains("Normal blending") ||
            QFileInfo::exists(unsupported) || !project.undo()) return fail(__LINE__);
        qInfo("Native OpenRaster evaluated layer, merged image and archive verified");
        ConstraintDefinition physics;
        physics.kind = ConstraintKind::physics;
        physics.bone = fixture->created_objects[1];
        const auto long_clip = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Physics", fixture->created_objects.front(), {}, {}, physics},
            CreateObject{"Long clip", {}, {}, {}, AnimationDefinition{fixture->created_objects.front(), 602 * animation_ticks_per_second}}});
        const auto rejected = directory.filePath("rejected");
        if (!long_clip || !viewport->export_png_frames(rejected, long_clip->created_objects.back(),
            64, 32, 1, 601, 601, true).contains("fixed-step budget") || QFileInfo::exists(rejected)) return fail(__LINE__);
        qInfo("Native offline PNG frame range, dimensions, transparency and document isolation verified");
        return true;
    }

#ifdef FOUNDATION_PYTHON
    bool exercise_python_console(const foundation::input::ActionRegistry& actions) {
        auto& project = viewport->document();
        const auto stamp = project.revision();
        const auto depth = project.history_usage().undo_entries;
        bool checked = false;
        QObject lifetime;
        QTimer::singleShot(0, &lifetime, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog || dialog->objectName() != "python.console") return;
            auto* script = dialog->findChild<QPlainTextEdit*>("python.script");
            auto* output = dialog->findChild<QPlainTextEdit*>("python.history");
            auto* run = dialog->findChild<QPushButton*>("python.run");
            auto* apply = dialog->findChild<QPushButton*>("python.apply");
            if (script && output && run && apply) {
                const bool bundled = qEnvironmentVariableIsSet("DYNAMO_EXPECT_BUNDLED_PYTHON");
                const QString probe = bundled ? QStringLiteral(
                    "import _ssl, _sqlite3, encodings, os, sys, tkinter, zlib\n"
                    "home = os.path.realpath(sys.prefix)\n"
                    "assert home.endswith('/Contents/Resources/DynaMoPython'), home\n"
                    "for module in (_ssl, _sqlite3, encodings, zlib):\n"
                    "    assert os.path.commonpath([home, os.path.realpath(module.__file__)]) == home, module.__file__\n"
                    "tcl = tkinter.Tcl()\n"
                    "assert os.path.commonpath([home, os.path.realpath(tcl.eval('info library'))]) == home\n"
                    "print('Bundled Python standard library verified')\n") : QString{};
                script->setPlainText(probe + "print('preview')\nsubmit([{'type':'create','name':'Script object'}])");
                run->click();
                if (apply->isEnabled() && project.revision() == stamp && project.children().empty() &&
                    output->toPlainText().contains("preview") &&
                    (!bundled || output->toPlainText().contains("Bundled Python standard library verified"))) {
                    if (bundled) qInfo("Bundled Python standard library verified");
                    apply->click();
                    checked = project.children().size() == 1 && project.revision() == stamp + 1 &&
                        project.history_usage().undo_entries == depth + 1 && !apply->isEnabled();
                } else if (bundled) {
                    qWarning().noquote() << "Bundled Python console probe failed:" << output->toPlainText();
                }
            }
            dialog->accept();
        });
        if (!actions.invoke("project.python_console") || !checked ||
            !actions.invoke("history.undo") || !project.children().empty() ||
            !actions.invoke("history.redo") || project.children().size() != 1) return false;
        auto stale = foundation::prepare_python_script(project, "submit([{'type':'create','name':'Stale'}])");
        if (!stale.ok || !actions.invoke("history.undo")) return false;
        const auto undo_revision = project.revision();
        if (foundation::apply_python_script(project, stale) || project.revision() != undo_revision ||
            !project.children().empty() || !actions.invoke("history.redo")) return false;
        qInfo("Native Python preview, explicit Apply and exact history verified");
        return true;
    }
#endif

    bool exercise_psd_import(const foundation::input::ActionRegistry& actions) {
        using namespace foundation;
        QTemporaryDir directory;
        if (!directory.isValid()) return false;
        const auto save = directory.filePath("Art.dynamo");
        if (!viewport->save_project(save)) return false;
        QFile input(directory.filePath("Layers.psd"));
        // Independent PSD v1 fixture with two one-pixel layers in top-first order.
        const auto bytes = QByteArray::fromHex("38425053000100000000000000030000000400000006000800030000000000000000000000ae000000a60002000000010000000300000002000000040004000000000003000100000003000200000003ffff000000033842494d6e6f726dff0000000000000c000000000000000003496e6b000000020000000100000003000000020004000000000003000100000003000200000003ffff000000033842494d6e6f726dff0002000000000c000000000000000003496e6b0000c800001400002800008000000500006e00001e0000ff000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000");
        if (!input.open(QIODevice::WriteOnly) || input.write(bytes) != bytes.size()) return false;
        input.close();
        auto& project = viewport->document();
        const auto history = project.history_usage().undo_entries;
        QObject lifetime;
        QTimer::singleShot(0, &lifetime, [&] {
            if (auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                picker->setDirectory(directory.path());
                auto* filename = picker->findChild<QLineEdit*>("fileNameEdit");
                if (!filename) { picker->reject(); return; }
                filename->setText("Layers.psd");
                QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
                if (picker->isVisible()) picker->reject();
            }
        });
        if (!actions.invoke("project.psd_import") || project.history_usage().undo_entries != history + 1 ||
            project.asset_ids().size() != 2 || project.children().size() != 1) return false;
        const auto root = project.children().front();
        const auto bones = project.children(root);
        std::map<int, std::pair<std::string, bool>> slots;
        for (const auto bone : bones) {
            for (const auto child : project.children(bone)) {
                const auto record = project.object(child);
                if (const auto* slot = std::get_if<SlotDefinition>(&record->rig))
                    slots.emplace(slot->order, std::pair{record->name, slot->visible});
            }
        }
        if (slots != std::map<int, std::pair<std::string, bool>>{{0, {"Ink", false}}, {1, {"Ink (2)", true}}})
            return false;
        const auto compiled = compile_rig(project, root);
        if (!compiled) return false;
        RigPose pose(*compiled);
        if (pose.regions().size() != 1 || pose.regions().front().world.translation != Vector2{.5, .5})
            return false;
        const auto asset = project.asset(pose.regions().front().asset);
        if (!asset) return false;
        QFile png(directory.filePath(QString::fromStdString(asset->path)));
        if (!png.open(QIODevice::ReadOnly)) return false;
        const auto png_bytes = png.readAll();
        const auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(png_bytes.constData()),
                                              static_cast<std::size_t>(png_bytes.size())});
        if (!image || image->rgba != std::vector<std::uint8_t>{200, 20, 40, 128} ||
            !actions.invoke("history.undo") || project.object(root) || !actions.invoke("history.redo") ||
            !project.object(root) || !viewport->save_project(save) || !viewport->open_project(save) ||
            !viewport->document().object(root)) return false;
        auto rejected_bytes = bytes;
        const auto blend = rejected_bytes.indexOf("8BIMnorm");
        if (blend < 0) return false;
        rejected_bytes.replace(blend + 4, 4, "mul ");
        QFile rejected(directory.filePath("Unsupported.psd"));
        if (!rejected.open(QIODevice::WriteOnly) || rejected.write(rejected_bytes) != rejected_bytes.size())
            return false;
        rejected.close();
        const auto stamp = viewport->document().revision();
        const auto folders = QDir(directory.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        if (editor::import_psd(*viewport, rejected.fileName()).isEmpty() ||
            viewport->document().revision() != stamp ||
            QDir(directory.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot) != folders) return false;
        const auto rle = QByteArray::fromHex("384250530001000000000000000300000001000000010008000300000000000000000000006c0000006400010000000000000000000000010000000100030000000000060001000000060002000000063842494d6e6f726dff0000000000001c000000000000000003496e6b3842494d6c796964000000040000004d00010002000c0001000200220001000200380000000000000c2238");
        const auto decoded = render::decode_psd({reinterpret_cast<const std::uint8_t*>(rle.constData()),
                                                  static_cast<std::size_t>(rle.size())});
        if (!decoded || decoded->layers.size() != 1 ||
            decoded->layers.front().image.rgba != std::vector<std::uint8_t>{12, 34, 56, 255}) return false;
        // Reimport an ID-less legacy layer through explicit mapping.
        auto& reopened = viewport->document();
        const auto unchanged_objects = reopened.traversal();
        std::vector<ObjectRecord> rig_before;
        for (const auto id : unchanged_objects) rig_before.push_back(*reopened.object(id));
        const auto old_asset = reopened.asset(asset->id);
        if (!old_asset) return false;
        QFile replacement(directory.filePath("Replacement.psd"));
        if (!replacement.open(QIODevice::WriteOnly) || replacement.write(rle) != rle.size()) return false;
        replacement.close();
        const auto depth = reopened.history_usage().undo_entries;
        const auto map_layer = [&](int expected) {
            bool mapped = false;
            QTimer::singleShot(0, &lifetime, [&] {
                auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                if (!picker) return;
                picker->setDirectory(directory.path());
                auto* field = picker->findChild<QLineEdit*>("fileNameEdit");
                if (!field) { picker->reject(); return; }
                field->setText("Replacement.psd");
                QTimer::singleShot(0, &lifetime, [&] {
                    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if (!dialog || dialog->objectName() != "psd.reimport.mapping") return;
                    const auto choices = dialog->findChildren<QComboBox*>("psd.reimport.layer");
                    auto* buttons = dialog->findChild<QDialogButtonBox*>();
                    if (choices.size() != 2 || !buttons) { dialog->reject(); return; }
                    const auto asset_ids = viewport->document().asset_ids();
                    const auto index = asset_ids.front() == old_asset->id ? 0 : 1;
                    if (choices[index]->currentIndex() != expected || choices[1 - index]->currentIndex() != 0) {
                        dialog->reject(); return;
                    }
                    choices[index]->setCurrentIndex(1);
                    buttons->button(QDialogButtonBox::Ok)->click();
                    mapped = !dialog->isVisible();
                    if (!mapped) dialog->reject();
                });
                QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
                if (picker->isVisible()) picker->reject();
            });
            return actions.invoke("project.psd_reimport") && mapped;
        };
        if (!map_layer(0) ||
            reopened.history_usage().undo_entries != depth + 1 ||
            reopened.traversal() != unchanged_objects || reopened.asset_ids().size() != 2) return false;
        for (const auto& record : rig_before)
            if (reopened.object(record.id) != record) return false;
        const auto refreshed = reopened.asset(old_asset->id);
        if (!refreshed || refreshed->path == old_asset->path) return false;
        QFile replaced(directory.filePath(QString::fromStdString(refreshed->path)));
        if (!replaced.open(QIODevice::ReadOnly)) return false;
        const auto replacement_bytes = replaced.readAll();
        const auto replacement_image = render::decode_png({
            reinterpret_cast<const std::uint8_t*>(replacement_bytes.constData()),
            static_cast<std::size_t>(replacement_bytes.size())});
        if (!replacement_image || replacement_image->rgba != std::vector<std::uint8_t>{12, 34, 56, 255} ||
            !actions.invoke("history.undo") || reopened.asset(old_asset->id) != old_asset ||
            !actions.invoke("history.redo") || reopened.asset(old_asset->id) != refreshed ||
            !viewport->save_project(save) || !viewport->open_project(save) ||
            viewport->document().asset(old_asset->id) != refreshed) return false;
        if (!map_layer(1) || !viewport->document().object(root) ||
            viewport->document().asset(old_asset->id)->metadata.at("psd.layer_id") != "77") return false;
        qInfo("Native PSD reimport mapping, exact rig and ID preservation, history and reopen verified");
        qInfo("Native PSD layer import, artwork, placement, visibility, history and reopen verified");
        return true;
    }

    bool exercise_atlas_export(const foundation::input::ActionRegistry& actions) {
        using namespace foundation;
        QTemporaryDir directory;
        if (!directory.isValid()) return false;
        const auto save = directory.filePath("Atlas.dynamo");
        const auto png = render::encode_png(render::Image{2, 1, {0, 0, 0, 0, 20, 40, 60, 255}});
        QFile source(directory.filePath("Sprite.png"));
        if (png.empty() || !source.open(QIODevice::WriteOnly) ||
            source.write(reinterpret_cast<const char*>(png.data()), static_cast<qint64>(png.size())) != static_cast<qint64>(png.size()))
            return false;
        source.close();
        if (!QFile::copy(source.fileName(), directory.filePath("Override.png"))) return false;
        const auto fixture = viewport->document().execute(std::vector<ProjectCommand>{
            RegisterAsset{"Sprite.png", {}},
            CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Bone", rig_transaction_ref(1), {}, {}, BoneDefinition{}},
            CreateObject{"Slot", rig_transaction_ref(2), {}, {}, SlotDefinition{0, "Sprite"}},
            CreateObject{"Sprite", rig_transaction_ref(3), {}, {}, RegionDefinition{}, {}, 0},
            CreateObject{"Skin", rig_transaction_ref(1), {}, {}, SkinDefinition{true, {
                {rig_transaction_ref(3), "Sprite", rig_transaction_ref(4)},
                {rig_transaction_ref(3), "Alternate", rig_transaction_ref(4)}}}},
            RegisterAsset{"Override.png", {}},
            CreateObject{"Override", rig_transaction_ref(3), {}, {}, RegionDefinition{}, {}, 6},
            CreateObject{"Variant", rig_transaction_ref(1), {}, {}, SkinDefinition{false, {
                {rig_transaction_ref(3), "Alternate", rig_transaction_ref(7)}}}}});
        if (!fixture || !viewport->save_project(save)) return false;
        const auto revision = viewport->document().revision();
        const auto verify = [&](const QString& name, int scope) {
            QObject lifetime;
            QTimer::singleShot(0, &lifetime, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog || dialog->objectName() != "project.atlas.export") return;
                auto* choices = dialog->findChild<QComboBox*>("atlas.scope");
                auto* target = dialog->findChild<QLineEdit*>("atlas.destination");
                auto* buttons = dialog->findChild<QDialogButtonBox*>();
                if (!choices || !target || !buttons) { dialog->reject(); return; }
                choices->setCurrentIndex(scope);
                target->setText(directory.filePath(name));
                buttons->button(QDialogButtonBox::Ok)->click();
                if (dialog->isVisible()) dialog->reject();
            });
            QFile manifest(directory.filePath(name + "/atlas.json"));
            if (!actions.invoke("project.atlas") || !manifest.open(QIODevice::ReadOnly)) return QByteArray{};
            return manifest.readAll();
        };
        const auto whole = verify("ProjectAtlas", 0);
        const auto skin = verify("SkinAtlas", 2);
        if (whole.isEmpty() || skin != whole || viewport->document().revision() != revision ||
            !QFileInfo::exists(directory.filePath("SkinAtlas/page-1.png"))) return false;
        qInfo("Native project and skin atlas export verified");
        return true;
    }

    bool exercise_project_merge(const foundation::input::ActionRegistry& actions) {
        using namespace foundation;
        const auto fail = [](int line) { qWarning() << "Native project merge failed" << line; return false; };
        QTemporaryDir directory;
        if (!directory.isValid()) return fail(__LINE__);
        const auto destination = directory.filePath("Destination.dynamo");
        const auto source_path = directory.filePath("Source.dynamo");
        Project source;
        const auto fixture = source.execute(std::vector<ProjectCommand>{
            CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{10}},
            CreateObject{"Walk", {}, {}, {}, AnimationDefinition{rig_transaction_ref(0), 48000}}});
        if (!fixture || !ProjectFormat::save(source, std::filesystem::path(source_path.toStdU16String())))
            return fail(__LINE__);
        auto& project = viewport->document();
        const auto original = project.execute(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}});
        if (!original || !viewport->save_project(destination)) return fail(__LINE__);
        const auto revision = project.revision();
        const auto history = project.history_usage().undo_entries;
        QObject lifetime;
        bool selected = false;
        QTimer::singleShot(0, &lifetime, [&] {
            auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if (!picker) return;
            picker->setDirectory(directory.path());
            auto* filename = picker->findChild<QLineEdit*>("fileNameEdit");
            if (!filename) { picker->reject(); return; }
            filename->setText("Source.dynamo");
            QTimer::singleShot(0, &lifetime, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog || dialog->objectName() != "project.merge.selection") return;
                auto* rig = dialog->findChild<QCheckBox*>("project.merge.rig");
                auto* clip = dialog->findChild<QComboBox*>("project.merge.clip");
                if (rig && clip) {
                    rig->setChecked(true);
                    clip->setCurrentIndex(1);
                    selected = true;
                    dialog->accept();
                } else dialog->reject();
            });
            QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
            if (picker->isVisible()) picker->reject();
        });
        if (!actions.invoke("project.merge") || !selected || project.revision() != revision + 1 ||
            project.history_usage().undo_entries != history + 1 || project.traversal().size() != 4)
            return fail(__LINE__);
        ObjectId imported;
        for (const auto id : project.children()) {
            const auto record = project.object(id);
            if (record && std::holds_alternative<AnimationDefinition>(record->rig)) imported = id;
        }
        if (!imported) return fail(__LINE__);
        const auto clip = project.object(imported);
        const auto rig = project.object(std::get<AnimationDefinition>(clip->rig).rig);
        if (!rig || rig->name == "Rig" || project.children(rig->id).size() != 1 ||
            !actions.invoke("history.undo") || project.traversal().size() != 1 ||
            !actions.invoke("history.redo") || project.object(imported) != clip ||
            !viewport->save_project(destination) || !viewport->open_project(destination) ||
            viewport->document().object(imported) != clip) return fail(__LINE__);
        qInfo("Native project merge selection, naming, atomic history and reopen verified");
        return true;
    }

    void merge_project() {
        using namespace foundation;
        const auto target_path = viewport->project_path();
        if (target_path.isEmpty()) {
            statusBar()->showMessage("Save the destination project before merging.", 5000);
            return;
        }
        const auto session = viewport->project_session();
        const EditContext context{viewport->document().id(), viewport->document().revision()};
        const auto source_path = QFileDialog::getOpenFileName(this, "Merge Project", target_path, "DynaMo projects (*.dynamo)");
        if (source_path.isEmpty()) return;
        const auto path = [](const QString& value) { return std::filesystem::path(value.toStdU16String()); };
        auto source = ProjectFormat::load(path(source_path));
        if (!source) {
            statusBar()->showMessage(QString::fromStdString(source.error().detail), 8000);
            return;
        }
        const auto current = [&] {
            return viewport->project_session() == session && viewport->project_path() == target_path &&
                   viewport->document().revision() == context.revision;
        };
        if (!current()) return;
        QDialog dialog(this);
        dialog.setObjectName("project.merge.selection");
        dialog.setWindowTitle("Merge Project");
        QVBoxLayout layout(&dialog);
        QLabel help("Select skeletons to import. For each clip, choose its imported skeleton or an existing compatible rig.", &dialog);
        help.setWordWrap(true);
        layout.addWidget(&help);
        QScrollArea scroll(&dialog);
        scroll.setWidgetResizable(true);
        auto* contents = new QWidget(&scroll);
        auto* form = new QFormLayout(contents);
        std::vector<std::pair<ObjectId, QCheckBox*>> rigs;
        std::vector<std::pair<ObjectId, QComboBox*>> clips;
        std::vector<std::pair<ObjectId, QString>> targets;
        for (const auto id : viewport->document().children()) {
            const auto record = viewport->document().object(id);
            if (record && std::holds_alternative<SkeletonDefinition>(record->rig))
                targets.emplace_back(id, QString::fromStdString(record->name));
        }
        for (const auto id : (*source)->children()) {
            const auto record = (*source)->object(id);
            if (record && std::holds_alternative<SkeletonDefinition>(record->rig)) {
                auto* box = new QCheckBox(QString::fromStdString(record->name), contents);
                box->setObjectName("project.merge.rig");
                rigs.emplace_back(id, box);
                form->addRow("Skeleton", box);
            }
        }
        for (const auto id : (*source)->children()) {
            const auto record = (*source)->object(id);
            const auto* clip = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr;
            if (!clip) continue;
            auto* choices = new QComboBox(contents);
            choices->setObjectName("project.merge.clip");
            choices->addItem("Skip");
            const auto owner = (*source)->object(clip->rig);
            choices->addItem("Import with " + QString::fromStdString(owner->name));
            for (const auto& [target, name] : targets) choices->addItem("Existing rig: " + name);
            const auto name = QString::fromStdString(record->name);
            choices->setAccessibleName(name);
            auto* label = new QLabel(name, contents);
            label->setTextFormat(Qt::PlainText);
            label->setBuddy(choices);
            form->addRow(label, choices);
            clips.emplace_back(id, choices);
        }
        scroll.setWidget(contents);
        layout.addWidget(&scroll);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        buttons.button(QDialogButtonBox::Ok)->setText("Merge");
        layout.addWidget(&buttons);
        connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        dialog.resize(570, 380);
        if (dialog.exec() != QDialog::Accepted || !current()) return;
        std::vector<ObjectId> selected_rigs;
        std::vector<std::pair<ObjectId, ObjectId>> selected_clips;
        for (const auto& [id, box] : rigs)
            if (box->isChecked()) selected_rigs.push_back(id);
        for (const auto& [id, choices] : clips) {
            const auto index = choices->currentIndex();
            if (index > 0) selected_clips.emplace_back(id, index == 1 ? ObjectId{} : targets.at(static_cast<std::size_t>(index - 2)).first);
        }
        const auto result = ProjectFormat::merge(viewport->document(), **source,
            path(QFileInfo(source_path).absolutePath()), path(QFileInfo(target_path).absolutePath()),
            selected_rigs, selected_clips, context);
        if (!result) {
            statusBar()->showMessage(QString::fromStdString(result.error().detail), 8000);
            return;
        }
        refresh_title();
        statusBar()->showMessage("Project selection merged.", 5000);
    }
#endif

    void setup_files(foundation::input::ActionRegistry& registry) {
        using namespace foundation::input;
        // Assemble the command sources before exposing platform application roles.
        menuBar()->setNativeMenuBar(false);
        auto* files = menuBar()->addMenu(QStringLiteral("File"));
        files->setObjectName(QStringLiteral("dynamo.file-menu"));
        const auto add = [&](QString id, QString label, QString reference, auto fn) {
            // Files and exports hold the project, never a proposal that is only previewed.
            const bool leaves_preview = id != "project.python_console";
            registry.menu(*files, {std::move(id), std::move(label), "Menu", std::move(reference),
                                   InputContext::global, false, false, [this, fn, leaves_preview](Trigger) {
                                       if (leaves_preview) viewport->end_project_preview();
                                       fn();
                                   }});
        };
        const auto open = [this] {
            if (!confirm_changes())
                return;
            const auto file =
                QFileDialog::getOpenFileName(this, QStringLiteral("Open Project"), viewport->project_path());
            if (file.isEmpty())
                return;
            open_file(file);
        };
        add("project.welcome", "Welcome…", {}, [this] { show_welcome(); });
        add("project.new", "New Project", "New Project", [this] {
            if (!confirm_changes()) return;
            viewport->new_project();
            remove_recovery();
            refresh_title();
        });
        add("project.open_recent", "Open Recent…", {}, [this] {
            if (!editor_settings) return;
            const auto recent = editor_settings->value("project/v1/recent").toStringList();
            if (recent.isEmpty()) {
                statusBar()->showMessage(QStringLiteral("No recent projects."), 4000);
                return;
            }
            bool accepted = false;
            const auto path = QInputDialog::getItem(this, "Open Recent Project", "Project",
                                                    recent, 0, false, &accepted);
            if (accepted && confirm_changes()) open_file(path);
        });
        add("project.open", "Open…", "Open Project", open);
        add("project.open_browse", "Browse for Project…", "Open Project (Browse)", open);
        add("project.save", "Save", "Save Project", [this] { save_file(false); });
        add("project.save_as", "Save As…", "Save Project As", [this] { save_file(true); });
        add("project.browse_assets", "Browse Project Assets…", {}, [this] {
            QDialog dialog(this);
            dialog.setWindowTitle(QStringLiteral("Project Assets"));
            QVBoxLayout layout(&dialog);
            QLabel summary(&dialog);
            summary.setObjectName("project.assets.summary");
            auto* list = new QListWidget(&dialog);
            list->setObjectName(QStringLiteral("project.assets.list"));
            list->setAccessibleName(QStringLiteral("Registered project assets"));
            layout.addWidget(&summary);
            layout.addWidget(list);
            const auto session = viewport->project_session();
            const auto project_path = viewport->project_path();
            const QDir root(QFileInfo(project_path).absolutePath());
            std::vector<foundation::AssetId> ids;
            const auto refresh = [&] {
                ids.clear();
                list->clear();
                std::size_t unavailable = 0;
                const auto& project = viewport->document();
                std::set<foundation::AssetId> rig_dependencies;
                for (const auto id : project.traversal()) {
                    const auto object = project.object(id);
                    const auto* character = object ? std::get_if<foundation::CharacterDefinition>(&object->rig) : nullptr;
                    if (character && character->external) rig_dependencies.insert(object->asset);
                }
                for (const auto id : project.asset_ids()) {
                    const auto asset = project.asset(id);
                    if (!asset || rig_dependencies.contains(id)) continue;
                    ids.push_back(id);
                    const auto dimensions = viewport->artwork_size(id);
                    if (!dimensions.isValid()) ++unavailable;
                    auto* row = new QListWidgetItem(QString::fromStdString(asset->path), list);
                    if (dimensions.isValid())
                        row->setText(row->text() + QStringLiteral(" — %1 × %2 px").arg(dimensions.width()).arg(dimensions.height()));
                    else
                        row->setText(row->text() + QStringLiteral(" — Unavailable image"));
                }
                summary.setText(list->count() == 0 ? QStringLiteral("No registered project images.") :
                    QStringLiteral("%1 registered images · %2 unavailable").arg(list->count()).arg(unavailable));
            };
            refresh();
            QDialogButtonBox buttons(QDialogButtonBox::Close, &dialog);
            auto* import_button = buttons.addButton(QStringLiteral("Import PNG…"), QDialogButtonBox::ActionRole);
            import_button->setObjectName("project.assets.import");
            import_button->setEnabled(!project_path.isEmpty());
            auto* relink = buttons.addButton(QStringLiteral("Relink Image…"), QDialogButtonBox::ActionRole);
            auto* folder = buttons.addButton(QStringLiteral("Find in Folder…"), QDialogButtonBox::ActionRole);
            folder->setObjectName("project.assets.folder");
            relink->setObjectName("project.assets.relink");
            const auto update_actions = [&] {
                const bool available = !project_path.isEmpty() && list->currentRow() >= 0;
                relink->setEnabled(available);
                folder->setEnabled(available);
            };
            connect(list, &QListWidget::currentRowChanged, &dialog, update_actions);
            update_actions();
            enum class ImageEdit { import, relink, folder };
            const auto choose = [&](ImageEdit edit) {
                const bool importing = edit == ImageEdit::import;
                const bool in_folder = edit == ImageEdit::folder;
                const auto row = list->currentRow();
                if ((!importing && row < 0) || viewport->project_session() != session || viewport->project_path() != project_path) return;
                auto& project = viewport->document();
                const auto context = foundation::EditContext{project.id(), project.revision()};
                const auto id = importing ? foundation::AssetId{} : ids.at(static_cast<std::size_t>(row));
                const auto asset = project.asset(id);
                if (!importing && !asset) return;
                QFileDialog chooser(&dialog, in_folder ? QStringLiteral("Find Image in Folder") :
                    importing ? QStringLiteral("Import PNG") : QStringLiteral("Relink Image"), root.path());
                chooser.setFileMode(in_folder ? QFileDialog::Directory : QFileDialog::ExistingFile);
                if (in_folder) chooser.setOption(QFileDialog::ShowDirsOnly);
                else chooser.setNameFilter(QStringLiteral("PNG images (*.png)"));
                const auto selected = chooser.exec() == QDialog::Accepted ? chooser.selectedFiles().value(0) : QString{};
                if (selected.isEmpty() || viewport->project_session() != session ||
                    viewport->project_path() != project_path || viewport->document().revision() != context.revision) return;
                const auto candidate = in_folder ? QDir(selected).filePath(QFileInfo(QString::fromStdString(asset->path)).fileName()) : selected;
                const auto canonical = QFileInfo(candidate).canonicalFilePath();
                const auto base = root.canonicalPath();
                QFile image(canonical);
                if (base.isEmpty() || !canonical.startsWith(base + QStringLiteral("/")) ||
                    !image.open(QIODevice::ReadOnly) || image.size() > 64 * 1024 * 1024) {
                    summary.setText("Choose a readable PNG inside the project directory.");
                    return;
                }
                const auto bytes = image.readAll();
                if (!foundation::render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                                     static_cast<std::size_t>(bytes.size())})) {
                    summary.setText("The selected image is not a readable PNG.");
                    return;
                }
                const auto relative = QDir(base).relativeFilePath(canonical).toStdString();
                const foundation::ProjectCommand command = importing
                    ? foundation::ProjectCommand{foundation::RegisterAsset{relative, {}}}
                    : foundation::ProjectCommand{foundation::RelinkAsset{id, relative}};
                const auto result = viewport->document().execute(command, context);
                if (!result) { summary.setText(QString::fromStdString(result.error().detail)); return; }
                viewport->redraw();
                refresh();
                update_actions();
            };
            connect(relink, &QPushButton::clicked, &dialog, [&] { choose(ImageEdit::relink); });
            connect(folder, &QPushButton::clicked, &dialog, [&] { choose(ImageEdit::folder); });
            connect(import_button, &QPushButton::clicked, &dialog, [&] { choose(ImageEdit::import); });
            connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            layout.addWidget(&buttons);
            dialog.resize(520, 320);
            dialog.exec();
        });
#ifdef FOUNDATION_VIEWPORT_FORMAT
#ifdef FOUNDATION_PYTHON
        add("project.python_console", "Python Console…", {}, [this] {
            if (agent_panel) foundation::editor::show_python_console(*this, *viewport, *agent_panel);
        });
#endif
        add("project.psd_import", "Import Layered PSD…", {}, [this] {
            // The layers are kept beside the project, so a new project needs its place first.
            if (viewport->project_path().isEmpty() && !save_file(false)) {
                statusBar()->showMessage(QStringLiteral("No layers were imported. They are kept beside the project, so save it first."), 8000);
                return;
            }
            const auto session = viewport->project_session();
            const auto revision = viewport->document().revision();
            const auto file = QFileDialog::getOpenFileName(this, "Import Layered PSD", {}, "Photoshop PSD (*.psd)");
            if (file.isEmpty() || session != viewport->project_session() ||
                revision != viewport->document().revision()) return;
            const auto error = foundation::editor::import_psd(*viewport, file);
            statusBar()->showMessage(error.isEmpty() ? QStringLiteral("PSD layers imported.") : error, 8000);
            refresh_title();
        });
        add("project.psd_reimport", "Reimport Layered PSD…", {}, [this] {
            const auto session = viewport->project_session();
            const auto revision = viewport->document().revision();
            const auto file = QFileDialog::getOpenFileName(this, "Reimport Layered PSD", {}, "Photoshop PSD (*.psd)");
            if (file.isEmpty() || session != viewport->project_session() ||
                revision != viewport->document().revision()) return;
            const auto error = foundation::editor::reimport_psd(*this, *viewport, file);
            if (!error.isEmpty()) statusBar()->showMessage(error, 8000);
            refresh_title();
        });
        add("project.merge", "Merge Project…", {}, [this] { merge_project(); });
        add("project.png_export", "Export Frames or Animation…", {}, [this] { export_png_frames(); });
        add("project.atlas", "Export Texture Atlas…", {}, [this] { foundation::editor::choose_atlas_export(*this, *viewport); });
#ifdef FOUNDATION_VIEWPORT_FORMAT
        add("project.runtime_export", "Export for Game Engine…", {}, [this] {
            foundation::editor::choose_runtime_export(*this, *viewport);
        });
        add("project.runtime_preview", "Preview Runtime Package…", {}, [this] {
            foundation::editor::choose_runtime_preview(*this);
        });
#endif
        add("project.recover", "Recover Project…", {}, [this] {
            const QDir directory(recovery_root_);
            auto names = directory.entryList({"*.dynamo-recovery"}, QDir::Files | QDir::NoSymLinks, QDir::Time);
            names.removeAll(QFileInfo(recovery_path_).fileName());
            if (names.isEmpty()) {
                statusBar()->showMessage("No recovery copies are available.", 4000);
                return;
            }
            bool confirmed = false;
            const auto entry = QInputDialog::getItem(this, "Recover Project", "Recovery copy", names,
                                                     0, false, &confirmed);
            if (!confirmed || !confirm_changes()) return;
            const auto path = directory.filePath(entry);
            if (!viewport->open_recovery(path)) {
                show_file_error();
                return;
            }
            remove_recovery();
            restored_recovery_ = path;
            refresh_title();
            statusBar()->showMessage("Opened an unsaved recovery copy. Use Save As to choose its destination.", 6000);
        });
#endif
        static constexpr const char* file_root[] = {"project.new", "project.open", "project.save", "project.save_as"};
        static constexpr const char* project[] = {"project.open_browse", "project.browse_assets", "project.recover"};
        static constexpr const char* recent[] = {"project.welcome", "project.open_recent"};
        static constexpr const char* import[] = {"project.psd_import", "project.psd_reimport", "project.merge"};
        static constexpr const char* export_group[] = {"project.runtime_export", "project.png_export", "project.atlas", "project.runtime_preview"};
        static constexpr const char* scripting[] = {
#ifdef FOUNDATION_PYTHON
            "project.python_console"
#else
            nullptr
#endif
        };
        const std::array file_sections{
            foundation::ui::MenuSection{"Project", "dynamo.file-menu.project", project},
            foundation::ui::MenuSection{"Recent and Welcome", "dynamo.file-menu.recent", recent},
            foundation::ui::MenuSection{"Import and Merge", "dynamo.file-menu.import", import},
            foundation::ui::MenuSection{"Export and Preview", "dynamo.file-menu.export", export_group},
            foundation::ui::MenuSection{"Scripting", "dynamo.file-menu.scripting", scripting}};
        foundation::ui::organize_menu(*files, std::span{file_root}, std::span{file_sections});
        setWindowModified(false);
        auto* dock = new QDockWidget("Diagnostics", this);
        dock->setObjectName("diagnostics");
        dock->setTitleBarWidget(new foundation::DockTabHeader(*this, *dock));
        auto* content = new QWidget(dock);
        auto* layout = new QVBoxLayout(content);
        project_metrics_ = new QLabel(content);
        metrics_ = new QLabel(content);
        attachment_metrics_ = new QLabel(content);
        project_metrics_->setObjectName("diagnostics.project");
        metrics_->setObjectName("diagnostics.frame");
        attachment_metrics_->setObjectName("diagnostics.attachment");
        project_metrics_->setAccessibleName("Project structure metrics");
        metrics_->setAccessibleName("Viewport metrics");
        attachment_metrics_->setAccessibleName("Selected attachment metrics");
        for (auto* label : {project_metrics_, metrics_, attachment_metrics_}) {
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
            layout->addWidget(label);
        }
        QObject::connect(dock, &QDockWidget::visibilityChanged, metrics_, [this](bool visible) {
            if (visible) refresh_diagnostic_metrics();
        });
        auto* filter = new QLineEdit(content);
        diagnostics_filter_ = filter;
        filter->setAccessibleName("Filter diagnostics");
        filter->setPlaceholderText("Filter diagnostics");
        layout->addWidget(filter);
        auto* category = new QComboBox(content);
        diagnostics_category_ = category;
        category->setObjectName("diagnostics.category");
        category->setAccessibleName("Diagnostic category");
        for (const auto& name : foundation::DiagnosticsModel().categories()) category->addItem(name);
        layout->addWidget(category);
        auto* clear = new QPushButton("Clear Diagnostics", content);
        clear->setObjectName("diagnostics.clear");
        clear->setAccessibleName("Clear diagnostics");
        layout->addWidget(clear);
        diagnostics_ = new QListWidget(content);
        diagnostics_->setAccessibleName("Editor diagnostics");
        diagnostics_->setTextElideMode(Qt::ElideNone);
        layout->addWidget(diagnostics_, 1);
        dock->setWidget(content);
        addDockWidget(Qt::BottomDockWidgetArea, dock);
        dock->hide();
        const auto refresh = [this] { refresh_diagnostic_entries(); };
        QObject::connect(filter, &QLineEdit::textChanged, dock, [refresh](const QString&) { refresh(); });
        QObject::connect(category, &QComboBox::currentIndexChanged, dock, [refresh](int) { refresh(); });
        QObject::connect(clear, &QPushButton::clicked, dock, [this] {
            diagnostic_model_.clear();
            refresh_diagnostic_entries();
        });
        registry.add({"diagnostics.panel", "Toggle Diagnostics", "Diagnostics",
            {}, InputContext::global, false, false, [dock](Trigger) { dock->setVisible(dock->isHidden()); }});
    }
    void report_metrics(const QString& text) {
        if (QDateTime::currentMSecsSinceEpoch() >= statusBar()->property("dynamo.noticeUntil").toLongLong())
            statusBar()->showMessage(text);
        if (metrics_ && metrics_->isVisible()) refresh_diagnostic_metrics();
    }
    void refresh_diagnostic_metrics() {
        if (!viewport) return;
        const auto stamp = std::pair{viewport->project_session(), viewport->document().revision()};
        if (diagnostic_stamp_ != stamp) {
            project_metrics_->setText(viewport->project_metrics());
            diagnostic_stamp_ = stamp;
        }
        const auto frame = viewport->frame_metrics();
        if (metrics_->text() != frame) metrics_->setText(frame);
        const auto attachment = viewport->attachment_metrics();
        if (attachment_metrics_->text() != attachment) attachment_metrics_->setText(attachment);
    }
    void enable_recovery(const QString& root) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
        if (root.isEmpty()) return;
        recovery_root_ = root;
        recovery_timer_.setInterval(30000);
        QObject::connect(&recovery_timer_, &QTimer::timeout, this, [this] { snapshot_recovery(); });
        recovery_timer_.start();
#else
        static_cast<void>(root);
#endif
    }
#ifdef FOUNDATION_VIEWPORT_FORMAT
    bool exercise_display_settings(const foundation::input::ActionRegistry& actions) {
        if (!editor_settings) return false;
        QEventLoop first_frame;
        bool presented = false;
        viewport->observe_outline_frames([&] {
            presented = true;
            QTimer::singleShot(0, &first_frame, &QEventLoop::quit);
        });
        QTimer::singleShot(2000, &first_frame, &QEventLoop::quit);
        viewport->redraw();
        first_frame.exec();
        viewport->observe_outline_frames({});
        if (!presented) return false;
        const auto revision = viewport->document().revision();
        const auto history = viewport->document().history_usage();
        const auto drive = [&](bool accept, bool reset) {
            bool delivered = false;
            QTimer::singleShot(0, this, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog || dialog->objectName() != "settings.viewport.dialog") return;
                auto* buttons = dialog->findChild<QDialogButtonBox*>();
                if (!buttons) { dialog->reject(); return; }
                for (const auto& option : display_options) {
                    auto* field = dialog->findChild<QCheckBox*>(QString::fromLatin1(option.key));
                    if (!field || field->accessibleName() != QString::fromLatin1(option.label)) {
                        dialog->reject();
                        return;
                    }
                    field->setFocus();
                    QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, {});
                    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, {});
                    QCoreApplication::sendEvent(field, &press);
                    QCoreApplication::sendEvent(field, &release);
                }
                if (reset) buttons->button(QDialogButtonBox::RestoreDefaults)->click();
                buttons->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
                delivered = !dialog->isVisible();
            });
            return actions.invoke("settings.viewport") && delivered;
        };
        const auto saved = [&] {
            const QSettings reopened(editor_settings->fileName(), QSettings::IniFormat);
            return read_display_preferences(reopened);
        };
        const DisplayPreferences defaults;
        const DisplayPreferences changed{false, false, false, true, true, true, true, true};
        if (viewport->display_preferences() != defaults || !drive(false, false) ||
            viewport->display_preferences() != defaults || saved() != defaults ||
            !drive(true, false) || viewport->display_preferences() != changed || saved() != changed)
            return false;
        viewport->set_display_preferences(defaults);
        viewport->set_display_preferences(saved());
        if (viewport->display_preferences() != changed || !drive(true, true) ||
            viewport->display_preferences() != defaults || saved() != defaults ||
            viewport->document().revision() != revision || viewport->project_dirty() ||
            viewport->document().history_usage().undo_entries != history.undo_entries ||
            viewport->document().history_usage().redo_entries != history.redo_entries) return false;
        qInfo("Native viewport preferences verified keyboard access, Cancel, persistence and Restore Defaults");
        return true;
    }

    bool exercise_authoring_context(foundation::AnimationPanel& animation,
                                    const foundation::input::ActionRegistry& actions) {
        using namespace foundation;
        const auto fail = [](const char* step) {
            qWarning() << "Setup/Animate context fixture failed at" << step;
            return false;
        };
        auto* setup_tab = findChild<QToolButton*>("dynamo.tab.rig");
        auto* animate_tab = findChild<QToolButton*>("dynamo.tab.animate");
        auto* context = findChild<QLabel*>("dynamo.authoring-context");
        if (!setup_tab || !animate_tab || !context) return fail("mode controls");

        const auto wait_context = [&](const QString& expected) {
            if (context->text() == expected) return true;
            QEventLoop events;
            QTimer poll;
            QObject::connect(&poll, &QTimer::timeout, &events, [&] {
                if (context->text() == expected) events.quit();
            });
            QTimer::singleShot(2000, &events, &QEventLoop::quit);
            poll.start(10);
            events.exec();
            if (context->text() == expected) return true;
            qWarning() << "Authoring context expected" << expected << "observed" << context->text();
            return false;
        };
        if (!setup_tab->isChecked() || !wait_context(QStringLiteral("No rig selected")) ||
            context->textFormat() != Qt::PlainText || context->focusPolicy() != Qt::NoFocus)
            return fail("initial empty Setup");

        auto& project = viewport->document();
        const auto rigs = project.execute(std::array<ProjectCommand, 4>{
            CreateObject{"First rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Second rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Root", rig_transaction_ref(2), {}, {}, BoneDefinition{}}});
        if (!rigs) return fail("duplicate bone fixture");
        const auto& ids = rigs->created_objects;
        const auto clips = project.execute(std::array<ProjectCommand, 3>{
            CreateObject{"Idle", {}, {}, {}, AnimationDefinition{ids[0], 48000, 24}},
            CreateObject{"Idle", {}, {}, {}, AnimationDefinition{ids[2], 48000, 24}},
            CreateObject{"Linked preview", {}, {}, {}, CharacterDefinition{ids[2], {}, {}}}});
        if (!clips) return fail("duplicate clip fixture");

        const auto& clip_ids = clips->created_objects;
        viewport->select_object(clip_ids[1]);
        if (!wait_context(QStringLiteral("Rig: Second rig"))) return fail("Setup selected clip owner");
        viewport->select_objects({ids[1], ids[3]});
        if (!wait_context(QStringLiteral("Multiple rigs: First rig, Second rig"))) return fail("multi-rig Setup");
        viewport->select_object(ids[3]);
        if (!wait_context(QStringLiteral("Rig: Second rig"))) return fail("Setup stable rig identity");

        const auto revision = project.revision();
        const auto history = project.history_usage();
        if (auto* current = layout()) current->activate();
        QCoreApplication::processEvents();
        const auto unchanged = [&](ObjectId selected) {
            return viewport->selected_object() == selected && project.revision() == revision &&
                project.history_usage().undo_entries == history.undo_entries &&
                project.history_usage().redo_entries == history.redo_entries;
        };
        viewport->set_pose_mode(true);
        if (!wait_context(QStringLiteral("Test pose, setup unchanged · Rig: Second rig")) || !unchanged(ids[3]))
            return fail("unlinked transient Setup pose context");
        viewport->set_pose_mode(false);
        if (!wait_context(QStringLiteral("Rig: Second rig")) || !unchanged(ids[3]))
            return fail("leaving transient Setup pose");

        animate_tab->click();
        if (!wait_context(QStringLiteral("First rig · Idle · Selection: Second rig")))
            return fail("mode switch context");
        if (auto* current = layout()) current->activate();
        QCoreApplication::processEvents();
        if (!animate_tab->isChecked() || setup_tab->isChecked() || !unchanged(ids[3])) {
            qWarning() << "Mode switch check" << animate_tab->isChecked() << setup_tab->isChecked()
                       << "selection retained" << (viewport->selected_object() == ids[3])
                       << "revision unchanged" << (project.revision() == revision)
                       << "history unchanged" << (project.history_usage().undo_entries == history.undo_entries &&
                                                  project.history_usage().redo_entries == history.redo_entries);
            return fail("mode switch state and mismatched bone owner");
        }

        viewport->select_object(clip_ids[0]);
        if (!wait_context(QStringLiteral("First rig · Idle"))) return fail("selection matches active clip");
        viewport->select_object(clip_ids[1]);
        const auto clip_stays_active = [&] {
            const auto active = animation.hierarchy_clip();
            return active && active->id() == clip_ids[0];
        };
        if (!wait_context(QStringLiteral("First rig · Idle · Selection: Second rig")) ||
            !clip_stays_active() || !unchanged(clip_ids[1]))
            return fail("Animate selected clip owner differs from active clip");

        if (!actions.invoke("animation.next_clip") || !wait_context(QStringLiteral("Second rig · Idle")) ||
            context->accessibleName() != QStringLiteral("Second rig · Idle"))
            return fail("active clip identity");
        const auto tick = viewport->authoring_tick();
        if (!actions.invoke("animation.next_frame") || viewport->authoring_tick() == tick ||
            context->text() != QStringLiteral("Second rig · Idle") || !unchanged(clip_ids[1]))
            return fail("stable context while seeking");

        if (!actions.invoke("animation.mode") || !wait_context(QStringLiteral("Rig: Second rig")) ||
            !setup_tab->isChecked() || !unchanged(clip_ids[1]))
            return fail("registered action mode switch");

        viewport->preview_character(clip_ids[2]);
        if (!wait_context(QStringLiteral("Rig: Second rig · Preview: Linked preview")))
            return fail("linked preview context");
        animate_tab->click();
        if (!wait_context(QStringLiteral("Second rig · Idle · Preview: Linked preview")) || !unchanged(clip_ids[2]))
            return fail("compatible linked preview");
        if (!actions.invoke("animation.previous_clip") ||
            !wait_context(QStringLiteral("First rig · Idle · Clip cannot animate preview · Selection: Second rig · Preview: Linked preview")) ||
            !clip_stays_active() || !unchanged(clip_ids[2]))
            return fail("incompatible linked preview");
        if (!actions.invoke("animation.mode") ||
            !wait_context(QStringLiteral("Rig: Second rig · Preview: Linked preview")) || !unchanged(clip_ids[2]))
            return fail("return to linked Setup preview");
        viewport->set_pose_mode(true);
        if (!wait_context(QStringLiteral("Character: Linked preview"))) return fail("linked pose context");

        const std::string long_name = "<b>Linked preview</b> " + std::string(100, 'W');
        const auto full_name = QString::fromStdString(long_name);
        if (!project.execute(RenameObject{clip_ids[2], long_name}) ||
            !wait_context(QStringLiteral("Character: %1").arg(full_name))) return fail("rename");
        if (context->sizeHint().width() > 420 ||
            context->accessibleName() != QStringLiteral("Character: %1").arg(full_name) ||
            !context->toolTip().contains("&lt;b&gt;Linked preview&lt;/b&gt;")) return fail("bounded label with full plain text");

        viewport->new_project();
        if (!wait_context(QStringLiteral("Test pose, setup unchanged · No rig selected")) || !viewport->authoring_pose())
            return fail("document replacement clears identities and retains Pose Mode");
        animate_tab->click();
        if (!wait_context(QStringLiteral("No active clip · No rig selected"))) return fail("empty Animate");
        if (context->toolTip().contains("<p>")) return fail("plain text mode hint");
        auto* sheet = findChild<QWidget*>("dynamo.dopesheet");
        if (!sheet || !sheet->accessibleDescription().contains("animation clip"))
            return fail("empty Dopesheet guidance");
        qInfo() << "Setup/Animate mode context verified";
        return true;
    }

    bool exercise_selection_groups(const foundation::input::ActionRegistry& actions) {
        using namespace foundation;
        const auto fail = [](const char* step) {
            qWarning() << "Native selection groups failed at" << step;
            return false;
        };
        QEventLoop first_frame;
        bool presented = false;
        viewport->observe_outline_frames([&] {
            presented = true;
            QTimer::singleShot(0, &first_frame, &QEventLoop::quit);
        });
        QTimer::singleShot(2000, &first_frame, &QEventLoop::quit);
        viewport->redraw();
        first_frame.exec();
        viewport->observe_outline_frames({});
        if (!presented) return fail("first presentation");
        if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
        const auto created = viewport->document().execute(std::array<ProjectCommand, 3>{
            CreateObject{"First object"}, CreateObject{"Second object"}, CreateObject{"Third object"}
        });
        if (!created) return fail("fixture");
        const auto& ids = created->created_objects;
        const std::array group{ids[1], ids[0]};
        auto& project = viewport->document();
        const auto revision = project.revision();
        const auto history = project.history_usage();
        viewport->select_objects({ids[1], ids[0]});
        const auto key = [&](int value, Qt::KeyboardModifiers modifiers) {
            QKeyEvent event(QEvent::KeyPress, value, modifiers, QString(QChar(value)));
            QCoreApplication::sendEvent(viewport, &event);
        };
        key(Qt::Key_1, input::primary_modifier());
        if (project.revision() != revision + 1 || project.history_usage().undo_entries != history.undo_entries + 1)
            return fail("keyboard store");
        if (!actions.invoke("history.undo") || !actions.invoke("selection.set.1") ||
            !viewport->selected_objects().empty() || !actions.invoke("history.redo"))
            return fail("undo and redo store");
        QTemporaryDir directory;
        const auto path = directory.filePath("Groups.dynamo");
        if (!directory.isValid() || !viewport->save_project(path) || !actions.invoke("project.new") ||
            !actions.invoke("selection.set.1") || !viewport->selected_objects().empty() ||
            !viewport->open_project(path)) return fail("document isolation and reopen");
        const auto reopened_revision = viewport->document().revision();
        if (!actions.invoke("tool.rotate")) return fail("rotate tool");
        if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
        key(Qt::Key_1, {});
        if (!std::ranges::equal(viewport->selected_objects(), group)) return fail("ordered keyboard recall");
        viewport->select_object(ids[2]);
        if (!actions.invoke("animation.mode") || actions.mode() != input::EditorMode::animate ||
            !actions.invoke("tool.translate") || !actions.invoke("selection.add.1") ||
            !std::ranges::equal(viewport->selected_objects(), std::array{ids[2], ids[1], ids[0]}) ||
            viewport->document().revision() != reopened_revision || viewport->project_dirty() ||
            viewport->document().history_usage().undo_entries != 0) return fail("additive recall is read-only");
        if (!actions.invoke("animation.mode") || actions.mode() != input::EditorMode::setup ||
            !viewport->document().execute(DeleteObject{ids[1]}) || !actions.invoke("selection.set.1") ||
            !std::ranges::equal(viewport->selected_objects(), std::array{ids[0]})) return fail("deleted member");
        const auto third = viewport->document().object(ids[2]);
        const auto first = viewport->document().object(ids[0]);
        const auto operation = [&](const QString& group_name, const QString& label, const QString& button_text) {
            bool delivered = false;
            QObject callbacks;
            QTimer::singleShot(0, &callbacks, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                auto* choices = dialog->findChild<QComboBox*>("selection.group");
                auto* field = dialog->findChild<QLineEdit*>("selection.group.name");
                if (!choices || !field) { dialog->reject(); return; }
                const auto index = choices->findText(group_name);
                if (index < 0) { dialog->reject(); return; }
                choices->setCurrentIndex(index);
                if (!label.isEmpty()) field->setText(label);
                for (auto* button : dialog->findChildren<QPushButton*>()) {
                    if (button->text() != button_text || !button->isEnabled()) continue;
                    button->click();
                    delivered = !dialog->isVisible();
                    break;
                }
                if (dialog->isVisible()) dialog->reject();
            });
            return actions.invoke("selection.manage_groups") && delivered;
        };
        viewport->select_objects({ids[2], ids[0]});
        const auto named_revision = viewport->document().revision();
        const auto named_history = viewport->document().history_usage();
        if (!operation("New Group", "Markers", "Store Selection") ||
            viewport->document().revision() != named_revision + 1 ||
            viewport->document().history_usage().undo_entries != named_history.undo_entries + 1 ||
            !operation("Markers", "Layout", "Rename") || !actions.invoke("history.undo") ||
            !operation("Markers", {}, "Select Group") || !actions.invoke("history.redo") ||
            !viewport->save_project(path) || !viewport->open_project(path)) return fail("named store, rename and reopen");
        viewport->select_object(ids[0]);
        const auto recalled_revision = viewport->document().revision();
        if (!operation("Layout", {}, "Add to Selection") ||
            !std::ranges::equal(viewport->selected_objects(), std::array{ids[0], ids[2]}) ||
            viewport->document().revision() != recalled_revision || viewport->project_dirty())
            return fail("named additive recall");
        viewport->select_object(ids[2]);
        if (!operation("Layout", {}, "Store Selection") || !operation("Layout", {}, "Delete Group") ||
            !actions.invoke("history.undo") || !operation("Layout", {}, "Select Group") ||
            !std::ranges::equal(viewport->selected_objects(), std::array{ids[2]}) ||
            !actions.invoke("history.redo") ||
            viewport->document().settings().contains("editor.named-selection-group.v1.Layout") ||
            viewport->document().object(ids[0]) != first || viewport->document().object(ids[2]) != third)
            return fail("named replace, delete and exact member records");
        qInfo("Native named selection groups verified store, replace, rename, delete, recall, history and reopen");
        qInfo("Native numbered selection group persistence, additive recall, history and isolation verified");
        return true;
    }

    bool exercise_welcome(const foundation::input::ActionRegistry& actions) {
        using namespace foundation;
        const auto fail = [](const char* step) {
            qWarning() << "Native welcome failed at" << step;
            return false;
        };
        QEventLoop first_frame;
        bool presented = false;
        viewport->observe_outline_frames([&] {
            presented = true;
            QTimer::singleShot(0, &first_frame, &QEventLoop::quit);
        });
        QTimer::singleShot(2000, &first_frame, &QEventLoop::quit);
        viewport->redraw();
        first_frame.exec();
        viewport->observe_outline_frames({});
        if (!presented) return fail("first presentation");
        const auto choose = [&](const char* action, const QString& expected_recent) {
            bool checked = false;
            QTimer::singleShot(0, this, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                auto* recent = dialog->findChild<QListWidget*>("project.welcome.recent");
                auto* button = dialog->findChild<QPushButton*>(action);
                checked = recent && button && button->isEnabled() && recent->accessibleName() == "Recent projects" &&
                    (expected_recent.isEmpty() ? recent->count() == 0 :
                        recent->count() == 1 && recent->item(0)->text() == expected_recent);
                if (checked) {
                    button->setFocus();
                    QKeyEvent key(QEvent::KeyPress, Qt::Key_Space, {});
                    QCoreApplication::sendEvent(button, &key);
                    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, {});
                    QCoreApplication::sendEvent(button, &release);
                }
                if (dialog->isVisible()) { checked = false; dialog->reject(); }
            });
            return actions.invoke("project.welcome") && checked;
        };
        const auto initial = viewport->project_session();
        // An empty project shows the first steps, and the first object replaces them.
        const auto first_steps = [&](bool shown) {
            const auto* bar = findChild<QWidget*>("dynamo.start");
            for (int i = 0; bar && i < 100 && bar->isHidden() == shown; ++i)
                QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 10);
            return bar && bar->isHidden() != shown;
        };
        if (!first_steps(true)) return fail("first steps");
        if (!choose("project.welcome.sample", {}) || viewport->project_session() == initial ||
            !viewport->project_path().isEmpty() || !viewport->project_dirty()) return fail("sample launch");
        auto& project = viewport->document();
        const auto ids = project.traversal();
        if (ids.size() != 3 || project.object(ids[0])->name != "Two-Bone Rig" ||
            project.object(ids[1])->parent != ids[0] || project.object(ids[2])->parent != ids[1] ||
            std::get<BoneDefinition>(project.object(ids[2])->rig).length != 36 ||
            project.history_usage().undo_entries != 1) return fail("sample records");
        if (!first_steps(false)) return fail("first steps after the sample");
        QTemporaryDir directory;
        if (!directory.isValid()) return fail("scratch");
        const auto path = directory.filePath("Two Bones.dynamo");
        if (!viewport->save_project(path)) return fail("save");
        remember_project();
        if (!actions.invoke("project.new") || !choose("project.welcome.open", path) ||
            viewport->project_path() != path || viewport->document().traversal() != ids ||
            viewport->project_dirty() || viewport->document().history_usage().undo_entries != 0)
            return fail("recent project reopen");
        qInfo("Native Welcome sample and recent project keyboard workflow verified");
        return true;
    }

    bool exercise_diagnostics(const foundation::input::ActionRegistry& actions) {
        using namespace foundation;
        const QDir directory(recovery_root_);
        const auto fail = [&](const char* step) {
            qWarning() << "Native diagnostics failed at" << step << project_metrics_->text()
                       << metrics_->text() << attachment_metrics_->text();
            return false;
        };
        if (!QDir().mkpath(directory.absolutePath())) return fail("fixture directory");
        QFile texture(directory.filePath("metrics.png"));
        const auto png = render::encode_png({6, 3, std::vector<std::uint8_t>(6 * 3 * 4, 255)});
        const auto size = static_cast<qint64>(png.size());
        if (png.empty() || !texture.open(QIODevice::WriteOnly) ||
            texture.write(reinterpret_cast<const char*>(png.data()), size) != size) return fail("fixture texture");
        texture.close();

        auto& project = viewport->document();
        const auto image = project.execute(RegisterAsset{"metrics.png", {}});
        if (!image) return fail("fixture asset");
        const auto asset = image->created_assets.front();
        const auto bone = rig_transaction_ref(1);
        MeshDefinition mesh;
        mesh.vertices = {{{2, 1}, {-20, -20}, {0, 0}, {{bone, 1}}},
                         {{2, 2}, {20, -20}, {1, 0}, {{bone, 1}}},
                         {{2, 3}, {0, 20}, {0.5, 1}, {{bone, 1}}}};
        mesh.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
        mesh.bones = {{bone, {}}};
        const auto rig = rig_transaction_ref(0);
        const auto slot = rig_transaction_ref(3);
        const auto created = project.execute(std::array<ProjectCommand, 8>{
            CreateObject{"Metrics Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Metrics Bone", rig, {}, {}, BoneDefinition{}},
            CreateObject{"Metrics Geometry", rig, {}, {}, mesh},
            CreateObject{"Metrics Slot", bone, {}, {}, SlotDefinition{0, "art"}},
            CreateObject{"Metrics Mesh", slot, {}, asset, MeshAttachmentDefinition{rig_transaction_ref(2)}},
            CreateObject{"Metrics Region", slot, {}, asset, RegionDefinition{}},
            CreateObject{"Default Metrics Skin", rig, {}, {}, SkinDefinition{true, {{slot, "art", rig_transaction_ref(4)}}}},
            CreateObject{"Alternate Metrics Skin", rig, {}, {}, SkinDefinition{false, {{slot, "art", rig_transaction_ref(5)}}}}
        });
        if (!created || !viewport->save_project(directory.filePath("Metrics.dynamo"))) return fail("fixture rig");
        const auto ids = created->created_objects;
        const auto revision = project.revision();
        const auto history = project.history_usage();
        if (!actions.invoke("diagnostics.panel") || !metrics_->isVisible()) return fail("open dock");

        const auto present = [&] {
            QEventLoop wait;
            bool presented = false;
            viewport->observe_outline_frames([&] {
                presented = true;
                QTimer::singleShot(0, &wait, &QEventLoop::quit);
            });
            QTimer::singleShot(2000, &wait, &QEventLoop::quit);
            if (!viewport->isExposed()) {
                raise();
                activateWindow();
            }
            viewport->redraw();
            wait.exec();
            viewport->observe_outline_frames({});
            return presented;
        };
        viewport->choose_skin(ids[6], ids[0]);
        viewport->select_object(ids[4]);
        if (viewport->active_skin(ids[0]) != ids[6] || !present() || project_metrics_->text() !=
                "Project objects: 8 · Rigs: 1 · Bones: 1 · Meshes: 1 · Regions: 1 · Characters: 0 · Assets: 1" ||
            !metrics_->text().contains("estimated GPU scene memory") ||
            !attachment_metrics_->text().contains("Metrics Mesh · Vertices: 3 · Triangles: 1 · 6 × 3 px"))
            return fail("mesh and project metrics");
        if (!actions.invoke("editor.general.next_skin") || viewport->active_skin(ids[0]) != ids[7] || !present() ||
            attachment_metrics_->text() != "No attachment for this selection is drawn in the current pose or skin.")
            return fail("inactive mesh metrics");
        viewport->select_object(ids[5]);
        if (!present() || !attachment_metrics_->text().contains("Metrics Region · Vertices: 4 · Triangles: 2 · 6 × 3 px") ||
            project.revision() != revision || project.dirty() ||
            project.history_usage().undo_entries != history.undo_entries ||
            project.history_usage().redo_entries != history.redo_entries) return fail("region metrics and history");
        if (!actions.invoke("project.new") || !present() ||
            project_metrics_->text() !=
                "Project objects: 0 · Rigs: 0 · Bones: 0 · Meshes: 0 · Regions: 0 · Characters: 0 · Assets: 0" ||
            attachment_metrics_->text() != "Select one attachment to inspect its geometry and texture.")
            return fail("project replacement");
        report_diagnostic("Detailed output fallback", DiagnosticCategory::Media, "Info");
        report_diagnostic("Detailed output fallback", DiagnosticCategory::Media, "Info");
        if (!actions.invoke("diagnostics.panel") || diagnostics_->count() != 1 ||
            !diagnostics_->item(0)->text().contains("×2")) return fail("diagnostics coalesce");
        report_diagnostic("Disk save rejected", DiagnosticCategory::Save, "Error");
        diagnostics_filter_->setText("disk");
        if (diagnostics_->count() != 1 || !diagnostics_->item(0)->text().contains("[Save]"))
            return fail("diagnostics text filter");
        diagnostics_filter_->clear();
        diagnostics_category_->setCurrentText("Media");
        if (diagnostics_->count() != 1 || !diagnostics_->item(0)->text().contains("[Media]"))
            return fail("diagnostics category filter");
        diagnostics_category_->setCurrentText("All");
        if (auto* clear = findChild<QPushButton*>("diagnostics.clear")) clear->click();
        if (!diagnostic_model_.entries().isEmpty() || diagnostics_->count() != 0)
            return fail("diagnostics clear");
        qInfo("Native Diagnostics project metrics, mesh and region costs, inactive skin, categorized filters, coalescing and clear verified");
        return true;
    }
#endif
    bool exercise_recovery(const foundation::input::ActionRegistry& actions) {
#ifndef FOUNDATION_VIEWPORT_FORMAT
        static_cast<void>(actions);
        return true;
#else
        const QDir directory(recovery_root_);
        if (!directory.mkpath("source") || !directory.mkpath("destination")) return false;
        const auto original = directory.filePath("source/Original.dynamo");
        QFile image(directory.filePath("source/source.png"));
        const auto pixels = foundation::render::encode_png({1, 1, {255, 255, 255, 255}});
        if (pixels.empty() || !image.open(QIODevice::WriteOnly) ||
            image.write(reinterpret_cast<const char*>(pixels.data()), static_cast<qint64>(pixels.size())) !=
                static_cast<qint64>(pixels.size())) return false;
        image.close();
        const auto choose_asset_file = [&](const char* action_id, const QString& path,
                                           const QString& expected_summary = {}) {
            bool delivered = false;
            bool reported = false;
            QObject callbacks;
            QTimer::singleShot(0, &callbacks, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                auto* button = dialog->findChild<QPushButton*>(action_id);
                auto* list = dialog->findChild<QListWidget*>("project.assets.list");
                auto* summary = dialog->findChild<QLabel*>("project.assets.summary");
                if (!button || !list || !summary) { dialog->reject(); return; }
                if (list->count()) list->setCurrentRow(0);
                if (!button->isEnabled()) { dialog->reject(); return; }
                QTimer::singleShot(0, &callbacks, [&] {
                    auto* chooser = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                    if (!chooser) return;
                    chooser->setDirectory(QFileInfo(path).absolutePath());
                    auto* filename = chooser->findChild<QLineEdit*>("fileNameEdit");
                    if (!filename) { chooser->reject(); return; }
                    filename->setText(QFileInfo(path).fileName());
                    QMetaObject::invokeMethod(chooser, "accept");
                    delivered = !chooser->isVisible();
                    if (!delivered) chooser->reject();
                });
                button->click();
                reported = expected_summary.isEmpty() || summary->text() == expected_summary;
                dialog->reject();
            });
            return actions.invoke("project.browse_assets") && delivered && reported;
        };
        if (!viewport->save_project(original)) return false;
        const auto import_revision = viewport->document().revision();
        if (!choose_asset_file("project.assets.import", image.fileName()) ||
            viewport->document().revision() != import_revision + 1 ||
            viewport->document().asset_ids().size() != 1) return false;
        const auto asset_id = viewport->document().asset_ids().front();
        const auto imported = viewport->document().asset(asset_id);
        if (!imported || imported->path != "source.png" || imported->linked ||
            viewport->artwork_size(asset_id) != QSize(1, 1) ||
            !actions.invoke("history.undo") || viewport->document().asset(asset_id) ||
            !actions.invoke("history.redo") || viewport->document().asset(asset_id) != imported) return false;
        using namespace foundation;
        const auto artwork = viewport->document().execute(std::array<ProjectCommand, 5>{
            CreateObject{"Relink Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Relink Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
            CreateObject{"Relink Slot", rig_transaction_ref(1), {}, {}, SlotDefinition{0, "art"}},
            CreateObject{"Relink Region", rig_transaction_ref(2), {}, asset_id, RegionDefinition{}},
            CreateObject{"Relink Skin", rig_transaction_ref(0), {}, {},
                         SkinDefinition{true, {{rig_transaction_ref(2), "art", rig_transaction_ref(3)}}}}});
        if (!artwork || !viewport->save_project(original)) return false;
        const auto region_id = artwork->created_objects.at(3);
        const auto region = viewport->document().object(region_id);
        if (!region || region->asset != asset_id) return false;
        const auto browse_fail = [](int line) {
            qWarning() << "Asset browser fixture failed at line" << line;
            return false;
        };
        const auto browse_revision = viewport->document().revision();
        const auto browse_history = viewport->document().history_usage();
        bool browsed = false;
        QObject browse_callbacks;
        QTimer::singleShot(0, &browse_callbacks, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            const auto* list = dialog->findChild<QListWidget*>("project.assets.list");
            browsed = list && list->count() == 1 && list->item(0)->text() == "source.png — 1 × 1 px";
            dialog->reject();
        });
        if (!actions.invoke("project.browse_assets") || !browsed ||
            viewport->document().revision() != browse_revision || viewport->project_dirty() ||
            viewport->document().history_usage().undo_entries != browse_history.undo_entries ||
            viewport->document().history_usage().redo_entries != browse_history.redo_entries) return browse_fail(__LINE__);
        const auto old_image = directory.filePath("source/source.png");
        const auto new_image = directory.filePath("source/moved/source.png");
        if (!directory.mkpath("source/moved") || !QFile::rename(old_image, new_image)) return browse_fail(__LINE__);
        bool missing_visible = false;
        QObject relink_callbacks;
        QTimer::singleShot(0, &relink_callbacks, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* list = dialog->findChild<QListWidget*>("project.assets.list");
            auto* folder = dialog->findChild<QPushButton*>("project.assets.folder");
            if (!list || !folder || list->count() != 1) { dialog->reject(); return; }
            missing_visible = list->item(0)->text() == "source.png — Unavailable image";
            list->setCurrentRow(0);
            QTimer::singleShot(0, &relink_callbacks, [&] {
                auto* chooser = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                if (!chooser) return;
                chooser->setDirectory(directory.filePath("source/moved"));
                chooser->selectFile(QString{});
                QMetaObject::invokeMethod(chooser, "accept");
                if (chooser->isVisible()) {
                    qWarning() << "Asset folder chooser did not accept the selected directory" << chooser->selectedFiles();
                    chooser->reject();
                }
            });
            folder->click();
            dialog->reject();
        });
        const auto original_asset = viewport->document().asset(asset_id);
        if (!original_asset || !actions.invoke("project.browse_assets") || !missing_visible) return browse_fail(__LINE__);
        auto relocated_asset = *original_asset;
        relocated_asset.path = "moved/source.png";
        if (viewport->document().asset(asset_id) != relocated_asset ||
            viewport->document().revision() != browse_revision + 1 ||
            viewport->document().history_usage().undo_entries != browse_history.undo_entries + 1 ||
            !viewport->can_load_artwork(asset_id)) {
            const auto actual = viewport->document().asset(asset_id);
            qWarning() << "Relink result path" << (actual ? QString::fromStdString(actual->path) : QString{})
                       << "revision" << viewport->document().revision() << "expected" << browse_revision + 1
                       << "loadable" << viewport->can_load_artwork(asset_id);
            return browse_fail(__LINE__);
        }
        const auto relinked_file = std::filesystem::path(directory.filePath("destination/Relinked.dynamo").toStdU16String());
        const auto source_root = std::filesystem::path(directory.filePath("source").toStdU16String());
        const auto portable = foundation::ProjectFormat::save_as(viewport->document(), source_root, relinked_file);
        const auto reopened = foundation::ProjectFormat::load(relinked_file);
        if (!portable || !reopened || (*reopened)->asset(asset_id) != (*portable)->asset(asset_id) ||
            !(*reopened)->asset(asset_id) || (*reopened)->dirty() || (*reopened)->object(region_id) != region ||
            !std::filesystem::is_regular_file(relinked_file.parent_path() / (*reopened)->asset(asset_id)->path) ||
            !actions.invoke("history.undo") || viewport->document().asset(asset_id) != original_asset ||
            !actions.invoke("history.redo") || viewport->document().asset(asset_id) != relocated_asset ||
            !actions.invoke("history.undo") || !QFile::rename(new_image, old_image)) return browse_fail(__LINE__);
        qInfo("Native asset folder relink, Undo/Redo and portable reopen verified");
        const auto portable_path = directory.filePath("destination/Relinked.dynamo");
        const auto replacement_path = directory.filePath("destination/rebound.png");
        const auto replacement_bytes = foundation::render::encode_png({2, 3, {
            255, 0, 0, 255, 0, 255, 0, 255,
            0, 0, 255, 255, 255, 0, 0, 255,
            0, 255, 0, 255, 0, 0, 255, 255}});
        QFile replacement(replacement_path);
        if (replacement_bytes.empty() || !replacement.open(QIODevice::WriteOnly) ||
            replacement.write(reinterpret_cast<const char*>(replacement_bytes.data()),
                              static_cast<qint64>(replacement_bytes.size())) != static_cast<qint64>(replacement_bytes.size()))
            return browse_fail(__LINE__);
        replacement.close();
        if (!viewport->open_project(portable_path)) return browse_fail(__LINE__);
        const auto rebased_image = viewport->document().asset(asset_id);
        if (!rebased_image || !rebased_image->linked || viewport->can_load_artwork(asset_id)) return browse_fail(__LINE__);
        const auto invalid_path = directory.filePath("destination/corrupt.png");
        QFile invalid_image(invalid_path);
        if (!invalid_image.open(QIODevice::WriteOnly) || invalid_image.write("broken PNG") != 10) return browse_fail(__LINE__);
        invalid_image.close();
        const auto before_invalid = viewport->document().revision();
        const auto history_before_invalid = viewport->document().history_usage();
        const auto dirty_before_invalid = viewport->project_dirty();
        if (!choose_asset_file("project.assets.relink", invalid_path, "The selected image is not a readable PNG.") ||
            viewport->document().asset(asset_id) != rebased_image || viewport->document().object(region_id) != region ||
            viewport->document().revision() != before_invalid || viewport->project_dirty() != dirty_before_invalid ||
            viewport->document().history_usage().undo_entries != history_before_invalid.undo_entries ||
            viewport->document().history_usage().redo_entries != history_before_invalid.redo_entries)
            return browse_fail(__LINE__);
        auto expected = *rebased_image;
        expected.path = "rebound.png";
        expected.linked = false;
        if (!choose_asset_file("project.assets.relink", replacement_path)) return browse_fail(__LINE__);
        if (viewport->document().asset(asset_id) != expected || viewport->document().object(region_id) != region ||
            viewport->artwork_size(asset_id) != QSize(2, 3) || viewport->document().history_usage().undo_entries != 1)
            return browse_fail(__LINE__);
        viewport->prepare_authoring_frame();
        const auto rendered = viewport->rendered_attachments();
        if (std::ranges::find(rendered, region_id) == rendered.end() ||
            !actions.invoke("viewport.frame_all")) return browse_fail(__LINE__);
        const auto capture_path = directory.filePath("resized-artwork.png");
        QEventLoop capture_wait;
        const auto captured = std::make_shared<std::optional<bool>>();
        raise();
        activateWindow();
        viewport->capture(capture_path, [guard = QPointer(&capture_wait), captured](bool ok) {
            *captured = ok;
            if (guard) guard->quit();
        });
        QTimer::singleShot(2000, &capture_wait, &QEventLoop::quit);
        if (!captured->has_value()) capture_wait.exec();
        QFile framebuffer(capture_path);
        if (!captured->value_or(false) || !framebuffer.open(QIODevice::ReadOnly)) return browse_fail(__LINE__);
        const auto frame_bytes = framebuffer.readAll();
        const auto frame = render::decode_png({reinterpret_cast<const std::uint8_t*>(frame_bytes.constData()),
                                               static_cast<std::size_t>(frame_bytes.size())});
        if (!frame) return browse_fail(__LINE__);
        std::array<std::size_t, 3> primary_pixels{};
        for (std::size_t offset = 0; offset < frame->rgba.size(); offset += 4) {
            for (std::size_t color = 0; color < primary_pixels.size(); ++color) {
                if (frame->rgba[offset + color] >= 200 &&
                    frame->rgba[offset + (color + 1) % 3] <= 50 && frame->rgba[offset + (color + 2) % 3] <= 50)
                    ++primary_pixels[color];
            }
        }
        qInfo() << "Native resized artwork framebuffer red, green and blue pixels"
                << primary_pixels[0] << primary_pixels[1] << primary_pixels[2];
        if (std::ranges::min(primary_pixels) < 64 ||
            !actions.invoke("history.undo") || viewport->document().asset(asset_id) != rebased_image ||
            !actions.invoke("history.redo") || viewport->document().asset(asset_id) != expected ||
            !viewport->save_project(portable_path) || !viewport->open_project(portable_path) ||
            viewport->document().asset(asset_id) != expected || viewport->document().object(region_id) != region ||
            viewport->artwork_size(asset_id) != QSize(2, 3)) return browse_fail(__LINE__);
        QFile rebound(replacement_path);
        if (!rebound.open(QIODevice::ReadOnly) || rebound.readAll() != QByteArray(
                reinterpret_cast<const char*>(replacement_bytes.data()), static_cast<qsizetype>(replacement_bytes.size())) ||
            !viewport->open_project(original)) return browse_fail(__LINE__);
        qInfo("Native rebased asset direct relink, exact PNG and reopen verified");
        qInfo("Native PNG import, resize replacement, atomic malformed PNG rejection and reopen verified");
        const auto read_original = [&] {
            QFile file(original);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
        };
        const auto unchanged = read_original();
        const auto changed = viewport->document().execute(foundation::CreateObject{"Recovered unsaved edit"});
        if (unchanged.isEmpty() || !changed || !viewport->project_dirty() ||
            !snapshot_recovery() || !QFile::exists(recovery_path_) || read_original() != unchanged)
            return false;
        const auto invalid = directory.filePath("invalid.dynamo-recovery");
        QFile corrupt(invalid);
        if (!corrupt.open(QIODevice::WriteOnly) || corrupt.write("bad snapshot") < 0) return false;
        corrupt.close();
        if (viewport->open_recovery(invalid) || !QFile::remove(invalid) ||
            viewport->project_path() != original || !viewport->project_dirty())
            return false;
        const auto fixture = QDir(recovery_root_).filePath("recovery-test.dynamo-recovery");
        if (!QFile::copy(recovery_path_, fixture)) return false;
        const auto objects = viewport->document().traversal();
        const auto document_id = viewport->document().id();
        QTimer::singleShot(0, this, [this] {
            auto* chooser = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if (!chooser) return;
            chooser->accept();
            QTimer::singleShot(0, this, [] {
                auto* confirm = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (confirm) confirm->button(QMessageBox::Discard)->click();
            });
        });
        if (!actions.invoke("project.recover") || !viewport->project_dirty() ||
            !viewport->project_path().isEmpty() || viewport->document().id() != document_id ||
            viewport->document().traversal() != objects || restored_recovery_ != fixture)
            return false;
        const auto proof = qEnvironmentVariable("DYNAMO_PHASE07_PROOF");
        if (!proof.isEmpty() && !grab().save(QDir(proof).filePath("recovered-copy.bmp"), "BMP")) return false;
        const auto destination = directory.filePath("destination/Recovered.dynamo");
        QTimer::singleShot(0, this, [destination] {
            auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if (!picker) return;
            const QFileInfo target(destination);
            picker->setDirectory(target.absolutePath());
            if (auto* field = picker->findChild<QLineEdit*>("fileNameEdit")) field->setText(target.fileName());
            QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
            if (picker->isVisible()) picker->reject();
        });
        const auto saved = actions.invoke("project.save") && viewport->project_path() == destination &&
                           !viewport->project_dirty() && QFile::exists(destination) && !QFile::exists(fixture);
        if (!saved || read_original() != unchanged || !viewport->open_project(destination) ||
            viewport->document().traversal() != objects)
            return false;
        const auto rebased = viewport->document().asset(asset_id);
        if (!rebased || rebased->path != "../source/source.png") return false;
        qInfo("Project recovery reopened unsaved edits, preserved the source file and rebased the asset");
        return true;
#endif
    }
    void report_diagnostic(const QString& detail, foundation::DiagnosticCategory category,
                           const QString& severity = QStringLiteral("Warning")) {
        if (!diagnostics_ || detail.isEmpty()) return;
        diagnostic_model_.add(category, severity, detail);
        refresh_diagnostic_entries();
    }
    void report_problem(const QString& detail, foundation::DiagnosticCategory category =
                           foundation::DiagnosticCategory::Project) {
        if (!diagnostics_ || detail.isEmpty()) return;
        if (detail == last_problem_ && !diagnostic_model_.entries().isEmpty()) {
            diagnostic_model_.add(category, QStringLiteral("Error"), detail);
            refresh_diagnostic_entries();
            return;
        }
        last_problem_ = detail;
        report_diagnostic(detail, category, QStringLiteral("Error"));
    }
    void refresh_diagnostic_entries() {
        if (!diagnostics_) return;
        diagnostics_->clear();
        const auto query = diagnostics_filter_ ? diagnostics_filter_->text() : QString{};
        const auto category = diagnostics_category_ ? diagnostics_category_->currentText() : QString{};
        for (const auto& entry : diagnostic_model_.matching(query, category)) {
            auto text = QStringLiteral("[%1] [%2] %3")
                            .arg(diagnostic_category_name(entry.category), entry.severity, entry.detail);
            if (entry.count > 1) text += QStringLiteral(" ×%1").arg(entry.count);
            auto* row = new QListWidgetItem(text, diagnostics_);
            row->setToolTip(entry.timestamp.toLocalTime().toString(Qt::ISODate) + " · " + text);
            row->setData(Qt::AccessibleDescriptionRole, foundation::diagnostic_category_name(entry.category));
        }
    }
    bool exercise_editor_preferences(const foundation::input::ActionRegistry& actions) {
        if (!editor_settings) return false;
        const auto before = foundation::read_editor_preferences(*editor_settings);
        const auto restore = qScopeGuard([&] {
            editor_settings->setValue("ghost/v1/previous", before.ghost_previous);
            editor_settings->setValue("ghost/v1/next", before.ghost_next);
            editor_settings->setValue("ghost/v1/spacing", before.ghost_spacing);
            editor_settings->setValue("ghost/v1/opacity", before.ghost_opacity);
            editor_settings->setValue("ghost/v1/past_rgb", QStringLiteral("%1").arg(before.ghost_past_rgb, 6, 16, QLatin1Char('0')));
            editor_settings->setValue("ghost/v1/future_rgb", QStringLiteral("%1").arg(before.ghost_future_rgb, 6, 16, QLatin1Char('0')));
            editor_settings->setValue("ghost/v1/textured", before.ghost_textured);
            editor_settings->setValue("playback/v1/speed", before.playback_speed);
            editor_settings->setValue("timeline/keyDisplay", before.key_display_mode);
            editor_settings->sync();
        });
        const auto drive = [&](bool accept, bool invalid, bool reset) {
            bool delivered = false;
            bool handled = false;
            auto message_timer = std::make_shared<QTimer>();
            QObject::connect(message_timer.get(), &QTimer::timeout, this, [&] {
                if (handled) return;
                handled = true;
                if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (auto* box = dialog->findChild<QMessageBox*>()) box->reject();
                    qWarning() << "Editor preferences dialog timeout" << dialog->objectName() << dialog->metaObject()->className();
                    dialog->reject();
                }
            });
            message_timer->start(2000);
            QTimer::singleShot(0, this, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog || dialog->objectName() != "settings.editor.dialog") {
                    if (dialog) {
                        qWarning() << "Editor preferences modal mismatch" << dialog->objectName() << dialog->metaObject()->className();
                        dialog->reject();
                    }
                    return;
                }
                handled = true;
                message_timer->stop();
                auto* past = dialog->findChild<QLineEdit*>("editor.preferences.ghost_past_color");
                auto* future = dialog->findChild<QLineEdit*>("editor.preferences.ghost_future_color");
                auto* speed = dialog->findChild<QDoubleSpinBox*>("editor.preferences.playback_speed");
                auto* previous = dialog->findChild<QSpinBox*>("editor.preferences.ghost_previous");
                auto* buttons = dialog->findChild<QDialogButtonBox*>();
                if (!past || !future || !speed || !previous || !buttons) { dialog->reject(); return; }
                if (invalid) past->setText("nope");
                else {
                    past->setText("112233");
                    future->setText("445566");
                    speed->setValue(1.75);
                    previous->setValue(3);
                }
                const auto rejected_invalid = !buttons->button(QDialogButtonBox::Ok)->isEnabled();
                if (reset) {
                    buttons->button(QDialogButtonBox::RestoreDefaults)->click();
                    if (!buttons->button(QDialogButtonBox::Ok)->isEnabled()) { dialog->reject(); return; }
                } else {
                    if (invalid && !rejected_invalid) { dialog->reject(); return; }
                    past->setText("112233");
                    future->setText("445566");
                    speed->setValue(1.75);
                    previous->setValue(3);
                }
                const auto ok = buttons->button(QDialogButtonBox::Ok);
                if (accept) ok->click(); else buttons->button(QDialogButtonBox::Cancel)->click();
                delivered = !dialog->isVisible();
                if (!delivered) { qWarning() << "Editor preference button did not close" << invalid << accept; dialog->reject(); }
            });
            return actions.invoke("settings.editor") && delivered;
        };
        const auto revision = viewport->document().revision();
        const auto history = viewport->document().history_usage();
        if (!drive(false, false, false) || foundation::read_editor_preferences(*editor_settings).playback_speed != before.playback_speed)
            return false;
        if (!drive(true, false, false)) return false;
        const auto changed = foundation::read_editor_preferences(*editor_settings);
        if (changed.ghost_previous != 3 || changed.ghost_past_rgb != 0x112233 ||
            changed.ghost_future_rgb != 0x445566 || std::abs(changed.playback_speed - 1.75) > 1e-9)
            return false;
        if (!drive(true, true, true) || foundation::read_editor_preferences(*editor_settings).ghost_previous != 1 ||
            foundation::read_editor_preferences(*editor_settings).ghost_past_rgb != 0xff664d)
            return false;
        if (viewport->document().revision() != revision || viewport->project_dirty() ||
            viewport->document().history_usage().undo_entries != history.undo_entries ||
            viewport->document().history_usage().redo_entries != history.redo_entries) return false;
        return true;
    }
    void refresh_title() {
        if (!viewport)
            return;
        const auto path = viewport->project_path();
        setWindowTitle((path.isEmpty() ? QStringLiteral("DynaMo") : QFileInfo(path).fileName()) +
                       QStringLiteral("[*]"));
        setWindowModified(viewport->project_dirty());
        if (project_bar) {
            // A preview has no history of its own. Undo works again when the project returns.
            const auto history = viewport->previewing_project() ? foundation::HistoryUsage{}
                                                                : viewport->document().history_usage();
            project_bar->sync_document(path, isWindowModified(), history.undo_entries != 0 || viewport->can_step_pose(false),
                                       history.redo_entries != 0 || viewport->can_step_pose(true));
            const bool preview = viewport->previewing_project();
            project_bar->sync_history(preview ? QStringLiteral("Undo") : viewport->history_label(false),
                                      preview ? QStringLiteral("Redo") : viewport->history_label(true));
        }
    }

  protected:
#ifdef Q_OS_MACOS
    void changeEvent(QEvent* event) override {
        QMainWindow::changeEvent(event);
        if (event->type() != QEvent::WindowStateChange) return;
        const bool was_minimized = static_cast<QWindowStateChangeEvent*>(event)->oldState()
            .testFlag(Qt::WindowMinimized);
        if (isMinimized() == was_minimized) return;
        if (workspace_controller) workspace_controller->set_main_window_minimized(isMinimized());
    }
#endif
    void closeEvent(QCloseEvent* event) override {
        if (viewport && !confirm_changes())
            event->ignore();
        else {
            QMainWindow::closeEvent(event);
            if (event->isAccepted()) remove_recovery();
        }
    }

  private:
    bool snapshot_recovery() {
        if (!viewport || recovery_root_.isEmpty()) return false;
        if (!viewport->project_dirty()) {
            remove_recovery();
            return true;
        }
        if (recovery_path_.isEmpty()) {
            const auto name = viewport->project_path().isEmpty() ? QStringLiteral("Untitled")
                : QFileInfo(viewport->project_path()).completeBaseName().left(80);
            const auto stamp = QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm-ss");
            const auto token = QUuid::createUuid().toString(QUuid::WithoutBraces);
            recovery_path_ = QDir(recovery_root_).filePath(name + " - " + stamp + " - " + token + ".dynamo-recovery");
        }
        const auto next = foundation::EditContext{viewport->own_document().id(), viewport->own_document().revision()};
        if (recovery_checkpoint_.document == next.document &&
            recovery_checkpoint_.revision == next.revision)
            return true;
        if (!QDir().mkpath(recovery_root_) || !viewport->write_recovery(recovery_path_)) {
            report_problem("Could not save the automatic project recovery copy.");
            return false;
        }
        recovery_checkpoint_ = next;
        return true;
    }
    void remove_recovery() {
        if (!recovery_path_.isEmpty()) QFile::remove(recovery_path_);
        recovery_path_.clear();
        if (!restored_recovery_.isEmpty()) QFile::remove(restored_recovery_);
        restored_recovery_.clear();
        recovery_checkpoint_ = {};
    }
    QTimer recovery_timer_;
    QString recovery_root_, recovery_path_, restored_recovery_;
    foundation::EditContext recovery_checkpoint_;
    void remember_project() {
        if (!editor_settings || viewport->project_path().isEmpty()) return;
        auto recent = editor_settings->value("project/v1/recent").toStringList();
        recent.removeAll(viewport->project_path());
        recent.prepend(viewport->project_path());
        while (recent.size() > 12) recent.removeLast();
        editor_settings->setValue("project/v1/recent", recent);
    }
    void show_welcome() {
        QDialog dialog(this);
        dialog.setWindowTitle("Welcome to DynaMo");
        dialog.setObjectName("project.welcome.dialog");
        QVBoxLayout layout(&dialog);
        QLabel recent_label("Recent projects", &dialog);
        QListWidget recent(&dialog);
        recent.setObjectName("project.welcome.recent");
        recent.setAccessibleName("Recent projects");
        recent_label.setBuddy(&recent);
        layout.addWidget(&recent_label);
        layout.addWidget(&recent);
        if (editor_settings) {
            for (const auto& path : editor_settings->value("project/v1/recent").toStringList())
                recent.addItem(path);
        }
        QDialogButtonBox buttons(QDialogButtonBox::Close, &dialog);
        auto* open = buttons.addButton("Open Recent", QDialogButtonBox::ActionRole);
        open->setObjectName("project.welcome.open");
        auto* sample = buttons.addButton("Open Two-Bone Rig Sample", QDialogButtonBox::ActionRole);
        sample->setObjectName("project.welcome.sample");
        layout.addWidget(&buttons);
        QLabel explanation("The sample opens as a new, editable project.", &dialog);
        layout.addWidget(&explanation);
        if (recent.count()) recent.setCurrentRow(0);
        else recent_label.setText("No recent projects yet.");
        open->setEnabled(recent.currentItem());
        connect(&recent, &QListWidget::currentItemChanged, &dialog,
                [open](QListWidgetItem* item) { open->setEnabled(item); });
        connect(open, &QPushButton::clicked, &dialog, [&] { dialog.done(2); });
        connect(&recent, &QListWidget::itemActivated, &dialog, [&] { dialog.done(2); });
        connect(sample, &QPushButton::clicked, &dialog, [&] { dialog.done(3); });
        connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        dialog.resize(520, 310);
        const auto result = dialog.exec();
        if (result == 2 && recent.currentItem() && confirm_changes()) {
            open_file(recent.currentItem()->text());
        } else if (result == 3 && confirm_changes()) {
            using namespace foundation;
            viewport->new_project();
            const auto created = viewport->document().execute(std::array<ProjectCommand, 3>{
                CreateObject{"Two-Bone Rig", {}, {}, {}, SkeletonDefinition{}},
                CreateObject{"Upper Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{48}},
                CreateObject{"Lower Bone", rig_transaction_ref(1), {{}, {48, 0}}, {}, BoneDefinition{36}}
            });
            if (created) viewport->select_object(created->created_objects.back());
            remove_recovery();
            refresh_title();
        }
    }
    void open_file(const QString& path) {
        if (!viewport->open_project(path)) {
            show_file_error();
            return;
        }
        remove_recovery();
        remember_project();
        refresh_title();
    }
  public:
    bool save_file(bool as) {
        auto path = viewport->project_path();
        if (as || path.isEmpty())
            path = QFileDialog::getSaveFileName(this, QStringLiteral("Save Project"), path);
        if (path.isEmpty())
            return false;
        if (!viewport->save_project(path)) {
            show_file_error();
            return false;
        }
        remove_recovery();
        remember_project();
        refresh_title();
        return true;
    }
  private:
    bool confirm_changes() {
        if (!viewport->project_dirty())
            return true;
        const auto choice = QMessageBox::warning(
            this, QStringLiteral("Unsaved Project"), QStringLiteral("Save your changes before continuing?"),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        return choice == QMessageBox::Discard || (choice == QMessageBox::Save && save_file(false));
    }
    void show_file_error() {
        report_problem(viewport->file_message());
        QMessageBox::critical(this, QStringLiteral("Project File"), viewport->file_message());
    }
    QLabel* project_metrics_{};
    QLabel* metrics_{};
    QLabel* attachment_metrics_{};
    std::optional<std::pair<std::uint64_t, std::uint64_t>> diagnostic_stamp_;
    QListWidget* diagnostics_{};
    QLineEdit* diagnostics_filter_{};
    QComboBox* diagnostics_category_{};
    foundation::DiagnosticsModel diagnostic_model_;
    QString last_problem_;
};

QIcon load_application_icon() {
    QFile resource(QStringLiteral(":/branding/dynamo-256.png"));
    if (!resource.open(QIODevice::ReadOnly))
        return {};
    const auto bytes = resource.readAll();
    const auto image = foundation::render::decode_png({
        reinterpret_cast<const std::uint8_t*>(bytes.constData()), static_cast<std::size_t>(bytes.size())});
    if (!image)
        return {};
    const QImage pixels(image->rgba.data(), static_cast<int>(image->width), static_cast<int>(image->height),
                        QImage::Format_RGBA8888);
    return QIcon(QPixmap::fromImage(pixels.copy()));
}

int run_editor(int argc, char** argv, const QElapsedTimer& startup, QElapsedTimer& shutdown) {
    QApplication app(argc, argv);
#ifdef FOUNDATION_VIEWPORT_FORMAT
    if (app.arguments().contains(QStringLiteral("--runtime-preview-smoke")))
        return foundation::editor::run_runtime_preview_smoke();
#endif
    QApplication::setApplicationName(QStringLiteral("DynaMo"));
    QApplication::setApplicationDisplayName(QStringLiteral("DynaMo"));
    const auto branding_icon = load_application_icon();
    if (branding_icon.isNull())
        qWarning("Could not load the DynaMo icon resource.");
    else
        QApplication::setWindowIcon(branding_icon);
    const auto arguments = app.arguments();
    const bool multiple_skeletons_smoke = arguments.contains(QStringLiteral("--gpu-multiple-skeletons-smoke"));
    const bool rig_control_smoke = arguments.contains(QStringLiteral("--gpu-rig-control-authoring"));
    const bool constraint_smoke = arguments.contains(QStringLiteral("--constraint-authoring-smoke"));
    const bool linked_mesh_smoke = arguments.contains(QStringLiteral("--gpu-linked-mesh-smoke"));
    const bool image_sequence_smoke = arguments.contains(QStringLiteral("--gpu-image-sequence-smoke"));
    const bool slot_tint_smoke = arguments.contains(QStringLiteral("--gpu-slot-tint-smoke"));
    const bool image_inspector_smoke = arguments.contains(QStringLiteral("--gpu-image-inspector-smoke"));
    const bool skin_inspector_smoke = arguments.contains(QStringLiteral("--gpu-skin-inspector-smoke"));
    const bool character_inspector_smoke = arguments.contains(QStringLiteral("--gpu-character-inspector-smoke"));
    const bool deform_inspector_smoke = arguments.contains(QStringLiteral("--gpu-deform-inspector-smoke"));
    const bool shape_inspector_smoke = arguments.contains(QStringLiteral("--gpu-shape-inspector-smoke"));
    const bool constraint_inspector_smoke = arguments.contains(QStringLiteral("--gpu-constraint-inspector-smoke"));
    const bool bone_inspector_smoke = arguments.contains(QStringLiteral("--gpu-bone-inspector-smoke"));
    const bool slot_inspector_smoke = arguments.contains(QStringLiteral("--gpu-slot-inspector-smoke"));
    const bool draw_order_group_smoke = arguments.contains(QStringLiteral("--gpu-draw-order-group-smoke"));
    const bool reference_image_smoke = arguments.contains(QStringLiteral("--gpu-reference-image-smoke"));
    const bool clipping_smoke = arguments.contains(QStringLiteral("--gpu-clipping-smoke"));
    const bool physics_smoke = arguments.contains(QStringLiteral("--gpu-physics-constraint-smoke"));
    const bool path_constraint_smoke = arguments.contains(QStringLiteral("--gpu-path-constraint-smoke"));
    const bool path_smoke = arguments.contains(QStringLiteral("--gpu-path-attachment-smoke"));
    const bool skin_membership_smoke = arguments.contains(QStringLiteral("--gpu-skin-membership-smoke"));
    const bool hitbox_smoke = arguments.contains(QStringLiteral("--gpu-hitbox-smoke"));
    const bool point_attachment_smoke = arguments.contains(QStringLiteral("--gpu-point-attachment-smoke"));
    const bool attachment_smoke = arguments.contains(QStringLiteral("--attachment-authoring-smoke"));
    const bool selection_groups_smoke = arguments.contains(QStringLiteral("--selection-groups-smoke"));
    const bool preferences_smoke = arguments.contains(QStringLiteral("--preferences-smoke"));
    const bool welcome_smoke = arguments.contains(QStringLiteral("--welcome-smoke"));
    const bool diagnostics_smoke = arguments.contains(QStringLiteral("--diagnostics-smoke"));
    const bool merge_smoke = arguments.contains(QStringLiteral("--project-merge-smoke"));
    const bool atlas_smoke = arguments.contains(QStringLiteral("--atlas-export-smoke"));
    const bool psd_smoke = arguments.contains(QStringLiteral("--psd-import-smoke"));
    const bool python_smoke = arguments.contains(QStringLiteral("--python-console-smoke"));
    const bool authoring_context_smoke = arguments.contains(QStringLiteral("--authoring-context-smoke"));
    const bool workspace_smoke = authoring_context_smoke || python_smoke || psd_smoke || atlas_smoke || merge_smoke || attachment_smoke || constraint_smoke || diagnostics_smoke || welcome_smoke || selection_groups_smoke || preferences_smoke ||
                                 arguments.contains(QStringLiteral("--workspace-smoke"));
    if (workspace_smoke || arguments.contains(QStringLiteral("--gpu-audio-smoke")))
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restart_at = arguments.indexOf(QStringLiteral("--workspace-restart-smoke"));
    const bool restart_smoke = restart_at >= 0 && restart_at + 2 < arguments.size();
    const bool integration_smoke = restart_smoke && arguments.contains(QStringLiteral("--mode-integration"));
    const auto workspace_capture_at = arguments.indexOf(QStringLiteral("--capture-workspaces"));
    const bool workspace_capture = workspace_capture_at >= 0 && workspace_capture_at + 1 < arguments.size();
    const bool development_run = std::ranges::any_of(arguments, [](const QString& value) {
        return value.startsWith("--gpu-") || value.startsWith("--benchmark") || value.startsWith("--capture") ||
               value == "--measure-timeline";
    });
    const bool measure_timeline = arguments.contains(QStringLiteral("--measure-timeline"));
    const bool ghost_smoke = arguments.contains(QStringLiteral("--gpu-ghosting-smoke"));
    const bool timeline_layout_smoke = arguments.contains(QStringLiteral("--gpu-timeline-layout-smoke"));
    const bool dopesheet_smoke = arguments.contains(QStringLiteral("--gpu-dopesheet-smoke"));
    const bool mix_preview_smoke = arguments.contains(QStringLiteral("--gpu-mix-preview-smoke"));
    const bool bone_transfer_smoke = arguments.contains(QStringLiteral("--gpu-bone-transfer-smoke"));
    const bool audio_smoke = arguments.contains(QStringLiteral("--gpu-audio-smoke"));
    const bool png_export_smoke = arguments.contains(QStringLiteral("--gpu-png-export-smoke"));
    const bool animation_smoke = png_export_smoke || audio_smoke || bone_transfer_smoke || ghost_smoke || dopesheet_smoke || timeline_layout_smoke || mix_preview_smoke || arguments.contains(QStringLiteral("--gpu-animation-smoke"));
    const bool cpu_deformation = arguments.contains(QStringLiteral("--cpu-deformation"));
    const auto mesh_capture = arguments.indexOf(QStringLiteral("--capture-weight-editor"));
    const bool external_weight_smoke = arguments.contains(QStringLiteral("--gpu-external-weight-smoke"));
    const bool direct_mesh_smoke = arguments.contains(QStringLiteral("--gpu-direct-mesh-smoke"));
    const bool weight_cleanup_smoke = arguments.contains(QStringLiteral("--gpu-weight-cleanup-smoke"));
    const auto ffd_export = arguments.indexOf(QStringLiteral("--ffd-export"));
    const bool ffd_cold = arguments.contains(QStringLiteral("--ffd-cold-reopen"));
    const bool ffd_playback_smoke = arguments.contains(QStringLiteral("--gpu-ffd-foldover-playback-smoke"));
    const bool ffd_stage_one_smoke = ffd_playback_smoke ||
        arguments.contains(QStringLiteral("--gpu-ffd-stage-one-smoke"));
    const bool stack_controls_smoke = arguments.contains(QStringLiteral("--gpu-stack-controls-smoke"));
    const bool nested_warp_smoke = arguments.contains(QStringLiteral("--gpu-nested-warp-smoke"));
    const bool weight_binding_smoke = arguments.contains(QStringLiteral("--gpu-weight-binding-smoke"));
    const bool beacon_reference = arguments.contains(QStringLiteral("--gpu-beacon-reference-smoke"));
    const bool topology_smoke = arguments.contains(QStringLiteral("--gpu-viewport-topology-smoke"));
    const bool first_frame_recovery = arguments.contains(QStringLiteral("--gpu-first-frame-recovery-smoke"));
    const bool hide_container = arguments.contains(QStringLiteral("--first-frame-hide-container"));
    const bool mesh_smoke = stack_controls_smoke || nested_warp_smoke || beacon_reference || external_weight_smoke || direct_mesh_smoke || ffd_stage_one_smoke || weight_binding_smoke || weight_cleanup_smoke || topology_smoke || first_frame_recovery ||
                           arguments.contains(QStringLiteral("--gpu-mesh-smoke"));
    const bool outline_smoke = arguments.contains(QStringLiteral("--gpu-outline-smoke"));
    const auto outline_benchmark = qEnvironmentVariable("DYNAMO_OUTLINE_BENCHMARK");
    const bool measure_outlines = outline_smoke && (outline_benchmark == "legacy" || outline_benchmark == "current");
    const bool input_smoke = outline_smoke || arguments.contains(QStringLiteral("--gpu-input-smoke"));
    const bool character_pose_smoke = arguments.contains(QStringLiteral("--gpu-character-pose-smoke"));
    QFile profile_resource(QStringLiteral(":/shortcuts/dynamo-default.json"));
    if (!profile_resource.open(QIODevice::ReadOnly)) {
        qCritical("Could not open the bundled shortcut baseline");
        return 1;
    }
    auto defaults = foundation::input::ShortcutProfile::deserialize(profile_resource.readAll());
    if (!defaults || !defaults->diagnostics.empty() || defaults->actions.empty()) {
        qCritical("Invalid bundled shortcut profile");
        return 1;
    }
    std::optional<foundation::input::ShortcutProfile> custom;
    const auto profile_at = arguments.indexOf(QStringLiteral("--shortcut-profile"));
    if (profile_at >= 0) {
        QFile profile(arguments.value(profile_at + 1));
        if (!profile.open(QIODevice::ReadOnly) || profile.size() > 1024 * 1024) {
            qCritical("Could not read the requested shortcut profile");
            return 1;
        }
        const auto bytes = profile.readAll();
        if (bytes.trimmed().startsWith('{'))
            custom = foundation::input::ShortcutProfile::deserialize(bytes);
        else
            custom = foundation::input::ShortcutProfile::import_text(QString::fromUtf8(bytes));
        if (!custom || !custom->diagnostics.empty() || custom->actions.empty()) {
            if (custom)
                for (const auto& diagnostic : custom->diagnostics)
                    qCritical().noquote() << diagnostic.line << diagnostic.detail;
            qCritical("Invalid shortcut profile");
            return 1;
        }
    }
    const auto export_at = arguments.indexOf(QStringLiteral("--export-shortcuts"));
    if (export_at >= 0) {
        QSaveFile output(arguments.value(export_at + 1));
        const auto bytes = (custom ? *custom : *defaults).serialize();
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
            qCritical("Could not export the shortcut profile");
            return 1;
        }
        return 0;
    }
    const bool smoke = arguments.contains(QStringLiteral("--gpu-smoke"));
    const bool rig_smoke = arguments.contains(QStringLiteral("--gpu-rig-smoke"));
    const auto animation_bench_at = arguments.indexOf(QStringLiteral("--benchmark-animation"));
    const auto animation_bench =
        animation_bench_at < 0 ? 0U : std::min(arguments.value(animation_bench_at + 1).toUInt(), 1000U);
    const bool benchmark_rig = arguments.contains(QStringLiteral("--benchmark-rig"));
    const auto character_at = arguments.indexOf(QStringLiteral("--character"));
    const auto skin_at = arguments.indexOf(QStringLiteral("--skin"));
    const bool edit_smoke = arguments.contains(QStringLiteral("--gpu-edit-smoke"));
    const bool hidden_pixel_smoke = arguments.contains(QStringLiteral("--gpu-pixel-hidden-smoke"));
    const bool pixel_smoke = hidden_pixel_smoke || arguments.contains(QStringLiteral("--gpu-pixel-smoke"));
    const bool lost_smoke = arguments.contains(QStringLiteral("--gpu-loss-smoke"));
    const auto capture_at = arguments.indexOf(QStringLiteral("--capture"));
    const auto benchmark_at = arguments.indexOf(QStringLiteral("--benchmark-viewport"));
    const bool capture = capture_at >= 0 && capture_at + 1 < arguments.size();
    const auto count = benchmark_at >= 0 && benchmark_at + 1 < arguments.size()
                           ? arguments.at(benchmark_at + 1).toUInt()
                           : 0U;
    unsigned frames = 0;
    const bool failure_smoke = arguments.contains(QStringLiteral("--gpu-failure-smoke"));
    foundation::apply_editor_style(app);
    MenuActivationGuard menu_activation(app);
    DecimalPointInput decimal_point(app);

    foundation::Engine engine([](foundation::LogRecord record) {
        qInfo().noquote() << "event=" << QString::fromUtf8(record.event) << QString::fromUtf8(record.message);
    });
    if (engine.start() != foundation::StartResult::started) {
        return 1;
    }

    enum class Stage { initial, resize, minimize, restore, finished };
    Stage stage = Stage::initial;
    const bool trace_mesh_start = mesh_smoke && qEnvironmentVariableIsSet("DYNAMO_TRACE_CAPTURE");
    enum class ExposureStep { initial, hide_queued, hidden, restore_queued, restored, verified };
    auto exposure_step = ExposureStep::initial;
    const bool trace_first_frame = mesh_smoke && qEnvironmentVariableIsSet("DYNAMO_TRACE_FIRST_FRAME");
    bool traced_startup_wait = false, traced_startup_skip = false;
    if (trace_mesh_start)
        QObject::connect(&app, &QGuiApplication::applicationStateChanged, &app,
                         [](Qt::ApplicationState state) { qInfo() << "Mesh smoke application state" << state; });
    const auto resize_probe = smoke ? qEnvironmentVariable("DYNAMO_RESIZE_PROBE") : QString{};
    if (!resize_probe.isEmpty() && resize_probe != "window" && resize_probe != "dock") return 1;
    std::shared_ptr<foundation::ResizeTiming> resize_timing;
    qint64 qt_resize_ns = 0;
    int dock_before = 0, dock_after = 0;
    QSize dock_host_size;
    QElapsedTimer operation;
    QSize first_frame;
    foundation::input::ActionRegistry actions;
    std::unique_ptr<foundation::input::ShortcutManager> shortcuts;
    EditorWindow window;
    std::unique_ptr<foundation::input::InputRouter> router;
    window.setWindowTitle(QStringLiteral("DynaMo"));
    // The FFD fixture compares pixel regions across animation panel updates. Reserve
    // room for the dock controls so their size hints do not resize the drawable.
    window.resize(ffd_stage_one_smoke ? 1000 : 1280, 800);
    window.statusBar()->showMessage(QStringLiteral("Initializing GPU viewport…"));
    foundation::Viewport* viewport = nullptr;
    std::unique_ptr<foundation::RigControls> rig_controls;
    bool input_smoke_started = false;
    std::size_t outline_frames = 0;
    QElapsedTimer outline_interval;
    std::optional<QTemporaryDir> outline_fixture;
    std::optional<QTemporaryDir> startup_capture;
    foundation::AnimationPanel* animation_panel = nullptr;
    std::optional<QTemporaryDir> workspace_fixture;
    std::unique_ptr<QSettings> workspace_settings;
    std::unique_ptr<foundation::Workspaces> workspaces;
    viewport = new foundation::Viewport(
        [&](QSize pixels) {
            window.report_problem(viewport->file_message());
            if (animation_panel) animation_panel->refresh();
            if (rig_controls) rig_controls->refresh();
            if (workspaces) workspaces->sync_paint_bone();
            window.report_metrics(viewport->status());
            if (window.viewport)
                window.refresh_title();
            if (multiple_skeletons_smoke) {
                if (stage != Stage::initial) return;
                stage = Stage::finished;
                QTimer::singleShot(0, &app, [&] {
                    const bool ok = viewport->isExposed() && rig_controls && rig_controls->exercise_multiple_skeletons();
                    app.exit(ok ? 0 : 1);
                });
                return;
            }
            if (linked_mesh_smoke || image_sequence_smoke || slot_tint_smoke || image_inspector_smoke || skin_inspector_smoke || character_inspector_smoke || shape_inspector_smoke || deform_inspector_smoke || constraint_inspector_smoke || bone_inspector_smoke || slot_inspector_smoke || draw_order_group_smoke) {
                if (stage != Stage::initial) return;
                stage = Stage::finished;
                QTimer::singleShot(0, &app, [&] {
                    const bool ok = viewport->isExposed() && rig_controls &&
                        (linked_mesh_smoke ? rig_controls->exercise_linked_mesh() :
                         image_sequence_smoke ? rig_controls->exercise_image_sequence() :
                         slot_tint_smoke ? rig_controls->exercise_slot_secondary_tint() :
                         image_inspector_smoke ? rig_controls->exercise_image_inspector() :
                         skin_inspector_smoke ? rig_controls->exercise_skin_inspector() :
                         character_inspector_smoke ? rig_controls->exercise_character_inspector() :
                         deform_inspector_smoke ? rig_controls->exercise_deform_inspector() :
                         shape_inspector_smoke ? rig_controls->exercise_shape_inspector() :
                         constraint_inspector_smoke ? rig_controls->exercise_constraint_inspector() :
                         bone_inspector_smoke ? rig_controls->exercise_bone_inspector() :
                         slot_inspector_smoke ? rig_controls->exercise_slot_inspector() : rig_controls->exercise_draw_order_group());
                    app.exit(ok ? 0 : 1);
                });
                return;
            }
            if (reference_image_smoke) {
                if (stage != Stage::initial) return;
                stage = Stage::finished;
                QTimer::singleShot(0, &app, [&] {
                    const bool ok = viewport->isExposed() && rig_controls && rig_controls->exercise_reference_image();
                    app.exit(ok ? 0 : 1);
                });
                return;
            }
            if (physics_smoke || path_constraint_smoke || path_smoke || skin_membership_smoke || clipping_smoke || hitbox_smoke || point_attachment_smoke) {
                if (stage != Stage::initial) return;
                stage = Stage::finished;
                QTimer::singleShot(0, &app, [&] {
                    const bool ok = viewport->isExposed() && rig_controls &&
                        (physics_smoke ? rig_controls->exercise_physics_constraint() :
                         path_constraint_smoke ? rig_controls->exercise_path_constraint() :
                         path_smoke ? rig_controls->exercise_path_attachment() :
                         skin_membership_smoke ? rig_controls->exercise_skin_membership() :
                         clipping_smoke ? rig_controls->exercise_clipping_attachment() :
                         hitbox_smoke ? rig_controls->exercise_hitbox_attachment() : rig_controls->exercise_point_attachment());
                    app.exit(ok ? 0 : 1);
                });
                return;
            }
            if (rig_control_smoke) {
                if (stage != Stage::initial) return;
                stage = Stage::finished;
                QTimer::singleShot(0, &app, [&] {
                    const bool ok = viewport->isExposed() && animation_panel &&
                        foundation::exercise_rig_control_authoring(window, *viewport, *animation_panel, actions);
                    app.exit(ok ? 0 : 1);
                });
                return;
            }
            if (restart_smoke) {
                if (stage != Stage::initial) return;
                stage = Stage::finished;
                QTimer::singleShot(0, &app, [&] {
                    const auto stage_name = arguments.at(restart_at + 2);
                    const bool writing = stage_name == "write";
                    const bool ok = workspaces && (writing || stage_name == "read") &&
                        (!integration_smoke || (rig_controls && viewport->gpu_deformed_vertices() > 0 &&
                                                rig_controls->exercise_mode_integration(writing))) &&
                        workspaces->exercise_restart(writing, actions);
                    if (ok && qEnvironmentVariableIsSet("DYNAMO_DOCK_GESTURE_LIVE")) return;
                    app.exit(ok ? 0 : 1);
                });
                return;
            }
            if (measure_timeline && animation_panel) {
                if (stage != Stage::initial) return;
                stage = Stage::finished;
                const bool measured = animation_panel->measure_timeline();
                QTimer::singleShot(0, &app, [&app, measured] { app.exit(measured ? 0 : 1); });
                return;
            }
            if (character_pose_smoke) {
                if (stage != Stage::initial) return;
                stage = Stage::finished;
                const auto character = viewport->document().object(viewport->previewed_character());
                const auto* link = character ? std::get_if<foundation::CharacterDefinition>(&character->rig) : nullptr;
                if (link && link->external && rig_controls) {
                    viewport->set_pose_mode(true);
                    const auto bone = viewport->external_inspector_bone();
                    viewport->select_object(bone);
                    const bool verified = bone && rig_controls->exercise_inherited_properties();
                    qInfo() << "External Inspector override isolation and history" << verified;
                    QTimer::singleShot(0, &app, [&app, verified] { app.exit(verified ? 0 : 1); });
                    return;
                }
                const bool ok = rig_controls && viewport->exercise_character_group_pose([&] {
                    return rig_controls->exercise_continuous_pose(true) && rig_controls->exercise_inherited_properties();
                }) && viewport->exercise_bone_names();
                qInfo() << "Character group pose override isolation and history" << ok;
                if (const auto proof = qEnvironmentVariable("DYNAMO_BONE_NAMES_CAPTURE"); ok && !proof.isEmpty()) {
                    viewport->capture(proof, [&app](bool saved) { app.exit(saved ? 0 : 1); });
                    return;
                }
                QTimer::singleShot(0, &app, [&app, ok] { app.exit(ok ? 0 : 1); });
                return;
            }
            if (animation_smoke) {
                if (stage != Stage::initial) return;
                stage = Stage::finished;
                if (png_export_smoke) {
                    QTimer::singleShot(0, &app, [&] {
                        app.exit(window.exercise_png_export() ? 0 : 1);
                    });
                    return;
                }
                if (audio_smoke) {
                    QTimer::singleShot(0, &app, [&] {
                        app.exit(animation_panel && viewport->isExposed() && animation_panel->exercise_audio() ? 0 : 1);
                    });
                    return;
                }
                if (bone_transfer_smoke) {
                    QTimer::singleShot(0, &app, [&] {
                        app.exit(animation_panel && viewport->isExposed() && animation_panel->exercise_bone_transfer() ? 0 : 1);
                    });
                    return;
                }
                if (mix_preview_smoke) {
                    QTimer::singleShot(0, &app, [&] {
                        app.exit(animation_panel && animation_panel->exercise_mix_preview() ? 0 : 1);
                    });
                    return;
                }
                if (timeline_layout_smoke) {
                    QTimer::singleShot(0, &app, [&] {
                        app.exit(animation_panel && viewport->isExposed() && animation_panel->exercise_timeline_layout() ? 0 : 1);
                    });
                    return;
                }
                if (dopesheet_smoke) {
                    QTimer::singleShot(0, &app, [&] {
                        app.exit(animation_panel && animation_panel->exercise_dopesheet_scale() ? 0 : 1);
                    });
                    return;
                }
                if (ghost_smoke) {
                    QTimer::singleShot(0, &app, [&] {
                        app.exit(animation_panel && animation_panel->exercise_ghosting() ? 0 : 1);
                    });
                    return;
                }
                const bool ok = animation_panel && animation_panel->exercise() && rig_controls && rig_controls->exercise_animate_numbers();
                qInfo() << "Animation timeline drag undo and frame shortcuts" << ok;
                QTimer::singleShot(0, &app, [&app, ok] { app.exit(ok ? 0 : 1); });
                return;
            }
            if (mesh_smoke) {
                if (stage == Stage::initial) {
                    if (first_frame_recovery) {
                        if (exposure_step != ExposureStep::restored || !window.isVisible() || !viewport->isExposed()) {
                            qCritical() << "First-frame exposure fixture presented before recovery"
                                        << static_cast<int>(exposure_step);
                            app.exit(1);
                            return;
                        }
                        exposure_step = ExposureStep::verified;
                        qInfo() << "First-frame exposure fixture presented after restoration"
                                << viewport->project_session() << pixels;
                    }
                    if (first_frame_recovery || trace_first_frame) viewport->observe_startup_draw({});
                    if (trace_mesh_start)
                        qInfo() << "Mesh smoke presented first frame; queueing workflow" << pixels;
                    stage = Stage::finished;
                    QTimer::singleShot(0, &app, [&, pixels] {
                        if (trace_mesh_start)
                            qInfo() << "Mesh smoke workflow callback delivered" << viewport->isExposed();
                        if (first_frame_recovery) {
                            const bool expected_backend = (viewport->gpu_deformed_vertices() == 0) == cpu_deformation;
                            startup_capture.emplace();
                            if (!expected_backend || !startup_capture->isValid()) {
                                app.exit(1);
                                return;
                            }
                            const auto file = startup_capture->filePath("first-frame.png");
                            viewport->capture(file, [&, file, pixels](bool ok) {
                                QFile png(file);
                                if (!ok || !png.open(QIODevice::ReadOnly)) {
                                    app.exit(1);
                                    return;
                                }
                                const auto bytes = png.readAll();
                                const auto frame = foundation::render::decode_png({
                                    reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                    static_cast<std::size_t>(bytes.size())});
                                const bool valid = frame && frame->width == static_cast<std::uint32_t>(pixels.width()) &&
                                    frame->height == static_cast<std::uint32_t>(pixels.height()) &&
                                    frame->rgba.size() >= 4 &&
                                    !std::equal(frame->rgba.begin() + 4, frame->rgba.end(), frame->rgba.begin());
                                qInfo() << "First-frame exposure fixture recovered framebuffer" << valid;
                                app.exit(valid ? 0 : 1);
                            });
                            return;
                        }
                        if (external_weight_smoke) {
                            const bool ok = viewport->exercise_pinned_weight_dock(window) &&
                                rig_controls->exercise_pinned_character_weights() &&
                                viewport->exercise_weight_copy_dock(window, true);
                            qInfo() << "External character weights numeric paint reset undo redo" << ok;
                            app.exit(ok ? 0 : 1);
                            return;
                        }
                        const bool production_path = (viewport->gpu_deformed_vertices() == 0) == cpu_deformation;
                        if (beacon_reference) {
                            const bool cold = arguments.contains(QStringLiteral("--beacon-cold-reopen"));
                            const auto artifact = cold ? arguments.value(2) :
                                (ffd_export < 0 ? QString{} : arguments.value(ffd_export + 1));
                            qInfo() << "Beacon reference backend guard" << production_path
                                    << "GPU-deformed vertices" << viewport->gpu_deformed_vertices();
                            const bool ok = production_path && viewport->exercise_beacon_reference(artifact, cold);
                            app.exit(ok ? 0 : 1);
                            return;
                        }
                        if (weight_cleanup_smoke) {
                            const bool ok = production_path && viewport->exercise_weight_cleanup_dock(window);
                            app.exit(ok ? 0 : 1);
                            return;
                        }
                        if (ffd_stage_one_smoke) {
                            qInfo() << "FFD Stage 1 startup backend guard" << production_path
                                    << "GPU-deformed vertices" << viewport->gpu_deformed_vertices()
                                    << "forced CPU deformation" << cpu_deformation;
                            const auto artifact = ffd_cold ? arguments.value(2)
                                : ffd_export < 0 ? QString{} : arguments.value(ffd_export + 1);
                            const bool ok = production_path &&
                                viewport->exercise_ffd_stage_one(artifact, ffd_cold, ffd_playback_smoke);
                            if (!ok) qWarning() << "FFD Stage 1 did not complete; backend guard passed" << production_path;
                            if (ok && !ffd_cold && !ffd_playback_smoke) qInfo("Native FFD Stage 1 reflected viewport translation and manual/auto key history verified");
                            app.exit(ok ? 0 : 1);
                            return;
                        }
                        if (stack_controls_smoke) {
                            const bool ok = production_path && viewport->exercise_stack_viewport_controls(window);
                            app.exit(ok ? 0 : 1);
                            return;
                        }
                        if (nested_warp_smoke) {
                            const bool ok = production_path && viewport->exercise_nested_warp_viewport();
                            app.exit(ok ? 0 : 1);
                            return;
                        }
                        if (weight_binding_smoke) {
                            const bool ok = production_path && viewport->exercise_weight_binding_dock(window);
                            app.exit(ok ? 0 : 1);
                            return;
                        }
                        const auto capture_path = mesh_capture < 0 ? QString{} : arguments.value(mesh_capture + 1);
                        if (topology_smoke) {
                            const bool ok = (production_path || !viewport->previewed_character()) &&
                                viewport->exercise_viewport_topology(window,
                                capture_path.isEmpty() ? QString{} : QFileInfo(capture_path).absolutePath());
                            qInfo() << "Main viewport region conversion and topology" << ok;
                            app.exit(ok ? 0 : 1);
                            return;
                        }
                        const bool direct = viewport->exercise_mesh_viewport(
                            capture_path.isEmpty() ? QString{} : QFileInfo(capture_path).absolutePath());
                        qInfo() << "Main viewport vertex edge warp weight cancellation undo redo" << direct;
                        if (direct_mesh_smoke) {
                            app.exit(production_path && direct ? 0 : 1);
                            return;
                        }
                        const bool ok = production_path && direct &&
                            animation_panel && animation_panel->exercise_deformation([&](foundation::ObjectId clip) {
                                return viewport->exercise_viewport_auto_key(
                                    clip, capture_path.isEmpty() ? QString{} : QFileInfo(capture_path).absolutePath());
                            }) && viewport->exercise_weight_copy_dock(window, false) &&
                            viewport->exercise_weight_copy_dock(window, false, true) &&
                            viewport->exercise_boundary_weld_dock(window) &&
                            viewport->exercise_weight_binding_dock(window);
                        qInfo() << "Mesh weight stroke cancellation undo redo" << ok;
                        app.exit(ok ? 0 : 1);
                    });
                }
                return;
            }
            if (hidden_pixel_smoke) {
                window.hide();
                return;
            }
            if (outline_smoke) {
                if (!std::exchange(input_smoke_started, true)) {
                    const auto ok = measure_outlines && qEnvironmentVariableIsSet("DYNAMO_OUTLINE_DEFORMED")
                        ? viewport->prepare_outline_mesh_benchmark() : viewport->exercise_attachment_outlines();
                    qInfo() << "Attachment outline geometry and hover history" << ok;
                    const auto evidence = qEnvironmentVariable("DYNAMO_OUTLINE_CAPTURE");
                    if (!ok)
                        app.exit(1);
                    else if (measure_outlines) {
                        outline_interval.start();
                        viewport->redraw_outline_sample();
                    } else {
                        outline_fixture.emplace();
                        if (evidence.isEmpty() && !outline_fixture->isValid()) {
                            app.exit(1);
                            return;
                        }
                        const auto output = evidence.isEmpty() ? outline_fixture->filePath("outlines.png") : evidence;
                        viewport->capture(output, [&app, output](bool captured) {
                            QFile file(output);
                            const auto png = captured && file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
                            const auto image = foundation::render::decode_png({
                                reinterpret_cast<const std::uint8_t*>(png.constData()),
                                static_cast<std::size_t>(png.size())});
                            std::size_t white = 0, turquoise = 0;
                            if (image) for (std::size_t i = 0; i + 3 < image->rgba.size(); i += 4) {
                                const auto r = image->rgba[i], g = image->rgba[i + 1], b = image->rgba[i + 2];
                                white += r >= 248 && g >= 248 && b >= 248;
                                turquoise += std::abs(r - 66) <= 4 && std::abs(g - 226) <= 4 &&
                                    std::abs(b - 207) <= 4;
                            }
                            const bool verified = white >= 16 && turquoise >= 16;
                            qInfo() << "Native outline pixels" << verified << white << turquoise;
                            app.exit(verified ? 0 : 1);
                        });
                    }
                } else if (measure_outlines) {
                    const auto interval = static_cast<double>(outline_interval.nsecsElapsed()) / 1e6;
                    outline_interval.restart();
                    if (++outline_frames > 10)
                        qInfo().noquote() << "outline_sample" << viewport->outline_preparation_ms()
                                          << interval << viewport->sample() << viewport->outline_transition_ms();
                    if (outline_frames == 74)
                        app.exit(0);
                    else
                        viewport->redraw_outline_sample();
                }
                return;
            }
            if (input_smoke) {
                if (std::exchange(input_smoke_started, true)) return;
                QTimer::singleShot(0, &app, [viewport, &app, &window] {
                    const bool ok = viewport->exercise_input(window);
                    qInfo() << "Shortcut dispatch and gesture cancellation" << ok;
                    const auto evidence = qEnvironmentVariable("DYNAMO_GROUP_TRANSFORM_CAPTURE");
                    if (ok && !evidence.isEmpty())
                        viewport->capture(evidence, [&app](bool captured) { app.exit(captured ? 0 : 1); });
                    else
                        app.exit(ok ? 0 : 1);
                });
                return;
            }
            if (rig_smoke) {
                const bool ok = viewport->exercise_rig();
                qInfo() << "Rig pose reset setup undo safe save reload" << ok;
                QTimer::singleShot(0, &app, [&app, ok] { app.exit(ok ? 0 : 1); });
                return;
            }
            if (edit_smoke) {
                const bool ok = viewport->exercise_editing();
                qInfo() << "Preview cancel commit undo redo and PNG" << ok;
                QTimer::singleShot(0, &app, [&app, ok] { app.exit(ok ? 0 : 1); });
                return;
            }
            if (count || benchmark_rig || animation_bench) {
                ++frames;
                if (frames > 12)
                    qInfo().noquote() << "sample" << viewport->sample();
                if (frames >= 72)
                    QTimer::singleShot(0, &app, &QCoreApplication::quit);
                else
                    viewport->redraw();
                return;
            }
            if (lost_smoke) {
                if (++frames == 1)
                    viewport->force_device_loss();
                else if (frames == 2) {
                    qInfo("Recovered surface after device loss");
                    app.quit();
                }
                return;
            }
            if (failure_smoke) {
                qCritical("GPU failure smoke unexpectedly presented a frame");
                app.exit(1);
                return;
            }
            if (!smoke) {
                return;
            }
            if (stage == Stage::initial) {
                first_frame = pixels;
                stage = Stage::resize;
                qInfo() << "Presented first frame" << pixels << "startup_ns" << startup.nsecsElapsed();
                QTimer::singleShot(300, &window, [&] {
                    if (resize_probe.isEmpty()) {
                        operation.start();
                        window.resize(1020, 640);
                        return;
                    }
                    const auto window_before = window.size();
                    auto* dock = window.findChild<QDockWidget*>("hierarchy");
                    resize_timing = std::make_shared<foundation::ResizeTiming>();
                    viewport->measure_resize(first_frame, resize_timing);
                    operation.start();
                    resize_timing->requested_at = std::chrono::steady_clock::now();
                    if (resize_probe == "dock") {
                        if (!dock || !dock->isVisible()) {
                            qCritical("The Hierarchy dock is unavailable for resize measurement");
                            app.exit(1);
                            return;
                        }
                        dock_host_size = window_before;
                        dock_before = dock->width();
                        window.resizeDocks({dock}, {dock_before + 64}, Qt::Horizontal);
                    } else {
                        window.resize(1020, 640);
                    }
                    window.layout()->activate();
                    qt_resize_ns = operation.nsecsElapsed();
                    if (resize_probe == "dock") {
                        dock_after = dock->width();
                        if (dock_after <= dock_before || window.size() != window_before) {
                            qCritical() << "Dock resize failed" << dock_before << dock_after
                                        << window_before << window.size();
                            app.exit(1);
                        }
                    }
                });
            } else if (stage == Stage::resize && operation.isValid() && pixels != first_frame) {
                stage = Stage::minimize;
                const auto presented_ns = operation.nsecsElapsed();
                qInfo() << "Presented resized frame" << pixels << "resize_ns" << presented_ns;
                if (resize_timing) {
                    if (resize_probe == "dock") {
                        const auto* dock = window.findChild<QDockWidget*>("hierarchy");
                        if (!dock || !dock->isVisible() || dock->width() != dock_after || window.size() != dock_host_size) {
                            qCritical("Dock or host geometry changed before viewport presentation");
                            app.exit(1);
                            return;
                        }
                    }
                    auto* poll = new QTimer(&window);
                    QObject::connect(poll, &QTimer::timeout, poll, [&, poll, pixels, presented_ns] {
                        viewport->poll_resize_timing();
                        if (!resize_timing->failed && !resize_timing->completion_ns) return;
                        poll->stop();
                        if (resize_timing->failed || resize_timing->surface_ns <= 0 ||
                            *resize_timing->completion_ns <= 0 || qt_resize_ns <= 0 ||
                            resize_timing->draw_start_ns < qt_resize_ns) {
                            qCritical("Resize timing did not receive valid measurements");
                            app.exit(1);
                            return;
                        }
                        qInfo().nospace().noquote()
                            << "resize_probe=" << resize_probe << " dpr=" << viewport->devicePixelRatio()
                            << " from=" << first_frame.width() << "x" << first_frame.height()
                            << " to=" << pixels.width() << "x" << pixels.height()
                            << " dock_before=" << dock_before << " dock_after=" << dock_after
                            << " qt_ns=" << qt_resize_ns << " qt_to_draw_ns=" << resize_timing->draw_start_ns
                            << " surface_ns=" << resize_timing->surface_ns
                            << " gpu_completion_ns=" << *resize_timing->completion_ns
                            << " presented_ns=" << presented_ns;
                        stage = Stage::finished;
                        app.exit(0);
                    });
                    poll->start(1);
                    return;
                }
                QTimer::singleShot(300, &window, [&] {
                    window.showMinimized();
                    QTimer::singleShot(500, &window, [&] {
                        if (!window.isMinimized()) {
                            qCritical("GPU smoke window did not minimize");
                            app.exit(1);
                            return;
                        }
                        stage = Stage::restore;
                        operation.start();
                        window.showNormal();
                    });
                });
            } else if (stage == Stage::restore && !window.isMinimized()) {
                stage = Stage::finished;
                qInfo() << "Presented restored frame" << pixels << "restore_ns" << operation.nsecsElapsed();
                QTimer::singleShot(300, &window, &QWidget::close);
            }
        },
        [&] {
            const auto message = QStringLiteral("GPU viewport unavailable. See application log.");
            window.statusBar()->showMessage(message);
            window.report_problem(message);
            if (smoke || failure_smoke || capture || count || lost_smoke || pixel_smoke || edit_smoke ||
                rig_smoke || benchmark_rig || animation_bench || input_smoke || mesh_smoke || animation_smoke || character_pose_smoke ||
                measure_timeline) {
                if (failure_smoke) {
                    qInfo("GPU failure reached the viewport error state");
                }
                app.exit(failure_smoke ? 0 : 1);
            }
        },
        failure_smoke,
        arguments.size() > 2 && arguments.at(1) == QStringLiteral("--project") ? arguments.at(2) : QString{});
    if (measure_outlines)
        viewport->benchmark_outlines(outline_benchmark == "legacy");
    if (cpu_deformation)
        viewport->use_cpu_deformation();
    if (animation_bench)
        viewport->benchmark_animation(animation_bench);
    if (benchmark_rig)
        viewport->benchmark_rig();
    if (character_at >= 0 && character_at + 1 < arguments.size()) {
        for (const auto id : viewport->document().children()) {
            const auto r = viewport->document().object(id);
            if (r && std::holds_alternative<foundation::CharacterDefinition>(r->rig) &&
                QString::fromStdString(r->name) == arguments.at(character_at + 1)) {
                viewport->preview_character(id);
                break;
            }
        }
    }
    const auto clip_at = arguments.indexOf(QStringLiteral("--clip"));
    if (clip_at >= 0) {
        auto find_clip = [&](const QString& name) -> std::shared_ptr<const foundation::CompiledAnimation> {
            for (const auto id : viewport->document().children()) {
                const auto record = viewport->document().object(id);
                if (!record || !std::holds_alternative<foundation::AnimationDefinition>(record->rig) ||
                    QString::fromStdString(record->name) != name)
                    continue;
                if (auto result = foundation::compile_animation(viewport->document(), id))
                    return *result;
            }
            return {};
        };
        auto clip = find_clip(arguments.value(clip_at + 1));
        const auto tick_at = arguments.indexOf(QStringLiteral("--tick"));
        bool ok = tick_at < 0;
        const auto ticks = tick_at < 0 ? 0 : arguments.value(tick_at + 1).toLongLong(&ok);
        if (!clip || !ok) {
            qCritical("Could not resolve animation clip or tick");
            return 1;
        }
        viewport->animate_clip(std::move(clip), ticks);
        const auto mix_at = arguments.indexOf(QStringLiteral("--mix-clip"));
        if (mix_at >= 0) {
            auto mix = find_clip(arguments.value(mix_at + 1));
            const auto weight = arguments.value(mix_at + 2).toDouble(&ok);
            if (!mix || !ok || !(weight >= 0 && weight <= 1)) {
                qCritical("Could not resolve transition clip or weight");
                return 1;
            }
            viewport->blend_clip(std::move(mix), ticks, weight);
        }
    }
    if (arguments.contains(QStringLiteral("--ghost")))
        viewport->ghosting(true);
    if (skin_at >= 0 && skin_at + 1 < arguments.size()) {
        for (const auto id : viewport->document().traversal()) {
            const auto r = viewport->document().object(id);
            if (r && std::holds_alternative<foundation::SkinDefinition>(r->rig) &&
                QString::fromStdString(r->name) == arguments.at(skin_at + 1)) {
                viewport->choose_skin(id);
                break;
            }
        }
    }
    if (count)
        viewport->benchmark(std::min(count, 100000U),
                            arguments.contains(QStringLiteral("--multiple-textures")));
    if (pixel_smoke)
        viewport->pixel_test([&](bool ok) {
            if (hidden_pixel_smoke) {
                const bool hidden_readback = !viewport->isExposed() && viewport->pixel_test_polled_while_hidden();
                qInfo() << "Pixel readback completed while hidden" << hidden_readback;
                ok = ok && hidden_readback;
            }
            qInfo() << "Pixel blend reference" << ok;
            app.exit(ok ? 0 : 1);
        });
    if (capture && qEnvironmentVariableIsSet("DYNAMO_ATTACHMENT_REOPEN_EXPECTED")) {
        const bool matches = viewport->verify_attachment_reopen(qEnvironmentVariable("DYNAMO_ATTACHMENT_REOPEN_EXPECTED"));
        qInfo() << "Independent attachment reopen matches recorded UVs and records" << matches;
        if (!matches) return 1;
    }
    if (capture)
        viewport->capture(arguments.at(capture_at + 1), [&](bool ok) { app.exit(ok ? 0 : 1); });
    if (resize_probe == "dock" ||
        !(smoke || failure_smoke || capture || count || lost_smoke || pixel_smoke || edit_smoke ||
          rig_smoke || benchmark_rig || animation_bench)) {
        window.viewport = viewport;
        window.setup_files(actions);
        viewport->register_input(actions, *window.menuBar()->addMenu(QStringLiteral("View")));
        rig_controls = std::make_unique<foundation::RigControls>(window, *viewport, actions,
            [&] { return animation_panel && animation_panel->is_animating(); },
            [&](foundation::ObjectId target, foundation::AnimationChannel channel) {
                return animation_panel && animation_panel->keyed_here(target, channel);
            });
        rig_controls->save_first = [&window] { return window.save_file(false); };
        animation_panel = new foundation::AnimationPanel(window, *viewport, actions);
        // Window tests neither read nor change the saved choice of the user.
        const bool window_test = std::ranges::any_of(arguments, [](const QString& value) { return value.endsWith("-smoke"); });
        if (!development_run && !window_test) animation_panel->remember_auto_key();
        viewport->use_animation_panel(*animation_panel);
#ifdef FOUNDATION_VIEWPORT_FORMAT
        window.agent_panel = new foundation::AgentPanel(window, *viewport, *animation_panel);
        window.agent_panel->changed = [&window] { window.refresh_title(); };
#ifdef FOUNDATION_PYTHON
        auto* script_console = new QDockWidget("Console", &window);
        script_console->setObjectName("pythonConsole");
        script_console->setTitleBarWidget(new foundation::DockTabHeader(window, *script_console));
        script_console->setWidget(new foundation::editor::PythonConsole(*viewport, *window.agent_panel, script_console));
        window.setTabPosition(Qt::BottomDockWidgetArea, QTabWidget::North);
        window.addDockWidget(Qt::BottomDockWidgetArea, script_console);
        window.tabifyDockWidget(animation_panel, script_console);
        script_console->hide();
#endif
#endif
        rig_controls->use_animation_panel(*animation_panel);
        foundation::register_mesh_editor(window, *viewport, *animation_panel, actions, rig_controls->deform_inspector());
        auto* views = window.menuBar()->addMenu(QStringLiteral("Views"));
        views->setObjectName("dynamo.views");
        using namespace foundation::input;
        for (const auto& [id, label, name] : std::array{
                 std::tuple{"view.tree", "Tree", "hierarchy"},
                 std::tuple{"view.inspector", "Inspector", "inspector"},
                 std::tuple{"view.tools", "Tools", "dynamo.tool-strip"},
                 std::tuple{"view.viewport_display", "Viewport Display", "dynamo.view-button"},
                 std::tuple{"view.rig_controls", "Rig Controls", "rigControls"},
#ifdef FOUNDATION_VIEWPORT_FORMAT
                 std::tuple{"view.agent", "Agent", "agent"},
#endif
                 std::tuple{"diagnostics.panel", "Metrics and Diagnostics", "diagnostics"}}) {
            const auto dock_name = QString::fromLatin1(name);
            auto* item = views->addAction(QString::fromLatin1(label));
            if (!actions.actions().contains(id))
                actions.add({id, label, "Views", {}, InputContext::global, false, false,
                    [&window, dock_name](Trigger) {
                        if (dock_name == "dynamo.tool-strip") {
                            if (window.workspace_controller) window.workspace_controller->toggle_tools();
                        } else if (dock_name == "dynamo.view-button") {
                            if (window.workspace_controller) window.workspace_controller->open_view_menu();
                        } else if (auto* dock = window.findChild<QDockWidget*>(dock_name)) {
                            dock->setVisible(dock->isHidden());
                            if (dock_name == "agent" && !dock->isHidden()) dock->raise();
                        }
                    }});
            actions.bind(*item, id);
            // Viewport Display opens a menu. The other entries show or hide a surface.
            if (dock_name == "dynamo.view-button") continue;
            item->setCheckable(true);
            QObject::connect(views, &QMenu::aboutToShow, item, [&window, item, dock_name] {
                if (auto* dock = window.findChild<QDockWidget*>(dock_name)) item->setChecked(!dock->isHidden());
            });
        }
        const auto bind_view = [&](const char* id, const char* label) {
            auto* item = views->addAction(QString::fromUtf8(label));
            actions.bind(*item, QString::fromLatin1(id));
            return item;
        };
        views->addSeparator();
        bind_view("mesh.show_tools", "Mesh Tools…");
        bind_view("mesh.show_weights", "Weights…");
        bind_view("rig.skin_select", "Skins…");
        bind_view("view.slot_color", "Slot Color");
#ifdef FOUNDATION_PYTHON
        if (auto* console = window.findChild<QDockWidget*>("pythonConsole")) {
            auto* console_action = console->toggleViewAction();
            console_action->setObjectName("dynamo.views.python_console");
            console_action->setData("view.python_console");
            views->addAction(console_action);
        }
#endif
        bind_view("character.preview", "Preview Character…");
        views->addSeparator();
        animation_panel->register_views(*views, actions);
        static constexpr const char* docks[] = {"view.tree", "view.inspector", "view.tools",
            "view.viewport_display", "view.rig_controls",
#ifdef FOUNDATION_VIEWPORT_FORMAT
            "view.agent",
#endif
            "diagnostics.panel",
#ifdef FOUNDATION_PYTHON
            "view.python_console",
#endif
        };
        static constexpr const char* panels[] = {"mesh.show_tools", "mesh.show_weights", "rig.skin_select",
            "view.slot_color", "character.preview"};
        static constexpr const char* animation_views[] = {"view.animations", "view.playback",
            nullptr, "animation.show_dopesheet", "animation.show_timeline",
            "animation.show_graph"};
        const std::array view_sections{
            foundation::ui::MenuSection{"Docks", "dynamo.views.docks", docks},
            foundation::ui::MenuSection{"Panels", "dynamo.views.panels", panels},
            foundation::ui::MenuSection{"Animation", "dynamo.views.animation", animation_views}};
        foundation::ui::organize_menu(*views, std::span<const char* const>{}, std::span{view_sections});
#ifdef Q_OS_MACOS
        actions.add({"editor.about", "About DynaMo", "Menu", {}, InputContext::global, false, false,
                     [&window](Trigger) { foundation::ui::show_about(window); }});
        actions.add({"editor.quit", "Quit DynaMo", "Menu", {}, InputContext::global, false, false,
                     [&window](Trigger) { window.close(); }});
#endif
        actions.add({"editor.command_search", "Search Commands…", "Menu", {}, InputContext::global, false, false,
            [&window, &actions, &shortcuts](Trigger) {
                foundation::ui::CommandSearch search(window, actions, *shortcuts);
                if (search.exec() != QDialog::Accepted) return;
                // The command may open its own dialog or depend on the focus restored after closing.
                QTimer::singleShot(0, &window, [&actions, id = search.command()] {
                    static_cast<void>(actions.invoke(id));
                });
            }});
        actions.add({"editor.main_menu", "DynaMo Main Menu", "Menu", {}, InputContext::global,
            false, false, [&window](Trigger) { if (window.project_bar) window.project_bar->open_menu(); },
            [&window] { return window.project_bar && window.project_bar->isVisible(); }});
        shortcuts = std::make_unique<foundation::input::ShortcutManager>(actions, std::move(*defaults));
        if (custom)
            shortcuts->use_profile(std::move(*custom));
        for (const auto& conflict : shortcuts->conflicts())
            qWarning().noquote() << "Shortcut conflict" << conflict;
        const auto* weights_dock = window.findChild<QDockWidget*>(QStringLiteral("dynamo.viewport-weights"));
        auto* fix_bar = dynamic_cast<foundation::WeightFixBar*>(window.findChild<QWidget*>("dynamo.weight-fix"));
        auto* trace_bar = dynamic_cast<foundation::ImageTraceBar*>(window.findChild<QWidget*>("dynamo.image-trace"));
        auto* ghost_bar = dynamic_cast<foundation::SettingsBar*>(window.findChild<QWidget*>("dynamo.ghosts"));
        auto* mix_bar = dynamic_cast<foundation::SettingsBar*>(window.findChild<QWidget*>("dynamo.mix"));
        auto* reduce_bar = dynamic_cast<foundation::SettingsBar*>(window.findChild<QWidget*>("dynamo.reduce-keys"));
        auto* uv_panel = dynamic_cast<foundation::UvPanel*>(window.findChild<QWidget*>("dynamo.uv"));
        auto* pick_bar = dynamic_cast<foundation::PickBar*>(window.findChild<QWidget*>("dynamo.pick"));
        auto* proposal_bar = window.findChild<QWidget*>("dynamo.proposal");
        router = std::make_unique<foundation::input::InputRouter>(
            actions, *shortcuts, window, *viewport,
            [viewport] {
                viewport->finish_point_entry();
                viewport->cancel_input();
            },
            [viewport](QEvent& event) { return viewport->route_pointer(event); },
            [viewport, weights_dock, fix_bar, trace_bar, uv_panel, pick_bar, ghost_bar, mix_bar, reduce_bar, proposal_bar, &window](QObject* target) {
                const auto* widget = qobject_cast<QWidget*>(target);
#ifdef FOUNDATION_VIEWPORT_FORMAT
                // The preview is over the whole project, so Escape ends it before anything in it.
                if (proposal_bar && proposal_bar->isVisible() &&
                    (target == viewport || (widget && (proposal_bar->isAncestorOf(widget) ||
                                                      window.agent_panel->isAncestorOf(widget))))) {
                    window.agent_panel->bar().leave_later();
                    return true;
                }
#endif
                // Escape in the viewport also ends a preview, because the pose cannot be edited during it.
                for (auto* bar : {ghost_bar, mix_bar, reduce_bar})
                    if (bar && bar->isVisible() &&
                        ((bar != ghost_bar && target == viewport) || (widget && bar->isAncestorOf(widget)))) {
                        bar->close_later();
                        return true;
                    }
                // The hierarchy can hold the focus here, because an object can be picked in it.
                if (pick_bar && pick_bar->isVisible() &&
                    (target == viewport || qobject_cast<QTreeView*>(target) || (widget && pick_bar->isAncestorOf(widget)))) {
                    pick_bar->cancel_later();
                    return true;
                }
                if (uv_panel && uv_panel->isVisible() &&
                    (target == viewport || (widget && uv_panel->isAncestorOf(widget)))) {
                    uv_panel->cancel_later();
                    return true;
                }
                if (trace_bar && trace_bar->isVisible() && !trace_bar->waiting() &&
                    (target == viewport || (widget && trace_bar->isAncestorOf(widget)))) {
                    trace_bar->escape_later();
                    return true;
                }
                if (fix_bar && fix_bar->isVisible() && !viewport->painting_weights() &&
                    (target == viewport || (widget && fix_bar->isAncestorOf(widget)))) {
                    fix_bar->cancel_later();
                    return true;
                }
                if (target == viewport && viewport->leave_point_weights_later()) return true;
                return weights_dock && widget && weights_dock->isAncestorOf(widget) &&
                    (viewport->weight_copy_ready() || viewport->boundary_weld_ready());
            });
    }
    const bool has_workspaces = (!development_run || workspace_smoke || workspace_capture) && rig_controls;
    auto* viewport_container = QWidget::createWindowContainer(viewport, &window);
    viewport_container->setObjectName("dynamo.viewport");
    if (has_workspaces) {
        // The viewport is a native surface, so its tools sit below it instead of overlapping it.
        auto* center = new QWidget(&window);
        auto* column = new QVBoxLayout(center);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        // The texture coordinates open beside the character.
        auto* row = new QHBoxLayout;
        row->setObjectName("dynamo.viewport.row");
        row->setSpacing(0);
        row->addWidget(viewport_container, 1);
        column->addLayout(row, 1);
        center->setFocusProxy(viewport_container);
        window.setCentralWidget(center);
    } else {
        window.setCentralWidget(viewport_container);
    }
    if (has_workspaces) {
        if (restart_smoke) {
            workspace_settings = std::make_unique<QSettings>(arguments.at(restart_at + 1), QSettings::IniFormat);
        } else if (workspace_smoke || workspace_capture) {
            workspace_fixture.emplace();
            if (!workspace_fixture->isValid()) return 1;
            workspace_settings = std::make_unique<QSettings>(workspace_fixture->filePath("workspaces.ini"), QSettings::IniFormat);
        } else
            workspace_settings = std::make_unique<QSettings>("DynaMo", "DynaMo");
        window.editor_settings = workspace_settings.get();
        if (!workspace_capture && !restart_smoke) {
            const auto data = workspace_smoke ? workspace_fixture->path()
                : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
            if (!data.isEmpty()) window.enable_recovery(QDir(data).filePath("Recovery"));
        }
        workspaces = std::make_unique<foundation::Workspaces>(window, *viewport, actions, *workspace_settings);
        window.workspace_controller = workspaces.get();
#ifdef FOUNDATION_VIEWPORT_FORMAT
        if (window.agent_panel)
            window.agent_panel->open_timeline = [controller = workspaces.get()] {
                const auto tab = controller->tab();
                static_cast<void>(controller->open_tab(foundation::input::EditorTab::animate));
                return std::function<void()>([controller, tab] { static_cast<void>(controller->open_tab(tab)); });
            };
#endif
        if (auto* views = window.findChild<QMenu*>(QStringLiteral("dynamo.views"))) {
            const std::array dock_toggles{
                std::pair{"view.tree", "hierarchy"}, std::pair{"view.inspector", "inspector"},
                std::pair{"view.rig_controls", "rigControls"},
                std::pair{"view.agent", "agent"}, std::pair{"diagnostics.panel", "diagnostics"}};
            const auto bind_dock_sync = [&](auto&& self, QMenu* menu) -> void {
                for (auto* item : menu->actions()) {
                    if (auto* child = item->menu()) {
                        self(self, child);
                        continue;
                    }
                    const auto id = item->data().toString();
                    for (const auto& [toggle_id, dock_name] : dock_toggles) {
                        if (id != QString::fromLatin1(toggle_id)) continue;
                        auto* dock = window.findChild<QDockWidget*>(QString::fromLatin1(dock_name));
                        if (!dock) continue;
                        auto sync = [dock, item] { item->setChecked(!dock->isHidden()); };
                        sync();
                        QObject::connect(dock, &QDockWidget::visibilityChanged, item, sync);
                    }
                }
            };
            bind_dock_sync(bind_dock_sync, views);
        }
        // The strip shows and edits the same transform values as the Inspector.
        const auto transform_values = workspaces->tool_strip().transform_values();
        for (auto* values : transform_values) {
            values->on_edit([controls = rig_controls.get()](foundation::TransformField field, double value) {
                controls->edit_transform_value(field, value);
            });
            values->on_key([&actions] { static_cast<void>(actions.invoke("animation.key_transform")); });
        }
        if (animation_panel)
            animation_panel->on_key_transform([controls = rig_controls.get(), values = transform_values.back()] {
                controls->key_transform_values(values->fields());
            });
        rig_controls->on_transform_state([transform_values](const foundation::TransformState& state) {
            for (auto* values : transform_values) values->show_state(state);
        });
        rig_controls->on_empty_project([&workspaces](bool empty) {
            if (workspaces) workspaces->set_empty_project(empty);
        });
        rig_controls->on_authoring_context([&workspaces](const QString& context) {
            workspaces->set_authoring_context(context);
        });

        if (profile_at < 0)
            if (auto profile = foundation::input::ShortcutProfile::deserialize(
                    workspace_settings->value("input/v1/profile").toByteArray());
                profile && profile->diagnostics.empty())
                shortcuts->use_profile(std::move(*profile));
        workspaces->sync_shortcut_hints(*shortcuts);
        if (animation_panel) animation_panel->sync_shortcut_hints(*shortcuts);
        auto& settings_menu = foundation::register_shortcut_settings(window, actions, *shortcuts, *workspace_settings,
            [controller = workspaces.get(), manager = shortcuts.get(), animation_panel, &window] {
                if (window.project_bar && manager) window.project_bar->sync_hints(*manager);
                if (animation_panel && manager) animation_panel->sync_shortcut_hints(*manager);
                if (controller && manager) controller->sync_shortcut_hints(*manager);
            });
        register_editor_preferences(settings_menu, actions, *workspace_settings, window,
            [panel = animation_panel](const foundation::EditorPreferences&) {
                if (panel) panel->reload_preferences();
            });
        register_display_settings(settings_menu, actions, *viewport, *workspace_settings,
                                  [controller = workspaces.get()] { if (controller) controller->sync_panels(); });
        window.project_bar = new foundation::ui::ProjectBar(window, *shortcuts, actions);
        workspaces->sync_panels();
        if (animation_panel) animation_panel->on_clip_change([&workspaces](const QString& name) {
            if (workspaces) workspaces->set_clip(name);
        });
        workspaces->on_tab_changed([bar = window.project_bar, panel = animation_panel](foundation::input::EditorTab tab) {
            bar->sync_tab(tab);
            // Painted weights can be judged in motion without leaving the tab.
            if (panel) panel->offer_setup_preview(tab == foundation::input::EditorTab::weights);
        });
        if (animation_panel)
            animation_panel->on_setup_preview([&workspaces, controls = rig_controls.get(), active = false](
                                                  const foundation::AnimationPanel::SetupPreview& state) mutable {
                if (workspaces)
                    workspaces->animation_bar().show_preview(state.offered, state.available, state.active,
                                                             state.playing, state.repeating, state.frame);
                if (std::exchange(active, state.active) != state.active) controls->refresh_authoring_context();
            });
        router->enable_menu_navigation(foundation::platform() == foundation::Platform::windows);
        window.refresh_title();
    }
    if (arguments.contains(QStringLiteral("--wireframe")))
        viewport->show_wireframe();
    if (animation_panel)
        animation_panel->on_mode_change([&] {
            rig_controls->cancel_mode_gestures();
            router->interrupt();
        }, workspaces ? std::function<void(bool)>{[&](bool animate) {
                            const bool was_docked = !animation_panel->isHidden() && !animation_panel->isFloating();
                            const auto previous_size = viewport->size();
                            workspaces->switch_mode(animate);
                            if (window.layout()) window.layout()->activate();
                            if (auto* center = window.centralWidget()->layout()) center->activate();
                            const auto target_size = viewport_container->size();
                            const bool shrank = target_size.width() < previous_size.width() ||
                                                target_size.height() < previous_size.height();
                            viewport->fit_animate_layout(animate && !was_docked && !animation_panel->isHidden() &&
                                                         !animation_panel->isFloating() && shrank, previous_size);
                            rig_controls->follow_mode();
                        }}
                      : std::function<void(bool)>{});
    std::optional<MeshWindowTrace> mesh_window_trace;
    if (trace_first_frame)
        mesh_window_trace.emplace(window, *viewport_container, *viewport);
    if (first_frame_recovery || trace_first_frame) {
        using StartupDraw = foundation::Viewport::StartupDraw;
        const auto trace = [&](const char* phase) {
            qInfo() << "First-frame exposure fixture" << phase << "session" << viewport->project_session()
                    << "host" << static_cast<const void*>(&window) << "viewport" << static_cast<const void*>(viewport)
                    << "visible" << window.isVisible() << "active" << window.isActiveWindow()
                    << "container visible" << viewport_container->isVisible()
                    << "exposed" << viewport->isExposed() << "size" << viewport->size();
        };
        auto* exposure_target = hide_container ? viewport_container : &window;
        viewport->observe_startup_draw([&, trace, exposure_target](StartupDraw draw) {
            if (draw == StartupDraw::waiting && !traced_startup_wait) {
                traced_startup_wait = true;
                trace("first renderer wait");
            }
            if (draw == StartupDraw::unexposed && traced_startup_wait && !traced_startup_skip) {
                traced_startup_skip = true;
                trace("first retry skipped for exposure");
            }
            if (!first_frame_recovery) return;
            if (draw == StartupDraw::waiting && exposure_step == ExposureStep::initial) {
                trace("waiting, queue hide");
                exposure_step = ExposureStep::hide_queued;
                QTimer::singleShot(0, &window, [&, trace, exposure_target] {
                    exposure_target->hide();
                    exposure_step = ExposureStep::hidden;
                    trace("target hidden");
                });
            } else if (draw == StartupDraw::unexposed && exposure_step == ExposureStep::hidden &&
                       !exposure_target->isVisible() && !viewport->isExposed()) {
                trace("retry skipped, queue restore");
                exposure_step = ExposureStep::restore_queued;
                QTimer::singleShot(0, &window, [&, trace, exposure_target] {
                    exposure_step = ExposureStep::restored;
                    exposure_target->show();
                    trace("target shown");
                });
            }
        });
    }
    if (resize_probe == "dock") {
        auto* dock = window.findChild<QDockWidget*>("hierarchy");
        if (!dock) return 1;
        dock->show();
    }
    window.show();
#ifdef Q_OS_MACOS
    foundation::install_main_window_reopen(window);
#endif
    if (workspace_capture)
        QTimer::singleShot(0, &app, [&] {
            const bool ok = workspaces && workspaces->capture_presets(*viewport, arguments.at(workspace_capture_at + 1), actions);
            app.exit(ok ? 0 : 1);
        });
    if (workspace_smoke)
        QTimer::singleShot(0, &app, [&] {
            if (app.windowIcon().isNull() || app.applicationDisplayName() != QStringLiteral("DynaMo")) {
                app.exit(1);
                return;
            }
            const auto previous_document = viewport->document().id();
            const bool fresh = actions.invoke("project.new") && viewport->document().id() != previous_document &&
                               viewport->document().traversal().empty() && !viewport->project_dirty();
            if (authoring_context_smoke) {
                app.exit(fresh && animation_panel && rig_controls &&
                    window.exercise_authoring_context(*animation_panel, actions) ? 0 : 1);
                return;
            }
#ifdef FOUNDATION_VIEWPORT_FORMAT
#ifdef FOUNDATION_PYTHON
            if (python_smoke) {
                app.exit(fresh && window.exercise_python_console(actions) ? 0 : 1);
                return;
            }
#endif
            if (psd_smoke) {
                app.exit(fresh && window.exercise_psd_import(actions) ? 0 : 1);
                return;
            }
            if (atlas_smoke) {
                app.exit(fresh && window.exercise_atlas_export(actions) ? 0 : 1);
                return;
            }
            if (merge_smoke) {
                app.exit(fresh && window.exercise_project_merge(actions) ? 0 : 1);
                return;
            }
            if (preferences_smoke) {
                const bool ok = fresh && window.exercise_editor_preferences(actions) &&
                    window.exercise_display_settings(actions) &&
                    foundation::exercise_shortcut_settings(actions, *shortcuts, *workspace_settings);
                if (ok) qInfo("Native editor preferences verified shared ghost, playback and key display settings with cancel, validation, persistence and reset");
                app.exit(ok ? 0 : 1);
                return;
            }
            if (selection_groups_smoke) {
                app.exit(fresh && window.exercise_selection_groups(actions) ? 0 : 1);
                return;
            }
            if (welcome_smoke) {
                app.exit(fresh && window.exercise_welcome(actions) ? 0 : 1);
                return;
            }
            if (diagnostics_smoke) {
                app.exit(fresh && window.exercise_diagnostics(actions) ? 0 : 1);
                return;
            }
#endif
            if (attachment_smoke) {
                const bool ok = fresh && rig_controls && window.exercise_recovery(actions) &&
                                rig_controls->exercise_attachment_authoring();
                app.exit(ok ? 0 : 1);
                return;
            }
            if (constraint_smoke) {
                const bool ok = fresh && rig_controls && window.exercise_recovery(actions) &&
                                rig_controls->exercise_constraint_authoring();
                app.exit(ok ? 0 : 1);
                return;
            }
            if (qEnvironmentVariable("DYNAMO_HIERARCHY_DRAG_CASE") == "stale-reopen" &&
                qEnvironmentVariableIsSet("DYNAMO_HIERARCHY_DRAG_COORDINATES")) {
                const bool ok = fresh && workspaces && rig_controls &&
                                workspaces->exercise() && rig_controls->exercise_inspector();
                app.exit(ok ? 0 : 1);
                return;
            }
            // The steps run in this order. --steps picks some of them by name, for a change that touches only one surface.
            struct Step {
                QString name;
                std::function<bool()> run;
                /// The step that leaves the project this one works on.
                QString needs{};
            };
            const std::vector<Step> steps{
                {"project-bar", [&] { return window.project_bar && window.project_bar->exercise(); }},
                {"workspaces", [&] { return workspaces && workspaces->exercise(); }},
                {"hierarchy-folders", [&] { return rig_controls->exercise_hierarchy_folders(); }},
                {"setup-preview", [&] { return !animation_panel || animation_panel->exercise_setup_preview(); }},
                {"target-turn", [&] { return !animation_panel || animation_panel->exercise_target_turn(); }},
                {"first-bone", [&] { return !animation_panel || viewport->exercise_first_bone(); }},
                {"row-controls", [&] { return !animation_panel || animation_panel->exercise_row_controls(); }},
                {"inspector", [&] { return rig_controls->exercise_inspector(); }},
                {"bone-creation", [&] { return rig_controls->exercise_bone_creation(); }, "inspector"},
                {"property-editors", [&] { return rig_controls->exercise_property_editors(); }, "inspector"},
                {"shortcut-settings", [&] {
                    return foundation::exercise_shortcut_settings(actions, *shortcuts, *workspace_settings);
                }},
                {"recovery", [&] { return window.exercise_recovery(actions); }},
                {"stack-and-drives", [&] { return rig_controls->exercise_stack_and_drive_inspector(); }, "recovery"},
                {"large-hierarchy", [&] {
                    return !qEnvironmentVariableIsSet("DYNAMO_LARGE_HIERARCHY") || rig_controls->exercise_large_hierarchy();
                }},
                {"modes", [&] { return workspaces->exercise_modes(actions); }},
                {"mode-policy", [&] { return rig_controls->exercise_mode_policy(); }, "recovery"},
                {"panels", [&] { return workspaces->exercise_panels(actions, *shortcuts); }},
                {"views", [&] { return workspaces->exercise_views(*viewport, actions, *shortcuts); }, "inspector"},
                {"mode-tree", [&] { return rig_controls->exercise_mode_tree(); }, "inspector"},
                {"contextual-inspector", [&] { return rig_controls->exercise_contextual_inspector(); }},
                {"transform-strip", [&] { return rig_controls->exercise_transform_strip(); }},
                {"rig-feedback", [&] { return rig_controls->exercise_rig_feedback(); }}};
            const auto steps_at = arguments.indexOf(QStringLiteral("--steps"));
            auto chosen = steps_at < 0 ? QStringList{} : arguments.value(steps_at + 1).split(u',', Qt::SkipEmptyParts);
            if ((steps_at >= 0 && chosen.isEmpty()) || !std::ranges::all_of(chosen, [&](const QString& name) {
                    return std::ranges::contains(steps, name, &Step::name);
                })) {
                QStringList names;
                for (const auto& step : steps) names.append(step.name);
                qCritical().noquote() << "Unknown workspace step. The steps are" << names.join(QStringLiteral(", "));
                app.exit(2);
                return;
            }
            for (const auto& step : steps)
                if (chosen.contains(step.name) && !step.needs.isEmpty() && !chosen.contains(step.needs)) chosen.append(step.needs);
            bool ok = fresh;
            for (const auto& step : steps) {
                if (!ok) break;
                if (!chosen.isEmpty() && !chosen.contains(step.name)) continue;
                ok = step.run();
                if (ok) qInfo().noquote() << "Workspace step passed:" << step.name;
                else qCritical().noquote() << "Workspace step failed:" << step.name;
            }
            app.exit(ok ? 0 : 1);
        });
    if (smoke || failure_smoke || capture || count || lost_smoke || pixel_smoke || edit_smoke || rig_smoke ||
        benchmark_rig || animation_bench || input_smoke || mesh_smoke || animation_smoke || rig_control_smoke || multiple_skeletons_smoke ||
        character_pose_smoke || measure_timeline) {
        QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [&] { shutdown.start(); });
        QTimer::singleShot(15000, &app, [&app, &stage, &window, viewport, pixel_smoke, capture, trace_mesh_start] {
            if (trace_mesh_start)
                qInfo() << "Mesh smoke deadline" << "stage" << static_cast<int>(stage)
                        << "host visible" << window.isVisible() << "host active" << window.isActiveWindow()
                        << "viewport exposed" << viewport->isExposed();
            if (pixel_smoke || capture) qCritical().noquote() << viewport->pixel_test_status();
            qCritical("GPU smoke test timed out");
            app.exit(1);
        });
    }
    const int result = app.exec();
    window.workspace_controller = nullptr;
    return smoke && stage != Stage::finished && result == 0 ? 1 : result;
}

} // namespace

int main(int argc, char** argv) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    if (argc > 1 && std::string_view(argv[1]) == "--batch") {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "minimal");
        QApplication app(argc, argv);
        return foundation::editor::run_batch_pipeline(app.arguments());
    }
#ifdef __APPLE__
    if (argc > 1 && std::string_view(argv[1]) == "--metal-layer-smoke") {
        QGuiApplication app(argc, argv);
        return foundation::exercise_layer_replacement() ? 0 : 1;
    }
#endif
    // An agent starts this process and talks to the open editor through it. It has no window.
    if (argc > 1 && std::string_view(argv[1]) == "--mcp")
        return foundation::mcp_live(argc == 4 && std::string_view(argv[2]) == "--agent-folder" ? std::filesystem::path(argv[3])
                                                                                                : foundation::agent_folder());
    if (argc > 1 && std::string_view(argv[1]) == "--agent-panel-smoke") {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "minimal");
        QApplication app(argc, argv);
        return foundation::run_agent_panel_smoke();
    }
    if (argc > 1 && std::string_view(argv[1]) == "--motion-path-smoke") {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "minimal");
        QGuiApplication app(argc, argv);
        return foundation::run_motion_path_smoke();
    }
    if (argc > 1 && std::string_view(argv[1]) == "--runtime-export-smoke") {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "minimal");
        QApplication app(argc, argv);
        return foundation::editor::run_runtime_export_smoke();
    }
#endif
    // The minimal Qt platform creates no window on the screen, so a check leaves the desktop and its focus alone.
    if (std::ranges::contains(argv + 1, argv + argc, std::string_view("--windowless"))) {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "minimal");
        // The native macOS style draws with views of the native platform and crashes without it.
        if (!qEnvironmentVariableIsSet("QT_STYLE_OVERRIDE")) qputenv("QT_STYLE_OVERRIDE", "fusion");
    }
    QElapsedTimer startup;
    QElapsedTimer shutdown;
    startup.start();
    const int result = run_editor(argc, argv, startup, shutdown);
    if (shutdown.isValid()) {
        qInfo() << "shutdown_ns" << shutdown.nsecsElapsed();
    }
    return result;
}
