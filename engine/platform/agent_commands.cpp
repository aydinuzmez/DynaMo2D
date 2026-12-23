#include "agent_commands.hpp"

#include "../scene/project_json.hpp"

namespace foundation {
namespace {

using namespace project_json;

Json encode(const ProjectCommand& command) {
    if (const auto* create = std::get_if<CreateObject>(&command)) {
        if (create->asset_command) throw BadInput{"An agent cannot add image files"};
        Json result{{"type", "create"}, {"name", create->name}, {"transform", transform(create->local)},
                    {"parent", create->parent_command ? Json{{"created", *create->parent_command}} : rig_reference(create->parent)},
                    {"asset", create->asset ? Json(id_string(create->asset)) : Json(nullptr)}};
        if (!std::holds_alternative<std::monostate>(create->rig)) result["rig"] = rig_definition(create->rig);
        return result;
    }
    if (const auto* rename = std::get_if<RenameObject>(&command))
        return {{"type", "rename"}, {"id", id_string(rename->id)}, {"name", rename->name}};
    if (const auto* update = std::get_if<UpdateRig>(&command))
        return {{"type", "rig_update"}, {"id", rig_reference(update->id)}, {"rig", rig_definition(update->definition)}};
    if (const auto* keys = std::get_if<EditAnimationKeys>(&command)) {
        auto edits = Json::array();
        for (const auto& edit : keys->edits) {
            Json entry{{"target", rig_reference(edit.target)}, {"channel", static_cast<unsigned>(edit.channel)}, {"id", edit.id}};
            if (edit.value) {
                AnimationDefinition one;
                one.tracks = {{edit.target, edit.channel, {*edit.value}}};
                entry["key"] = rig_definition(RigDefinition{one}).at("tracks").at(0).at("keys").at(0);
            }
            edits.push_back(std::move(entry));
        }
        return {{"type", "keys"}, {"clip", rig_reference(keys->clip)}, {"edits", std::move(edits)}};
    }
    throw BadInput{"An agent cannot propose this command"};
}

ProjectCommand decode(const Json& data) {
    const auto type = data.at("type").get<std::string>();
    if (type == "create") {
        fields(data, {"type", "name", "parent", "transform", "asset"}, {"rig"});
        CreateObject create{data.at("name").get<std::string>(), rig_id(data.at("parent"), true, true), transform(data.at("transform")),
                            identifier<AssetId>(data.at("asset"), parse_asset_id, true)};
        if (data.contains("rig")) create.rig = rig_definition(data.at("rig"), true);
        return create;
    }
    if (type == "rename") {
        fields(data, {"type", "id", "name"});
        return RenameObject{rig_id(data.at("id"), false, false), data.at("name").get<std::string>()};
    }
    if (type == "rig_update") {
        fields(data, {"type", "id", "rig"});
        return UpdateRig{rig_id(data.at("id"), true, false), rig_definition(data.at("rig"), true)};
    }
    if (type != "keys") throw BadInput{"An agent cannot propose this command"};
    fields(data, {"type", "clip", "edits"});
    if (!data.at("edits").is_array()) throw BadInput{"Expected a list of key edits"};
    EditAnimationKeys keys{rig_id(data.at("clip"), true, false), {}};
    for (const auto& entry : data.at("edits")) {
        fields(entry, {"target", "channel", "id"}, {"key"});
        // A clip with one key carries the target, the channel and the key through the reader of the project format.
        const auto parsed = rig_definition(Json{{"kind", "animation"}, {"rig", entry.at("target")}, {"duration", 1U}, {"fps", 24U},
            {"loop", nullptr}, {"events", Json::array()}, {"tracks", Json::array({{{"target", entry.at("target")},
                {"channel", entry.at("channel")}, {"keys", entry.contains("key") ? Json::array({entry.at("key")}) : Json::array()}}})}}, true);
        const auto& track = std::get<AnimationDefinition>(parsed).tracks.front();
        keys.edits.push_back({track.target, track.channel, unsigned_number(entry.at("id")),
                              track.keys.empty() ? std::nullopt : std::optional{track.keys.front()}});
    }
    return keys;
}

template <typename Run>
auto guarded(Run run) -> ProjectResult<decltype(run())> {
    try {
        return run();
    } catch (const BadInput& error) {
        return std::unexpected(ProjectError{ProjectErrorCode::malformed, error.detail});
    } catch (const Json::exception& error) {
        return std::unexpected(ProjectError{ProjectErrorCode::malformed, error.what()});
    }
}

} // namespace

ProjectResult<std::string> encode_agent_commands(std::span<const ProjectCommand> commands) {
    return guarded([&] {
        if (commands.empty() || commands.size() > max_agent_commands) throw BadInput{"Expected 1 to 512 commands"};
        auto list = Json::array();
        for (const auto& command : commands) list.push_back(encode(command));
        return list.dump();
    });
}

ProjectResult<std::vector<ProjectCommand>> decode_agent_commands(std::string_view text) {
    return guarded([&] {
        const auto list = parse(text);
        if (!list.is_array() || list.empty() || list.size() > max_agent_commands) throw BadInput{"Expected 1 to 512 commands"};
        std::vector<ProjectCommand> commands;
        for (const auto& item : list) commands.push_back(decode(item));
        return commands;
    });
}

} // namespace foundation
