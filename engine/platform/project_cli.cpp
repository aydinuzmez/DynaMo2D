#include <foundation/deformation.hpp>
#include "../scene/project_json.hpp"
#include "foundation/animation.hpp"
#include "foundation/runtime_package.hpp"
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <cstdio>
#endif
#include <charconv>
#ifdef FOUNDATION_PYTHON
#include "python_script.hpp"
#include <pybind11/embed.h>
#include <fstream>
#ifdef __APPLE__
#include <dlfcn.h>
#include <filesystem>
#endif
#endif

#include <array>
#include <iostream>

namespace foundation {
namespace {

using namespace project_json;

int report(const ProjectError& error) {
    Json output{{"ok", false}, {"code", error_name(error.code)}, {"detail", error.detail}};
    if (error.command_index) output["command_index"] = *error.command_index;
    std::cout << output.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n';
    return 1;
}

ProjectMetadata metadata(const Json& value) {
    fields(value, {"name", "fields"});
    return {value.at("name").get<std::string>(), properties(value.at("fields"))};
}

ProjectCommand command_from(const Json& data) {
    const auto type = data.at("type").get<std::string>();
    const auto object = [&] { return identifier<ObjectId>(data.at("id"), parse_object_id); };
    const auto parent = [&] { return identifier<ObjectId>(data.at("parent"), parse_object_id, true); };
    const auto asset = [&](bool optional) { return identifier<AssetId>(data.at("asset"), parse_asset_id, optional); };
    if (type == "create") {
        fields(data, {"type", "name"}, {"parent", "transform", "asset", "rig"});
        return CreateObject{data.at("name").get<std::string>(), data.contains("parent") ? rig_id(data.at("parent"),data.contains("rig"),true) : ObjectId{},
                            data.contains("transform") ? transform(data.at("transform")) : Transform2D{},
                            data.contains("asset") ? asset(true) : AssetId{},
                            data.contains("rig")?rig_definition(data.at("rig"),true):RigDefinition{}};
    }
    if (type=="rig_update") {
        fields(data,{"type","id","rig"});
        return UpdateRig{rig_id(data.at("id"),true,false),rig_definition(data.at("rig"),true)};
    }
    const auto vertex_id = [](const Json& value) {
            const auto decoded = identifier<ObjectId>(value, parse_object_id);
            return MeshVertexId{decoded.scope, decoded.sequence};
        };
    const auto point = [](const Json& value) {
            if (!value.is_array() || value.size() != 2 ||
                !value[0].is_number() || !value[1].is_number())
                throw BadInput{"Expected a mesh coordinate pair"};
            return Vector2{value[0].get<double>(), value[1].get<double>()};
        };
    const auto refresh = [&] {
        if (!data.contains("refresh")) return false;
        if (!data.at("refresh").is_boolean()) throw BadInput{"Expected true or false"};
        return data.at("refresh").get<bool>();
    };
    if (type == "mesh_add_vertex") {
        fields(data, {"type", "id", "topology_revision", "position", "uv"});
        return AddMeshVertex{object(), unsigned_number(data.at("topology_revision")),
                             point(data.at("position")), point(data.at("uv"))};
    }
    if (type == "mesh_split_face") {
        fields(data, {"type", "id", "topology_revision", "face", "position"}, {"refresh"});
        const auto face = vertex_id(data.at("face"));
        return SplitMeshFace{object(), unsigned_number(data.at("topology_revision")), {face.scope, face.sequence},
                             point(data.at("position")), refresh()};
    }
    if (type == "mesh_edit_edges") {
        fields(data, {"type", "id", "topology_revision"}, {"add", "remove"});
        const auto edges = [&](const char* name) {
            std::vector<std::array<MeshVertexId, 2>> result;
            if (!data.contains(name)) return result;
            if (!data.at(name).is_array()) throw BadInput{"Expected an array of mesh edges"};
            for (const auto& value : data.at(name)) {
                if (!value.is_array() || value.size() != 2) throw BadInput{"Expected two mesh edge endpoints"};
                result.push_back({vertex_id(value[0]), vertex_id(value[1])});
            }
            return result;
        };
        return EditMeshEdges{object(), unsigned_number(data.at("topology_revision")), edges("add"), edges("remove")};
    }
    if (type == "mesh_reshape") {
        fields(data, {"type", "id", "topology_revision", "points", "triangles"});
        if (!data.at("points").is_array() || !data.at("triangles").is_array())
            throw BadInput{"Expected arrays of mesh points and triangles"};
        ReshapeMesh command{object(), unsigned_number(data.at("topology_revision")), {}, {}};
        for (const auto& value : data.at("points")) {
            const bool kept = value.is_object() && value.contains("vertex");
            fields(value, {kept ? "vertex" : "position"});
            command.points.push_back(kept ? MeshShapePoint{vertex_id(value.at("vertex")), {}}
                                          : MeshShapePoint{{}, point(value.at("position"))});
        }
        for (const auto& value : data.at("triangles")) {
            if (!value.is_array() || value.size() != 3) throw BadInput{"Expected three places in the point list"};
            command.triangles.push_back({static_cast<std::size_t>(unsigned_number(value[0])),
                static_cast<std::size_t>(unsigned_number(value[1])), static_cast<std::size_t>(unsigned_number(value[2]))});
        }
        return command;
    }
    if (type == "mesh_add_face") {
        fields(data, {"type", "id", "topology_revision", "vertices"});
        const auto& vertices = data.at("vertices");
        if (!vertices.is_array() || vertices.size() != 3) throw BadInput{"Expected three face vertices"};
        return AddMeshFace{object(), unsigned_number(data.at("topology_revision")),
                           {vertex_id(vertices[0]), vertex_id(vertices[1]), vertex_id(vertices[2])}};
    }
    if (type == "mesh_remove_elements" || type == "mesh_triangulate") {
        const auto vertices = [&](const Json& value) {
            if (!value.is_array()) throw BadInput{"Expected mesh vertex identity array"};
            std::vector<MeshVertexId> result;
            for (const auto& id : value) result.push_back(vertex_id(id));
            return result;
        };
        if (type == "mesh_triangulate") {
            fields(data, {"type", "id", "topology_revision"}, {"boundary", "contours", "constraints"});
            TriangulateMesh command{object(), unsigned_number(data.at("topology_revision")), {}};
            if (data.contains("boundary")) command.boundary = vertices(data.at("boundary"));
            if (data.contains("contours")) {
                if (!data.at("contours").is_array()) throw BadInput{"Expected a contour array"};
                for (const auto& ring : data.at("contours")) command.contours.push_back(vertices(ring));
            }
            if (data.contains("constraints")) {
                if (!data.at("constraints").is_array()) throw BadInput{"Expected a constrained edge array"};
                for (const auto& entry : data.at("constraints")) {
                    const auto edge = vertices(entry);
                    if (edge.size() != 2) throw BadInput{"Expected two constrained edge endpoints"};
                    command.constraints.push_back({edge[0], edge[1]});
                }
            }
            return command;
        }
        fields(data, {"type", "id", "topology_revision", "vertices", "faces"}, {"refresh"});
        if (!data.at("faces").is_array()) throw BadInput{"Expected mesh face identity array"};
        std::vector<MeshFaceId> faces;
        for (const auto& value : data.at("faces")) {
            const auto id = vertex_id(value);
            faces.push_back({id.scope, id.sequence});
        }
        return RemoveMeshElements{object(), unsigned_number(data.at("topology_revision")),
                                  vertices(data.at("vertices")), std::move(faces), refresh()};
    }
    if (type == "mesh_edit_vertices" || type == "mesh_split_edge" || type == "mesh_flip_edge") {
        if (type != "mesh_edit_vertices") {
            const bool split = type == "mesh_split_edge";
            if (split) fields(data, {"type", "id", "topology_revision", "first", "second"}, {"fraction", "refresh"});
            else fields(data, {"type", "id", "topology_revision", "first", "second"});
            const auto revision = unsigned_number(data.at("topology_revision"));
            const auto first = vertex_id(data.at("first"));
            const auto second = vertex_id(data.at("second"));
            if (split) {
                SplitMeshEdge command{object(), revision, first, second};
                if (data.contains("fraction")) {
                    if (!data.at("fraction").is_number()) throw BadInput{"Expected a number between 0 and 1"};
                    command.fraction = data.at("fraction").get<double>();
                }
                command.refresh = refresh();
                return command;
            }
            return FlipMeshEdge{object(), revision, first, second};
        }
        fields(data, {"type", "id", "topology_revision", "edits"}, {"refresh"});
        if (!data.at("edits").is_array()) throw BadInput{"Expected mesh vertex edit array"};
        EditMeshVertices batch{object(), unsigned_number(data.at("topology_revision")), {}, refresh()};
        for (const auto& value : data.at("edits")) {
            fields(value, {"vertex"}, {"position", "uv", "influences"});
            MeshVertexEdit edit{vertex_id(value.at("vertex"))};
            if (value.contains("position")) edit.position = point(value.at("position"));
            if (value.contains("uv")) edit.uv = point(value.at("uv"));
            if (value.contains("influences")) {
                if (!value.at("influences").is_array()) throw BadInput{"Expected mesh influence array"};
                edit.influences.emplace();
                for (const auto& influence : value.at("influences")) {
                    fields(influence, {"bone", "weight"});
                    edit.influences->push_back({rig_id(influence.at("bone"), false, false),
                                                influence.at("weight").get<double>()});
                }
            }
            batch.edits.push_back(std::move(edit));
        }
        return batch;
    }
    if (type=="duplicate_rig" || type=="make_unique") {
        fields(data,{"type","id","name"});
        auto name=data.at("name").get<std::string>();
        if (type=="duplicate_rig") return DuplicateRig{object(),std::move(name)};
        return MakeUnique{object(),std::move(name)};
    }
    if (type == "duplicate_animation") {
        fields(data, {"type","id","name"});
        return DuplicateAnimation{object(), data.at("name").get<std::string>()};
    }
    if (type=="duplicate_bone") {
        fields(data,{"type","id","name"});
        return DuplicateBone{object(),data.at("name").get<std::string>()};
    }
    if (type == "delete") {
        fields(data, {"type", "id"});
        return DeleteObject{object()};
    }
    if (type == "rename") {
        fields(data, {"type", "id", "name"});
        return RenameObject{object(), data.at("name").get<std::string>()};
    }
    if (type == "transform") {
        fields(data, {"type", "id", "transform"});
        return UpdateTransform{object(), transform(data.at("transform"))};
    }
    if (type == "reparent") {
        fields(data, {"type", "id", "parent", "preserve"});
        const auto mode = data.at("preserve").get<std::string>();
        if (mode != "local" && mode != "world") throw BadInput{"Expected local or world reparent mode"};
        return ReparentObject{object(), parent(), mode == "local" ? ReparentMode::preserve_local
                                                               : ReparentMode::preserve_world};
    }
    if (type == "duplicate_hierarchy") {
        fields(data, {"type", "ids"}, {"name"});
        if (!data.at("ids").is_array()) throw BadInput{"Expected hierarchy root IDs"};
        DuplicateHierarchy command;
        for (const auto& id : data.at("ids"))
            command.roots.push_back(identifier<ObjectId>(id, parse_object_id));
        if (data.contains("name")) command.name = data.at("name").get<std::string>();
        return command;
    }
    if (type == "order_objects") {
        fields(data, {"type", "ids", "parent", "before", "preserve"});
        const auto mode = data.at("preserve").get<std::string>();
        if (mode != "local" && mode != "world") throw BadInput{"Expected local or world reparent mode"};
        if (!data.at("ids").is_array()) throw BadInput{"Expected ordered object IDs"};
        OrderObjects command{{}, parent(), identifier<ObjectId>(data.at("before"), parse_object_id, true),
                             mode == "local" ? ReparentMode::preserve_local : ReparentMode::preserve_world};
        for (const auto& id : data.at("ids"))
            command.ids.push_back(identifier<ObjectId>(id, parse_object_id));
        return command;
    }
    if (type == "metadata") {
        fields(data, {"type", "value"});
        return UpdateMetadata{metadata(data.at("value"))};
    }
    if (type == "settings") {
        fields(data, {"type", "value"});
        return UpdateSettings{properties(data.at("value"))};
    }
    if (type == "register_asset") {
        fields(data, {"type", "path"}, {"metadata"});
        return RegisterAsset{data.at("path").get<std::string>(),
                             data.contains("metadata") ? properties(data.at("metadata")) : Properties{}};
    }
    if (type == "remove_asset") {
        fields(data, {"type", "asset"});
        return RemoveAsset{asset(false)};
    }
    if (type == "assign_asset") {
        fields(data, {"type", "id", "asset"});
        return AssignAsset{object(), asset(true)};
    }
    throw BadInput{"Unknown command type"};
}

template <typename Id>
Json encode_ids(const std::vector<Id>& values) {
    auto result = Json::array();
    for (const auto id : values) result.push_back(id_string(id));
    return result;
}

std::vector<ProjectCommand> commands_from(const Json& commands) {
    if (!commands.is_array()) throw BadInput{"Expected a command array"};
    std::vector<ProjectCommand> group;
    group.reserve(commands.size());
    for (const auto& item : commands) group.push_back(command_from(item));
    return group;
}

ProjectResult<EditReceipt> operation(Project& project, const Json& data, EditContext context) {
    if (data.contains("commands")) {
        fields(data, {"commands"});
        return project.execute(commands_from(data.at("commands")), context);
    }
    fields(data, {"history"});
    const auto action = data.at("history").get<std::string>();
    if (action == "undo") return project.undo(context);
    if (action == "redo") return project.redo(context);
    throw BadInput{"Expected undo or redo"};
}

int edit(Project& project, const std::filesystem::path& path) {
    std::array<char, 16384> buffer{};
    std::string input;
    while (std::cin.read(buffer.data(), static_cast<std::streamsize>(buffer.size())) || std::cin.gcount() != 0) {
        const auto count = static_cast<std::size_t>(std::cin.gcount());
        if (count > ProjectFormat::max_bytes - input.size()) throw BadInput{"Edit request exceeds the size limit"};
        input.append(buffer.data(), count);
    }
    if (std::cin.bad() || !std::cin.eof()) return report({ProjectErrorCode::io, "Could not read the edit request"});
    const auto request = parse(input);
    fields(request, {"document", "revision", "operations"});
    const auto& operations = request.at("operations");
    if (!operations.is_array() || operations.empty()) throw BadInput{"Expected a nonempty operations array"};
    EditContext context{identifier<DocumentId>(request.at("document"), parse_document_id),
                        unsigned_number(request.at("revision"))};
    Json receipts = Json::array();
    for (const auto& item : operations) {
        const auto result = operation(project, item, context);
        if (!result) return report(result.error());
        context.revision = result->revision;
        receipts.push_back({{"revision", result->revision}, {"objects", encode_ids(result->created_objects)},
                            {"assets", encode_ids(result->created_assets)}});
    }
    if (const auto saved = ProjectFormat::save(project, path); !saved) return report(saved.error());
    const Json output{{"ok", true}, {"document", id_string(project.id())}, {"revision", project.revision()},
                      {"operations", std::move(receipts)}};
    std::cout << output.dump() << '\n';
    return 0;
}

} // namespace

#ifdef FOUNDATION_PYTHON
PythonScriptPlan prepare_python_script(const Project& project, std::string_view script) {
    namespace py = pybind11;
    PythonScriptPlan plan{false, {project.id(), project.revision()}, {}, {}};
    if (script.size() > 1024 * 1024 || script.find('\0') != script.npos) {
        plan.output = "Expected a trusted script of at most 1 MiB without NUL bytes";
        return plan;
    }
    const auto snapshot = ProjectFormat::encode(project);
    if (!snapshot) {
        plan.output = snapshot.error().detail;
        return plan;
    }
    std::optional<py::scoped_interpreter> interpreter;
    try {
        PyConfig config;
        PyConfig_InitIsolatedConfig(&config);
        config.site_import = 0;
        config.install_signal_handlers = 0;
        config.write_bytecode = 0;
#ifdef __APPLE__
        Dl_info python_image{};
        if (dladdr(reinterpret_cast<const void*>(&Py_GetVersion), &python_image) && python_image.dli_fname) {
            const auto home = std::filesystem::path(python_image.dli_fname).parent_path();
            if (home.filename() == "DynaMoPython" && home.parent_path().filename() == "Resources") {
                const auto status = PyConfig_SetBytesString(&config, &config.home, home.c_str());
                if (PyStatus_Exception(status)) {
                    PyConfig_Clear(&config);
                    throw std::runtime_error(status.err_msg ? status.err_msg : "Cannot set bundled Python home");
                }
            }
        }
#endif
        interpreter.emplace(&config, 0, nullptr, false);
        auto json = py::module_::import("json");
        auto sys = py::module_::import("sys");
        const auto stdout_before = sys.attr("stdout").cast<py::object>();
        const auto stderr_before = sys.attr("stderr").cast<py::object>();
        auto output = py::module_::import("io").attr("StringIO")();
        py::dict scope;
        py::list commands;
        std::string encoded_commands;
        scope["snapshot"] = json.attr("loads")(*snapshot);
        scope["submit"] = py::cpp_function([json, commands](const py::list& items) {
            if (items.size() > 4096 || commands.size() + items.size() > 4096)
                throw py::value_error("A transaction may stage at most 4096 commands");
            // Copy out user-owned containers so later script mutations cannot change staged commands.
            commands.attr("extend")(json.attr("loads")(json.attr("dumps")(items)));
        });
        sys.attr("stdout") = output;
        sys.attr("stderr") = output;
        try {
            py::exec(std::string(script), scope);
            encoded_commands = json.attr("dumps")(commands).cast<std::string>();
        } catch (...) {
            sys.attr("stdout") = stdout_before;
            sys.attr("stderr") = stderr_before;
            plan.output = output.attr("getvalue")().cast<std::string>();
            throw;
        }
        sys.attr("stdout") = stdout_before;
        sys.attr("stderr") = stderr_before;
        plan.output = output.attr("getvalue")().cast<std::string>();
        if (encoded_commands.size() > ProjectFormat::max_bytes)
            throw BadInput{"Staged transaction exceeds the size limit"};
        plan.commands = std::move(encoded_commands);
        const auto copy = ProjectFormat::decode(*snapshot);
        if (!copy) throw BadInput{copy.error().detail};
        if (!commands.empty()) {
            const auto validated = operation(**copy, Json{{"commands", parse(plan.commands)}}, plan.context);
            if (!validated) throw BadInput{validated.error().detail};
        }
        plan.ok = true;
    } catch (const py::error_already_set& error) {
        plan.output += error.what();
    } catch (const BadInput& error) {
        plan.output += error.detail;
    } catch (const std::exception& error) {
        plan.output += error.what();
    }
    return plan;
}

ProjectResult<std::vector<ProjectCommand>> python_script_commands(const PythonScriptPlan& plan) {
    if (!plan.ok) return std::unexpected(ProjectError{ProjectErrorCode::malformed, "No validated script plan"});
    try {
        return commands_from(parse(plan.commands));
    } catch (const BadInput& error) {
        return std::unexpected(ProjectError{ProjectErrorCode::malformed, error.detail});
    } catch (const Json::exception& error) {
        return std::unexpected(ProjectError{ProjectErrorCode::malformed, error.what()});
    }
}

ProjectResult<EditReceipt> apply_python_script(Project& project, const PythonScriptPlan& plan) {
    if (!plan.ok || !plan.context.document || !plan.context.revision)
        return std::unexpected(ProjectError{ProjectErrorCode::malformed, "No validated script plan"});
    try {
        return operation(project, Json{{"commands", parse(plan.commands)}}, plan.context);
    } catch (const BadInput& error) {
        return std::unexpected(ProjectError{ProjectErrorCode::malformed, error.detail});
    } catch (const Json::exception& error) {
        return std::unexpected(ProjectError{ProjectErrorCode::malformed, error.what()});
    }
}
#endif

int project_cli(int argc, char** argv) {
    const std::string_view action = argv[1];
    const bool extra = action == "save-as" || action == "refresh-rig";
    const bool sample = action == "sample-animation";
#ifdef FOUNDATION_PYTHON
    if (action == "script") {
        if (argc != 5 || (std::string_view(argv[4]) != "--dry-run" && std::string_view(argv[4]) != "--apply"))
            return report({ProjectErrorCode::malformed, "Expected script PROJECT SCRIPT --dry-run|--apply"});
        const auto project_file = std::filesystem::path(argv[2]);
        const auto project = ProjectFormat::load(project_file);
        if (!project) return report(project.error());
        std::ifstream input(argv[3], std::ios::binary);
        std::string script(1024 * 1024 + 1, '\0');
        if (!input) return report({ProjectErrorCode::io, "Cannot open trusted script"});
        input.read(script.data(), static_cast<std::streamsize>(script.size()));
        if (input.bad()) return report({ProjectErrorCode::io, "Cannot read trusted script"});
        script.resize(static_cast<std::size_t>(input.gcount()));
        const auto plan = prepare_python_script(**project, script);
        if (!plan.ok) return report({ProjectErrorCode::malformed, plan.output});
        const bool apply = std::string_view(argv[4]) == "--apply";
        if (apply && plan.commands != "[]") {
            const auto applied = apply_python_script(**project, plan);
            if (!applied) return report(applied.error());
            const auto saved = ProjectFormat::save(**project, project_file);
            if (!saved) return report(saved.error());
        }
        std::cout << Json{{"ok", true}, {"applied", apply}, {"output", plan.output}, {"commands", parse(plan.commands)}}.dump() << '\n';
        return 0;
    }
#endif
    const bool runtime_export = action == "export-runtime";
    if (argc < (runtime_export ? 6 : sample ? 5 : extra ? 4 : 3) ||
        argc > (runtime_export || sample ? 6 : extra || action == "new" ? 4 : 3)) {
        return report({ProjectErrorCode::malformed, "Expected an action and project file"});
    }
    const std::filesystem::path path(argv[2]);
    try {
        if (action == "new") {
            std::error_code error;
            if (std::filesystem::exists(path, error)) return report({ProjectErrorCode::duplicate, "Project file exists"});
            if (error) return report({ProjectErrorCode::io, "Could not inspect the project path"});
            Project project;
            if (argc == 4) {
                const auto renamed = project.execute(UpdateMetadata{{argv[3], {}}});
                if (!renamed) return report(renamed.error());
            }
            if (const auto saved = ProjectFormat::save(project, path); !saved) return report(saved.error());
            std::cout << Json{{"ok", true}, {"document", id_string(project.id())}, {"revision", project.revision()}}.dump()
                      << '\n';
            return 0;
        }
        const auto loaded = ProjectFormat::load(path);
        if (!loaded) return report(loaded.error());
        auto& project = **loaded;
        if (action == "edit") return edit(project, path);
        const auto directory = path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
        if (runtime_export) {
            const std::string_view format = argv[4];
            if (format != "json" && format != "binary")
                return report({ProjectErrorCode::malformed, "Expected json or binary runtime encoding"});
            const auto bytes = RuntimePackage::encode(project, parse_object_id(argv[3]), argv[5],
                format == "json" ? RuntimeEncoding::json : RuntimeEncoding::binary);
            if (!bytes) return report(bytes.error());
#ifdef _WIN32
            if (_setmode(_fileno(stdout), _O_BINARY) == -1)
                return report({ProjectErrorCode::io, "Cannot select binary output mode"});
#endif
            std::cout.write(bytes->data(), static_cast<std::streamsize>(bytes->size()));
            return std::cout ? 0 : 1;
        }
        if (sample) {
            const auto clip = compile_animation(project, parse_object_id(argv[3]));
            if (!clip) return report(clip.error());
            const std::string_view text = argv[4];
            AnimationTick tick{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), tick);
            if (error != std::errc{} || end != text.data() + text.size())
                return report({ProjectErrorCode::malformed,"Expected an integer tick"});
            std::unique_ptr<RigPose> pose;
            std::shared_ptr<const CompiledRig> rig;
            if (argc == 6) {
                CharacterRigCache cache;
                const auto character = cache.resolve(project, parse_object_id(argv[5]));
                if (!character) return report(character.error());
                rig = character->definition;
                pose = std::make_unique<RigPose>(rig, character->skin, character->regions, character->controls, character->mesh_weights);
            } else {
                const auto master = compile_rig(project, (*clip)->clip().rig);
                if (!master) return report(master.error());
                rig = *master;
                pose = std::make_unique<RigPose>(rig);
            }
            AnimationMixer mixer;
            const AnimationLayer layer{clip->get(), tick};
            if (const auto result = mixer.sample(*pose, std::span{&layer, std::size_t{1}}); !result)
                return report(result.error());
            auto bones = Json::array();
            for (std::size_t i = 0; i < pose->world().size(); ++i)
                bones.push_back({{"id",id_string(rig->bones()[i].id)},{"world",transform(pose->world()[i])}});
            Json response{{"ok", true}, {"tick", std::clamp(tick, AnimationTick{}, (*clip)->clip().duration)},
                          {"bones", std::move(bones)}};
            if (!pose->meshes().empty()) {
                auto meshes = Json::array();
                for (const auto& attachment : pose->meshes()) {
                    auto positions = Json::array();
                    const auto points = pose->mesh_positions(attachment.id);
                    for (std::size_t i = 0; i < points.size(); ++i) {
                        const auto vertex = attachment.definition->vertices()[i].id;
                        positions.push_back({{"id", id_string(ObjectId{vertex.scope, vertex.sequence})},
                                             {"position", {points[i].x, points[i].y}}});
                    }
                    meshes.push_back({{"attachment", id_string(attachment.id)},
                                      {"mesh", id_string(attachment.definition->id())},
                                      {"topology_revision", attachment.definition->topology_revision()},
                                      {"vertices", std::move(positions)}});
                }
                response["meshes"] = std::move(meshes);
            }
            std::cout << response.dump() << '\n';
            return 0;
        }
        if (action == "save-as") {
            const auto destination = std::filesystem::path(argv[3]);
            std::error_code error;
            if (std::filesystem::exists(destination, error))
                return report({ProjectErrorCode::duplicate, "Destination project exists"});
            if (error) return report({ProjectErrorCode::io, error.message()});
            if (const auto copied = ProjectFormat::save_as(project, directory, destination); !copied)
                return report(copied.error());
            std::cout << Json{{"ok", true}, {"document", id_string(project.id())}, {"revision", project.revision()}}.dump() << '\n';
            return 0;
        }
        if (action == "refresh-rig") {
            const auto id = parse_object_id(argv[3]);
            if (const auto updated = ProjectFormat::refresh_rig_dependency(project, id, directory, {project.id(), project.revision()}); !updated)
                return report(updated.error());
            if (const auto saved = ProjectFormat::save(project, path); !saved) return report(saved.error());
            std::cout << Json{{"ok", true}, {"document", id_string(project.id())}, {"revision", project.revision()}}.dump() << '\n';
            return 0;
        }
        if (action == "inspect") {
            const auto encoded = ProjectFormat::encode(project);
            if (!encoded) return report(encoded.error());
            std::cout << *encoded;
            return 0;
        }
        std::map<DocumentId, AssetId> pins;
        for (const auto id : project.children()) {
            const auto record = project.object(id);
            const auto* link = std::get_if<CharacterDefinition>(&record->rig);
            if (!link || !link->external) continue;
            const auto [known, inserted] = pins.emplace(link->external->document, record->asset);
            if (!inserted && known->second != record->asset)
                return report({ProjectErrorCode::duplicate, "External rig document identity occurs at distinct asset paths"});
            if (const auto resolved = ProjectFormat::load_rig_dependency(project, id, directory); !resolved)
                return report(resolved.error());
        }
        const auto missing = project.missing_assets(directory);
        if (!missing) return report(missing.error());
        std::cout << Json{{"ok", true}, {"document", id_string(project.id())}, {"revision", project.revision()},
                          {"missing_assets", encode_ids(*missing)}}.dump() << '\n';
        return 0;
    } catch (const BadInput& error) {
        return report({ProjectErrorCode::malformed, error.detail});
    } catch (const Json::exception& error) {
        return report({ProjectErrorCode::malformed, error.what()});
    }
}

} // namespace foundation
