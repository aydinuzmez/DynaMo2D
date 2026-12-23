#pragma once

#include "../viewport/viewport.hpp"
#include "renderer/atlas.hpp"
#include "renderer/png.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QTemporaryDir>
#include <set>

namespace foundation::editor {

/// Packs these textures of the saved project into a new directory. Returns the problem, or an empty text.
inline QString write_atlas(Viewport& viewport, const std::set<AssetId>& assets, const QString& destination,
                           render::AtlasOptions options);

inline QString export_atlas(Viewport& viewport, ObjectId skin, const QString& destination,
                            render::AtlasOptions options) {
    if (viewport.project_path().isEmpty()) return "Save the project before exporting an atlas.";
    const auto& project = viewport.document();
    std::set<AssetId> assets;
    const auto collect = [&](ObjectId id) {
        const auto record = project.object(id);
        if (!record || (!std::holds_alternative<RegionDefinition>(record->rig) &&
                        !std::holds_alternative<MeshAttachmentDefinition>(record->rig))) return;
        if (record->asset) assets.insert(record->asset);
        if (const auto* sequence = image_sequence(record->rig))
            assets.insert(sequence->frames.begin(), sequence->frames.end());
    };
    if (skin) {
        const auto record = project.object(skin);
        const auto* definition = record ? std::get_if<SkinDefinition>(&record->rig) : nullptr;
        if (!definition) return "The selected skin is unavailable.";
        std::set<std::pair<ObjectId, std::string>> keys;
        for (const auto& entry : definition->entries) {
            keys.emplace(entry.slot, entry.key);
            collect(entry.region);
        }
        for (const auto id : project.children(record->parent)) {
            const auto sibling = project.object(id);
            const auto* fallback = sibling ? std::get_if<SkinDefinition>(&sibling->rig) : nullptr;
            if (!fallback || !fallback->fallback || id == skin) continue;
            for (const auto& entry : fallback->entries)
                if (!keys.contains({entry.slot, entry.key})) collect(entry.region);
        }
    } else {
        for (const auto id : project.traversal()) collect(id);
    }
    if (assets.empty()) return "No texture assets in the selected scope.";
    return write_atlas(viewport, assets, destination, options);
}

inline QString write_atlas(Viewport& viewport, const std::set<AssetId>& assets, const QString& destination,
                           render::AtlasOptions options) {
    const auto& project = viewport.document();
    const QDir root(QFileInfo(viewport.project_path()).absolutePath());
    std::vector<render::AtlasInput> input;
    std::uint64_t decoded_bytes = 0;
    for (const auto id : assets) {
        const auto asset = project.asset(id);
        if (!asset) return "An atlas texture registration is missing.";
        QFile source(root.filePath(QString::fromStdString(asset->path)));
        if (!source.open(QIODevice::ReadOnly) || source.size() > 64 * 1024 * 1024)
            return "Cannot read atlas texture: " + QString::fromStdString(asset->path);
        const auto bytes = source.readAll();
        auto image = render::decode_png({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                        static_cast<std::size_t>(bytes.size())});
        if (!image) return "Invalid PNG texture: " + QString::fromStdString(asset->path);
        decoded_bytes += image->rgba.size();
        if (decoded_bytes > 256ULL * 1024 * 1024) return "Atlas source textures exceed the memory limit.";
        input.push_back({id, std::move(image)});
    }
    const auto packed = render::pack_atlas(input, options);
    if (!packed) {
        for (const auto& one : input)
            if (!render::pack_atlas({&one, 1}, options))
                return QStringLiteral("%1 is too large. On an atlas page of %2 pixels an image can have up to %3 on a side.")
                    .arg(QString::fromStdString(project.asset(one.asset)->path)).arg(options.page_width)
                    .arg(options.page_width - 2 * options.padding);
        return QString::fromStdString(packed.error());
    }
    const QFileInfo target(destination);
    auto directory = target.absoluteDir();
    if (target.fileName().isEmpty() || target.exists()) return "Choose a new atlas directory.";
    QTemporaryDir staging(directory.filePath(".dynamo-atlas-XXXXXX"));
    if (!staging.isValid()) return "Cannot create an atlas staging directory.";
    const auto write = [&](const QString& name, const char* bytes, qsizetype size) {
        QSaveFile file(staging.filePath(name));
        return size > 0 && file.open(QIODevice::WriteOnly) && file.write(bytes, size) == size && file.commit();
    };
    QJsonArray pages, regions;
    for (std::size_t i = 0; i < packed->pages.size(); ++i) {
        const auto page = QStringLiteral("page-%1.png").arg(i + 1);
        const auto bytes = render::encode_png(packed->pages[i]);
        if (!write(page, reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())))
            return "Cannot write atlas page.";
        pages.append(page);
    }
    for (const auto& r : packed->regions) {
        const auto id = QStringLiteral("%1:%2").arg(r.asset.scope, 0, 16).arg(r.asset.sequence, 0, 16);
        regions.append(QJsonObject{{"asset", id}, {"source", QString::fromStdString(project.asset(r.asset)->path)},
            {"page", static_cast<qint64>(r.page)}, {"x", static_cast<qint64>(r.x)}, {"y", static_cast<qint64>(r.y)},
            {"width", static_cast<qint64>(r.width)}, {"height", static_cast<qint64>(r.height)},
            {"sourceWidth", static_cast<qint64>(r.source_width)}, {"sourceHeight", static_cast<qint64>(r.source_height)},
            {"trimX", static_cast<qint64>(r.trim_x)}, {"trimY", static_cast<qint64>(r.trim_y)},
            {"trimWidth", static_cast<qint64>(r.trim_width)}, {"trimHeight", static_cast<qint64>(r.trim_height)},
            {"rotatedClockwise", r.rotated}});
    }
    const auto manifest = QJsonDocument(QJsonObject{{"version", 1}, {"pages", pages}, {"regions", regions}}).toJson();
    if (!write("atlas.json", manifest.constData(), manifest.size()) ||
        !directory.rename(QFileInfo(staging.path()).fileName(), target.fileName()))
        return "Cannot finish atlas export.";
    return {};
}

inline void choose_atlas_export(QWidget& owner, Viewport& viewport) {
    QDialog dialog(&owner);
    dialog.setWindowTitle("Export Texture Atlas");
    dialog.setObjectName("project.atlas.export");
    QFormLayout form(&dialog);
    QComboBox scope(&dialog);
    scope.setObjectName("atlas.scope");
    scope.addItem("Project textures");
    std::vector<ObjectId> skins;
    for (const auto id : viewport.document().traversal()) {
        const auto record = viewport.document().object(id);
        if (record && std::holds_alternative<SkinDefinition>(record->rig)) {
            skins.push_back(id);
            const auto rig = viewport.document().object(record->parent);
            scope.addItem(QString::fromStdString(rig->name + " / " + record->name));
        }
    }
    form.addRow("Scope", &scope);
    QLineEdit destination(QFileInfo(viewport.project_path()).absoluteDir().filePath("Atlas"), &dialog);
    destination.setObjectName("atlas.destination");
    form.addRow("New output directory", &destination);
    QSpinBox size(&dialog), padding(&dialog), limit(&dialog);
    size.setRange(64, 4096); size.setValue(2048);
    padding.setRange(0, 32); padding.setValue(2);
    limit.setRange(1, 32); limit.setValue(8);
    form.addRow("Square page size", &size);
    form.addRow("Padding (pixels)", &padding);
    form.addRow("Maximum pages", &limit);
    QCheckBox trim("Trim transparent borders", &dialog), rotate("Allow 90° rotation", &dialog);
    trim.setChecked(true);
    form.addRow(&trim);
    form.addRow(&rotate);
    QLabel feedback(&dialog);
    feedback.setTextFormat(Qt::PlainText);
    feedback.setWordWrap(true);
    form.addRow(&feedback);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons.button(QDialogButtonBox::Ok)->setText("Export");
    form.addRow(&buttons);
    const auto stamp = viewport.document().revision();
    const auto session = viewport.project_session();
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (stamp != viewport.document().revision() || session != viewport.project_session()) {
            feedback.setText("The project changed. Reopen the export dialog.");
            return;
        }
        const auto index = scope.currentIndex();
        const auto dimension = static_cast<std::uint32_t>(size.value());
        const auto error = export_atlas(viewport, index > 0 ? skins.at(static_cast<std::size_t>(index - 1)) : ObjectId{},
            destination.text(), {dimension, dimension, static_cast<std::uint32_t>(padding.value()),
                static_cast<std::uint32_t>(limit.value()), trim.isChecked(), rotate.isChecked()});
        if (error.isEmpty()) dialog.accept();
        else feedback.setText(error);
    });
    dialog.exec();
}

} // namespace foundation::editor
