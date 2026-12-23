#include "project_internal.hpp"
#include "project_json.hpp"
#include "foundation/skeleton.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <random>
#include <system_error>

namespace foundation {
namespace project_json {

namespace {

// Validate structure through SAX. The DOM callback parser searches the parent
// array for discarded values after each object, even when all objects are kept.
class StrictJson final : public nlohmann::json_sax<Json> {
public:
    bool null() override { return true; }
    bool boolean(bool) override { return true; }
    bool number_integer(Json::number_integer_t) override { return true; }
    bool number_unsigned(Json::number_unsigned_t) override { return true; }
    bool number_float(Json::number_float_t, const Json::string_t&) override { return true; }
    bool string(Json::string_t&) override { return true; }
    bool binary(Json::binary_t&) override { return true; }

    bool start_object(std::size_t) override {
        descend();
        keys_.emplace_back();
        return true;
    }

    bool key(Json::string_t& value) override {
        if (!keys_.back().insert(value).second) throw BadInput{"Duplicate JSON member"};
        return true;
    }

    bool end_object() override {
        keys_.pop_back();
        --depth_;
        return true;
    }

    bool start_array(std::size_t) override {
        descend();
        return true;
    }

    bool end_array() override {
        --depth_;
        return true;
    }

    bool parse_error(std::size_t, const std::string&, const Json::exception& error) override {
        throw BadInput{error.what()};
    }

private:
    void descend() {
        if (++depth_ > 64) throw BadInput{"JSON nesting limit exceeded"};
    }

    std::vector<std::set<std::string>> keys_;
    std::size_t depth_ = 0;
};

} // namespace

Json parse(std::string_view text) {
    if (text.size() > ProjectFormat::max_bytes) throw BadInput{"JSON size limit exceeded"};
    StrictJson validator;
    if (!Json::sax_parse(text.begin(), text.end(), &validator)) throw BadInput{"Invalid JSON"};
    return Json::parse(text.begin(), text.end());
}

void fields(const Json& value, std::initializer_list<std::string_view> required,
            std::initializer_list<std::string_view> optional) {
    if (!value.is_object()) throw BadInput{"Expected a JSON object"};
    for (const auto key : required) {
        if (!value.contains(key)) throw BadInput{"Missing field: " + std::string(key)};
    }
    for (auto it = value.begin(); it != value.end(); ++it) {
        if (std::ranges::find(required, it.key()) == required.end() &&
            std::ranges::find(optional, it.key()) == optional.end()) {
            throw BadInput{"Unexpected field: " + it.key()};
        }
    }
}

std::uint64_t unsigned_number(const Json& value) {
    if (!value.is_number_unsigned()) throw BadInput{"Expected an unsigned integer"};
    return value.get<std::uint64_t>();
}

Properties properties(const Json& value) {
    if (!value.is_object()) throw BadInput{"Expected string key/value pairs"};
    return value.get<Properties>();
}

Transform2D transform(const Json& value) {
    if (!value.is_array() || value.size() != 6) throw BadInput{"Expected six affine components"};
    std::array<double, 6> components{};
    for (std::size_t index = 0; index < components.size(); ++index) {
        const auto& item = value.at(index);
        if (!item.is_number()) throw BadInput{"Expected a numeric affine component"};
        components[index] = item.get<double>();
    }
    const auto [a, b, c, d, x, y] = components;
    return {{a, b, c, d}, {x, y}};
}

Json transform(Transform2D value) {
    const auto [a, b, c, d] = value.linear;
    return Json::array({a, b, c, d, value.translation.x, value.translation.y});
}

} // namespace project_json

namespace {

using namespace project_json;
using project_detail::fail;
using enum ProjectErrorCode;

template <typename Id>
std::string hex_id(Id id) {
    if (!id) return {};
    constexpr std::string_view digits = "0123456789abcdef";
    std::string result(32, '0');
    for (std::size_t i = 0; i < 16; ++i) {
        const auto shift = (15 - i) * 4;
        result[i] = digits[(id.scope >> shift) & 15U];
        result[16 + i] = digits[(id.sequence >> shift) & 15U];
    }
    return result;
}

template <typename Id>
Id parse_id(std::string_view text) noexcept {
    if (text.size() != 32 || text.find_first_not_of("0123456789abcdef") != std::string_view::npos) return {};
    Id id;
    const auto* begin = text.data();
    if (std::from_chars(begin, begin + 16, id.scope, 16).ec != std::errc{} ||
        std::from_chars(begin + 16, begin + 32, id.sequence, 16).ec != std::errc{}) return {};
    return id ? id : Id{};
}

template <typename Id>
Json nullable(Id id) {
    if (!id) return nullptr;
    return id_string(id);
}

class TemporaryDirectory {
public:
    explicit TemporaryDirectory(std::filesystem::path path) : path_(std::move(path)) {}
    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove(path_ / "project", ignored);
        std::filesystem::remove(path_, ignored);
    }
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    [[nodiscard]] std::filesystem::path file() const { return path_ / "project"; }

private:
    std::filesystem::path path_;
};

ProjectResult<std::filesystem::path> make_temporary_directory(const std::filesystem::path& parent) {
    std::random_device random;
    for (int attempt = 0; attempt < 16; ++attempt) {
        const auto path = parent / (".foundation-save-" + std::to_string(random()) + "-" + std::to_string(random()));
        std::error_code error;
        if (std::filesystem::create_directory(path, error)) return path;
        if (error && error != std::errc::file_exists) return fail(io, "Cannot create temporary save directory");
    }
    return fail(io, "Cannot reserve a temporary save location");
}

} // namespace

std::string id_string(ObjectId id) { return hex_id(id); }
std::string id_string(AssetId id) { return hex_id(id); }
std::string id_string(DocumentId id) { return hex_id(id); }
ObjectId parse_object_id(std::string_view text) noexcept { return parse_id<ObjectId>(text); }
AssetId parse_asset_id(std::string_view text) noexcept { return parse_id<AssetId>(text); }
DocumentId parse_document_id(std::string_view text) noexcept { return parse_id<DocumentId>(text); }

ProjectResult<std::string> ProjectFormat::encode(const Project& project) {
    const auto& source = *project.state_;
    Json objects = Json::array();
    Json assets = Json::array();
    std::uint64_t file_version=1;
    for (const auto& [id, record] : source.objects) {
        objects.push_back({{"id", id_string(id)}, {"name", record.name}, {"parent", nullable(record.parent)},
                           {"transform", transform(record.local)}, {"asset", nullable(record.asset)}});
        if (record.sibling_order) {
            objects.back()["sibling_order"] = *record.sibling_order;
            file_version = version;
        }
        if (record.rig.index()) {
            objects.back()["rig"]=rig_definition(record.rig);
            if (std::holds_alternative<AnimationDefinition>(record.rig))
                objects.back()["rig"]["last_identity"] = project.animation_key_watermark(id);
            const auto* character = std::get_if<CharacterDefinition>(&record.rig);
            const std::uint64_t required = record.rig.index() >= 9 || (character && (!character->controls.empty() || !character->mesh_weights.empty())) ? 5 :
                                           std::holds_alternative<AnimationDefinition>(record.rig) ? 4 :
                                           character ? 3 : 2;
            file_version = std::max(file_version, required);
        }
    }
    for (const auto& [id, record] : source.assets) {
        assets.push_back({{"id", id_string(id)}, {"path", record.path}, {"metadata", record.metadata}});
        if (record.linked) {
            assets.back()["linked"] = true;
            file_version = std::max(file_version, std::uint64_t{3});
        }
    }
    if (file_version >= 3) {
        std::size_t index = 0;
        for (const auto& [id, record] : source.objects) {
            if (std::holds_alternative<SkeletonDefinition>(record.rig))
                objects[index]["rig_revision"] = project.rig_revision(id).value();
            ++index;
        }
    }
    Json scopes = Json::array();
    std::vector<std::uint64_t> issued(source.issued_scopes.size());
    for (const auto& [scope, position] : source.issued_scopes) issued[position] = scope;
    for (const auto scope : issued) {
        scopes.push_back(hex_id(ObjectId{scope, 1}).substr(0, 16));
    }
    const Json encoded{
        {"format", "foundation-project"}, {"version", file_version}, {"document", id_string(source.document)},
        {"revision", source.revision}, {"metadata", {{"name", source.metadata.name}, {"fields", source.metadata.fields}}},
        {"settings", source.settings}, {"objects", std::move(objects)}, {"assets", std::move(assets)},
        {"issued_scopes", std::move(scopes)},
    };
    auto text = encoded.dump(2);
    text += '\n';
    if (text.size() > max_bytes) return fail(io, "Project exceeds the file size limit");
    return text;
}

ProjectResult<std::unique_ptr<Project>> ProjectFormat::decode(std::string_view text, HistoryLimits limits) {
    try {
        const auto data = parse(text);
        if (!data.is_object() || data.at("format") != "foundation-project") {
            return fail(malformed, "Unrecognized project format");
        }
        const auto file_version=unsigned_number(data.at("version"));
        if (file_version < 1 || file_version > version) {
            return fail(unsupported_version, "Unsupported project format version");
        }
        fields(data, {"format", "version", "document", "revision", "metadata", "settings", "objects", "assets", "issued_scopes"});
        auto project = std::make_unique<Project>(limits);
        auto& target = *project->state_;
        target.document = identifier<DocumentId>(data.at("document"), parse_document_id);
        target.revision = unsigned_number(data.at("revision"));
        const auto& metadata = data.at("metadata");
        fields(metadata, {"name", "fields"});
        target.metadata = {metadata.at("name").get<std::string>(), properties(metadata.at("fields"))};
        target.settings = properties(data.at("settings"));
        const auto& assets = data.at("assets");
        const auto& objects = data.at("objects");
        if (!assets.is_array() || !objects.is_array()) throw BadInput{"Expected asset and object arrays"};
        const auto& scopes = data.at("issued_scopes");
        if (!scopes.is_array()) throw BadInput{"Expected an issued scope array"};
        for (const auto& item : scopes) {
            const auto& text_value = item.get_ref<const std::string&>();
            if (text_value.size() != 16 || text_value.find_first_not_of("0123456789abcdef") != std::string::npos) {
                return fail(invalid_id, "Invalid allocation scope");
            }
            std::uint64_t scope = 0;
            const auto* begin = text_value.data();
            if (std::from_chars(begin, begin + 16, scope, 16).ec != std::errc{} || !scope) {
                return fail(invalid_id, "Invalid allocation scope");
            }
            if (!target.issued_scopes.emplace(scope, target.issued_scopes.size()).second) return fail(duplicate, "Duplicate allocation scope");
        }
        for (const auto& item : assets) {
            fields(item, {"id", "path", "metadata"}, {"linked"});
            if (file_version < 3 && item.contains("linked"))
                throw BadInput{"Linked paths require project format 3"};
            const auto id = identifier<AssetId>(item.at("id"), parse_asset_id);
            auto path = item.at("path").get<std::string>();
            if (!target.asset_paths.emplace(path, id).second ||
                !target.assets.emplace(id, AssetRecord{id, std::move(path), properties(item.at("metadata")), item.value("linked", false)}).second) {
                return fail(duplicate, "Duplicate asset path or ID");
            }
        }
        for (const auto& item : objects) {
            fields(item, {"id", "name", "parent", "transform", "asset"}, {"rig", "rig_revision", "sibling_order"});
            if (file_version==1 && item.contains("rig")) throw BadInput{"Rig nodes require project format 2"};
            const auto id = identifier<ObjectId>(item.at("id"), parse_object_id);
            const auto parent = identifier<ObjectId>(item.at("parent"), parse_object_id, true);
            const auto asset = identifier<AssetId>(item.at("asset"), parse_asset_id, true);
            auto definition = item.contains("rig") ? rig_definition(item.at("rig"), false) : RigDefinition{};
            const auto* character = std::get_if<CharacterDefinition>(&definition);
            if (file_version < 5 && (definition.index() >= 9 || (character && (!character->controls.empty() || !character->mesh_weights.empty()))))
                throw BadInput{"Deformation records require project format 5"};
            if (file_version < 4 && std::holds_alternative<AnimationDefinition>(definition))
                throw BadInput{"Animation assets require project format 4"};
            if (file_version < 3 && std::holds_alternative<CharacterDefinition>(definition))
                throw BadInput{"Linked characters require project format 3"};
            std::optional<std::uint64_t> order;
            if (item.contains("sibling_order")) {
                if (file_version < 6) throw BadInput{"Sibling order requires project format 6"};
                order = unsigned_number(item.at("sibling_order"));
            }
            if (!target.objects.emplace(id, ObjectRecord{id, item.at("name").get<std::string>(), parent,
                                                         transform(item.at("transform")), asset,
                                                         std::move(definition), order}).second) {
                return fail(duplicate, "Duplicate object ID");
            }
            if (std::holds_alternative<CharacterDefinition>(target.objects.at(id).rig))
                ++target.character_count;
            if (std::holds_alternative<PathAttachmentDefinition>(target.objects.at(id).rig))
                ++target.path_count;
            if (const auto animation = std::get_if<AnimationDefinition>(&target.objects.at(id).rig))
                target.animation_identities.emplace(id, animation->last_identity);
            const auto is_skeleton = std::holds_alternative<SkeletonDefinition>(target.objects.at(id).rig);
            if (item.contains("rig_revision") && (!is_skeleton || file_version < 3))
                throw BadInput{"Rig revision requires a version 3 skeleton root"};
            if (is_skeleton) {
                const auto stamp = item.contains("rig_revision") ? unsigned_number(item.at("rig_revision")) : target.revision;
                if (stamp > target.revision) throw BadInput{"Rig revision exceeds document revision"};
                target.rig_revisions.emplace(id, stamp);
            }
            target.edges.emplace(parent, id);
            if (asset) ++target.asset_uses[asset];
            if (const auto* sequence = image_sequence(target.objects.at(id).rig))
                for (auto frame : sequence->frames) ++target.asset_uses[frame];
        }
        while (target.issued_scopes.contains(target.identity_scope)) {
            ++target.identity_scope;
            if (!target.identity_scope) ++target.identity_scope;
        }
        target.saved_scope_count = target.issued_scopes.size();
        if (const auto valid = project->validate(); !valid) return std::unexpected(valid.error());
        return project;
    } catch (const BadInput& error) {
        return fail(malformed, error.detail);
    } catch (const Json::exception& error) {
        return fail(malformed, error.what());
    }
}

ProjectResult<std::unique_ptr<Project>> ProjectFormat::load(const std::filesystem::path& path, HistoryLimits limits) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return fail(io, "Could not open the project file");
    std::string text;
    std::array<char, 64 * 1024> block{};
    while (file.read(block.data(), static_cast<std::streamsize>(block.size())) || file.gcount() != 0) {
        const auto count = static_cast<std::size_t>(file.gcount());
        if (count > max_bytes - text.size()) return fail(malformed, "Project size limit exceeded");
        text.append(block.data(), count);
    }
    if (file.bad() || !file.eof()) return fail(io, "Could not read the project file");
    return decode(text, limits);
}

ProjectResult<std::unique_ptr<Project>> ProjectFormat::load_rig_dependency(
    const Project& owner, ObjectId character, const std::filesystem::path& directory) {
    const auto record = owner.object(character);
    const auto* link = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
    if (!link || !link->external) return fail(invalid_reference, "Expected an external rig reference");
    const auto asset = owner.asset(record->asset);
    if (!asset) return fail(invalid_reference, "Missing external rig registration");
    auto source = load(directory / std::filesystem::path(std::u8string(asset->path.begin(), asset->path.end())));
    if (!source) return source;
    if ((*source)->id() == owner.id()) return fail(cycle, "External rig document references itself");
    CharacterRigCache cache;
    if (auto checked = cache.resolve(owner, character, source->get()); !checked)
        return std::unexpected(checked.error());
    return source;
}

ProjectResult<EditReceipt> ProjectFormat::link_rig_dependency(
    Project& owner, const std::filesystem::path& directory, const std::filesystem::path& source_path,
    ExternalRigPin expected, ObjectId rig, std::string name, EditContext context) {
    if (auto checked = owner.state_->check_context(context); !checked) return std::unexpected(checked.error());
    std::error_code ec;
    const auto base = std::filesystem::canonical(directory, ec);
    if (ec) return fail(io, "Cannot resolve the consuming project directory");
    const auto file = std::filesystem::canonical(source_path, ec);
    if (ec || !std::filesystem::is_regular_file(file, ec) || ec)
        return fail(io, "External rig project is missing or cannot be read");
    auto source = load(file);
    if (!source) return std::unexpected(source.error());
    if ((*source)->id() == owner.id()) return fail(cycle, "A project cannot link to itself");
    if (ExternalRigPin{(*source)->id(), (*source)->revision()} != expected)
        return fail(invalid_reference, "External source changed. Load the source again before linking.");
    if (auto compiled = compile_rig(**source, rig); !compiled) return std::unexpected(compiled.error());
    const auto relative = file.lexically_relative(base).generic_u8string();
    const std::string path(relative.begin(), relative.end());
    const bool linked = path.starts_with("../");
    if (!project_detail::valid_asset_path(path, linked))
        return fail(invalid_path, "External rig path cannot be made relative to this project");
    CreateObject character{std::move(name), {}, {}, {}, CharacterDefinition{.skeleton = rig, .external = expected}};
    for (const auto id : owner.asset_ids()) {
        if (owner.asset(id)->path != path) continue;
        character.asset = id;
        return owner.execute(std::move(character), context);
    }
    character.asset_command = 0;
    return owner.execute(std::array<ProjectCommand, 2>{
        RegisterAsset{path, {}, linked}, std::move(character)}, context);
}

ProjectResult<EditReceipt> ProjectFormat::refresh_rig_dependency(
    Project& owner, ObjectId id, const std::filesystem::path& directory, EditContext context) {
    if (auto checked = owner.state_->check_context(context); !checked) return std::unexpected(checked.error());
    const auto record = owner.object(id);
    const auto* link = record ? std::get_if<CharacterDefinition>(&record->rig) : nullptr;
    if (!link || !link->external) return fail(invalid_reference, "Expected an external rig reference");
    const auto asset = owner.asset(record->asset);
    if (!asset) return fail(invalid_reference, "Missing external rig registration");
    auto source = load(directory / std::filesystem::path(std::u8string(asset->path.begin(), asset->path.end())));
    if (!source) return std::unexpected(source.error());
    if ((*source)->id() != link->external->document || (*source)->id() == owner.id())
        return fail(invalid_reference, "External rig source identity changed");
    auto updated = *link;
    updated.external->revision = (*source)->revision();
    auto text = encode(owner);
    if (!text) return std::unexpected(text.error());
    auto staged = decode(*text);
    if (!staged) return std::unexpected(staged.error());
    if (auto valid = (*staged)->execute(UpdateRig{id, updated}); !valid) return std::unexpected(valid.error());
    CharacterRigCache cache;
    if (auto valid = cache.resolve(**staged, id, source->get()); !valid)
        return fail(valid.error().code, "Source revision " + std::to_string((*source)->revision()) +
            " is incompatible with pinned revision " + std::to_string(link->external->revision) +
            ". " + valid.error().detail + ". The existing pin and overrides were retained.");
    return owner.execute(UpdateRig{id, std::move(updated)}, context);
}

ProjectResult<EditReceipt> ProjectFormat::make_external_unique(
    Project& owner, ObjectId id, std::string name, const std::filesystem::path& directory, EditContext context) {
    if (auto checked = owner.state_->check_context(context); !checked) return std::unexpected(checked.error());
    const auto loaded = load_rig_dependency(owner, id, directory);
    if (!loaded) return std::unexpected(loaded.error());
    const auto record = owner.object(id);
    const auto& link = std::get<CharacterDefinition>(record->rig);
    const auto asset = owner.asset(record->asset);
    const auto reference = directory / std::filesystem::path(std::u8string(asset->path.begin(), asset->path.end()));
    std::error_code ec;
    const auto base = std::filesystem::canonical(directory, ec);
    if (ec) return fail(io, "Cannot resolve destination asset directory");
    const auto referenced = std::filesystem::canonical(reference.parent_path(), ec);
    if (ec) return fail(io, "Cannot resolve source asset directory");
    ExternalRigCopy copy{*link.external, {}, {}};
    std::vector<ObjectId> pending{link.skeleton};
    while (!pending.empty()) {
        const auto current = pending.back();
        pending.pop_back();
        copy.records.push_back(*(*loaded)->object(current));
        const auto children = (*loaded)->children(current);
        pending.insert(pending.end(), children.rbegin(), children.rend());
        std::vector<AssetId> image_ids{copy.records.back().asset};
        if (const auto* sequence = image_sequence(copy.records.back().rig))
            image_ids.insert(image_ids.end(), sequence->frames.begin(), sequence->frames.end());
        for (auto image_id : image_ids) {
            if (!image_id || copy.images.contains(image_id)) continue;
            auto image = (*loaded)->asset(image_id).value();
            const auto input = referenced / std::filesystem::path(std::u8string(image.path.begin(), image.path.end()));
            const auto resolved = std::filesystem::canonical(input, ec);
            if (ec || !std::filesystem::is_regular_file(resolved, ec) || ec)
                return fail(io, "Missing external image: " + image.path);
            const auto relative = resolved.lexically_relative(base).generic_u8string();
            image.path.assign(relative.begin(), relative.end());
            image.linked = image.path.starts_with("../");
            if (!project_detail::valid_asset_path(image.path, image.linked))
                return fail(invalid_path, "External image cannot be rebased");
            copy.images.emplace(image_id, std::move(image));
        }
    }
    return owner.execute(MakeUnique{id, std::move(name), std::move(copy)}, context);
}

ProjectResult<EditReceipt> ProjectFormat::merge(
    Project& destination, const Project& source, const std::filesystem::path& source_directory,
    const std::filesystem::path& destination_directory, std::span<const ObjectId> rigs,
    std::span<const std::pair<ObjectId, ObjectId>> clips, EditContext context) {
    if (const auto checked = destination.state_->check_context(context); !checked)
        return std::unexpected(checked.error());
    if (rigs.empty() && clips.empty()) return fail(invalid_reference, "Select at least one skeleton or clip");
    const auto skeleton = [](const Project& project, ObjectId id) {
        const auto record = project.object(id);
        return record && std::holds_alternative<SkeletonDefinition>(record->rig);
    };
    std::vector<ProjectCommand> commands;
    std::map<ObjectId, ObjectId> mapped;
    std::map<ObjectId, std::size_t> create_indices;
    // This plan contains only one-ID allocations. Capture the draft's next
    // identity under the same edit context so forward rig references can be
    // populated before the complete batch is validated and published.
    auto next = destination.state_->next_id;
    const auto scope = destination.state_->identity_scope;
    std::map<AssetId, AssetId> assets;
    std::map<std::string, AssetRecord> destination_assets;
    for (const auto id : destination.asset_ids()) {
        auto record = *destination.asset(id);
        destination_assets.emplace(record.path, std::move(record));
    }
    std::set<std::string> names;
    for (const auto id : destination.children()) names.insert(destination.object(id)->name);
    const auto unique_name = [&](const std::string& name) {
        auto candidate = name;
        for (std::size_t suffix = 2; !names.insert(candidate).second; ++suffix)
            candidate = name + " (" + std::to_string(suffix) + ")";
        return candidate;
    };
    const auto asset_ref = [&](AssetId id) -> ProjectResult<AssetId> {
        if (!id) return AssetId{};
        if (const auto found = assets.find(id); found != assets.end()) return found->second;
        const auto record = source.asset(id);
        if (!record) return fail(invalid_reference, "Missing source asset registration");
        std::error_code ec;
        const auto base = std::filesystem::canonical(destination_directory, ec);
        if (ec) return fail(io, "Cannot resolve destination asset directory");
        const auto source_path = std::filesystem::canonical(
            source_directory / std::filesystem::path(std::u8string(record->path.begin(), record->path.end())), ec);
        if (ec || !std::filesystem::is_regular_file(source_path, ec) || ec)
            return fail(io, "Cannot resolve merged asset: " + record->path);
        const auto relative = source_path.lexically_relative(base).generic_u8string();
        const std::string path(relative.begin(), relative.end());
        const auto linked = path.starts_with("../");
        if (!project_detail::valid_asset_path(path, linked))
            return fail(invalid_path, "Merged asset cannot be rebased: " + record->path);
        AssetId result;
        if (const auto found = destination_assets.find(path); found != destination_assets.end()) {
            if (found->second.metadata != record->metadata)
                return fail(duplicate, "Merged asset metadata conflicts: " + path);
            result = found->second.id;
        } else {
            if (next == std::numeric_limits<std::uint64_t>::max())
                return fail(exhausted, "Identity space exhausted");
            result = {scope, next++};
            commands.emplace_back(RegisterAsset{path, record->metadata, linked});
            destination_assets.emplace(path, AssetRecord{result, path, record->metadata, linked});
        }
        assets.emplace(id, result);
        return result;
    };
    const auto create = [&](const ObjectRecord& record, std::string name, ObjectId parent,
                            RigDefinition rig) -> ProjectResult<ObjectId> {
        const auto asset = asset_ref(record.asset);
        if (!asset) return std::unexpected(asset.error());
        CreateObject command{std::move(name), parent, record.local, *asset, std::move(rig)};
        if (next == std::numeric_limits<std::uint64_t>::max())
            return fail(exhausted, "Identity space exhausted");
        const ObjectId id{scope, next++};
        create_indices.emplace(id, commands.size());
        commands.emplace_back(std::move(command));
        return id;
    };
    std::vector<ObjectRecord> records;
    for (const auto rig : rigs) {
        if (!skeleton(source, rig) || mapped.contains(rig))
            return fail(invalid_reference, "Expected distinct source skeletons");
        std::vector<ObjectId> queue{rig};
        for (std::size_t i = 0; i < queue.size(); ++i) {
            auto record = *source.object(queue[i]);
            const auto root = !i;
            const auto copy = create(record, root ? unique_name(record.name) : record.name,
                                      root ? ObjectId{} : mapped.at(record.parent),
                                      root ? record.rig : RigDefinition{});
            if (!copy) return std::unexpected(copy.error());
            mapped.emplace(record.id, *copy);
            if (!root) records.push_back(std::move(record));
            const auto children = source.ordered_children(queue[i]);
            queue.insert(queue.end(), children.begin(), children.end());
        }
    }
    for (auto& record : records) {
        bool complete = true;
        const auto map_id = [&](ObjectId& id) {
            if (!id) return;
            const auto found = mapped.find(id);
            if (found == mapped.end()) complete = false;
            else id = found->second;
        };
        std::visit([&]<class Type>(Type& value) {
            if constexpr (std::is_same_v<Type, SkinDefinition>) {
                for (auto& id : value.bones) map_id(id);
                for (auto& id : value.constraints) map_id(id);
                for (auto& entry : value.entries) { map_id(entry.slot); map_id(entry.region); }
            } else if constexpr (std::is_same_v<Type, ConstraintDefinition>) {
                map_id(value.bone); map_id(value.child); map_id(value.target);
                for (auto& id : value.path_bones) map_id(id);
            } else if constexpr (std::is_same_v<Type, MeshDefinition>) {
                for (auto& bone : value.bones) map_id(bone.id);
                for (auto& vertex : value.vertices)
                    for (auto& influence : vertex.influences) map_id(influence.bone);
            } else if constexpr (std::is_same_v<Type, WarpDefinition>) {
                for (auto& id : value.additional_meshes) map_id(id);
            } else if constexpr (std::is_same_v<Type, DriveDefinition>) {
                map_id(value.source); map_id(value.target);
            } else if constexpr (std::is_same_v<Type, PathAttachmentDefinition>) {
                for (auto& knot : value.knots)
                    for (auto* point : {&knot.position, &knot.incoming, &knot.outgoing})
                        for (auto& influence : point->influences) map_id(influence.bone);
            } else if constexpr (std::is_same_v<Type, ClippingAttachmentDefinition>) {
                map_id(value.end_slot);
            } else if constexpr (std::is_same_v<Type, MeshAttachmentDefinition>) {
                map_id(value.mesh); map_id(value.source_attachment);
            }
        }, record.rig);
        if (!complete) return fail(invalid_reference, "Merged skeleton has an unresolved object reference");
        const auto resolve_sequence = [&](ImageSequence& sequence) -> ProjectResult<void> {
            for (auto& id : sequence.frames) {
                const auto ref = asset_ref(id);
                if (!ref) return std::unexpected(ref.error());
                id = *ref;
            }
            return {};
        };
        if (auto* region = std::get_if<RegionDefinition>(&record.rig)) {
            if (const auto result = resolve_sequence(region->sequence); !result) return std::unexpected(result.error());
        }
        if (auto* mesh = std::get_if<MeshAttachmentDefinition>(&record.rig)) {
            if (const auto result = resolve_sequence(mesh->sequence); !result) return std::unexpected(result.error());
        }
        std::get<CreateObject>(commands.at(create_indices.at(mapped.at(record.id)))).rig = std::move(record.rig);
    }
    using Paths = std::map<std::vector<std::string>, ObjectRecord>;
    const auto bone_paths = [](const Project& project, ObjectId rig) -> std::optional<Paths> {
        Paths paths;
        std::vector<std::pair<ObjectId, std::vector<std::string>>> work{{rig, {}}};
        while (!work.empty()) {
            auto [parent, prefix] = std::move(work.back());
            work.pop_back();
            for (const auto id : project.children(parent)) {
                const auto record = project.object(id);
                if (!record || !std::holds_alternative<BoneDefinition>(record->rig)) continue;
                auto path = prefix;
                path.push_back(record->name);
                if (!paths.emplace(path, *record).second) return {};
                work.emplace_back(id, std::move(path));
            }
        }
        return paths;
    };
    std::set<ObjectId> selected_clips;
    for (const auto& [clip_id, target] : clips) {
        const auto record = source.object(clip_id);
        const auto* definition = record ? std::get_if<AnimationDefinition>(&record->rig) : nullptr;
        if (!definition || !selected_clips.insert(clip_id).second)
            return fail(invalid_reference, "Expected distinct source animation clips");
        auto clip = *definition;
        std::map<ObjectId, ObjectId> bone_mapping;
        if (target) {
            if (!skeleton(destination, target)) return fail(invalid_reference, "Invalid destination skeleton");
            if (source.object(clip.rig)->local != destination.object(target)->local)
                return fail(invalid_reference, "Clip transfer requires matching skeleton transforms");
            const auto src = bone_paths(source, clip.rig), dst = bone_paths(destination, target);
            if (!src || !dst || src->size() != dst->size())
                return fail(invalid_reference, "Clip transfer requires matching unique bone paths");
            for (const auto& [path, bone] : *src) {
                const auto found = dst->find(path);
                if (found == dst->end() || found->second.local != bone.local)
                    return fail(invalid_reference, "Clip transfer requires matching bind transforms");
                const auto& a = std::get<BoneDefinition>(bone.rig);
                const auto& b = std::get<BoneDefinition>(found->second.rig);
                if (a.inheritance != b.inheritance || a.length != b.length)
                    return fail(invalid_reference, "Clip transfer requires matching bone inheritance and length");
                bone_mapping.emplace(bone.id, found->second.id);
            }
            clip.rig = target;
        } else {
            const auto rig = mapped.find(clip.rig);
            if (rig == mapped.end()) return fail(invalid_reference, "Select the source skeleton for this clip");
            clip.rig = rig->second;
        }
        for (auto& track : clip.tracks) {
            const auto& mapping = target ? bone_mapping : mapped;
            const auto match = mapping.find(track.target);
            if (match == mapping.end() || (target && track.channel > AnimationChannel::shear_y))
                return fail(invalid_reference, "Clip has a channel without a compatible target");
            track.target = match->second;
        }
        const auto copied = create(*record, unique_name(record->name), {}, std::move(clip));
        if (!copied) return std::unexpected(copied.error());
    }
    return destination.execute(commands, {destination.id(), destination.revision()});
}

ProjectResult<std::unique_ptr<Project>> ProjectFormat::save_as(
    const Project& source, const std::filesystem::path& source_directory,
    const std::filesystem::path& destination) {
    if (source.state_->notifying) return fail(reentrant_edit, "Cannot save during notification");
    auto encoded = encode(source);
    if (!encoded) return std::unexpected(encoded.error());
    auto copy = decode(*encoded);
    if (!copy) return copy;
    auto& state = *(*copy)->state_;
    const auto parent = destination.has_parent_path() ? destination.parent_path() : std::filesystem::path(".");
    std::error_code ec;
    const auto destination_directory = std::filesystem::canonical(parent, ec);
    if (ec) return fail(io, "Cannot resolve the destination directory: " + ec.message());
    state.asset_paths.clear();
    for (auto& [id, record] : state.assets) {
        const auto path = std::filesystem::canonical(source_directory / std::filesystem::path(std::u8string(record.path.begin(), record.path.end())), ec);
        if (ec || !std::filesystem::is_regular_file(path, ec) || ec)
            return fail(io, "Missing dependency: " + record.path);
        const auto relative = path.lexically_relative(destination_directory).generic_u8string();
        std::string rebased(relative.begin(), relative.end());
        if (!project_detail::valid_asset_path(rebased, true))
            return fail(invalid_path, "Dependency cannot be expressed as a relative path: " + record.path);
        if (!state.asset_paths.emplace(rebased, id).second)
            return fail(duplicate, "Dependencies resolve to the same path: " + record.path);
        record.linked = rebased.starts_with("../");
        record.path = std::move(rebased);
    }
    if (auto saved = save(**copy, destination); !saved) return std::unexpected(saved.error());
    return copy;
}

ProjectResult<void> ProjectFormat::save(Project& project, const std::filesystem::path& path) {
    if (project.state_->notifying) return fail(reentrant_edit, "Cannot save during notification");
    if (path.filename().empty()) return fail(io, "Expected a file path");
    const auto text = encode(project);
    if (!text) return std::unexpected(text.error());
    const auto parent = path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
    auto location = make_temporary_directory(parent);
    if (!location) return std::unexpected(location.error());
    const TemporaryDirectory temporary(std::move(*location));
    const auto staged_file = temporary.file();
    std::ofstream file(staged_file, std::ios::binary | std::ios::trunc);
    if (!file) return fail(io, "Could not open the temporary project file");
    file.write(text->data(), static_cast<std::streamsize>(text->size()));
    file.close();
    if (!file) return fail(io, "Could not finish writing the project file");
    std::error_code error;
    std::filesystem::rename(staged_file, path, error);
    if (error) return fail(io, "Could not replace the project file: " + error.message());
    project.state_->saved_token = project.state_->token;
    project.state_->saved_scope_count = project.state_->issued_scopes.size();
    return {};
}

} // namespace foundation
