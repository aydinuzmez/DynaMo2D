#pragma once

#include "../viewport/viewport.hpp"
#include "renderer/png.hpp"
#include "renderer/psd.hpp"
#include <QDir>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QInputDialog>
#include <QVBoxLayout>
#include <QScrollArea>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryDir>
#include <set>

namespace foundation::editor {

inline std::expected<render::PsdDocument, std::string> read_psd(const QString& filename) {
    QFile input(filename);
    constexpr qint64 limit = 128LL * 1024 * 1024;
    if (!input.open(QIODevice::ReadOnly) || input.size() > limit)
        return std::unexpected("Cannot open a bounded PSD file.");
    const auto bytes = input.read(limit + 1);
    if (input.error() != QFile::NoError || bytes.size() > limit)
        return std::unexpected("Cannot read the PSD file.");
    return render::decode_psd({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                               static_cast<std::size_t>(bytes.size())});
}

inline QString import_psd(Viewport& viewport, const QString& filename) {
    if (viewport.project_path().isEmpty()) return "Save the project before importing a PSD.";
    const auto decoded = read_psd(filename);
    if (!decoded) return QString::fromStdString(decoded.error());
    auto& project = viewport.document();
    const EditContext context{project.id(), project.revision()};
    auto directory = QFileInfo(viewport.project_path()).absoluteDir();
    QTemporaryDir stage(directory.filePath(".dynamo-psd-XXXXXX"));
    if (!stage.isValid()) return "Cannot stage imported artwork.";
    unsigned suffix = 1;
    QString folder;
    do {
        folder = QStringLiteral("PSD Artwork %1").arg(suffix++);
    } while (QFileInfo(directory.filePath(folder)).exists() || QFileInfo(directory.filePath(folder)).isSymLink());

    std::set<std::string> root_names, labels;
    for (auto id : project.children()) root_names.insert(project.object(id)->name);
    const auto unique = [](std::set<std::string>& names, const std::string& base) {
        auto name = base;
        for (unsigned index = 2; !names.insert(name).second; ++index)
            name = base + " (" + std::to_string(index) + ")";
        return name;
    };
    const auto ref = rig_transaction_ref;
    std::vector<ProjectCommand> commands{
        CreateObject{unique(root_names, "PSD Artwork"), {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Artwork", ref(0), {}, {}, BoneDefinition{}}};
    SkinDefinition skin{true, {}};
    int order = 0;
    for (auto layer = decoded->layers.rbegin(); layer != decoded->layers.rend(); ++layer) {
        const auto key = std::to_string(order + 1);
        const auto label = unique(labels, layer->name.empty() ? "Layer" : layer->name);
        const auto image = render::encode_png(layer->image);
        const auto file = QStringLiteral("layer-%1.png").arg(order + 1);
        QSaveFile output(stage.filePath(file));
        const auto size = static_cast<qint64>(image.size());
        if (!size || !output.open(QIODevice::WriteOnly) ||
            output.write(reinterpret_cast<const char*>(image.data()), size) != size || !output.commit())
            return "Cannot stage a PSD layer PNG.";

        const auto asset = commands.size();
        Properties provenance{{"psd.import_group", folder.toStdString()}, {"psd.layer_name", layer->name}};
        if (layer->source_id) provenance.emplace("psd.layer_id", std::to_string(*layer->source_id));
        commands.emplace_back(RegisterAsset{(folder + '/' + file).toStdString(), std::move(provenance)});
        const auto slot = ref(commands.size());
        commands.emplace_back(CreateObject{label, ref(1), {}, {}, SlotDefinition{order++, key, layer->visible}});
        const auto attachment = ref(commands.size());
        RegionDefinition region;
        region.dimensions = {static_cast<double>(layer->image.width), static_cast<double>(layer->image.height)};
        const Transform2D placement{{}, {
            static_cast<double>(layer->left) + region.dimensions.x / 2 - static_cast<double>(decoded->width) / 2,
            static_cast<double>(decoded->height) / 2 - static_cast<double>(layer->top) - region.dimensions.y / 2}};
        commands.emplace_back(CreateObject{label, slot, placement, {}, region, {}, asset});
        skin.entries.push_back({slot, key, attachment});
    }
    if (skin.entries.empty()) return "The PSD contains no supported raster layers.";
    commands.emplace_back(CreateObject{"Artwork Skin", ref(0), {}, {}, skin});
    const auto staging_name = QFileInfo(stage.path()).fileName();
    if (!directory.rename(staging_name, folder)) return "Cannot publish the PSD artwork folder.";
    const auto applied = project.execute(commands, context);
    if (!applied) {
        const auto detail = QString::fromStdString(applied.error().detail);
        if (!directory.rename(folder, staging_name))
            return detail + " The imported PNG folder could not be rolled back: " + folder;
        return detail;
    }
    return {};
}

using PsdMatches = std::vector<std::pair<AssetId, std::size_t>>;

inline QString apply_psd_reimport(Viewport& viewport, const render::PsdDocument& source,
                                  const PsdMatches& matches, EditContext context) {
    if (matches.empty()) return {};
    if (viewport.project_path().isEmpty()) return "Save the project before reimporting artwork.";
    auto& project = viewport.document();
    if (project.id() != context.document || project.revision() != context.revision)
        return "The project changed. Select the layer matches again.";
    auto root = QFileInfo(viewport.project_path()).absoluteDir();
    QTemporaryDir staging(root.filePath(".dynamo-psd-refresh-XXXXXX"));
    if (!staging.isValid()) return "Cannot stage replacement artwork.";
    const auto staging_name = QFileInfo(staging.path()).fileName();
    const auto folder = QStringLiteral("PSD Refresh ") + staging_name.sliced(staging_name.lastIndexOf('-') + 1);
    std::set<AssetId> targets;
    std::set<std::size_t> layers;
    std::vector<ProjectCommand> commands;
    for (const auto& [asset, layer] : matches) {
        if (!project.asset(asset) || layer >= source.layers.size() ||
            !targets.insert(asset).second || !layers.insert(layer).second)
            return "Layer mapping must be one-to-one.";
        const auto png = render::encode_png(source.layers[layer].image);
        const auto name = QStringLiteral("layer-%1.png").arg(layer + 1);
        QSaveFile output(staging.filePath(name));
        const auto size = static_cast<qint64>(png.size());
        if (!size || !output.open(QIODevice::WriteOnly) ||
            output.write(reinterpret_cast<const char*>(png.data()), size) != size || !output.commit())
            return "Cannot stage a replacement layer PNG.";
        const auto target = *project.asset(asset);
        auto provenance = target.metadata;
        provenance.try_emplace("psd.import_group", target.path.substr(0, target.path.find('/')));
        provenance.insert_or_assign("psd.layer_name", source.layers[layer].name);
        provenance.erase("psd.layer_id");
        if (const auto id = source.layers[layer].source_id)
            provenance.emplace("psd.layer_id", std::to_string(*id));
        commands.emplace_back(RelinkAsset{asset, (folder + '/' + name).toStdString(), std::move(provenance)});
    }
    if (!root.rename(staging_name, folder)) return "Cannot publish the replacement artwork folder.";
    const auto result = project.execute(commands, context);
    if (!result) {
        const auto detail = QString::fromStdString(result.error().detail);
        if (!root.rename(folder, staging_name)) return detail + " Could not roll back folder: " + folder;
        return detail;
    }
    return {};
}

inline QString reimport_psd(QWidget& owner, Viewport& viewport, const QString& filename) {
    const auto source = read_psd(filename);
    if (!source) return QString::fromStdString(source.error());
    const auto& project = viewport.document();
    const EditContext context{project.id(), project.revision()};
    const auto session = viewport.project_session();
    std::map<std::string, std::vector<AssetRecord>> groups;
    for (const auto id : project.asset_ids()) {
        const auto asset = *project.asset(id);
        if (const auto group = asset.metadata.find("psd.import_group"); group != asset.metadata.end()) {
            groups[group->second].push_back(asset);
        } else if (const auto slash = asset.path.find('/'); slash != std::string::npos &&
                   asset.path.starts_with("PSD Artwork ") &&
                   asset.path.substr(slash + 1).starts_with("layer-") && asset.path.ends_with(".png")) {
            groups[asset.path.substr(0, slash)].push_back(asset);
        }
    }
    if (groups.empty()) return "This project has no PSD artwork to reimport.";
    QStringList names;
    for (const auto& [name, assets] : groups) {
        static_cast<void>(assets);
        names.append(QString::fromStdString(name));
    }
    bool accepted = false;
    const auto group = names.size() == 1 ? names.front() :
        QInputDialog::getItem(&owner, "Reimport Layered PSD", "Imported artwork", names, 0, false, &accepted);
    if (names.size() != 1 && !accepted) return {};
    const auto& assets = groups.at(group.toStdString());
    QDialog dialog(&owner);
    dialog.setObjectName("psd.reimport.mapping");
    dialog.setWindowTitle("Match PSD Layers");
    QVBoxLayout layout(&dialog);
    QLabel help("Review which replacement layer updates each existing image. Unmatched assets are kept.", &dialog);
    help.setWordWrap(true);
    layout.addWidget(&help);
    QScrollArea scroll(&dialog);
    scroll.setWidgetResizable(true);
    auto* rows = new QWidget(&scroll);
    auto* form = new QFormLayout(rows);
    std::vector<QComboBox*> choices;
    std::map<std::string, std::vector<int>> incoming;
    std::map<std::string, unsigned> existing_count;
    for (std::size_t i = 0; i < source->layers.size(); ++i)
        if (const auto id = source->layers[i].source_id)
            incoming[std::to_string(*id)].push_back(static_cast<int>(i + 1));
    for (const auto& asset : assets)
        if (const auto id = asset.metadata.find("psd.layer_id"); id != asset.metadata.end())
            ++existing_count[id->second];
    for (const auto& asset : assets) {
        auto* choice = new QComboBox(rows);
        choice->setObjectName("psd.reimport.layer");
        choice->addItem("Keep existing image");
        for (std::size_t i = 0; i < source->layers.size(); ++i)
            choice->addItem(QStringLiteral("%1. %2").arg(i + 1).arg(QString::fromStdString(source->layers[i].name)));
        if (const auto id = asset.metadata.find("psd.layer_id"); id != asset.metadata.end() &&
            existing_count[id->second] == 1 && incoming[id->second].size() == 1)
            choice->setCurrentIndex(incoming[id->second].front());
        const auto label = asset.metadata.find("psd.layer_name");
        auto* title = new QLabel(QString::fromStdString(label == asset.metadata.end() ? asset.path : label->second), rows);
        title->setTextFormat(Qt::PlainText);
        title->setBuddy(choice);
        form->addRow(title, choice);
        choices.push_back(choice);
    }
    scroll.setWidget(rows);
    layout.addWidget(&scroll);
    QLabel error(&dialog);
    error.setTextFormat(Qt::PlainText);
    error.setWordWrap(true);
    layout.addWidget(&error);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout.addWidget(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (viewport.project_session() != session) {
            error.setText("The project changed. Reopen the reimport dialog.");
            return;
        }
        PsdMatches matches;
        for (std::size_t i = 0; i < choices.size(); ++i) {
            const auto index = choices[i]->currentIndex();
            if (index > 0) matches.emplace_back(assets[i].id, static_cast<std::size_t>(index - 1));
        }
        const auto problem = apply_psd_reimport(viewport, *source, matches, context);
        if (problem.isEmpty()) dialog.accept();
        else error.setText(problem);
    });
    dialog.resize(620, 410);
    dialog.exec();
    return {};
}

} // namespace foundation::editor
