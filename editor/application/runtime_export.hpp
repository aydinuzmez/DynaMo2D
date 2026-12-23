#pragma once

#include "atlas_export.hpp"
#include <foundation/runtime_package.hpp>
#include <QRegularExpression>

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

/// Writes one rig with its clips and textures for a game engine: NAME.dynrt, atlas.json and the atlas pages. The folder
/// is new, or holds an earlier export of the same name, which is updated. Returns the problem, or an empty text.
inline QString export_runtime(Viewport& viewport, ObjectId rig, const QString& destination) {
    if (viewport.project_path().isEmpty()) return "Save the project before you export it.";
    const auto& project = viewport.document();
    const auto record = project.object(rig);
    if (!record || !std::holds_alternative<SkeletonDefinition>(record->rig)) return "Choose the rig to export.";
    const auto payload = runtime_file_name(QString::fromStdString(record->name)) + ".dynrt";
    const QFileInfo target(destination);
    auto parent = target.absoluteDir();
    if (destination.trimmed().isEmpty() || target.fileName().isEmpty()) return "Choose a folder for the export.";
    if (!parent.exists()) return "The folder that should hold the export does not exist.";
    const QDir existing(target.absoluteFilePath());
    if (target.isSymLink() || (target.exists() && !target.isDir())) return "Choose a folder, not a file or a link.";
    const bool update = target.exists() && !existing.isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    if (update && !(existing.exists(payload)))
        return "This folder holds other files. Choose a new folder, or the folder of an earlier export of this rig.";

    const auto bytes = RuntimePackage::encode(project, rig, "atlas.json", RuntimeEncoding::binary);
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
    } else if (const auto problem = write_atlas(viewport, assets, staged.path(), {2048, 2048, 2, 8, true, false});
               !problem.isEmpty()) {
        return problem;
    }
    QFile manifest(staged.filePath("atlas.json"));
    if (!manifest.open(QIODevice::ReadOnly)) return "Cannot read the export back.";
    const auto text = manifest.readAll();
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
        const auto name = runtime_file_name(rigs.at(static_cast<std::size_t>(std::max(index, 0))).second);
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
    if (dialog.exec() == QDialog::Accepted)
        owner.statusBar()->showMessage("Exported to " + QDir::toNativeSeparators(destination.text()), 8000);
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
    if (!QFile::remove(files.filePath("Arm.png")) || export_runtime(viewport, rigs[0].first, folder).isEmpty() ||
        read(name) != updated || !QDir(files.path()).entryList({".dynamo-*"}, QDir::AllEntries | QDir::Hidden).isEmpty())
        return fail(__LINE__);
    qInfo("Runtime export wrote, updated and protected its folder");
    return 0;
}

} // namespace foundation::editor
