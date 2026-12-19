#pragma once

#include "../viewport/viewport.hpp"
#include "renderer/png.hpp"
#include "renderer/psd.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryDir>
#include <set>

namespace foundation::editor {

inline QString import_psd(Viewport& viewport, const QString& filename) {
    if (viewport.project_path().isEmpty()) return "Save the project before importing a PSD.";
    QFile input(filename);
    constexpr qint64 limit = 128LL * 1024 * 1024;
    if (!input.open(QIODevice::ReadOnly) || input.size() > limit) return "Cannot open a bounded PSD file.";
    const auto bytes = input.read(limit + 1);
    if (input.error() != QFile::NoError || bytes.size() > limit) return "Cannot read the PSD file.";
    const auto decoded = render::decode_psd({reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                            static_cast<std::size_t>(bytes.size())});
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
        commands.emplace_back(RegisterAsset{(folder + '/' + file).toStdString(), {}});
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

} // namespace foundation::editor
