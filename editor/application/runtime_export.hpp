#pragma once

#include "atlas_export.hpp"
#include <foundation/runtime_package.hpp>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QSettings>

namespace foundation::editor {

/// The rigs of the project with their names, in hierarchy order.
inline std::vector<std::pair<ObjectId, QString>> project_rigs(const Project& project) {
    std::vector<std::pair<ObjectId, QString>> rigs;
    for (const auto id : project.children())
        if (const auto record = project.object(id); record && std::holds_alternative<SkeletonDefinition>(record->rig))
            rigs.emplace_back(id, QString::fromStdString(record->name));
    return rigs;
}

/// A file name for a rig that every supported system accepts.
inline QString runtime_file_name(const QString& rig) {
    static const QRegularExpression unsafe("[^\\p{L}\\p{N} _-]+");
    auto name = QString(rig).replace(unsafe, "_").left(80).trimmed();
    return name.isEmpty() ? QStringLiteral("Rig") : name;
}

/// The file of an earlier export of this rig in a folder, also when the rig had another name then. A file of this name
/// that belongs to another rig does not count.
inline QString exported_file(const QDir& folder, ObjectId rig, const QString& name) {
    bool other = false;
    for (const auto& file : folder.entryList({"*.dynrt"}, QDir::Files, QDir::Name)) {
        QFile input(folder.filePath(file));
        if (!input.open(QIODevice::ReadOnly)) continue;
        const auto bytes = input.readAll();
        const auto package = RuntimePackage::decode({bytes.constData(), static_cast<std::size_t>(bytes.size())},
                                                    RuntimeEncoding::binary);
        if (package && package->rig == rig) return file;
        other |= package && file.compare(name, Qt::CaseInsensitive) == 0;
    }
    return !other && folder.exists(name) ? name : QString{};
}

/// What an export of this rig leaves out, as sentences for the user. Empty when it holds everything.
inline QString runtime_omissions(const Project& project, ObjectId rig) {
    QStringList sound;
    int loose = 0;
    for (const auto id : project.children()) {
        const auto record = project.object(id);
        if (!record) continue;
        if (const auto* clip = std::get_if<AnimationDefinition>(&record->rig); clip && clip->rig == rig && record->asset)
            sound.append(QString::fromStdString(record->name));
        if (const auto* image = std::get_if<ReferenceImageDefinition>(&record->rig)) loose += image->loose;
    }
    QString text;
    if (!sound.isEmpty()) text += QStringLiteral(" Without the sound of %1.").arg(sound.join(", "));
    if (loose) text += (loose == 1 ? QStringLiteral(" Without %1 image that is not attached to a bone.")
                                   : QStringLiteral(" Without %1 images that are not attached to a bone.")).arg(loose);
    return text;
}

/// Writes one rig with its clips and textures for a game engine: NAME.dynrt, atlas.json and the atlas pages. The folder
/// is new, or holds an earlier export of the rig, which is updated under its file name. Sound is left out. Returns the problem, or an empty text.
inline QString export_runtime(Viewport& viewport, ObjectId rig, const QString& destination) {
    if (viewport.project_path().isEmpty()) return "Save the project before you export it.";
    const auto& project = viewport.document();
    const auto record = project.object(rig);
    if (!record || !std::holds_alternative<SkeletonDefinition>(record->rig)) return "Choose the rig to export.";
    auto payload = runtime_file_name(QString::fromStdString(record->name)) + ".dynrt";
    const QFileInfo target(destination);
    auto parent = target.absoluteDir();
    if (destination.trimmed().isEmpty() || target.fileName().isEmpty()) return "Choose a folder for the export.";
    if (!parent.exists()) return "The folder that should hold the export does not exist.";
    const QDir existing(target.absoluteFilePath());
    if (target.isSymLink() || (target.exists() && !target.isDir())) return "Choose a folder, not a file or a link.";
    auto present = existing.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    // Files that a file manager adds by itself do not make a folder count as used.
    const bool update = target.exists() && !present.isEmpty();
    for (const auto* own : {".DS_Store", "Thumbs.db", "desktop.ini"}) present.removeAll(QString::fromLatin1(own));
    if (target.exists() && !present.isEmpty()) {
        payload = exported_file(existing, rig, payload);
        if (payload.isEmpty())
            return "This folder holds other files. Choose a new folder, or the folder of an earlier export of this rig.";
    }

    const auto bytes = RuntimePackage::encode(project, rig, "atlas.json", RuntimeEncoding::binary, RuntimeAudio::leave_out);
    if (!bytes) return QString::fromStdString(bytes.error().detail);
    const auto package = RuntimePackage::decode(*bytes, RuntimeEncoding::binary);
    if (!package) return QString::fromStdString(package.error().detail);
    const auto ids = package->project->asset_ids();
    const std::set<AssetId> assets(ids.begin(), ids.end());

    QTemporaryDir staging(parent.filePath(".dynamo-runtime-XXXXXX"));
    if (!staging.isValid()) return "Cannot write to the folder that should hold the export.";
    const QDir staged(staging.filePath("export"));
    const auto write = [](const QString& path, const char* data, qint64 size) {
        QSaveFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data, size) == size && file.commit();
    };
    if (assets.empty()) {
        // The package names its atlas, so a rig without textures gets an empty one.
        const QByteArray empty(R"({"version":1,"pages":[],"regions":[]})");
        if (!QDir(staging.path()).mkdir("export") || !write(staged.filePath("atlas.json"), empty.constData(), empty.size()))
            return "Cannot prepare the export.";
    } else if (!write_atlas(viewport, assets, staged.path(), {2048, 2048, 2, 8, true, false}).isEmpty()) {
        // Large artwork needs larger pages.
        if (const auto problem = write_atlas(viewport, assets, staged.path(), {4096, 4096, 2, 8, true, false}); !problem.isEmpty())
            return problem;
    }
    QFile manifest(staged.filePath("atlas.json"));
    if (!manifest.open(QIODevice::ReadOnly)) return "Cannot read the export back.";
    const auto text = manifest.readAll();
    // Windows does not move a folder while one of its files is open.
    manifest.close();
    if (const auto bound = package->resolve_atlas({text.constData(), static_cast<std::size_t>(text.size())}); !bound)
        return QString::fromStdString(bound.error().detail);
    if (!write(staged.filePath(payload), bytes->data(), static_cast<qint64>(bytes->size()))) return "Cannot write the export.";
    if (!update) {
        if (target.exists() && !parent.rmdir(target.fileName())) return "Cannot replace the empty folder.";
        return parent.rename(QDir(staging.path()).dirName() + "/export", target.fileName()) ? QString{}
                                                                                           : "Cannot finish the export.";
    }
    // The engine keeps its own files beside these, so only the exported files change. The rig comes last.
    auto names = staged.entryList(QDir::Files, QDir::Name);
    names.removeAll(payload);
    names.append(payload);
    for (const auto& name : names) {
        QFile source(staged.filePath(name));
        if (!source.open(QIODevice::ReadOnly)) return "Cannot read the export back.";
        const auto content = source.readAll();
        if (!write(existing.filePath(name), content.constData(), content.size()))
            return QStringLiteral("Cannot replace %1. Export again after you close other programs that use it.").arg(name);
    }
    return {};
}

/// The setting that keeps the export folder of one rig of one project.
inline QString runtime_folder_setting(const QString& project, ObjectId rig) {
    const auto file = QCryptographicHash::hash(QFileInfo(project).absoluteFilePath().toUtf8(), QCryptographicHash::Sha1).toHex();
    return QStringLiteral("runtimeExport/%1/%2-%3").arg(QString::fromLatin1(file)).arg(rig.scope, 0, 16).arg(rig.sequence, 0, 16);
}

inline void choose_runtime_export(QMainWindow& owner, Viewport& viewport) {
    const auto rigs = project_rigs(viewport.document());
    if (viewport.project_path().isEmpty() || rigs.empty()) {
        owner.statusBar()->showMessage(rigs.empty() ? "Create a rig before you export it."
                                                    : "Save the project before you export it.", 6000);
        return;
    }
    QDialog dialog(&owner);
    dialog.setWindowTitle("Export for Game Engine");
    dialog.setObjectName("project.runtime.export");
    QFormLayout form(&dialog);
    form.setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    QComboBox rig(&dialog);
    rig.setObjectName("runtime.rig");
    auto selected = viewport.selected_object();
    while (const auto record = viewport.document().object(selected)) {
        if (!record->parent) break;
        selected = record->parent;
    }
    for (const auto& [id, name] : rigs) {
        rig.addItem(name);
        if (id == selected) rig.setCurrentIndex(rig.count() - 1);
    }
    form.addRow("Rig", &rig);
    const auto folder_of = [&](int index) {
        const auto& [id, rig_name] = rigs.at(static_cast<std::size_t>(std::max(index, 0)));
        // The last folder of this rig comes back while the folder around it exists.
        const auto last = QSettings("DynaMo", "DynaMo").value(runtime_folder_setting(viewport.project_path(), id)).toString();
        if (!last.isEmpty() && QFileInfo(last).absoluteDir().exists()) return last;
        const auto name = runtime_file_name(rig_name);
        return QFileInfo(viewport.project_path()).absoluteDir().filePath(name + " Export");
    };
    QWidget place(&dialog);
    QHBoxLayout row(&place);
    row.setContentsMargins(0, 0, 0, 0);
    QLineEdit destination(folder_of(rig.currentIndex()), &place);
    destination.setObjectName("runtime.destination");
    destination.setAccessibleName("Folder");
    destination.setMinimumWidth(360);
    QPushButton choose("Choose…", &place);
    row.addWidget(&destination, 1);
    row.addWidget(&choose);
    form.addRow("Folder", &place);
    QObject::connect(&rig, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
        if (!destination.isModified()) destination.setText(folder_of(index));
    });
    QObject::connect(&choose, &QPushButton::clicked, &dialog, [&] {
        const auto path = QFileDialog::getExistingDirectory(&dialog, "Folder for the Export", QFileInfo(destination.text()).path());
        if (path.isEmpty()) return;
        destination.setText(path);
        destination.setModified(true);
    });
    QLabel feedback("Writes the rig with its clips, and an atlas of the textures it uses. Export to the same folder again "
                    "to update it.", &dialog);
    feedback.setObjectName("runtime.feedback");
    feedback.setTextFormat(Qt::PlainText);
    feedback.setWordWrap(true);
    form.addRow(&feedback);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons.button(QDialogButtonBox::Ok)->setText("Export");
    form.addRow(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto problem = export_runtime(viewport, rigs.at(static_cast<std::size_t>(rig.currentIndex())).first, destination.text());
        if (problem.isEmpty()) dialog.accept();
        else feedback.setText(problem);
    });
    if (dialog.exec() != QDialog::Accepted) return;
    const auto exported = rigs.at(static_cast<std::size_t>(rig.currentIndex())).first;
    const auto folder = QFileInfo(destination.text()).absoluteFilePath();
    QSettings("DynaMo", "DynaMo").setValue(runtime_folder_setting(viewport.project_path(), exported), folder);
    const auto omitted = runtime_omissions(viewport.document(), exported);
    owner.statusBar()->showMessage(QStringLiteral("Exported to %1.").arg(QDir::toNativeSeparators(folder)) + omitted,
                                   omitted.isEmpty() ? 8000 : 20000);
}

/// Exports a rig twice without a window and reads the files back.
inline int run_runtime_export_smoke() {
    const auto fail = [](int line, const QString& detail = {}) {
        qCritical().noquote() << "Runtime export smoke failed at line" << line << detail;
        return 1;
    };
    QTemporaryDir files;
    const auto png = render::encode_png(render::Image{2, 1, {0, 0, 0, 0, 20, 40, 60, 255}});
    const auto save = [&](const QString& name) {
        QSaveFile file(files.filePath(name));
        const auto size = static_cast<qint64>(png.size());
        return file.open(QIODevice::WriteOnly) && file.write(reinterpret_cast<const char*>(png.data()), size) == size && file.commit();
    };
    if (!files.isValid() || png.empty() || !save("Arm.png") || !save("Other.png")) return fail(__LINE__);
    Viewport viewport({}, {}, false, {});
    viewport.new_project();
    const auto ref = rig_transaction_ref;
    const auto made = viewport.document().execute(std::vector<ProjectCommand>{
        RegisterAsset{"Arm.png", {}}, RegisterAsset{"Other.png", {}},
        CreateObject{"Hero: 1/2", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", ref(2), {}, {}, BoneDefinition{}},
        CreateObject{"Slot", ref(3), {}, {}, SlotDefinition{0, "Arm"}},
        CreateObject{"Arm", ref(4), {}, {}, RegionDefinition{}, {}, 0},
        CreateObject{"Skin", ref(2), {}, {}, SkinDefinition{true, {{ref(4), "Arm", ref(5)}}}},
        CreateObject{"Walk", {}, {}, {}, AnimationDefinition{ref(2), 24000}},
        CreateObject{"Second", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Root", ref(8), {}, {}, BoneDefinition{}}});
    if (!made) return fail(__LINE__, QString::fromStdString(made.error().detail));
    const auto rigs = project_rigs(viewport.document());
    const auto folder = files.filePath("Hero Export");
    if (rigs.size() != 2 || export_runtime(viewport, rigs[0].first, folder).isEmpty()) return fail(__LINE__);
    if (!viewport.save_project(files.filePath("Hero.dynamo"))) return fail(__LINE__, viewport.file_message());
    const auto revision = viewport.document().revision();
    const auto read = [&](const QString& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    if (const auto problem = export_runtime(viewport, rigs[0].first, folder); !problem.isEmpty()) return fail(__LINE__, problem);
    const auto name = folder + "/Hero_ 1_2.dynrt";
    const auto bytes = read(name), manifest = read(folder + "/atlas.json");
    const auto package = RuntimePackage::decode({bytes.constData(), static_cast<std::size_t>(bytes.size())}, RuntimeEncoding::binary);
    if (!package || package->clips.size() != 1 || package->project->asset_ids().size() != 1 || manifest.contains("Other.png") ||
        !package->resolve_atlas({manifest.constData(), static_cast<std::size_t>(manifest.size())}) ||
        !QFileInfo::exists(folder + "/page-1.png")) return fail(__LINE__);
    // A second export updates its own files and leaves those of the engine alone.
    QFile meta(name + ".meta");
    if (!meta.open(QIODevice::WriteOnly) || meta.write("engine") != 6) return fail(__LINE__);
    meta.close();
    if (!viewport.document().execute(CreateObject{"Run", {}, {}, {}, AnimationDefinition{rigs[0].first, 24000}}) ||
        !viewport.save_project(files.filePath("Hero.dynamo"))) return fail(__LINE__);
    if (const auto problem = export_runtime(viewport, rigs[0].first, folder); !problem.isEmpty()) return fail(__LINE__, problem);
    const auto updated = read(name);
    const auto again = RuntimePackage::decode({updated.constData(), static_cast<std::size_t>(updated.size())}, RuntimeEncoding::binary);
    if (!again || again->clips.size() != 2 || read(name + ".meta") != "engine" ||
        viewport.document().revision() != revision + 1) return fail(__LINE__);
    // Another rig does not mix into that folder. A rig without textures gets an empty atlas.
    if (export_runtime(viewport, rigs[1].first, folder).isEmpty() || read(name) != updated) return fail(__LINE__);
    const auto bare = files.filePath("Second Export");
    if (const auto problem = export_runtime(viewport, rigs[1].first, bare); !problem.isEmpty()) return fail(__LINE__, problem);
    if (!QFileInfo::exists(bare + "/Second.dynrt") || !read(bare + "/atlas.json").contains("regions")) return fail(__LINE__);
    // Sound, a new rig name and large artwork do not stop an export. The first file name stays, so the engine finds it.
    auto& edited = viewport.document();
    const auto walk = made->created_objects[5];
    const auto large = render::encode_png(render::Image{3000, 2, std::vector<std::uint8_t>(3000 * 2 * 4, 255)});
    QSaveFile art(files.filePath("Large.png"));
    if (!art.open(QIODevice::WriteOnly) || art.write(reinterpret_cast<const char*>(large.data()),
            static_cast<qint64>(large.size())) != static_cast<qint64>(large.size()) || !art.commit()) return fail(__LINE__);
    const auto sound = edited.execute(std::vector<ProjectCommand>{RegisterAsset{"step.wav", {}}, RegisterAsset{"Large.png", {}}});
    if (!sound || !edited.execute(std::vector<ProjectCommand>{AssignAsset{walk, sound->created_assets[0]},
            AssignAsset{made->created_objects[3], sound->created_assets[1]}, RenameObject{rigs[0].first, "Renamed"},
            CreateObject{"Loose", {}, {}, sound->created_assets[1], ReferenceImageDefinition{true, true}}})) return fail(__LINE__);
    if (const auto problem = export_runtime(viewport, rigs[0].first, folder); !problem.isEmpty()) return fail(__LINE__, problem);
    const auto kept = read(name);
    const auto silent = RuntimePackage::decode({kept.constData(), static_cast<std::size_t>(kept.size())}, RuntimeEncoding::binary);
    if (!silent || silent->clips.size() != 2 || silent->project->asset_ids().size() != 1 ||
        silent->project->object(rigs[0].first)->name != "Renamed" || QFileInfo::exists(folder + "/Renamed.dynrt") ||
        runtime_omissions(edited, rigs[0].first) != " Without the sound of Walk. Without 1 image that is not attached to a bone." ||
        !runtime_omissions(edited, rigs[1].first).startsWith(" Without 1 image")) return fail(__LINE__);
    const auto used = files.filePath("Opened");
    QFile finder(used + "/.DS_Store");
    if (!QDir(files.path()).mkdir("Opened") || !finder.open(QIODevice::WriteOnly)) return fail(__LINE__);
    finder.close();
    if (const auto problem = export_runtime(viewport, rigs[1].first, used); !problem.isEmpty()) return fail(__LINE__, problem);
    // Another rig with the same name does not replace the export of the first one.
    if (!edited.execute(RenameObject{rigs[1].first, "Hero: 1/2"}) || export_runtime(viewport, rigs[1].first, folder).isEmpty() ||
        read(name) != kept || !edited.undo() || !edited.undo() || !edited.undo()) return fail(__LINE__);
    if (!QFile::remove(files.filePath("Arm.png")) || export_runtime(viewport, rigs[0].first, folder).isEmpty() ||
        read(name) != kept || !QDir(files.path()).entryList({".dynamo-*"}, QDir::AllEntries | QDir::Hidden).isEmpty())
        return fail(__LINE__);
    qInfo("Runtime export wrote, updated and protected its folder");
    return 0;
}

} // namespace foundation::editor
