#include "foundation/project_format.hpp"
#include "../scene/project_json.hpp"
#include <algorithm>
#include <iostream>
#include <fstream>
#include <utility>
#ifdef FOUNDATION_PYTHON
#include "python_script.hpp"
#endif

namespace foundation {
namespace {
using Json = nlohmann::json;
constexpr std::string_view uri = "dynamo://project/snapshot";
constexpr std::size_t max_message = 64 * 1024;

void send(const Json& response) { std::cout << response.dump() << '\n' << std::flush; }

struct Skill {
    std::string name, version, prompt, script;
    std::map<std::string, std::string> dependencies;
    /// One sentence for lists.
    std::string description{};
};
/// A prompt is one text or a list of its lines, which keeps long skills readable.
std::string skill_prompt(const Json& prompt) {
    if (!prompt.is_array()) return prompt.get<std::string>();
    std::string text;
    for (const auto& line : prompt) text += line.get<std::string>() + '\n';
    return text;
}
class Session {
public:
    Session(std::unique_ptr<Project> project, std::filesystem::path file, bool apply, std::string script_skill, std::map<std::string, Skill> skills)
        : project_(std::move(project)), file_(std::move(file)), apply_(apply), script_skill_(std::move(script_skill)), skills_(std::move(skills)) {}

    static Json content(std::string text, bool failed = false) {
        return {{"content", Json::array({{{"type", "text"}, {"text", std::move(text)}}})}, {"isError", failed}};
    }

    Json stage(const Json& commands) {
        pending_.clear();
        if (!commands.is_array() || commands.empty() || commands.size() > 256)
            return content("Expected 1–256 rename commands.", true);
        std::vector<ProjectCommand> staged;
        for (const auto& command : commands) {
            if (!command.is_object() || command.size() != 3 || command.value("type", Json{}) != "rename" ||
                !command.value("id", Json{}).is_string() || !command.value("name", Json{}).is_string())
                return content("This session accepts only typed rename commands.", true);
            const auto object = parse_object_id(command.at("id").get<std::string>());
            if (!object || !project_->object(object)) return content("Unknown object identity.", true);
            staged.emplace_back(RenameObject{object, command.at("name").get<std::string>()});
        }
        const auto encoded = ProjectFormat::encode(*project_);
        if (!encoded) return content(encoded.error().detail, true);
        auto clone = ProjectFormat::decode(*encoded);
        if (!clone) return content(clone.error().detail, true);
        const auto validated = (*clone)->execute(staged, {project_->id(), project_->revision()});
        if (!validated) return content(validated.error().detail, true);
        pending_ = std::move(staged);
        ++plan_id_;
        return content(Json{{"plan", plan_id_}, {"document", id_string(project_->id())},
                            {"revision", project_->revision()}, {"commands", commands}}.dump());
    }

    Json apply_plan(const Json& args) {
        if (!apply_) return content("Apply permission was not granted at startup.", true);
        if (pending_.empty() || args.value("plan", Json{}) != plan_id_)
            return content("A current preview plan is required.", true);
        const auto commands = std::exchange(pending_, {});
        auto current = ProjectFormat::load(file_);
        if (!current) return content(current.error().detail, true);
        if ((*current)->id() != project_->id() || (*current)->revision() != project_->revision())
            return content("The project changed. Restart the session and preview again.", true);
        const auto result = (*current)->execute(commands, {project_->id(), project_->revision()});
        if (!result) return content(result.error().detail, true);
        if (const auto saved = ProjectFormat::save(**current, file_); !saved)
            return content(saved.error().detail, true);
        project_ = std::move(*current);
        return content(Json{{"revision", project_->revision()}, {"applied", true}}.dump());
    }

    void receive(const Json& request) {
        const auto id = request.is_object() ? request.value("id", Json{}) : Json{};
        const auto error = [&](int code, const char* message) {
            send({{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}});
        };
        if (!request.is_object() || request.value("jsonrpc", Json{}) != "2.0" ||
            !request.value("method", Json{}).is_string() ||
            (!id.is_null() && !id.is_string() && !id.is_number_integer())) {
            error(-32600, "Invalid request");
            return;
        }
        const auto method = request.at("method").get<std::string>();
        if (!request.contains("id")) {
            if (method == "notifications/initialized" && initialized_) ready_ = true;
            return;
        }
        const auto snapshot = [&] { const auto encoded = ProjectFormat::encode(*project_); return encoded.value_or(""); };
        const auto params = request.value("params", Json::object());
        if (!params.is_object()) { error(-32602, "Invalid parameters"); return; }
        Json result;
        if (method == "initialize" && !initialized_) {
            if (!params.value("protocolVersion", Json{}).is_string()) {
                error(-32602, "Expected a protocol version");
                return;
            }
            initialized_ = true;
            result = {{"protocolVersion", "2025-06-18"}, {"serverInfo", {{"name", "DynaMo2D"}, {"version", "0.1.0"}}},
                      {"capabilities", {{"resources", Json::object()}, {"tools", Json::object()}, {"prompts", Json::object()}}}};
        } else if (method == "ping") {
            result = Json::object();
        } else if (!ready_) {
            error(-32000, "Session is not initialized");
            return;
        } else if (method == "resources/list") {
            result = {{"resources", Json::array({{{"uri", uri}, {"name", "Project snapshot"},
                                                   {"mimeType", "application/json"}}})}};
        } else if (method == "resources/read" && params.value("uri", Json{}) == uri) {
            result = {{"contents", Json::array({{{"uri", uri}, {"mimeType", "application/json"},
                                                 {"text", snapshot()}}})}};
        } else if (method == "prompts/list") {
            auto prompts = Json::array();
            for (const auto& [name, skill] : skills_)
                prompts.push_back({{"name", name}, {"description",
                    skill.description.empty() ? "Skill version " + skill.version : skill.description + " (version " + skill.version + ")"}});
            result = {{"prompts", std::move(prompts)}};
        } else if (method == "prompts/get" && params.value("name", Json{}).is_string() && skills_.contains(params.at("name").get<std::string>())) {
            const auto& skill = skills_.at(params.at("name").get<std::string>());
            result = {{"messages", Json::array({{{"role", "user"}, {"content", {{"type", "text"}, {"text", skill.prompt}}}}})}};
        } else if (method == "tools/list") {
            const auto tool = [](const char* name, const char* description, Json properties, Json required) {
                return Json{{"name", name}, {"description", description}, {"inputSchema",
                    {{"type", "object"}, {"properties", std::move(properties)},
                     {"required", std::move(required)}, {"additionalProperties", false}}}};
            };
            auto tools = Json::array();
            tools.push_back(tool("inspect_project", "Read project state", Json::object(), Json::array()));
            tools.push_back(tool("preview_rename", "Validate a batch against a private snapshot",
                {{"commands", {{"type", "array"}, {"items", {{"type", "object"}}}}}}, Json::array({"commands"})));
            if (apply_) tools.push_back(tool("apply_plan", "Apply a specific reviewed plan",
                {{"plan", {{"type", "integer"}}}}, Json::array({"plan"})));
            if (!script_skill_.empty())
                tools.push_back(tool("preview_skill", "Run the explicitly authorized trusted script and preview edits", Json::object(), Json::array()));
            result = {{"tools", std::move(tools)}};
        } else if (method == "tools/call") {
            const auto name = params.value("name", Json{});
            const auto args = params.value("arguments", Json::object());
            if (!args.is_object()) { error(-32602, "Expected tool arguments"); return; }
            if (name == "inspect_project" && args.empty()) result = content(snapshot());
            else if (name == "preview_rename" && args.size() == 1) result = stage(args.value("commands", Json{}));
            else if (name == "apply_plan" && args.size() == 1) result = apply_plan(args);
            else if (name == "preview_skill" && args.empty()) {
                pending_.clear();
                result = content("Skill script permission was not granted.", true);
#ifdef FOUNDATION_PYTHON
                if (!script_skill_.empty()) {
                    const auto script = prepare_python_script(*project_, skills_.at(script_skill_).script);
                    result = script.ok ? stage(Json::parse(script.commands)) : content(script.output, true);
                }
#endif
            } else { error(-32602, "Unsupported tool"); return; }
        } else {
            error(method == "resources/read" || method == "tools/call" ? -32602 : -32601, "Unsupported request");
            return;
        }
        send({{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}});
    }

private:
    std::unique_ptr<Project> project_;
    std::filesystem::path file_;
    bool apply_{};
    std::string script_skill_;
    std::map<std::string, Skill> skills_;
    std::uint64_t plan_id_{};
    std::vector<ProjectCommand> pending_;
    bool initialized_{};
    bool ready_{};
};
} // namespace

int mcp_server(int argc, char** argv) {
    if (argc < 3) { std::cerr << "Expected mcp PROJECT [--allow-apply] [--skill MANIFEST] [--allow-skill-script NAME]\n"; return 2; }
    const std::filesystem::path file(argv[2]);
    bool apply = false;
    std::string script_skill;
    std::map<std::string, Skill> skills{
        {"technical", {"technical", "1", "Inspect the project structure before proposing changes.", {}, {}}},
        {"artistic", {"artistic", "1", "Describe the intended animation pose and timing before editing.", {}, {}}},
        {"evaluation", {"evaluation", "1", "Inspect the current project and report observable results.", {}, {}}},
        {"refinement", {"refinement", "1", "Propose a small revision and preview its commands before Apply.", {}, {}}}};
    const auto load_skill = [&](const std::filesystem::path& manifest) {
        std::ifstream input(manifest, std::ios::binary);
        std::string body(max_message + 1, '\0');
        if (!input) return false;
        input.read(body.data(), static_cast<std::streamsize>(body.size()));
        if (input.bad() || input.gcount() > static_cast<std::streamsize>(max_message)) return false;
        body.resize(static_cast<std::size_t>(input.gcount()));
        try {
            const auto entry = project_json::parse(body);
            Skill skill{entry.at("name").get<std::string>(), entry.at("version").get<std::string>(),
                skill_prompt(entry.at("prompt")), entry.value("script", std::string{}),
                entry.value("dependencies", std::map<std::string, std::string>{}), entry.value("description", std::string{})};
            if (skill.name.empty() || skill.version.empty() || skills.contains(skill.name)) return false;
            const auto name = skill.name;
            skills.emplace(name, std::move(skill));
            return true;
        } catch (const project_json::BadInput&) { return false; }
          catch (const Json::exception&) { return false; }
    };
    for (int i = 3; i < argc; ++i) {
        const std::string_view option(argv[i]);
        if (option == "--allow-apply") apply = true;
        else if (option == "--allow-skill-script" && i + 1 < argc && script_skill.empty())
            script_skill = argv[++i];
        else if (option == "--skill" && i + 1 < argc) {
            if (!load_skill(argv[++i])) return 2;
        } else if (option == "--project-skills") {
            const auto folder = file.parent_path() / ".dynamo-skills";
            std::error_code error;
            const auto status = std::filesystem::symlink_status(folder, error);
            if (error || !std::filesystem::is_directory(status)) return 2;
            std::vector<std::filesystem::path> manifests;
            for (auto iter = std::filesystem::directory_iterator(folder, error);
                 !error && iter != std::filesystem::directory_iterator{}; iter.increment(error)) {
                if (iter->path().extension() != ".json") continue;
                if (!std::filesystem::is_regular_file(iter->symlink_status(error)) || error ||
                    manifests.size() >= 64) return 2;
                manifests.push_back(iter->path());
            }
            if (error) return 2;
            std::ranges::sort(manifests);
            for (const auto& manifest : manifests)
                if (!load_skill(manifest)) return 2;
        } else return 2;
    }
    for (const auto& [name, skill] : skills) {
        for (const auto& [dependency, version] : skill.dependencies) {
            const auto found = skills.find(dependency);
            if (dependency == name || found == skills.end() || found->second.version != version) {
                std::cerr << "Unresolved skill dependency.\n";
                return 2;
            }
        }
    }
#ifndef FOUNDATION_PYTHON
    if (!script_skill.empty()) { std::cerr << "Skill scripts require Python support.\n"; return 2; }
#endif
    if (!script_skill.empty() && (!skills.contains(script_skill) || skills.at(script_skill).script.empty()))
        return 2;
    auto project = ProjectFormat::load(file);
    if (!project) { std::cerr << project.error().detail << '\n'; return 1; }
    if (apply) std::cerr << "Apply grants this client rename authority. Use a single project writer.\n";
    if (!script_skill.empty()) std::cerr << "Authorized skill preview executes trusted Python with host OS permissions.\n";
    Session session(std::move(*project), file, apply, std::move(script_skill), std::move(skills));
    std::string line;
    while (std::cin) {
        line.clear();
        bool oversized = false;
        for (int ch; (ch = std::cin.get()) != EOF && ch != '\n';) {
            if (line.size() < max_message) line.push_back(static_cast<char>(ch));
            else oversized = true;
        }
        if (!std::cin && line.empty()) break;
        if (!oversized) {
            try {
                session.receive(project_json::parse(line));
                continue;
            } catch (const project_json::BadInput&) {} catch (const Json::exception&) {}
        }
        send({{"jsonrpc", "2.0"}, {"id", nullptr}, {"error", {{"code", -32700}, {"message", "Malformed or oversized JSON"}}}});
    }
    return std::cin.bad() ? 1 : 0;
}
} // namespace foundation
