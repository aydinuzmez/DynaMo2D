#include <foundation/deformation.hpp>
#include "viewport_scene.hpp"
#include "../transform_components.hpp"
#include <QElapsedTimer>
#ifdef FOUNDATION_VIEWPORT_FORMAT
#include "foundation/project_format.hpp"
#endif
#include "renderer/png.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <algorithm>
#include <cstring>
#include <numbers>
#include <set>
#include <utility>

namespace foundation {
namespace {
using namespace render;
Color linear_color(std::uint32_t rgb) {
    const auto channel = [](std::uint32_t value) {
        const auto s = static_cast<float>(value & 0xff) / 255;
        return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    };
    return {channel(rgb >> 16), channel(rgb >> 8), channel(rgb), 1};
}
/// The colors of the bones, mixed by their weights. Grey stands for no weight.
Color mixed_bone_color(std::span<const MeshInfluence> row, const std::map<ObjectId, Color>& colors) {
    Color result{0, 0, 0, 1};
    double total = 0;
    for (const auto& influence : row) total += influence.weight;
    if (!(total > 0)) return {0.3f, 0.3f, 0.3f, 1};
    for (const auto& influence : row)
        if (const auto found = colors.find(influence.bone); found != colors.end())
            for (std::size_t i = 0; i < 3; ++i) result[i] += static_cast<float>(influence.weight / total) * found->second[i];
    return result;
}
std::shared_ptr<const Image> procedural(unsigned style) {
    constexpr std::uint32_t side = 96;
    auto result = std::make_shared<Image>(Image{side, side, std::vector<std::uint8_t>(side * side * 4)});
    constexpr std::array<std::array<unsigned, 3>, 4> colors{
        {{50, 220, 210}, {255, 138, 72}, {186, 102, 255}, {255, 65, 170}}};
    for (std::uint32_t y = 0; y < side; ++y)
        for (std::uint32_t x = 0; x < side; ++x) {
            const double dx = (x + 0.5) / 48.0 - 1, dy = (y + 0.5) / 48.0 - 1;
            const auto radius = style == 1 ? std::max(std::abs(dx), std::abs(dy)) : std::hypot(dx, dy);
            const auto edge = std::clamp((0.98 - radius) * 24, 0.0, 1.0);
            const auto stripes = 0.70 + 0.30 * std::sin(16 * (dx + dy)) * std::sin(12 * dy);
            const auto i = (std::size_t{y} * side + x) * 4;
            for (std::size_t c = 0; c < 3; ++c)
                result->rgba[i + c] = static_cast<std::uint8_t>(colors[style][c] * stripes);
            result->rgba[i + 3] = static_cast<std::uint8_t>(edge * (style == 1 ? 205 : 237));
        }
    return result;
}
std::shared_ptr<const Image> png(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024 * 1024)
        return {};
    const auto bytes = file.read(64 * 1024 * 1024 + 1);
    return decode_png(
        {reinterpret_cast<const std::uint8_t*>(bytes.constData()), static_cast<std::size_t>(bytes.size())});
}
} // namespace
ViewportScene::ViewportScene(const QString& file) : project_(std::make_unique<Project>()) {
    images.emplace(missing_artwork_texture, procedural(3));
    if (file.isEmpty()) {
        initialize_demo();
        demo_revision_ = project_->revision();
        observe();
    } else if (!open(file)) {
        observe();
    }
}

ViewportScene::ViewportScene(std::unique_ptr<Project> project, const QString& file,
                             std::optional<TextureSources> preview_textures)
    : project_(std::make_unique<Project>()) {
    images.emplace(missing_artwork_texture, procedural(3));
    replace_project(std::move(project), file);
    preview_textures_ = std::move(preview_textures);
}

bool ViewportScene::dirty() const {
    if (aside_)
        return aside_->recovered_copy ||
            (path_.isEmpty() ? aside_->project->revision() != aside_->demo_revision : aside_->project->dirty());
    return recovered_copy_ || (path_.isEmpty() ? project_->revision() != demo_revision_ : project_->dirty());
}

void ViewportScene::new_project() {
    replace_project(std::make_unique<Project>(), {});
}

void ViewportScene::replace_project(std::unique_ptr<Project> project, const QString& file) {
    finish(false);
    finish_target(false);
    preview_skins_.clear();
    styled_assets_.clear();
    sequence_assets_.clear();
    sequence_images_.clear();
    character_ = {};
    away_roots_.clear();
    away_revision_.reset();
    character_cache_ = {};
    animation_.reset();
    preview_layers_.clear();
    character_previews_.clear();
    active_configuration_.reset();
    inspector_source_.reset();
    inspector_source_character_ = {};
    inspector_preview_.clear();
    inspector_setup_preview_ = {};
    target_positions_.clear();
    tested_bones_.clear();
    forget_test_steps();
    items.clear();
    rigs_.clear();
    bones.clear();
    targets.clear();
    evaluated_points.clear();
    evaluated_hitboxes.clear();
    evaluated_paths.clear();
    clipping_overlay.clear();
    mesh_placements_.clear();
    rest_preview_mesh_ = {};
    rest_preview_positions_.clear();
    weight_colors_.reset();
    weight_preview_.reset();
    warp_preview_.clear();
    warp_cell_preview_.clear();
    ffd_preview_.clear();
    subscription_.reset();
    project_ = std::move(project);
    demo_revision_ = project_->revision();
    recovered_copy_ = false;
    path_ = file.isEmpty() ? QString{} : QFileInfo(file).absoluteFilePath();
    root_ = path_.isEmpty() ? QString{} : QFileInfo(path_).absolutePath();
    styles_.clear();
    changes_.clear();
    dirty_ = assets_dirty_ = true;
    message_.clear();
    observe();
}

void ViewportScene::swap_project(std::unique_ptr<Project> project) {
    const auto path = path_, root = root_;
    const auto character = character_;
    auto skins = preview_skins_;
    auto styles = styles_;
    auto away = away_roots_;
    replace_project(std::move(project), {});
    away_roots_ = std::move(away);
    path_ = path;
    root_ = root;
    character_ = character;
    preview_skins_ = std::move(skins);
    styles_ = std::move(styles);
}

void ViewportScene::begin_project_preview(std::unique_ptr<Project> copy) {
    end_project_preview();
    finish(false);
    finish_target(false);
    park_character_preview();
    subscription_.reset();
    Aside aside{std::exchange(project_, std::make_unique<Project>()), demo_revision_, recovered_copy_,
                std::move(character_previews_)};
    swap_project(std::move(copy));
    aside_ = std::move(aside);
}

bool ViewportScene::end_project_preview() {
    if (!aside_) return false;
    auto aside = std::move(*aside_);
    aside_.reset();
    swap_project(std::move(aside.project));
    demo_revision_ = aside.demo_revision;
    recovered_copy_ = aside.recovered_copy;
    character_previews_ = std::move(aside.character_previews);
    return true;
}

bool ViewportScene::open(const QString& file) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto utf8 = file.toUtf8();
    auto result = ProjectFormat::load(std::filesystem::path(std::u8string(utf8.cbegin(), utf8.cend())));
    if (!result) {
        message_ = QString::fromUtf8(error_name(result.error().code)) + QStringLiteral(": ") +
                   QString::fromStdString(result.error().detail);
        return false;
    }
    replace_project(std::move(*result), file);
    return true;
#else
    static_cast<void>(file);
    message_ = QStringLiteral("Project format support is disabled");
    return false;
#endif
}

bool ViewportScene::write_recovery(const QString& path) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto content = ProjectFormat::encode(own_document());
    if (!content || content->size() > ProjectFormat::max_bytes) {
        message_ = QStringLiteral("Could not encode the project recovery copy.");
        return false;
    }
    // Keep the source asset root separate from the project payload.
    const auto header = QByteArray("DYNAMO_RECOVERY_V1 ") + root_.toUtf8().toBase64() + '\n';
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(header) != header.size() ||
        file.write(content->data(), static_cast<qint64>(content->size())) != static_cast<qint64>(content->size()) ||
        !file.commit()) {
        message_ = QStringLiteral("Could not write the project recovery copy.");
        return false;
    }
    return true;
#else
    static_cast<void>(path);
    return false;
#endif
}

bool ViewportScene::open_recovery(const QString& path) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    QFile file(path);
    constexpr auto prefix = QByteArrayView("DYNAMO_RECOVERY_V1 ");
    if (file.open(QIODevice::ReadOnly)) {
        const auto header = file.readLine(32768);
        if (header.startsWith(prefix) && header.endsWith('\n') && file.bytesAvailable() <= static_cast<qint64>(ProjectFormat::max_bytes)) {
            const auto root = QByteArray::fromBase64Encoding(
                header.mid(prefix.size()).trimmed(), QByteArray::AbortOnBase64DecodingErrors);
            if (root && (root.decoded.isEmpty() || QDir::isAbsolutePath(QString::fromUtf8(root.decoded)))) {
                const auto payload = file.readAll();
                auto loaded = ProjectFormat::decode({payload.constData(), static_cast<std::size_t>(payload.size())});
                if (loaded) {
                    replace_project(std::move(*loaded), {});
                    root_ = QString::fromUtf8(root.decoded);
                    recovered_copy_ = true;
                    return true;
                }
            }
        }
    }
    message_ = QStringLiteral("Could not read a valid project recovery copy.");
#else
    static_cast<void>(path);
#endif
    return false;
}

bool ViewportScene::save(const QString& file) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto destination = QFileInfo(file).absoluteFilePath();
    const auto directory = QFileInfo(destination).absolutePath();
    const auto utf8 = destination.toUtf8();
    const auto target = std::filesystem::path(std::u8string(utf8.cbegin(), utf8.cend()));
    const auto result = [&]() -> ProjectResult<void> {
        if (root_.isEmpty() || directory == root_)
            return ProjectFormat::save(*project_, target);
        const auto source = root_.toUtf8();
        auto relocated = ProjectFormat::save_as(
            *project_, std::filesystem::path(std::u8string(source.cbegin(), source.cend())), target);
        if (!relocated)
            return std::unexpected(relocated.error());
        finish(false);
        finish_target(false);
        subscription_.reset();
        project_ = std::move(*relocated);
        styles_.clear();
        changes_.clear();
        dirty_ = assets_dirty_ = true;
        observe();
        return {};
    }();
    if (!result) {
        message_ = QString::fromUtf8(error_name(result.error().code)) + QStringLiteral(": ") +
                   QString::fromStdString(result.error().detail);
        return false;
    }
    path_ = destination;
    if (root_.isEmpty()) {
        assets_dirty_ = true;
        dirty_ = true;
    }
    root_ = directory;
    recovered_copy_ = false;
    message_.clear();
    return true;
#else
    static_cast<void>(file);
    message_ = QStringLiteral("Project format support is disabled");
    return false;
#endif
}

void ViewportScene::observe() {
    subscription_ = project_->subscribe([this](const ProjectChange& change) {
        assets_dirty_ |= !change.assets.empty() || std::ranges::any_of(change.objects, [&](const auto& object) {
            if (object.presentation_only) return false;
            const auto record = project_->object(object.id);
            const auto asset = record && !std::holds_alternative<CharacterDefinition>(record->rig)
                ? record->asset : AssetId{};
            const auto sequence = record ? image_sequence(record->rig) : nullptr;
            const auto prior = sequence_assets_.find(object.id);
            const bool frames_changed = sequence && !sequence->frames.empty()
                ? prior == sequence_assets_.end() || prior->second != sequence->frames
                : prior != sequence_assets_.end();
            if (frames_changed) return true;
            const auto styled = styled_assets_.find(object.id);
            return asset != (styled == styled_assets_.end() ? AssetId{} : styled->second);
        });
        dirty_ |= assets_dirty_ || (!rigs_.empty() && std::ranges::any_of(change.objects, [](const auto& object) {
            return !object.presentation_only;
        }));
        for (const auto& object : change.objects) {
            if (object.presentation_only) continue;
            if (const auto record = project_->object(object.id); record && record->rig.index() != 0)
                dirty_ = true;
            if (object.hierarchy_changed || object.kind != ChangeKind::modified)
                dirty_ = true;
            else
                changes_.push_back(object.id);
        }
    });
}
void ViewportScene::initialize_demo() {
    using namespace render;
    images.emplace(1, procedural(0));
    images.emplace(2, procedural(1));
    images.emplace(3, procedural(2));
    mesh = {{{-100, -52, 0, 1, white},
             {12, -79, 0.53f, 1, white},
             {103, -35, 1, 0.8f, white},
             {85, 65, 1, 0, white},
             {-16, 89, 0.48f, 0, white},
             {-92, 46, 0, 0.15f, white},
             {0, 0, 0.5f, 0.5f, white}},
            {0, 1, 6, 1, 2, 6, 2, 3, 6, 3, 4, 6, 4, 5, 6, 5, 0, 6}};
    auto add = [&](const char* name, Vector2 offset, double rotation, Vector2 scale, Vector2 shear,
                   ObjectId parent, TextureKey texture, Blend blend, bool indexed) {
        const auto result = project_->execute(
            CreateObject{name, parent, Transform2D::from_components(offset, rotation, scale, shear)});
        if (!result)
            return ObjectId{};
        const auto id = result->created_objects.front();
        styles_.emplace(
            id, Item{id, {}, indexed ? &mesh : &sprite, texture, blend, Filter::linear, {1, 1, 1, 0.86f}, true, {}, indexed});
        return id;
    };
    const auto root = add("Turquoise", {-110, 32}, 0.26, {1.7, 1.35}, {0.12, 0}, {}, 1, Blend::normal, false);
    add("Amber", {61, -35}, -0.36, {-1.05, 0.85}, {-0.22, 0.1}, root, 2, Blend::normal, false);
    add("Violet", {96, 27}, 0.18, {1.45, 1.45}, {}, {}, 3, Blend::screen, false);
    add("Amber overlay", {125, -70}, -0.3, {0.9, 0.8}, {}, {}, 2, Blend::multiply, false);
    add("Iridescent mesh", {-12, -115}, 0.1, {1.2, 0.84}, {0.2, 0}, {}, 1, Blend::additive, true);
}
std::shared_ptr<const Image> ViewportScene::artwork(AssetId id) const {
    const auto asset = project_->asset(id);
    if (!asset || root_.isEmpty()) return {};
    const auto canonical = QFileInfo(QDir(root_).filePath(QString::fromStdString(asset->path))).canonicalFilePath();
    const auto base = QFileInfo(root_).canonicalFilePath();
    if (canonical.isEmpty() || (!asset->linked && (base.isEmpty() ||
        !canonical.startsWith(base + QStringLiteral("/"))))) return {};
    return png(canonical);
}
QSize ViewportScene::artwork_size(AssetId id) const {
    const auto image = artwork(id);
    return image ? QSize(static_cast<int>(image->width), static_cast<int>(image->height)) : QSize{};
}
QImage ViewportScene::artwork_thumbnail(AssetId id, QSize extent) const {
    const auto image = artwork(id);
    if (!image) return {};
    const QImage pixels(image->rgba.data(), static_cast<int>(image->width), static_cast<int>(image->height),
                        static_cast<qsizetype>(image->width) * 4, QImage::Format_RGBA8888);
    // A copy, because the pixels belong to the decoded image.
    if (pixels.width() <= extent.width() && pixels.height() <= extent.height()) return pixels.copy();
    return pixels.scaled(extent, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}
void ViewportScene::read_assets() {
    if (root_.isEmpty() && !preview_textures_)
        return;
    std::erase_if(images, [](const auto& entry) { return entry.first >= 5; });
    external_images_.clear();
    QStringList paths;
    std::set<QString> linked_paths;
    sequence_assets_.clear();
    sequence_images_.clear();
    const auto add_path = [&](AssetId id) {
        const auto asset = project_->asset(id);
        if (!asset) return;
        const auto path = QString::fromStdString(asset->path);
        if (asset->linked) linked_paths.insert(path);
        if (!paths.contains(path)) paths.push_back(path);
    };
    for (const auto id : project_->traversal()) {
        const auto object = project_->object(id);
        if (!object || std::holds_alternative<CharacterDefinition>(object->rig)) continue;
        add_path(object->asset);
        if (const auto sequence = image_sequence(object->rig); sequence && !sequence->frames.empty()) {
            sequence_assets_.emplace(id, sequence->frames);
            for (auto frame : sequence->frames) add_path(frame);
        }
    }
    paths.sort(Qt::CaseSensitive);
    std::map<QString, render::TextureKey> keys;
    for (const auto& path : paths) {
        std::shared_ptr<const Image> bytes;
        if (preview_textures_) {
            if (const auto found = preview_textures_->find(path); found != preview_textures_->end())
                bytes = found->second;
        } else {
            const auto canonical = QFileInfo(QDir(root_).filePath(path)).canonicalFilePath();
            const auto base = QFileInfo(root_).canonicalFilePath();
            if (linked_paths.contains(path) || (!base.isEmpty() && canonical.startsWith(base + QStringLiteral("/"))))
                bytes = png(canonical);
        }
        const auto key = static_cast<render::TextureKey>(keys.size()) + 5;
        keys.emplace(path, bytes ? key : missing_artwork_texture);
        if (bytes)
            images.emplace(key, std::move(bytes));
    }
    for (const auto& [attachment, frames] : sequence_assets_) {
        static_cast<void>(attachment);
        for (auto frame : frames)
            if (const auto asset = project_->asset(frame))
                sequence_images_.emplace(frame, keys.at(QString::fromStdString(asset->path)));
    }
    styles_.clear();
    styled_assets_.clear();
    for (const auto id : project_->traversal()) {
        const auto record = project_->object(id);
        if (!record || !record->asset || std::holds_alternative<CharacterDefinition>(record->rig))
            continue;
        const auto asset = project_->asset(record->asset);
        if (asset) {
            styled_assets_.emplace(id, record->asset);
            styles_.emplace(id, render::Item{id, {}, &sprite, keys.at(QString::fromStdString(asset->path))});
        }
    }
}
void ViewportScene::extract() {
    const auto snapshot = project_->runtime_snapshot();
    items.clear();
    reference_meshes_.clear();
    loose_items_.clear();
    for (const auto id : project_->ordered_children({})) {
        const auto row = project_->object(id);
        const auto* reference = row ? std::get_if<ReferenceImageDefinition>(&row->rig) : nullptr;
        const auto style = styles_.find(id);
        if (!reference || !reference->visible || style == styles_.end()) continue;
        const auto bitmap = images.find(style->second.texture);
        if (bitmap == images.end()) continue;
        const auto& image = *bitmap->second;
        auto& geometry = reference_meshes_.emplace(id,
            render::quad(static_cast<float>(image.width), static_cast<float>(image.height))).first->second;
        auto item = style->second;
        item.mesh = &geometry;
        item.transform = row->local;
        (reference->loose ? loose_items_ : items).push_back(item);
    }
    if (!snapshot) {
        message_ = QString::fromStdString(snapshot.error().detail);
        return;
    }
    for (const auto& node : snapshot->nodes()) {
        const auto record = project_->object(node.id);
        if (!record || record->rig.index() != 0)
            continue;
        if (!root_.isEmpty() && !styles_.contains(node.id))
            continue;
        auto item = styles_.contains(node.id) ? styles_.at(node.id) : render::Item{node.id, {}, &sprite};
        item.transform = node.world;
        items.push_back(item);
    }
    generic_items_ = items.size();
    refresh_rigs();
}
void ViewportScene::preview_character(ObjectId id) {
    finish(false);
    finish_target(false);
    park_character_preview();
    target_positions_.clear();
    tested_bones_.clear();
    forget_test_steps();
    character_ = id;
    message_.clear();
    dirty_ = assets_dirty_ = true;
}
bool ViewportScene::refresh_character_source(ObjectId id) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto root = root_.toUtf8();
    const auto result = ProjectFormat::refresh_rig_dependency(
        *project_, id, std::filesystem::path(std::u8string(root.cbegin(), root.cend())),
        {project_->id(), project_->revision()});
    if (result) {
        preview_character(id);
        return true;
    }
    message_ = QString::fromStdString(result.error().detail);
#else
    static_cast<void>(id);
    message_ = QStringLiteral("Project format support is disabled");
#endif
    return false;
}
bool ViewportScene::make_external_unique(ObjectId id, std::string name) {
#ifdef FOUNDATION_VIEWPORT_FORMAT
    const auto root = root_.toUtf8();
    const auto result = ProjectFormat::make_external_unique(
        *project_, id, std::move(name), std::filesystem::path(std::u8string(root.cbegin(), root.cend())),
        {project_->id(), project_->revision()});
    if (result) {
        preview_character(id);
        return true;
    }
    message_ = QString::fromStdString(result.error().detail);
#else
    static_cast<void>(id);
    static_cast<void>(name);
    message_ = QStringLiteral("Project format support is disabled");
#endif
    return false;
}
void ViewportScene::park_character_preview() {
    if (!active_configuration_)
        return;
    const auto current = rigs_.find(character_);
    if (current == rigs_.end())
        return;
    character_previews_.insert_or_assign(character_, CharacterPreview{std::move(current->second),
                                                                      std::move(*active_configuration_),
                                                                      std::move(target_positions_)});
    rigs_.erase(current);
    active_configuration_.reset();
}
void ViewportScene::refresh_rigs() {
    motion_clip_.reset();
    park_character_preview();
    inspector_source_.reset();
    inspector_source_character_ = {};
    rigs_.clear();
    std::erase_if(character_previews_, [&](const auto& entry) { return !project_->object(entry.first); });
    std::erase_if(preview_skins_, [&](const auto& entry) { return !project_->object(entry.first); });
    owners_.clear();
    region_meshes_.clear();
    for (const auto& [asset, key] : external_images_) {
        static_cast<void>(asset);
        if (key != missing_artwork_texture) images.erase(key);
    }
    external_images_.clear();
    const auto linked = project_->object(character_);
    if (linked && std::holds_alternative<CharacterDefinition>(linked->rig)) {
        const auto& appearance = std::get<CharacterDefinition>(linked->rig);
        std::unique_ptr<Project> external;
#ifdef FOUNDATION_VIEWPORT_FORMAT
        if (appearance.external) {
            const auto root = root_.toUtf8();
            auto loaded = ProjectFormat::load_rig_dependency(
                *project_, character_, std::filesystem::path(std::u8string(root.cbegin(), root.cend())));
            if (!loaded) {
                message_ = QString::fromStdString(loaded.error().detail);
                evaluate_rigs();
                return;
            }
            external = std::move(*loaded);
        }
#endif
        auto resolved = character_cache_.resolve(*project_, character_, external.get());
        if (!resolved) {
            message_ = QString::fromStdString(resolved.error().detail);
            evaluate_rigs();
            return;
        }
        std::unique_ptr<RigPose> pose;
        if (const auto parked = character_previews_.find(character_); parked != character_previews_.end()) {
            if (parked->second.configuration.skin != appearance.skin) preview_skins_.erase(character_);
            if (parked->second.entry.definition == resolved->definition &&
                parked->second.configuration == appearance) {
                pose = std::move(parked->second.entry.pose);
                target_positions_ = std::move(parked->second.targets);
            }
            character_previews_.erase(parked);
        }
        if (!pose) {
            target_positions_.clear();
            pose = std::make_unique<RigPose>(resolved->definition, resolved->skin, resolved->regions, resolved->controls, resolved->mesh_weights);
        }
        active_configuration_ = appearance;
        if (!pose->select_skin(active_skin(character_))) {
            preview_skins_.erase(character_);
            static_cast<void>(pose->select_skin(resolved->skin));
        }
        for (const auto& [region, change] : resolved->regions) {
            static_cast<void>(region);
            if (const auto image = project_->asset(change.image)) {
                if (auto bitmap = png(QDir(root_).filePath(QString::fromStdString(image->path)))) {
                    const auto key = images.empty() ? 5 : images.rbegin()->first + 1;
                    images.emplace(key, std::move(bitmap));
                    external_images_.emplace(change.image, key);
                }
            }
        }
        if (external) {
            const auto path = project_->asset(linked->asset)->path;
            const auto source = QFileInfo(QDir(root_).filePath(QString::fromStdString(path))).absolutePath();
            const auto load_image = [&](AssetId id) {
                if (external_images_.contains(id)) return;
                const auto asset = external->asset(id);
                if (!asset) return;
                const auto canonical = QFileInfo(QDir(source).filePath(
                    QString::fromStdString(asset->path))).canonicalFilePath();
                const auto root = QFileInfo(source).canonicalFilePath();
                auto bitmap = !canonical.isEmpty() && (asset->linked ||
                    (!root.isEmpty() && canonical.startsWith(root + QStringLiteral("/")))) ? png(canonical) : nullptr;
                if (bitmap) {
                    const auto key = images.empty() ? 5 : images.rbegin()->first + 1;
                    images.emplace(key, std::move(bitmap));
                    external_images_.emplace(id, key);
                } else external_images_.emplace(id, missing_artwork_texture);
            };
            for (const auto id : external->traversal()) {
                const auto record = external->object(id);
                if (!record) continue;
                if (const auto sequence = image_sequence(record->rig)) {
                    load_image(record->asset);
                    for (auto frame : sequence->frames) load_image(frame);
                }
            }
        }
        for (const auto& bone : resolved->definition->bones())
            owners_.emplace(bone.id, character_);
        for (const auto& constraint : resolved->definition->constraints())
            owners_.emplace(constraint.id, character_);
        rigs_.emplace(character_, RigEntry{resolved->definition, std::move(pose)});
        inspector_source_ = std::move(external);
        inspector_source_character_ = inspector_source_ ? character_ : ObjectId{};
        evaluate_rigs();
        return;
    }
    for (const auto id : project_->children()) {
        const auto record = project_->object(id);
        if (!record || !std::holds_alternative<SkeletonDefinition>(record->rig))
            continue;
        const auto compiled = compile_rig(*project_, id);
        if (!compiled) {
            message_ = QString::fromStdString(compiled.error().detail);
            continue;
        }
        auto pose = std::make_unique<RigPose>(*compiled);
        if (const auto skin = active_skin(id); !pose->select_skin(skin))
            preview_skins_.erase(id);
        for (const auto& bone : (*compiled)->bones()) {
            owners_.emplace(bone.id, id);
            if (const auto found = tested_bones_.find(bone.id); found != tested_bones_.end())
                static_cast<void>(pose->override_bone(bone.id, found->second));
        }
        for (const auto& entry : (*compiled)->constraints()) {
            owners_.emplace(entry.id, id);
            if (const auto found = target_positions_.find(entry.id); found != target_positions_.end())
                static_cast<void>(pose->override_target(entry.id, found->second));
        }
        rigs_.emplace(id, RigEntry{*compiled, std::move(pose)});
    }
    evaluate_rigs();
}
void ViewportScene::clear_animation_edits() {
    for (const auto& [bone, owner] : animation_edits_)
        if (const auto found = rigs_.find(owner); found != rigs_.end())
            found->second.pose->clear_override(bone);
    animation_edits_.clear();
    animation_preview_.clear();
    if (!dirty_)
        evaluate_rigs();
}
std::vector<ViewportScene::PosedBone> ViewportScene::animation_pose() const {
    std::vector<PosedBone> result;
    for (const auto& [bone, owner] : animation_edits_)
        if (const auto found = rigs_.find(owner); found != rigs_.end())
            if (const auto value = found->second.pose->bone_override(bone)) result.push_back({bone, owner, *value});
    return result;
}
void ViewportScene::restore_animation_pose(std::span<const PosedBone> posed) {
    for (const auto& [bone, owner] : animation_edits_)
        if (const auto found = rigs_.find(owner); found != rigs_.end())
            found->second.pose->clear_override(bone);
    animation_edits_.clear();
    for (const auto& [bone, owner, value] : posed)
        if (const auto found = rigs_.find(owner); found != rigs_.end() && found->second.pose->override_bone(bone, value))
            animation_edits_.insert_or_assign(bone, owner);
    if (!dirty_)
        evaluate_rigs();
}
bool ViewportScene::pose_clip_bone(ObjectId bone, const BoneChannels& values) {
    if (!animation_ || clip_preview_ || aside_ || !drags_.empty()) return false;
    prepare();
    const auto owner = owners_.find(bone);
    if (owner == owners_.end()) return false;
    const auto& rig = rigs_.at(owner->second);
    const auto compiled_bones = rig.definition->bones();
    const auto found = std::ranges::find(compiled_bones, bone, &CompiledRig::Bone::id);
    if (found == compiled_bones.end() || rig.definition->skeleton() != animation_->clip().rig) return false;
    // The clip evaluates its channels the same way.
    const auto& [x, y, rotation, scale_x, scale_y, shear_x, shear_y] = values;
    auto local = found->setup;
    local.translation = local.translation + Vector2{x, y};
    local.linear = local.linear * Transform2D::from_components({}, rotation, {scale_x, scale_y}, {shear_x, shear_y}).linear;
    if (!rig.pose->override_bone(bone, local)) return false;
    animation_edits_.insert_or_assign(bone, owner->second);
    evaluate_rigs();
    return true;
}
void ViewportScene::animate_clip(std::shared_ptr<const CompiledAnimation> clip, AnimationTick time,
                                 std::span<const AnimationPreviewValue> preview) {
    if ((animation_ != clip || animation_time_ != time) && !animation_edits_.empty())
        clear_animation_edits();
    animation_ = std::move(clip);
    animation_time_ = time;
    animation_preview_.assign(preview.begin(), preview.end());
    preview_layers_.clear();
    if (!dirty_)
        evaluate_rigs();
}
void ViewportScene::blend_clip(std::shared_ptr<const CompiledAnimation> clip, AnimationTick time,
                               double weight) {
    preview_layers({{std::move(clip), time, weight}});
}
void ViewportScene::preview_layers(std::vector<PreviewLayer> layers) {
    preview_layers_ = std::move(layers);
    if (!dirty_)
        evaluate_rigs();
}
void ViewportScene::ghosting(bool enabled) {
    ghosting_ = enabled;
    if (!dirty_)
        evaluate_rigs();
}
void ViewportScene::configure_ghosts(GhostOptions options) {
    ghost_options_ = options;
    if (ghosting_ && !dirty_) evaluate_rigs();
}
Vector2 ViewportScene::MotionPath::at(AnimationTick time) const {
    if (points.empty()) return {};
    const auto next = std::ranges::lower_bound(points, time, {}, &Point::time);
    if (next == points.begin()) return next->position;
    if (next == points.end()) return points.back().position;
    const auto& before = *std::prev(next);
    const auto part = static_cast<double>(time - before.time) / static_cast<double>(next->time - before.time);
    return lerp(before.position, next->position, part);
}
RigPose ViewportScene::clip_pose(ObjectId owner, const RigPose& shown) const {
    auto pose = shown;
    pose.preview_warp_points({});
    pose.preview_ffd_points({});
    pose.preview_ffd_vertices({}, {});
    pose.preview_mesh_rest({}, {});
    pose.preview_mesh_placements({});
    pose.preview_stack({});
    pose.preview_drives({});
    pose.preview_lengths({});
    pose.reset();
    static_cast<void>(pose.select_skin(active_skin(owner)));
    return pose;
}
ViewportScene::PoseDrag ViewportScene::pose_drag() const {
    if (!animation_ || adjusting_animation_) return {};
    if (target_drag_) return {{}, std::pair{target_drag_->id, target_drag_->current}};
    return {animation_drag_edits(), {}};
}
const ViewportScene::MotionPath& ViewportScene::motion_path(ObjectId part, std::shared_ptr<const CompiledAnimation> posed) {
    static const MotionPath none;
    if (!part || !animation_ || clip_preview_ || !preview_layers_.empty() || animation_instances || dirty_) return none;
    const auto record = project_->object(part);
    const auto* constraint = record ? std::get_if<ConstraintDefinition>(&record->rig) : nullptr;
    const auto bone = !constraint ? bone_of(part) : !constraint->path_bones.empty() ? constraint->path_bones.back() :
        constraint->child ? constraint->child : constraint->bone;
    const auto owner = owners_.find(bone);
    if (owner == owners_.end() || is_put_away(bone)) return none;
    const auto rig = rigs_.find(owner->second);
    if (rig == rigs_.end() || rig->second.definition->skeleton() != animation_->clip().rig) return none;
    const auto& definition = rig->second.definition;
    if (motion_part_ == part && motion_path_.bone == bone && motion_clip_ == animation_ && motion_posed_ == posed &&
        motion_rig_ == definition)
        return motion_path_;
    motion_part_ = part;
    motion_posed_ = std::move(posed);
    motion_clip_ = animation_;
    motion_rig_ = definition;
    motion_path_ = {};
    motion_path_.bone = bone;
    const auto bone_view = definition->bones();
    const auto found = std::ranges::find(bone_view, bone, &CompiledRig::Bone::id);
    if (found == bone_view.end()) return motion_path_;
    const auto index = static_cast<std::size_t>(found - bone_view.begin());
    const auto& clip = animation_->clip();
    constexpr AnimationTick limit = 1200;
    const auto frames = clip.duration * clip.frames_per_second / animation_ticks_per_second;
    const auto step = std::max<AnimationTick>(1, (frames + limit - 1) / limit);
    std::vector<AnimationTick> times;
    for (AnimationTick frame = 0; frame <= frames; frame += step)
        if (const auto time = animation_time(static_cast<double>(frame), clip.frames_per_second);
            time && *time < clip.duration)
            times.push_back(*time);
    times.push_back(clip.duration);
    auto pose = clip_pose(rig->first, *rig->second.pose);
    if (!pose.bone_active(index)) return motion_path_;
    AnimationMixer mixer;
    // A clip that is too long for physics keeps the part that can be sampled.
    static_cast<void>(mixer.sample_times(pose, motion_posed_ ? *motion_posed_ : *animation_, times, [&](std::size_t i) {
        motion_path_.points.push_back({times[i], pose.world()[index].local_to_world({pose.bone_length(index), 0})});
    }));
    // An IK limb is keyed on its target, so those keys belong to the bones of the limb and to the bone at its end.
    std::set<ObjectId> sources{bone, part};
    const auto parent = found->parent ? bone_view[*found->parent].id : ObjectId{};
    for (const auto& entry : definition->constraints()) {
        const auto& settings = std::get<ConstraintDefinition>(entry.rig);
        if (entry.id != part && (!settings.enabled || settings.kind != ConstraintKind::two_bone ||
                                 (settings.bone != bone && settings.child != bone && settings.child != parent))) continue;
        sources.insert(entry.id);
        sources.insert(settings.target);
    }
    std::set<AnimationTick> keys;
    for (const auto& track : clip.tracks)
        if (sources.contains(track.target))
            for (const auto& key : track.keys) keys.insert(key.time);
    motion_path_.keys.assign(keys.begin(), keys.end());
    return motion_path_;
}
void ViewportScene::profile_animation_frame(std::size_t instances) {
    if (!animation_ || rigs_.empty())
        return;
    if (animation_instances == 0) {
        const auto match = std::ranges::find_if(rigs_, [&](const auto& entry) {
            return entry.second.definition->skeleton() == animation_->clip().rig;
        });
        if (match == rigs_.end())
            return;
        auto definition = match->second.definition;
        auto prototype = *match->second.pose;
        rigs_.clear();
        for (std::size_t i = 0; i < instances; ++i)
            rigs_.emplace(ObjectId{1, i + 1}, RigEntry{definition, std::make_unique<RigPose>(prototype)});
        animation_instances = rigs_.size();
    }
    profile_tick_ += 800;
    evaluate_rigs();
}
void ViewportScene::put_away(std::set<ObjectId> roots) {
    finish(false);
    finish_target(false);
    away_roots_ = std::move(roots);
    away_revision_.reset();
    if (!dirty_) evaluate_rigs();
}
void ViewportScene::show_put_away(bool show) {
    if (std::exchange(away_paused_, show) != show && !away_roots_.empty() && !dirty_) evaluate_rigs();
}
const std::set<ObjectId>& ViewportScene::put_away_parts() const {
    if (away_revision_ == project_->revision()) return away_parts_;
    away_revision_ = project_->revision();
    away_parts_.clear();
    std::vector<ObjectId> pending;
    for (const auto root : away_roots_)
        if (project_->object(root)) pending.push_back(root);
    while (!pending.empty()) {
        const auto id = pending.back();
        pending.pop_back();
        if (!away_parts_.insert(id).second) continue;
        const auto children = project_->children(id);
        pending.insert(pending.end(), children.begin(), children.end());
    }
    if (away_parts_.empty()) return away_parts_;
    // A constraint goes with the bones it moves, and its target bone goes when nothing else uses it.
    std::map<ObjectId, bool> targets_away;
    for (const auto id : project_->traversal()) {
        const auto record = project_->object(id);
        const auto* constraint = record ? std::get_if<ConstraintDefinition>(&record->rig) : nullptr;
        if (!constraint) continue;
        const auto away = [&](ObjectId bone) { return !bone || away_parts_.contains(bone); };
        const bool gone = away(constraint->bone) && away(constraint->child) && std::ranges::all_of(constraint->path_bones, away);
        if (constraint->target) {
            const auto [target, first] = targets_away.emplace(constraint->target, gone);
            if (!first) target->second &= gone;
        }
        if (gone) away_parts_.insert(id);
    }
    for (const auto& [target, gone] : targets_away)
        if (gone && project_->children(target).empty()) away_parts_.insert(target);
    return away_parts_;
}
/// Gives the items of a pose the clipping mask of their slot. `keep` stores a mask and returns its lasting address.
/// Returns what is wrong with a mask that was left out, or an empty text.
static QString clip_items(const RigPose& pose, Vector2 placement, std::span<render::Item> items,
                          const std::map<ObjectId, std::pair<int, ObjectId>>& order,
                          const std::function<const render::ClipMask*(render::ClipMask&&)>& keep) {
    QString problem;
    const auto masks = pose.clipping_masks();
    if (masks.empty()) return problem;
    const auto slots = pose.painter_slots();
    auto valid_until = slots.begin();
    for (auto slot = slots.begin(); slot != slots.end(); ++slot) {
        const auto mask = std::ranges::find(masks, *slot, &EvaluatedClippingMask::slot);
        if (mask == masks.end()) continue;
        if (slot < valid_until) {
            problem = QStringLiteral("Overlapping clipping attachment is inactive.");
            continue;
        }
        const auto end = std::ranges::find(slots, mask->end_slot);
        if (end == slots.end() || end <= slot) {
            problem = QStringLiteral("Clipping end slot must follow its start in draw order.");
            continue;
        }
        render::ClipMask clip;
        clip.id = mask->id;
        clip.inverse = mask->inverse;
        clip.mesh.indices.assign(mask->indices.begin(), mask->indices.end());
        for (auto vertex : mask->vertices) {
            vertex = vertex + placement;
            clip.mesh.vertices.push_back({static_cast<float>(vertex.x), static_cast<float>(vertex.y), 0, 0, render::white});
        }
        if (!clip.mesh.valid()) continue;
        const auto* kept = keep(std::move(clip));
        valid_until = std::next(end);
        for (auto& item : items) {
            const auto draw = std::ranges::find(slots, order.at(item.id).second);
            if (draw > slot && draw < valid_until) item.clip = kept;
        }
    }
    return problem;
}

void ViewportScene::evaluate_rigs() {
    animation_error_.clear();
    ++pose_generation_;
    previewed_weight_vertices_ = 0;
    shown_weights_.clear();
    shown_rows_.clear();
    shown_bone_colors_.clear();
    bones.clear();
    targets.clear();
    evaluated_points.clear();
    evaluated_hitboxes.clear();
    evaluated_paths.clear();
    clipping_overlay.clear();
    ghosts.clear();
    ghost_samples.clear();
    items.resize(generic_items_);
    QElapsedTimer frame;
    if (animation_instances)
        frame.start();
    qint64 evaluation_ns = 0;
    animation_channels_ms = animation_pose_ms = 0;
    std::size_t instance = 0;
    std::vector<AnimationLayer> layers;
    if (animation_) layers.reserve(1 + preview_layers_.size());
    for (auto& [id, rig] : rigs_) {
        static_cast<void>(id);
        rig.pose->preview_warp_points(warp_preview_, warp_cell_preview_);
        rig.pose->preview_ffd_points(ffd_preview_);
        rig.pose->preview_ffd_vertices(ffd_preview_mesh_, ffd_vertex_preview_);
        rig.pose->preview_mesh_rest(rest_preview_mesh_, rest_preview_positions_);
        rig.pose->preview_mesh_placements(mesh_placements_);
        rig.pose->preview_stack(inspector_setup_preview_.stack);
        rig.pose->preview_drives(inspector_setup_preview_.drives);
        rig.pose->preview_lengths(inspector_setup_preview_.lengths);
        auto overrides = std::span<const AnimationPreviewValue>{animation_preview_};
        std::vector<AnimationPreviewValue> combined;
        if (!inspector_preview_.empty()) {
            combined = animation_ ? animation_preview_ : std::vector<AnimationPreviewValue>{};
            combined.insert(combined.end(), inspector_preview_.begin(), inspector_preview_.end());
            overrides = combined;
        }
        if (animation_ && animation_->clip().rig == rig.definition->skeleton()) {
            QElapsedTimer evaluate;
            if (animation_instances)
                evaluate.start();
            const auto stamp = [&](const CompiledAnimation* clip, AnimationTick normal) {
                if (!animation_instances || !clip || clip->clip().duration == 0)
                    return normal;
                return (profile_tick_ + static_cast<AnimationTick>(instance) * 1037) % clip->clip().duration;
            };
            layers.clear();
            layers.push_back({animation_.get(), stamp(animation_.get(), animation_time_)});
            for (const auto& layer : preview_layers_)
                layers.push_back({layer.clip.get(), stamp(layer.clip.get(), layer.time), layer.weight, layer.blend});
            AnimationSampleTiming timing;
            if (auto result =
                    animation_mixer_.sample(*rig.pose, layers, animation_instances ? &timing : nullptr, overrides);
                !result) {
                animation_error_ = message_ = QString::fromStdString(result.error().detail);
                rig.pose->clear_animation();
                rig.pose->evaluate();
            }
            if (animation_instances) {
                evaluation_ns += evaluate.nsecsElapsed();
                animation_channels_ms += timing.channels_ms;
                animation_pose_ms += timing.pose_ms;
            }
        } else if (!inspector_preview_.empty() && !animation_) {
            static_cast<void>(animation_mixer_.sample(*rig.pose, {}, nullptr, overrides));
        } else {
            rig.pose->clear_animation();
            rig.pose->evaluate();
        }
        if (ghosting_ && animation_ && animation_->clip().rig == rig.definition->skeleton() &&
            animation_time_ >= 0 && animation_time_ <= animation_->clip().duration) {
            if (!rig.ghost)
                rig.ghost = std::make_unique<RigPose>(clip_pose(id, *rig.pose));
            const auto fps = animation_->clip().frames_per_second;
            const auto duration = animation_->clip().duration;
            for (const bool future : {false, true}) {
                const auto count = future ? ghost_options_.next : ghost_options_.previous;
                // The furthest pose comes first, so the nearest one is drawn over it.
                for (int sample = count; sample >= 1; --sample) {
                    const auto offset = animation_time(sample * ghost_options_.spacing, fps);
                    if (!offset || *offset <= 0 ||
                        *offset > (future ? duration - animation_time_ : animation_time_)) continue;
                    const auto time = animation_time_ + (future ? *offset : -*offset);
                    const AnimationLayer layer{animation_.get(), time};
                    if (!animation_mixer_.sample(*rig.ghost, std::span{&layer, std::size_t{1}})) continue;
                    const auto world = rig.ghost->world();
                    const auto bone_view = rig.definition->bones();
                    GhostSample ghost_sample;
                    ghost_sample.time = time;
                    ghost_sample.future = future;
                    ghost_sample.strength = static_cast<float>(count + 1 - sample) / static_cast<float>(count);
                    if (ghost_samples.empty()) ghost_layer = items.size();
                    for (std::size_t index = 0; index < world.size(); ++index)
                        if (bone_view[index].definition.visible && !is_put_away(bone_view[index].id)) {
                            ghosts.push_back({
                                world[index].translation,
                                world[index].local_to_world({bone_view[index].definition.length, 0}), future, time});
                            if (ghost_options_.textured)
                                ghost_sample.bone_lines.emplace_back(ghosts.back().origin, ghosts.back().tip);
                        }
                    if (ghost_options_.textured) {
                        const auto tint = future ? ghost_options_.future_rgb : ghost_options_.past_rgb;
                        const render::Color color{
                            static_cast<float>((tint >> 16) & 255U) / 255.0f,
                            static_cast<float>((tint >> 8) & 255U) / 255.0f,
                            static_cast<float>(tint & 255U) / 255.0f,
                            ghost_sample.strength * static_cast<float>(ghost_options_.opacity) / 100.0f};
                        std::map<ObjectId, std::pair<int, ObjectId>> order;
                        const auto rgb = [&](AssetId asset, ObjectId attachment) -> render::TextureKey {
                            if (const auto image = external_images_.find(asset); image != external_images_.end())
                                return image->second;
                            if (const auto frame = sequence_images_.find(asset); frame != sequence_images_.end())
                                return frame->second;
                            if (const auto style = styles_.find(attachment); style != styles_.end())
                                return style->second.texture;
                            return missing_artwork_texture;
                        };
                        for (const auto& region : rig.ghost->regions()) {
                            auto found = region_meshes_.find(region.id);
                            if (found == region_meshes_.end()) {
                                auto geometry = render::quad(static_cast<float>(region.image.dimensions.x),
                                                             static_cast<float>(region.image.dimensions.y));
                                for (auto& vertex : geometry.vertices) {
                                    vertex.x += static_cast<float>(
                                        region.image.dimensions.x * (0.5 - region.image.pivot.x));
                                    vertex.y += static_cast<float>(
                                        region.image.dimensions.y * (0.5 - region.image.pivot.y));
                                    vertex.u = static_cast<float>(
                                        std::lerp(region.image.uv[0], region.image.uv[2], vertex.u));
                                    vertex.v = static_cast<float>(
                                        std::lerp(region.image.uv[1], region.image.uv[3], vertex.v));
                                }
                                found = region_meshes_.emplace(region.id, std::move(geometry)).first;
                            }
                            order.emplace(region.id, std::pair{region.order, region.slot});
                            ghost_sample.items.push_back({region.id, region.world, &found->second,
                                rgb(region.asset, region.id), static_cast<render::Blend>(region.material.blend),
                                render::Filter::linear, color});
                        }
                        for (const auto& attachment : rig.ghost->meshes()) {
                            auto& geometry = *ghost_sample.meshes.emplace_back(std::make_unique<render::Mesh>());
                            const auto indices = attachment.definition->indices();
                            geometry.indices.assign(indices.begin(), indices.end());
                            geometry.vertices.resize(attachment.definition->vertices().size());
                            const auto positions = rig.ghost->mesh_positions(attachment.id);
                            for (std::size_t i = 0; i < positions.size(); ++i) {
                                const auto uv = attachment.uv_transform.local_to_world(
                                    attachment.definition->vertices()[i].uv);
                                geometry.vertices[i] = {static_cast<float>(positions[i].x),
                                                        static_cast<float>(positions[i].y),
                                                        static_cast<float>(uv.x), static_cast<float>(uv.y),
                                                        render::white};
                            }
                            order.emplace(attachment.id, std::pair{attachment.order, attachment.slot});
                            // The positions are final. A skin would read the pose that is sampled next.
                            ghost_sample.items.push_back({attachment.id, {}, &geometry,
                                rgb(attachment.asset, attachment.id),
                                static_cast<render::Blend>(attachment.blend), render::Filter::linear, color,
                                true, {}, true});
                        }
                        std::ranges::sort(ghost_sample.items, {}, [&](const render::Item& item) {
                            return order.at(item.id);
                        });
                        // Every ghost is cut by the mask of its own pose. The current pose already reports a wrong mask.
                        static_cast<void>(clip_items(*rig.ghost, {}, ghost_sample.items, order, [&](render::ClipMask&& mask) {
                            return ghost_sample.masks.emplace_back(
                                std::make_unique<render::ClipMask>(std::move(mask))).get();
                        }));
                    }
                    std::erase_if(ghost_sample.items, [&](const auto& item) { return is_put_away(item.id); });
                    ghost_samples.push_back(std::move(ghost_sample));
                }
            }
        }
        if (!animation_instances) {
            const auto world = rig.pose->world();
            const auto definitions = rig.definition->bones();
            for (std::size_t i = 0; i < world.size(); ++i) {
                const auto& bone = definitions[i];
                if (!bone.definition.visible || !rig.pose->bone_active(i) || is_put_away(bone.id))
                    continue;
                bones.push_back({bone.id, world[i].translation,
                                 world[i].local_to_world({rig.pose->bone_length(i), 0}),
                                 bone.parent ? std::optional{world[*bone.parent].translation} : std::nullopt,
                                 bone.definition.display_rgb,
                                 !animation_ || animation_->clip().rig == rig.definition->skeleton(),
                                 bone.parent ? std::optional{world[*bone.parent].local_to_world(
                                                   {rig.pose->bone_length(*bone.parent), 0})} : std::nullopt});
            }
            for (const auto& point : rig.definition->point_attachments())
                if (const auto transform = rig.pose->point_attachment_transform(point.first);
                    transform && !is_put_away(point.first))
                    evaluated_points.emplace(point.first, *transform);
            const auto constraints = rig.definition->constraints();
            for (std::size_t index = 0; index < constraints.size(); ++index) {
                if (!rig.pose->constraint_active(index)) continue;
                const auto& c = constraints[index];
                if (is_put_away(c.id)) continue;
                const auto& constraint = std::get<ConstraintDefinition>(c.rig);
                if (!constraint.enabled || constraint.kind == ConstraintKind::path || constraint.kind == ConstraintKind::physics)
                    continue;
                const auto bone = std::ranges::find(definitions, constraint.bone, &CompiledRig::Bone::id);
                if (bone == definitions.end())
                    continue;
                auto target = rig.pose->animated_position(c.id).value_or(constraint.position);
                if (const auto at = target_positions_.find(c.id); at != target_positions_.end())
                    target = at->second;
                else if (constraint.target) {
                    const auto found =
                        std::ranges::find(definitions, constraint.target, &CompiledRig::Bone::id);
                    if (found != definitions.end())
                        target = world[static_cast<std::size_t>(found - definitions.begin())].translation;
                }
                std::optional<Vector2> elbow;
                if (constraint.child) {
                    const auto child = std::ranges::find(definitions, constraint.child, &CompiledRig::Bone::id);
                    if (child != definitions.end())
                        elbow = world[static_cast<std::size_t>(child - definitions.begin())].translation;
                }
                const auto diagnostics = rig.pose->diagnostics();
                const auto diagnostic = std::ranges::find(diagnostics, c.id, &RigDiagnostic::constraint);
                targets.push_back({c.id, target, world[static_cast<std::size_t>(bone - definitions.begin())].translation,
                                   elbow, diagnostic == diagnostics.end() ? QString{} : QString::fromUtf8(diagnostic->code),
                                   constraint.kind == ConstraintKind::transform,
                                   !animation_ || animation_->clip().rig == rig.definition->skeleton()});
            }
        }
        const auto columns =
            animation_instances
                ? static_cast<std::size_t>(std::ceil(std::sqrt(static_cast<double>(animation_instances))))
                : 1;
        const auto placement = animation_instances ? Vector2{static_cast<double>(instance % columns) * 390,
                                                             static_cast<double>(instance / columns) * 420}
                                                   : Vector2{};
        ++instance;
        for (auto path : rig.pose->paths()) {
            if (is_put_away(path.id)) continue;
            for (auto& knot : path.knots)
                for (auto* control : {&knot.position, &knot.incoming, &knot.outgoing})
                    control->position = control->position + placement;
            evaluated_paths.push_back(std::move(path));
        }
        for (auto hitbox : rig.pose->hitboxes()) {
            if (is_put_away(hitbox.id)) continue;
            for (auto& point : hitbox.vertices) point = point + placement;
            hitbox.bounds.minimum = hitbox.bounds.minimum + placement;
            hitbox.bounds.maximum = hitbox.bounds.maximum + placement;
            evaluated_hitboxes.push_back(std::move(hitbox));
        }
        if (!rig.pose->diagnostics().empty())
            message_ = QString::fromUtf8(rig.pose->diagnostics().front().code);
        const auto item_base = items.size();
        const bool has_meshes = !rig.pose->meshes().empty() || !rig.pose->clipping_masks().empty();
        std::map<ObjectId, std::pair<int, ObjectId>> attachment_order;
        const auto image_texture = [&](AssetId asset, ObjectId attachment) -> render::TextureKey {
            if (const auto image = external_images_.find(asset); image != external_images_.end())
                return image->second;
            if (const auto frame = sequence_images_.find(asset); frame != sequence_images_.end())
                return frame->second;
            if (const auto style = styles_.find(attachment); style != styles_.end())
                return style->second.texture;
            return missing_artwork_texture;
        };
        const auto secondary_tint = [](const std::array<double, 3>& tint) {
            return std::array{static_cast<float>(tint[0]), static_cast<float>(tint[1]), static_cast<float>(tint[2])};
        };
        for (const auto& region : rig.pose->regions()) {
            auto found = region_meshes_.find(region.id);
            if (found == region_meshes_.end()) {
                auto geometry = render::quad(static_cast<float>(region.image.dimensions.x),
                                             static_cast<float>(region.image.dimensions.y));
                for (auto& v : geometry.vertices) {
                    v.x += static_cast<float>(region.image.dimensions.x * (0.5 - region.image.pivot.x));
                    v.y += static_cast<float>(region.image.dimensions.y * (0.5 - region.image.pivot.y));
                    v.u = static_cast<float>(std::lerp(region.image.uv[0], region.image.uv[2], v.u));
                    v.v = static_cast<float>(std::lerp(region.image.uv[1], region.image.uv[3], v.v));
                }
                found = region_meshes_.emplace(region.id, std::move(geometry)).first;
            }
            render::Color tint{};
            for (std::size_t i = 0; i < tint.size(); ++i)
                tint[i] = static_cast<float>(region.image.tint[i] * region.material.tint[i]);
            const auto texture = image_texture(region.asset, region.id);
            if (has_meshes)
                attachment_order.emplace(region.id, std::pair{region.order, region.slot});
            auto world_transform = region.world;
            if (!inspector_setup_preview_.regions.empty()) {
                const auto edited = inspector_setup_preview_.regions.find(region.id);
                if (edited != inspector_setup_preview_.regions.end()) {
                    const auto& next = edited->second;
                    const auto& prior = region.image;
                    world_transform = world_transform * Transform2D{
                        {next.dimensions.x / prior.dimensions.x, 0, 0, next.dimensions.y / prior.dimensions.y},
                        {next.dimensions.x * (prior.pivot.x - next.pivot.x),
                         next.dimensions.y * (prior.pivot.y - next.pivot.y)}};
                }
            }
            world_transform.translation = world_transform.translation + placement;
            items.push_back({region.id, world_transform, &found->second, texture,
                             static_cast<render::Blend>(region.material.blend), render::Filter::linear, tint,
                             true, {}, false, secondary_tint(region.material.secondary_tint)});
        }
        for (const auto& attachment : rig.pose->meshes()) {
            auto [entry, inserted] = rig.mesh_geometry.try_emplace(attachment.id);
            auto& geometry = entry->second;
            const auto indices = attachment.definition->id() == rest_preview_mesh_ && !rest_preview_indices_.empty()
                ? std::span<const std::uint32_t>{rest_preview_indices_} : attachment.definition->indices();
            const bool moves_uv = attachment.definition->id() == rest_preview_mesh_ && !rest_preview_uvs_.empty();
            if (!std::ranges::equal(geometry.indices, indices)) geometry.indices.assign(indices.begin(), indices.end());
            if (inserted) geometry.vertices.resize(attachment.definition->vertices().size());
            const auto positions = rig.pose->mesh_positions(attachment.id);
            const auto* brush = weight_preview_ && weight_preview_->mesh == attachment.definition->id() &&
                weight_preview_->topology == attachment.definition->topology_revision() &&
                (!weight_preview_->scope ||
                    (weight_preview_->scope->attachment == attachment.id && weight_preview_->scope->owner == id))
                ? &*weight_preview_ : nullptr;
            const auto active_bone = brush ? std::ranges::find(rig.definition->bones(), brush->bone, &CompiledRig::Bone::id)
                                           : rig.definition->bones().end();
            const bool colored = weight_colors_ && weight_colors_->attachment == attachment.id &&
                (!weight_colors_->owner || weight_colors_->owner == id) && weight_colors_->amounts.size() == positions.size() &&
                weight_colors_->rows.size() == positions.size();
            const bool every_bone = colored && weight_colors_->every_bone;
            if (colored) {
                shown_weights_ = weight_colors_->amounts;
                shown_rows_ = weight_colors_->rows;
            }
            // The order of the skeleton gives the colors, so painting never changes them.
            if (every_bone)
                shown_bone_colors_ = mesh_bone_colors(attachment.id, weight_colors_->bones);
            for (std::size_t i = 0; i < positions.size(); ++i) {
                const auto& source = attachment.definition->vertices()[i];
                const auto moved = moves_uv ? rest_preview_uvs_.find(source.id) : rest_preview_uvs_.end();
                const auto uv = attachment.uv_transform.local_to_world(moved == rest_preview_uvs_.end() ? source.uv : moved->second);
                auto point = positions[i];
                auto color = render::white;
                std::array<float, 3> dark{};
                if (brush && active_bone != rig.definition->bones().end()) {
                    const auto& rest = attachment.definition->vertices()[i];
                    const auto at = brush->weights.find(rest.id);
                    if (at != brush->weights.end()) {
                        if (const auto preview = rig.pose->sample_mesh_weight_preview(attachment, i, at->second)) {
                            point = *preview;
                            ++previewed_weight_vertices_;
                        }
                        double total = 0, weight = 0;
                        for (const auto& value : at->second) {
                            total += value.weight;
                            if (value.bone == brush->bone) weight = value.weight;
                        }
                        if (colored) shown_weights_[i] = static_cast<float>(total > 0 ? weight / total : weight);
                        if (colored) shown_rows_[i] = at->second;
                    }
                }
                if (colored) {
                    const auto full = every_bone ? mixed_bone_color(shown_rows_[i], shown_bone_colors_) : weight_color(shown_weights_[i]);
                    // The color lies over the artwork, which stays faintly visible.
                    for (std::size_t channel = 0; channel < 3; ++channel) {
                        dark[channel] = weight_strength * full[channel];
                        color[channel] = 1 - weight_strength + weight_strength * full[channel];
                    }
                }
                geometry.vertices[i] = {static_cast<float>(point.x), static_cast<float>(point.y),
                                        static_cast<float>(uv.x), static_cast<float>(uv.y), color, dark};
            }
            render::Color tint{};
            for (std::size_t i = 0; i < tint.size(); ++i)
                tint[i] = static_cast<float>(attachment.tint[i]);
            attachment_order.emplace(attachment.id, std::pair{attachment.order, attachment.slot});
            const auto deformation = rig.pose->mesh_deformation(attachment.id);
            items.push_back({attachment.id, {{}, placement}, &geometry, image_texture(attachment.asset, attachment.id),
                             static_cast<render::Blend>(attachment.blend), render::Filter::linear, tint, true,
                             (brush || attachment.sparse_weights || rest_preview_mesh_ == attachment.definition->id()) ? render::SkinInput{} :
                                render::SkinInput{attachment.definition, rig.pose->world(), deformation.offsets,
                                    attachment.attachment_local, deformation.warps, deformation.controls,
                                    deformation.warp_linear}, true, secondary_tint(attachment.secondary_tint)});
        }
        if (has_meshes)
            std::ranges::sort(std::span(items).subspan(item_base), {}, [&](const render::Item& item) {
                return attachment_order.at(item.id);
            });
        if (const auto problem = clip_items(*rig.pose, placement, std::span(items).subspan(item_base), attachment_order,
                [&](render::ClipMask&& mask) { return &clipping_overlay.emplace_back(std::move(mask)); }); !problem.isEmpty())
            message_ = problem;
    }
    // Artwork that waits for a bone lies above the rigs. Clips and characters never contain it.
    if (!animation_ && !character_)
        for (auto item : loose_items_) {
            if (const auto record = project_->object(item.id)) item.transform = record->local;
            items.push_back(std::move(item));
        }
    // Every item stays in the list, because other parts can be clipped by it or ordered against it.
    for (auto& item : items) item.visible = !is_put_away(item.id);
    if (animation_instances) {
        animation_evaluation_ms = static_cast<double>(evaluation_ns) / 1e6;
        animation_extraction_ms = static_cast<double>(frame.nsecsElapsed() - evaluation_ns) / 1e6;
    }
}
std::map<ObjectId, render::Color> ViewportScene::mesh_bone_colors(ObjectId attachment, std::span<const ObjectId> bound) const {
    std::map<ObjectId, render::Color> colors;
    for (const auto& [id, rig] : rigs_) {
        if (!std::ranges::contains(rig.pose->meshes(), attachment, &EvaluatedMesh::id)) continue;
        for (const auto& bone : rig.definition->bones())
            if (std::ranges::contains(bound, bone.id)) colors.emplace(bone.id, bone_color(colors.size()));
        break;
    }
    return colors;
}
render::Color ViewportScene::weight_color(float amount) noexcept {
    static const std::array stops{linear_color(0x1a1430), linear_color(0x5a2150), linear_color(0xa83e45),
                                  linear_color(0xf08a2c), linear_color(0xffe08a)};
    const auto at = std::clamp(amount, 0.0f, 1.0f) * static_cast<float>(stops.size() - 1);
    const auto low = std::min(static_cast<std::size_t>(at), stops.size() - 2);
    const auto part = at - static_cast<float>(low);
    render::Color result{0, 0, 0, 1};
    for (std::size_t i = 0; i < 3; ++i) result[i] = stops[low][i] + (stops[low + 1][i] - stops[low][i]) * part;
    return result;
}
render::Color ViewportScene::bone_color(std::size_t place) noexcept {
    // The first bone is often the trunk and mixes with most others, so those mixtures must not turn grey.
    // Orange, cyan and the pink of targets are left out. They mark the selected bone, the selected image and the targets.
    static const std::array colors{
        linear_color(0x4c7df0), linear_color(0xb8324a), linear_color(0x8cc63f), linear_color(0x2b3c94),
        linear_color(0xb4cef7), linear_color(0xe05a6a), linear_color(0x8e1f3d), linear_color(0xcdbb96),
        linear_color(0xf0d44a), linear_color(0xd94fd0), linear_color(0xdda3ec), linear_color(0x7a2fa8)};
    return colors[place % colors.size()];
}
void ViewportScene::show_weight_colors(std::optional<WeightColors> colors) {
    if (colors == weight_colors_) return;
    weight_colors_ = std::move(colors);
    if (dirty_)
        prepare();
    else
        evaluate_rigs();
}
void ViewportScene::preview_weights(ObjectId requested, Revision topology, ObjectId bone, BrushWeights weights,
                                    std::optional<WeightPreviewScope> scope) {
    weight_preview_ = WeightPreview{requested, topology, bone, std::move(weights), scope};
    if (dirty_)
        prepare();
    else
        evaluate_rigs();
}
void ViewportScene::preview_warp_points(std::map<ObjectId, Vector2> points, RigPose::WarpCellPreview cells) {
    if (points == warp_preview_ && cells == warp_cell_preview_)
        return;
    warp_preview_ = std::move(points);
    warp_cell_preview_ = std::move(cells);
    if (dirty_)
        prepare();
    else
        evaluate_rigs();
}
void ViewportScene::preview_mesh_rest(ObjectId mesh_id, RigPose::RestPositions positions, std::vector<std::uint32_t> indices,
                                      RigPose::RestPositions uvs) {
    if (mesh_id == rest_preview_mesh_ && positions == rest_preview_positions_ && indices == rest_preview_indices_ &&
        uvs == rest_preview_uvs_)
        return;
    rest_preview_indices_ = std::move(indices);
    rest_preview_uvs_ = std::move(uvs);
    rest_preview_mesh_ = mesh_id;
    rest_preview_positions_ = std::move(positions);
    if (dirty_)
        prepare();
    else
        evaluate_rigs();
}
void ViewportScene::preview_inspector_values(std::span<const AnimationPreviewValue> values, InspectorPreview setup) {
    inspector_setup_preview_ = std::move(setup);
    inspector_preview_.assign(values.begin(), values.end());
    prepare();
    evaluate_rigs();
}
void ViewportScene::preview_ffd_points(std::map<ObjectId, Vector2> points, ObjectId owner, RigPose::RestPositions vertices) {
    if (points == ffd_preview_ && owner == ffd_preview_mesh_ && vertices == ffd_vertex_preview_)
        return;
    ffd_preview_ = std::move(points);
    ffd_preview_mesh_ = owner;
    ffd_vertex_preview_ = std::move(vertices);
    if (dirty_)
        prepare();
    else
        evaluate_rigs();
}
void ViewportScene::clear_weight_preview() {
    if (!weight_preview_)
        return;
    weight_preview_.reset();
    previewed_weight_vertices_ = 0;
    if (!dirty_)
        evaluate_rigs();
}
bool ViewportScene::mesh_uniform_reflection(ObjectId requested) const {
    for (const auto& [id, rig] : rigs_) {
        static_cast<void>(id);
        const auto meshes = rig.pose->meshes();
        const auto attachment = std::ranges::find(meshes, requested, &EvaluatedMesh::id);
        if (attachment != meshes.end())
            return rig.pose->mesh_uniform_reflection(*attachment);
    }
    return false;
}
ProjectResult<std::vector<MeshStageResult>> ViewportScene::inspect_mesh_stages(ObjectId requested) const {
    for (const auto& [id, rig] : rigs_) {
        static_cast<void>(id);
        for (const auto& attachment : rig.pose->meshes())
            if (attachment.id == requested || attachment.definition->id() == requested)
                return rig.pose->inspect_mesh_stages(attachment.id);
    }
    return std::unexpected(ProjectError{ProjectErrorCode::invalid_reference, "Select a visible mesh or attachment"});
}
ProjectResult<MeshStageResult> ViewportScene::inspect_viewport_stage(
    ObjectId id, std::uint64_t operation, std::optional<DeformerKind> implicit_kind) const {
    const auto item = std::ranges::find(items, id, &render::Item::id);
    if (item != items.end() && item->visible && item->mesh_attachment) {
        for (const auto& [owner, rig] : rigs_) {
            static_cast<void>(owner);
            const auto meshes = rig.pose->meshes();
            const auto attachment = std::ranges::find(meshes, id, &EvaluatedMesh::id);
            if (attachment == meshes.end()) continue;
            auto stages = rig.pose->inspect_mesh_stages(id);
            if (!stages) return std::unexpected(stages.error());
            const auto stage = std::ranges::find_if(*stages, [&](const MeshStageResult& candidate) {
                return candidate.operation == operation && (!implicit_kind || candidate.kind == *implicit_kind);
            });
            if (stage == stages->end()) break;
            // Before skinning, display the actual intermediate output in the
            // attachment's bind placement. Posed output already includes skinning.
            const auto transform = stage->posed_space ? item->transform :
                item->transform * attachment->definition->mesh_to_bind() * attachment->attachment_local;
            for (auto& position : stage->positions)
                position = transform.local_to_world(position);
            return std::move(*stage);
        }
    }
    return std::unexpected(ProjectError{ProjectErrorCode::invalid_reference,
        "The selected stage has no visible result for this attachment"});
}
void ViewportScene::pose_mode(bool value) {
    finish(false);
    finish_target(false);
    pose_mode_ = value;
    if (!value)
        reset_pose();
    forget_test_steps();
}
void ViewportScene::add_test_step(TestPose before) {
    constexpr std::size_t kept_steps = 100;
    before.project_edits = project_->history_usage().position;
    test_undo_.push_back(std::move(before));
    if (test_undo_.size() > kept_steps) test_undo_.erase(test_undo_.begin());
    test_redo_.clear();
}
void ViewportScene::forget_test_steps() {
    test_undo_.clear();
    test_redo_.clear();
}
bool ViewportScene::can_step_test_pose(bool redo) const {
    const auto& steps = redo ? test_redo_ : test_undo_;
    if (!pose_mode_ || animation_ || steps.empty() || (redo && project_->revision() != test_redo_revision_)) return false;
    // Project edits made after the pose change are undone before it and redone after it.
    const auto edits = project_->history_usage().position;
    return redo ? edits >= steps.back().project_edits : edits <= steps.back().project_edits;
}
bool ViewportScene::step_test_pose(bool redo) {
    if (!can_step_test_pose(redo)) return false;
    finish(false);
    finish_target(false);
    prepare();
    auto& from = redo ? test_redo_ : test_undo_;
    auto& to = redo ? test_undo_ : test_redo_;
    auto step = std::move(from.back());
    from.pop_back();
    for (auto& [owner, rig] : rigs_) {
        static_cast<void>(owner);
        for (const auto& [bone, local] : tested_bones_) rig.pose->clear_override(bone);
        for (const auto& [target, place] : target_positions_) rig.pose->clear_target(target);
        for (const auto& [bone, local] : step.bones) static_cast<void>(rig.pose->override_bone(bone, local));
        for (const auto& [target, place] : step.targets) static_cast<void>(rig.pose->override_target(target, place));
    }
    to.push_back({std::exchange(tested_bones_, std::move(step.bones)),
                  std::exchange(target_positions_, std::move(step.targets)), step.project_edits});
    test_redo_revision_ = project_->revision();
    evaluate_rigs();
    return true;
}
void ViewportScene::reset_pose() {
    if (pose_mode_ && !(tested_bones_.empty() && target_positions_.empty()))
        add_test_step({tested_bones_, target_positions_});
    target_positions_.clear();
    tested_bones_.clear();
    for (auto& [id, rig] : rigs_) {
        static_cast<void>(id);
        rig.pose->reset();
        static_cast<void>(rig.pose->select_skin(active_skin(id)));
    }
    evaluate_rigs();
}
void ViewportScene::commit_pose() {
    if (animation_) {
        message_ = QStringLiteral("Switch to Setup before editing setup transforms.");
        return;
    }
    if (character_) {
        message_ = QStringLiteral("Use Character Bone Override to edit linked setup.");
        return;
    }
    std::vector<ProjectCommand> edits;
    const auto revision = project_->revision();
    for (const auto& [id, rig] : rigs_) {
        static_cast<void>(id);
        if (rig.definition->revision() != revision) {
            message_ = QStringLiteral("stale_revision: Pose needs refreshing");
            return;
        }
        for (const auto& bone : rig.definition->bones()) {
            if (const auto value = rig.pose->bone_override(bone.id))
                edits.push_back(UpdateTransform{bone.id, *value});
        }
    }
    if (edits.empty())
        return;
    const auto result = project_->execute(edits, {project_->id(), revision});
    if (!result)
        message_ = QString::fromStdString(result.error().detail);
    else {
        reset_pose();
        forget_test_steps();
    }
}
void ViewportScene::benchmark_pose() {
    for (auto& [id, rig] : rigs_) {
        static_cast<void>(id);
        for (const auto& entry : rig.definition->constraints()) {
            const auto& c = std::get<ConstraintDefinition>(entry.rig);
            if (c.kind == ConstraintKind::transform || c.kind == ConstraintKind::physics || c.target)
                continue;
            phase_ += 0.18;
            const auto p = c.position + Vector2{8 * std::sin(phase_), 12 * std::cos(phase_)};
            target_positions_.insert_or_assign(entry.id, p);
            static_cast<void>(rig.pose->override_target(entry.id, p));
            evaluate_rigs();
            return;
        }
    }
}
ObjectId ViewportScene::active_skin(ObjectId owner) const {
    if (const auto found = preview_skins_.find(owner); found != preview_skins_.end()) return found->second;
    return owner == character_ && active_configuration_ ? active_configuration_->skin : ObjectId{};
}
void ViewportScene::skin(ObjectId id, ObjectId owner) {
    prepare();
    for (auto& [key, rig] : rigs_) {
        if (owner && key != owner) continue;
        if (!rig.pose->select_skin(id)) continue;
        rig.ghost.reset();
        motion_clip_.reset();
        if (key == character_ || id) preview_skins_[key] = id;
        else preview_skins_.erase(key);
    }
    evaluate_rigs();
}
std::vector<ObjectRecord> ViewportScene::preview_rig_records(ObjectId character) const {
    if (!character || character != character_ || !active_configuration_) return {};
    const auto* source = inspector_source_ ? inspector_source_.get() : project_.get();
    std::vector<ObjectRecord> result;
    auto pending = source->ordered_children(active_configuration_->skeleton);
    for (std::size_t i = 0; i < pending.size(); ++i) {
        const auto record = source->object(pending[i]);
        if (!record) continue;
        result.push_back(*record);
        const auto children = source->ordered_children(record->id);
        pending.insert(pending.end(), children.begin(), children.end());
    }
    return result;
}
ObjectId ViewportScene::rig_of(ObjectId id) const {
    if (const auto owner = owners_.find(id); owner != owners_.end()) return owner->second;
    auto record = project_->object(id);
    while (record && !std::holds_alternative<SkeletonDefinition>(record->rig))
        record = record->parent ? project_->object(record->parent) : std::nullopt;
    return record ? record->id : ObjectId{};
}
ObjectId ViewportScene::bone_of(ObjectId id) const {
    const auto read = [&](ObjectId object) {
        const auto record = project_->object(object);
        return record ? record : pinned_source_record(object);
    };
    auto record = read(id);
    while (record && !std::holds_alternative<BoneDefinition>(record->rig))
        record = record->parent ? read(record->parent) : std::nullopt;
    return record ? record->id : ObjectId{};
}
ObjectId ViewportScene::rotation_driver(ObjectId bone) const {
    const auto rig = owners_.find(bone);
    if (rig == owners_.end()) return {};
    for (const auto id : project_->children(rig->second)) {
        const auto record = project_->object(id);
        const auto* constraint = record ? std::get_if<ConstraintDefinition>(&record->rig) : nullptr;
        if (!constraint || !constraint->enabled || constraint->mix < 1) continue;
        if ((constraint->kind == ConstraintKind::aim && constraint->bone == bone) ||
            (constraint->kind == ConstraintKind::two_bone && (constraint->bone == bone || constraint->child == bone)))
            return id;
    }
    return {};
}
std::optional<Transform2D> ViewportScene::bone_world(ObjectId id) const {
    const auto owner = owners_.find(id);
    if (owner == owners_.end()) return {};
    const auto& rig = rigs_.at(owner->second);
    const auto compiled_bones = rig.definition->bones();
    const auto bone = std::ranges::find(compiled_bones, id, &CompiledRig::Bone::id);
    if (bone == compiled_bones.end()) return {};
    return rig.pose->world()[static_cast<std::size_t>(bone - compiled_bones.begin())];
}
ObjectId ViewportScene::rotation_target(ObjectId bone) const {
    const auto turn = target_turn(bone);
    return turn ? turn->constraint : ObjectId{};
}
std::optional<ViewportScene::TargetTurn> ViewportScene::target_turn(ObjectId bone) const {
    if (aside_ || (keep_children_ && !animation_ && !pose_mode_) || (animation_ ? clip_preview_ || !animation_target : bool(character_))) return {};
    const auto owner = owners_.find(bone);
    if (owner == owners_.end()) return {};
    const auto& rig = rigs_.at(owner->second);
    if (animation_ && rig.definition->skeleton() != animation_->clip().rig) return {};
    const auto constraints = rig.definition->constraints();
    const auto writes = [](const ConstraintDefinition& c, ObjectId id) {
        return id && (c.bone == id || c.child == id || std::ranges::find(c.path_bones, id) != c.path_bones.end());
    };
    std::optional<std::size_t> driver;
    for (std::size_t i = 0; i < constraints.size(); ++i) {
        const auto c = rig.pose->constraint_settings(i);
        if (!c.enabled || c.mix <= 0 || !writes(c, bone)) continue;
        if (driver) return {};
        driver = i;
    }
    if (!driver) return {};
    const auto c = rig.pose->constraint_settings(*driver);
    const auto id = constraints[*driver].id;
    if ((c.kind != ConstraintKind::aim && c.kind != ConstraintKind::two_bone) || c.target || c.mix < 1 ||
        c.softness > 0 || c.stretch || c.compress || !project_->object(id)) return {};
    // Another constraint on the other bone of the chain would not follow the target.
    for (std::size_t i = 0; i < constraints.size(); ++i) {
        const auto other = rig.pose->constraint_settings(i);
        if (i != *driver && other.enabled && other.mix > 0 && (writes(other, c.bone) || writes(other, c.child))) return {};
    }
    const auto overlay = std::ranges::find(targets, id, &TargetOverlay::id);
    if (overlay == targets.end() || !overlay->diagnostic.isEmpty()) return {};
    const auto first = prepare_drag(c.bone, {}, 'g', false, true);
    const auto inverse = first ? first->parent.inverse() : std::nullopt;
    if (!inverse) return {};
    const auto compiled_bones = rig.definition->bones();
    const auto index = [&](ObjectId target) {
        return static_cast<std::size_t>(std::ranges::find(compiled_bones, target, &CompiledRig::Bone::id) - compiled_bones.begin());
    };
    const auto world = rig.pose->world();
    const auto origin = inverse->local_to_world(world[index(c.bone)].translation);
    TargetTurn turn{id, first->parent, origin, inverse->local_to_world(overlay->position)};
    if (bone == c.child) {
        const auto child = index(c.child);
        turn.pivot = inverse->local_to_world(world[child].translation);
        turn.target = inverse->local_to_world(world[child].local_to_world({rig.pose->bone_length(child), 0}));
        const auto link = turn.pivot - origin, end = turn.target - turn.pivot;
        turn.toward_bend = -c.bend;
        turn.joint = turn.toward_bend * std::atan2(link.x * end.y - link.y * end.x, link.x * end.x + link.y * end.y);
        if (*turn.joint < -1e-3) return {};
    }
    const auto arm = turn.target - turn.pivot;
    return std::hypot(arm.x, arm.y) > 1e-6 ? std::optional{turn} : std::nullopt;
}
void ViewportScene::preview_target_turn(Vector2 from, Vector2 to) {
    auto& turn = *target_turn_;
    const auto inverse = turn.frame.inverse();
    if (!inverse) return;
    const auto a = inverse->local_to_world(from) - turn.pivot, b = inverse->local_to_world(to) - turn.pivot;
    if (std::hypot(a.x, a.y) < 1e-6 || std::hypot(b.x, b.y) < 1e-6) return;
    // Follow the pointer over more than half a turn, so that a joint at its limit does not jump to the other one.
    const auto angle = std::atan2(b.y, b.x) - std::atan2(a.y, a.x);
    turn.turned += std::remainder(angle - turn.turned, 2 * std::numbers::pi);
    auto applied = turn.turned;
    if (turn.joint) {
        // The IK keeps its bend side, so the joint stops when it is straight and just before it folds flat.
        const auto joint = std::clamp(*turn.joint + turn.toward_bend * applied, 0.0, std::numbers::pi - 1e-3);
        applied = turn.toward_bend * (joint - *turn.joint);
    }
    drag_angle_ = applied;
    if (std::abs(applied) < 1e-9) return preview_target(target_drag_->before);
    const auto rotated = Transform2D::from_components({}, applied).linear * (turn.target - turn.pivot);
    preview_target(turn.frame.local_to_world(turn.pivot + rotated));
}
ObjectId ViewportScene::pick_bone(Vector2 position, double tolerance, ObjectId preferred,
                                  std::span<const ObjectId> only) const {
    ObjectId selected{};
    bool animated = false;
    // Bones of the preferred rig win when both are about equally close.
    const auto slack = tolerance / 4;
    auto best = tolerance;
    for (const auto& bone : bones) {
        if (!only.empty() && !std::ranges::contains(only, bone.id)) continue;
        const auto direction = bone.tip - bone.origin, p = position - bone.origin;
        const auto square = direction.x * direction.x + direction.y * direction.y;
        const auto t =
            square > 0 ? std::clamp((direction.x * p.x + direction.y * p.y) / square, 0.0, 1.0) : 0.0;
        const auto delta = p - direction * t;
        auto distance = std::hypot(delta.x, delta.y);
        if (distance >= tolerance) continue;
        if (preferred && rig_of(bone.id) == preferred) distance -= slack;
        // The active clip can only animate its own rig, so that rig comes first.
        if (animated && !bone.in_active_clip) continue;
        const bool first = animation_ && bone.in_active_clip && !animated;
        if (!first && distance >= best) continue;
        animated |= first;
        selected = bone.id;
        best = distance;
    }
    return selected;
}
bool ViewportScene::shows_at(const render::Item& item, Vector2 position) const {
    const auto found = images.find(item.texture);
    if (found == images.end() || !found->second) return render::covers(item, position);
    const auto& texture = *found->second;
    return render::covers(item, position, texture.rgba, texture.width, texture.height);
}
std::vector<const render::Item*> ViewportScene::images_at(Vector2 position, ObjectId preferred, double reach,
                                                         bool front_only, bool every_rig) const {
    const auto loose = [&](const render::Item* item) { return std::ranges::contains(loose_items_, item->id, &render::Item::id); };
    auto rig = animation_ ? animation_->clip().rig : preferred;
    std::vector<const render::Item*> found, around;
    // Dense meshes far away are left out by their box. The others are kept for the places beside.
    const auto beside = [&](const render::Item& item) {
        const auto box = render::bounds(item);
        return !box.empty() && position.x >= box.minimum.x - reach && position.x <= box.maximum.x + reach &&
            position.y >= box.minimum.y - reach && position.y <= box.maximum.y + reach;
    };
    // True when this image is the one in front, whatever lies behind it.
    const auto take = [&](const render::Item* item, Vector2 at) {
        if (std::ranges::contains(found, item->id, &render::Item::id) || !shows_at(*item, at)) return false;
        found.push_back(item);
        return front_only && (!rig || (found.size() == 1 && loose(item)) || rig_of(item->id) == rig);
    };
    for (const auto& item : std::views::reverse(items)) {
        if (!beside(item)) continue;
        around.push_back(&item);
        if (take(&item, position)) break;
    }
    for (int i = 0; i < 8 && reach > 0 && found.empty(); ++i) {
        const auto angle = i * std::numbers::pi / 4;
        const auto at = position + Vector2{std::cos(angle), std::sin(angle)} * reach;
        for (const auto* item : around)
            if (take(item, at)) break;
    }
    if (found.empty() || every_rig) return found;
    if (!rig || std::ranges::none_of(found, [&](const auto* item) { return !loose(item) && rig_of(item->id) == rig; })) {
        const auto front = std::ranges::find_if_not(found, loose);
        rig = front == found.end() ? ObjectId{} : rig_of((*front)->id);
    }
    std::erase_if(found, [&](const auto* item) { return !loose(item) && rig_of(item->id) != rig; });
    if (front_only && found.size() > 1) found.resize(1);
    return found;
}
bool ViewportScene::target_movable(ObjectId id) const {
    if (aside_ || target_drag_ || (animation_ ? clip_preview_ || !animation_target : character_ && !pose_mode_)) return false;
    const auto owner = owners_.find(id);
    if (owner == owners_.end() || !std::ranges::contains(targets, id, &TargetOverlay::id)) return false;
    if (animation_ && rigs_.at(owner->second).definition->skeleton() != animation_->clip().rig) return false;
    const auto record = project_->object(id);
    const auto* constraint = record ? std::get_if<ConstraintDefinition>(&record->rig) : nullptr;
    return constraint && constraint->kind != ConstraintKind::transform && (!constraint->target || pose_mode_);
}
ObjectId ViewportScene::pick_target(Vector2 position, double tolerance) const {
    for (const auto& target : targets) {
        const auto p = target.position - position;
        if (std::hypot(p.x, p.y) <= tolerance && target_movable(target.id)) return target.id;
    }
    return {};
}
void ViewportScene::begin_target(ObjectId id) {
    const auto target = std::ranges::find(targets, id, &TargetOverlay::id);
    if (target == targets.end())
        return;
    const auto at = target_positions_.find(id);
    target_drag_ = TargetDrag{id, target->position, target->position, project_->revision(),
                              at == target_positions_.end() ? std::nullopt : std::optional{at->second}};
}

void ViewportScene::preview_target(Vector2 position) {
    if (!target_drag_)
        return;
    target_drag_->current = position;
    target_positions_.insert_or_assign(target_drag_->id, position);
    static_cast<void>(
        rigs_.at(owners_.at(target_drag_->id)).pose->override_target(target_drag_->id, position));
    evaluate_rigs();
}
void ViewportScene::finish_target(bool commit) {
    if (!target_drag_)
        return;
    const auto drag = *target_drag_;
    if (target_turn_) {
        target_turn_.reset();
        drags_.clear();
    }
    if (animation_) {
        target_drag_.reset();
        target_positions_.erase(drag.id);
        rigs_.at(owners_.at(drag.id)).pose->clear_target(drag.id);
        evaluate_rigs();
        if (commit && drag.current != drag.before && project_->revision() == drag.revision)
            animation_target(drag.id, drag.current);
        return;
    }
    if (commit && !pose_mode_ && drag.current != drag.before) {
        if (const auto record = project_->object(drag.id)) {
            auto definition = std::get<ConstraintDefinition>(record->rig);
            definition.position = drag.current;
            const auto result =
                project_->execute(UpdateRig{drag.id, definition}, {project_->id(), drag.revision});
            if (!result)
                message_ = QString::fromStdString(result.error().detail);
        }
    }
    if (commit && pose_mode_ && drag.current != drag.before) {
        TestPose before{tested_bones_, target_positions_};
        if (drag.previous) before.targets.insert_or_assign(drag.id, *drag.previous);
        else before.targets.erase(drag.id);
        add_test_step(std::move(before));
    }
    if (!commit && pose_mode_) {
        if (drag.previous)
            preview_target(*drag.previous);
        else {
            target_positions_.erase(drag.id);
            rigs_.at(owners_.at(drag.id)).pose->clear_target(drag.id);
            evaluate_rigs();
        }
    }
    if (!pose_mode_) {
        target_positions_.erase(drag.id);
        dirty_ = true;
    }
    target_drag_.reset();
}
void ViewportScene::prepare() {
    if (assets_dirty_) {
        read_assets();
        assets_dirty_ = false;
    }
    if (dirty_) {
        extract();
        dirty_ = false;
    } else if (!changes_.empty()) {
        std::set<ObjectId> affected;
        while (!changes_.empty()) {
            const auto id = changes_.back();
            changes_.pop_back();
            if (!affected.insert(id).second)
                continue;
            const auto children = project_->children(id);
            changes_.insert(changes_.end(), children.begin(), children.end());
        }
        for (auto& item : items)
            if (affected.contains(item.id)) {
                if (const auto world = project_->world_transform(item.id))
                    item.transform = *world;
            }
    }
    changes_.clear();
}
void ViewportScene::animate() {
    if (mesh.vertices.empty())
        return;
    phase_ += 0.19;
    mesh.vertices.back().x = static_cast<float>(19 * std::sin(phase_));
    mesh.vertices.back().y = static_cast<float>(28 * std::cos(phase_));
    mesh.vertices.back().u = static_cast<float>(0.5 + 0.29 * std::sin(phase_));
    mesh.vertices[4].y = static_cast<float>(89 + 11 * std::sin(phase_));
}
std::optional<ViewportScene::Drag> ViewportScene::prepare_drag(ObjectId id, Vector2 world, char mode, bool world_axes,
                                                             bool read_only) const {
    if (aside_ && !read_only) return std::nullopt;
    if ((!animation_ && character_ && !pose_mode_) || (animation_ && ((clip_preview_ && !read_only) || !animation_edit)))
        return std::nullopt;
    const auto record = project_->object(id);
    const auto owner = owners_.find(id);
    const auto* rig = owner == owners_.end() ? nullptr : &rigs_.at(owner->second);
    auto parent = Transform2D{};
    auto before = Transform2D{};
    std::optional<Transform2D> previous;
    if (rig) {
        const auto compiled_bones = rig->definition->bones();
        const auto bone = std::ranges::find(compiled_bones, id, &CompiledRig::Bone::id);
        if (bone == compiled_bones.end() || (animation_ && rig->definition->skeleton() != animation_->clip().rig))
            return std::nullopt;
        const auto index = static_cast<std::size_t>(bone - compiled_bones.begin());
        parent = inherited_transform(bone->parent ? rig->pose->world()[*bone->parent] : rig->definition->origin(),
                                     bone->definition.inheritance);
        previous = rig->pose->bone_override(id);
        before = pose_mode_ || animation_ ? rig->pose->authored_local(index) : bone->setup;
    } else {
        if (!record || animation_ || pose_mode_ ||
            (record->rig.index() != 0 && !std::holds_alternative<RegionDefinition>(record->rig) &&
             !std::holds_alternative<MeshAttachmentDefinition>(record->rig) &&
             !std::holds_alternative<ReferenceImageDefinition>(record->rig)))
            return std::nullopt;
        const auto slot = record->parent ? project_->object(record->parent) : std::nullopt;
        // An attachment is drawn on the posed bone, which a constraint can move away from its setup.
        const auto posed = slot && std::holds_alternative<SlotDefinition>(slot->rig) ? bone_world(slot->parent) : std::nullopt;
        if (posed) {
            parent = *posed;
        } else if (record->parent) {
            const auto transform = project_->world_transform(record->parent);
            if (!transform) return std::nullopt;
            parent = *transform;
        }
        before = record->local;
    }
    if (!parent.inverse()) return std::nullopt;
    return Drag{id, project_->revision(), before, before, parent, world, mode, world_axes, previous};
}
void ViewportScene::begin(ObjectId id, Vector2 world, char mode, bool world_axes) {
    begin_transform(std::span{&id, 1}, id, world, mode, world_axes);
}
bool ViewportScene::transform_root(ObjectId id, std::span<const ObjectId> selection) const {
    const auto parent_id = [&](ObjectId id) {
        if (const auto found = owners_.find(id); found != owners_.end()) {
            const auto compiled_bones = rigs_.at(found->second).definition->bones();
            const auto node = std::ranges::find(compiled_bones, id, &CompiledRig::Bone::id);
            if (node != compiled_bones.end()) return node->parent ? compiled_bones[*node->parent].id : ObjectId{};
        }
        const auto record = project_->object(id);
        return record ? record->parent : ObjectId{};
    };
    for (auto ancestor = parent_id(id); ancestor; ancestor = parent_id(ancestor))
        if (std::ranges::find(selection, ancestor) != selection.end()) return false;
    return true;
}
std::optional<Vector2> ViewportScene::transform_pivot(std::span<const ObjectId> selection) const {
    Vector2 pivot{};
    std::size_t count = 0;
    for (const auto id : selection) {
        const auto frame = transform_gizmo(id);
        if (!frame) return std::nullopt;
        if (transform_root(id, selection)) {
            pivot = pivot + frame->translation;
            ++count;
        }
    }
    if (!count) return std::nullopt;
    return pivot * (1.0 / static_cast<double>(count));
}
void ViewportScene::begin_transform(std::span<const ObjectId> selection, ObjectId primary, Vector2 world,
                                    char mode, bool world_axes, TransformAxis axis, bool interactive, double reach) {
    if (!drags_.empty()) finish(false);
    // A pointer or an arrow key must not move what nobody sees. Number fields still can.
    if (std::ranges::any_of(selection, [this](ObjectId id) { return is_put_away(id); })) return;
    const auto first = prepare_drag(primary, world, mode, world_axes);
    if (!first) return;
    for (const auto id : selection) {
        const auto entry = prepare_drag(id, world, mode, world_axes);
        if (!entry) {
            drags_.clear();
            return;
        }
        if (transform_root(id, selection)) drags_.push_back(*entry);
    }
    if (drags_.empty()) return;
    drag_axis_ = axis;
    drag_reach_ = reach;
    drag_angle_ = 0;
    drag_factors_ = {1, 1};
    drag_basis_ = world_axes ? Matrix2{} : (first->parent * first->before).linear;
    drag_pivot_ = {};
    for (const auto& entry : drags_)
        drag_pivot_ = drag_pivot_ + entry.parent.local_to_world(entry.before.translation);
    drag_pivot_ = drag_pivot_ * (1.0 / static_cast<double>(drags_.size()));
    adjusting_animation_ = interactive && animation_ && animation_adjust &&
        (mode == 'g' || mode == 'r' || mode == 's') && animation_adjust(AdjustPhase::begin, mode, {});
    if (mode == 'r' && drags_.size() == 1 && !adjusting_animation_)
        if (auto turn = target_turn(drags_.front().id)) {
            begin_target(turn->constraint);
            target_turn_ = std::move(turn);
        }
}
std::optional<Transform2D> ViewportScene::transform_parent(ObjectId id, std::span<const ObjectId> selection) const {
    // Undo can remove a rig before the next frame rebuilds this scene. The next frame then reports the position.
    const auto missing = [&](ObjectId object) {
        const auto owner = owners_.find(object);
        return owner != owners_.end() && !rigs_.contains(owner->second);
    };
    if (missing(id) || std::ranges::any_of(selection, missing)) return std::nullopt;
    const auto entry = prepare_drag(id, {}, 'g', true, true);
    return entry && transform_root(id, selection) ? std::optional{entry->parent} : std::nullopt;
}
std::optional<Transform2D> ViewportScene::transform_gizmo(ObjectId id) const {
    if (is_put_away(id)) return std::nullopt;
    if (const auto entry = prepare_drag(id, {}, 'g', true))
        return entry->parent * entry->before;
    return std::nullopt;
}
std::optional<Vector2> ViewportScene::active_transform_pivot() const {
    if (drags_.empty()) return std::nullopt;
    if (drags_.front().mode != 'g') return drag_pivot_;
    // The arrows travel with what they move.
    Vector2 pivot{};
    for (const auto& entry : drags_) pivot = pivot + entry.parent.local_to_world(entry.staged.translation);
    return pivot * (1.0 / static_cast<double>(drags_.size()));
}
std::optional<ObjectRecord> ViewportScene::external_inspector_record(ObjectId id) const {
    return pose_mode_ ? pinned_source_record(id) : std::nullopt;
}
const Project* ViewportScene::pinned_source() const {
    if (!inspector_source_ || inspector_source_character_ != character_ ||
        !active_configuration_ || !active_configuration_->external) return nullptr;
    const auto owner = project_->object(character_);
    const auto* link = owner ? std::get_if<CharacterDefinition>(&owner->rig) : nullptr;
    if (!link || link->external != active_configuration_->external ||
        link->skeleton != active_configuration_->skeleton) return nullptr;
    return inspector_source_.get();
}
std::optional<ObjectRecord> ViewportScene::pinned_source_record(ObjectId id) const {
    const auto* source = pinned_source();
    if (!source) return {};
    const auto record = source->object(id);
    auto ancestor = record;
    while (ancestor && ancestor->parent)
        ancestor = source->object(ancestor->parent);
    return ancestor && ancestor->id == active_configuration_->skeleton ? record : std::nullopt;
}
std::optional<Transform2D> ViewportScene::authoring_transform(ObjectId id) const {
    if ((!animation_ && !pose_mode_) || !owners_.contains(id)) return std::nullopt;
    const auto edit = prepare_drag(id, {}, 'g', false, true);
    return edit ? std::optional{edit->before} : std::nullopt;
}
bool ViewportScene::begin_numeric_transform(std::span<const UpdateTransform> values) {
    if (values.empty() || !drags_.empty()) return false;
    for (const auto& value : values) {
        const auto edit = prepare_drag(value.id, {}, 'g', false);
        if (!edit) {
            drags_.clear();
            return false;
        }
        drags_.push_back(*edit);
    }
    numeric_transform_ = true;
    return preview_numeric_transform(values);
}
bool ViewportScene::preview_numeric_transform(std::span<const UpdateTransform> values) {
    if (!numeric_transform_ || values.size() != drags_.size() ||
        project_->revision() != drags_.front().revision)
        return false;
    for (std::size_t i = 0; i < values.size(); ++i)
        if (values[i].id != drags_[i].id) return false;
    for (std::size_t i = 0; i < values.size(); ++i)
        drags_[i].staged = values[i].local;
    evaluate_drag_preview();
    return true;
}
void ViewportScene::finish_numeric_transform(bool commit) {
    if (numeric_transform_) finish(commit);
}
bool ViewportScene::apply_authoring_transforms(std::span<const UpdateTransform> values) {
    if (!begin_numeric_transform(values)) return false;
    finish_numeric_transform(true);
    return true;
}
std::optional<Transform2D> ViewportScene::bone_creation_parent(ObjectId parent) const {
    if (animation_ || pose_mode_ || character_) return std::nullopt;
    if (const auto skeleton = rigs_.find(parent); skeleton != rigs_.end())
        return skeleton->second.definition->origin();
    const auto owner = owners_.find(parent);
    if (owner == owners_.end()) return std::nullopt;
    const auto ready = rigs_.find(owner->second);
    if (ready == rigs_.end()) return std::nullopt;
    const auto& rig = ready->second;
    const auto definitions = rig.definition->bones();
    const auto found = std::ranges::find(definitions, parent, &CompiledRig::Bone::id);
    if (found == definitions.end()) return std::nullopt;
    return rig.pose->world()[static_cast<std::size_t>(found - definitions.begin())];
}

bool ViewportScene::nudge(std::span<const ObjectId> selection, Vector2 offset) {
    if (selection.empty() || !drags_.empty()) return false;
    begin_transform(selection, selection.front(), {}, 'g', true);
    if (drags_.empty()) return false;
    preview(offset);
    finish(true);
    return true;
}
void ViewportScene::preview(Vector2 world) {
    if (drags_.empty() || project_->revision() != drags_.front().revision) return;
    auto& gesture = drags_.front();
    if (gesture.mode == 'r' && drag_reach_ > 0) {
        const auto from = gesture.start - drag_pivot_, to = world - drag_pivot_;
        if (std::hypot(from.x, from.y) < drag_reach_ / 5) {
            if (std::hypot(to.x, to.y) < drag_reach_ / 5) return;
            gesture.start = world;
        }
    }
    if (target_turn_) return preview_target_turn(gesture.start, world);
    auto offset = world - gesture.start;
    if (gesture.mode == 'g' && drag_axis_ != TransformAxis::free) {
        const auto direction = drag_basis_ * (drag_axis_ == TransformAxis::x ? Vector2{1, 0} : Vector2{0, 1});
        const auto length_squared = direction.x * direction.x + direction.y * direction.y;
        if (length_squared <= 1e-12) return;
        offset = direction * ((offset.x * direction.x + offset.y * direction.y) / length_squared);
    }
    Matrix2 world_linear;
    if (gesture.mode != 'g') {
        const auto inverse = drag_basis_.inverse();
        if (!inverse) return;
        const auto a = *inverse * (gesture.start - drag_pivot_);
        const auto b = *inverse * (world - drag_pivot_);
        const auto start = std::hypot(a.x, a.y);
        const auto reach = *inverse * Vector2{drag_reach_, 0};
        const auto length = gesture.mode == 'r' ? start : std::max(start, std::hypot(reach.x, reach.y));
        if (length < 1e-6) return;
        const auto angle = gesture.mode == 'r' ? std::atan2(b.y, b.x) - std::atan2(a.y, a.x) : 0;
        const auto scale = gesture.mode == 's' ? std::clamp(1 + (std::hypot(b.x, b.y) - start) / length, 0.025, 40.0) : 1.0;
        Matrix2 linear;
        if (gesture.mode == 'h') {
            if (drag_axis_ == TransformAxis::y)
                linear.m10 = std::clamp((b.y - a.y) / length, -8., 8.);
            else
                linear.m01 = std::clamp((b.x - a.x) / length, -8., 8.);
        } else {
            Vector2 factors{scale, scale};
            if (gesture.mode == 's' && drag_axis_ != TransformAxis::free) {
                auto& selected_factor = drag_axis_ == TransformAxis::x ? factors.x : factors.y;
                auto& other_factor = drag_axis_ == TransformAxis::x ? factors.y : factors.x;
                const auto start_axis = drag_axis_ == TransformAxis::x ? a.x : a.y;
                const auto end_axis = drag_axis_ == TransformAxis::x ? b.x : b.y;
                if (std::abs(start_axis) < 1e-6) return;
                const auto factor = end_axis / start_axis;
                selected_factor = std::copysign(std::clamp(std::abs(factor), 0.025, 40.0), factor);
                other_factor = 1;
            }
            linear = Transform2D::from_components({}, angle, factors).linear;
            drag_angle_ = std::remainder(angle, 2 * std::numbers::pi);
            drag_factors_ = factors;
        }
        world_linear = drag_basis_ * linear * *inverse;
    }
    for (auto& entry : drags_) {
        const auto inverse = entry.parent.inverse();
        if (!inverse) return;
        entry.staged = entry.before;
        if (gesture.mode == 'g')
            entry.staged.translation = entry.before.translation + inverse->linear * offset;
        else {
            const auto origin = entry.parent.local_to_world(entry.before.translation);
            entry.staged.translation = inverse->local_to_world(drag_pivot_ + world_linear * (origin - drag_pivot_));
            entry.staged.linear = inverse->linear * world_linear * entry.parent.linear * entry.before.linear;
        }
    }
    evaluate_drag_preview();
    if (adjusting_animation_)
        static_cast<void>(animation_adjust(AdjustPhase::preview, gesture.mode, animation_drag_edits()));
}
std::optional<ViewportScene::DragChange> ViewportScene::drag_change() const {
    if (drags_.empty()) {
        if (!target_drag_) return std::nullopt;
        return DragChange{'g', target_drag_->current - target_drag_->before};
    }
    const auto& entry = drags_.front();
    const auto offset = entry.staged.translation - entry.before.translation;
    auto angle = drag_angle_;
    if (entry.mode == 'h') {
        // The same number that the Inspector shows changes.
        const auto before = editable_linear_transform(entry.before.linear), after = editable_linear_transform(entry.staged.linear);
        if (!before || !after) return std::nullopt;
        angle = after->shear - before->shear;
    }
    auto turn = angle;
    const auto& frame = target_turn_ ? target_turn_->frame.linear : drag_basis_;
    if (const auto inverse = frame.inverse(); inverse && entry.mode == 'r') {
        const auto from = entry.start - drag_pivot_;
        const auto to = frame * (Transform2D::from_components({}, angle).linear * (*inverse * from));
        const auto whole = angle - std::remainder(angle, 2 * std::numbers::pi);
        turn = std::remainder(std::atan2(to.y, to.x) - std::atan2(from.y, from.x), 2 * std::numbers::pi) +
            (frame.m00 * frame.m11 - frame.m01 * frame.m10 < 0 ? -whole : whole);
    }
    return DragChange{entry.mode, entry.world_axes ? entry.parent.linear * offset : offset, angle, drag_factors_,
                      entry.start, drag_pivot_, turn};
}
std::vector<ViewportScene::BoneTransformEdit> ViewportScene::animation_drag_edits() const {
    std::vector<BoneTransformEdit> edits;
    for (const auto& entry : drags_) {
        if (entry.staged == entry.before) continue;
        const auto owner = owners_.find(entry.id);
        if (owner == owners_.end()) continue;
        const auto definitions = rigs_.at(owner->second).definition->bones();
        const auto bone = std::ranges::find(definitions, entry.id, &CompiledRig::Bone::id);
        if (bone != definitions.end()) edits.push_back({entry.id, bone->setup, entry.before, entry.staged});
    }
    return edits;
}
ProjectResult<std::vector<UpdateTransform>> ViewportScene::kept_children() {
    std::vector<UpdateTransform> edits;
    for (const auto& entry : drags_)
        if (entry.staged != entry.before) edits.push_back({entry.id, entry.staged});
    return kept_children(edits);
}
ProjectResult<std::vector<UpdateTransform>> ViewportScene::kept_children(std::span<const UpdateTransform> edits) {
    if (!keep_children_ || edits.empty() || animation_ || pose_mode_ || character_) return {};
    std::map<ObjectId, BoneFrames> frames;
    for (auto& [id, rig] : rigs_) {
        std::vector<std::pair<std::size_t, const UpdateTransform*>> changed;
        const auto compiled = rig.definition->bones();
        for (const auto& edit : edits)
            if (const auto bone = std::ranges::find(compiled, edit.id, &CompiledRig::Bone::id); bone != compiled.end())
                changed.emplace_back(static_cast<std::size_t>(bone - compiled.begin()), &edit);
        if (changed.empty()) continue;
        auto& pose = *rig.pose;
        // Compare the poses without the children that an earlier step of this gesture already holds.
        for (const auto& child : kept_children_) pose.clear_override(child.id);
        for (const auto& [index, edit] : changed) pose.clear_override(edit->id);
        pose.evaluate();
        for (const auto& [index, edit] : changed) frames[edit->id].before = pose.world()[index];
        for (const auto& [index, edit] : changed) static_cast<void>(pose.override_bone(edit->id, edit->local));
        pose.evaluate();
        for (const auto& [index, edit] : changed) frames[edit->id].after = pose.world()[index];
        for (const auto& [index, edit] : changed) pose.clear_override(edit->id);
        pose.evaluate();
    }
    return keep_children_in_place(*project_, edits, frames);
}
void ViewportScene::evaluate_drag_preview() {
    bool rig_changed = false;
    if (kept_images_.empty() && keep_children_)
        for (const auto& item : items) kept_images_.emplace(item.id, item.transform);
    if (auto kept = kept_children()) {
        for (const auto& child : kept_children_)
            if (const auto owner = owners_.find(child.id); owner != owners_.end())
                rigs_.at(owner->second).pose->clear_override(child.id);
        kept_children_ = std::move(*kept);
        for (const auto& child : kept_children_)
            if (const auto owner = owners_.find(child.id); owner != owners_.end())
                static_cast<void>(rigs_.at(owner->second).pose->override_bone(child.id, child.local));
    }
    for (const auto& entry : drags_) {
        if (const auto owner = owners_.find(entry.id); owner != owners_.end()) {
            static_cast<void>(rigs_.at(owner->second).pose->override_bone(entry.id, entry.staged));
            rig_changed = true;
        } else if (const auto record = project_->object(entry.id);
                   record && std::holds_alternative<MeshAttachmentDefinition>(record->rig)) {
            mesh_placements_.insert_or_assign(entry.id, entry.staged);
            rig_changed = true;
        }
    }
    if (rig_changed) evaluate_rigs();
    std::map<ObjectId, Transform2D> worlds, moves;
    std::vector<ObjectId> queue;
    for (const auto& entry : drags_)
        if (!owners_.contains(entry.id) && !mesh_placements_.contains(entry.id)) {
            worlds.emplace(entry.id, entry.parent * entry.staged);
            // Bones already place the points of a mesh, so a moved parent only adds its own movement.
            if (const auto inverse = (entry.parent * entry.before).inverse())
                moves.emplace(entry.id, entry.parent * entry.staged * *inverse);
            queue.push_back(entry.id);
        }
    for (std::size_t i = 0; i < queue.size(); ++i) {
        for (const auto child : project_->children(queue[i])) {
            worlds.emplace(child, worlds.at(queue[i]) * project_->object(child)->local);
            if (const auto move = moves.find(queue[i]); move != moves.end()) moves.emplace(child, Transform2D{move->second});
            queue.push_back(child);
        }
    }
    for (auto& item : items)
        if (item.mesh_attachment) {
            if (const auto move = moves.find(item.id); move != moves.end()) item.transform = move->second;
        } else if (const auto found = worlds.find(item.id); found != worlds.end())
            item.transform = found->second;
    for (const auto& child : kept_children_)
        if (const auto before = kept_images_.find(child.id); before != kept_images_.end() && !owners_.contains(child.id))
            for (auto& item : items)
                if (item.id == child.id) item.transform = before->second;
}
void ViewportScene::finish(bool commit) {
    numeric_transform_ = false;
    if (drags_.empty()) return;
    if (target_turn_) return finish_target(commit);
    const auto revision = drags_.front().revision;
    commit &= project_->revision() == revision;
    if (std::exchange(adjusting_animation_, false)) {
        const auto mode = drags_.front().mode;
        auto edits = animation_drag_edits();
        // Undo the temporary pose override before using the committed clip.
        finish(false);
        static_cast<void>(animation_adjust(commit ? AdjustPhase::commit : AdjustPhase::cancel, mode, edits));
        return;
    }
    if (animation_ && commit && animation_edit) {
        std::vector<BoneTransformEdit> edits;
        for (const auto& entry : drags_) {
            if (entry.staged == entry.before) continue;
            const auto owner = owners_.find(entry.id);
            if (owner == owners_.end()) continue;
            const auto compiled_bones = rigs_.at(owner->second).definition->bones();
            const auto bone = std::ranges::find(compiled_bones, entry.id, &CompiledRig::Bone::id);
            if (bone != compiled_bones.end()) {
                animation_edits_.insert_or_assign(entry.id, owner->second);
                edits.push_back({entry.id, bone->setup, entry.before, entry.staged});
            }
        }
        // The receiver may commit keys and refresh playback synchronously.
        auto completed = std::exchange(drags_, {});
        if (edits.empty() || animation_edit(edits)) return;
        drags_ = std::move(completed);
        commit = false;
    }
    if (!animation_ && commit && character_ && pose_mode_) {
        const auto record = project_->object(character_);
        if (record && std::holds_alternative<CharacterDefinition>(record->rig)) {
            auto link = std::get<CharacterDefinition>(record->rig);
            bool changed = false;
            for (const auto& entry : drags_) {
                if (entry.staged == entry.before) continue;
                auto& setup = link.bones[entry.id];
                setup.setup = entry.staged;
                setup.translation.reset();
                setup.rotation.reset();
                setup.scale.reset();
                changed = true;
            }
            if (changed) {
                const auto result = project_->execute(UpdateRig{character_, std::move(link)}, {project_->id(), revision});
                if (!result) message_ = QString::fromStdString(result.error().detail);
            }
        }
        // Restore the preview overrides. A successful command will re-extract the instance.
        commit = false;
    }
    bool rig_changed = !std::exchange(mesh_placements_, {}).empty();
    std::vector<ProjectCommand> commands;
    if (commit) {
        auto kept = kept_children();
        if (kept)
            for (auto& child : *kept) commands.emplace_back(std::move(child));
        else {
            message_ = QString::fromStdString(kept.error().detail);
            commit = false;
        }
    }
    for (const auto& child : std::exchange(kept_children_, {})) {
        if (const auto owner = owners_.find(child.id); owner != owners_.end())
            rigs_.at(owner->second).pose->clear_override(child.id);
        rig_changed = true;
        changes_.push_back(child.id);
    }
    kept_images_.clear();
    if (commit && pose_mode_ && !animation_ && std::ranges::any_of(drags_, [&](const auto& entry) {
            return entry.staged != entry.before && owners_.contains(entry.id);
        })) {
        add_test_step({tested_bones_, target_positions_});
        for (const auto& entry : drags_)
            if (entry.staged != entry.before && owners_.contains(entry.id))
                tested_bones_.insert_or_assign(entry.id, entry.staged);
    }
    for (const auto& entry : drags_) {
        if (const auto owner = owners_.find(entry.id); owner != owners_.end()) {
            auto& rig = rigs_.at(owner->second);
            auto& pose = *rig.pose;
            if (!commit || !pose_mode_) {
                if (entry.earlier_override)
                    static_cast<void>(pose.override_bone(entry.id, *entry.earlier_override));
                else
                    pose.clear_override(entry.id);
                rig_changed = true;
            }
            if (pose_mode_ || animation_) continue;
        }
        if (commit && entry.staged != entry.before)
            commands.emplace_back(UpdateTransform{entry.id, entry.staged});
        changes_.push_back(entry.id);
    }
    drags_.clear();
    if (rig_changed) evaluate_rigs();
    if (!commands.empty()) {
        const auto result = project_->execute(commands, {project_->id(), revision});
        if (!result) message_ = QString::fromStdString(result.error().detail);
    }
}
void ViewportScene::history(bool redo) {
    finish(false);
    const auto revision = project_->revision();
    const auto result = redo ? project_->redo() : project_->undo();
    if (test_redo_revision_ == revision) test_redo_revision_ = project_->revision();
    if (!result)
        message_ = QString::fromStdString(result.error().detail);
}
} // namespace foundation
