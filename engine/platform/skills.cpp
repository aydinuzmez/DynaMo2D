#include "skills.hpp"

#include "../scene/project_json.hpp"

#include <algorithm>
#include <fstream>

namespace foundation {
namespace {
using Json = nlohmann::json;
constexpr std::size_t max_manifest = 64 * 1024, max_files = 64;

/// A prompt is one text or a list of its lines, which keeps long skills readable.
std::string prompt_text(const Json& prompt) {
    if (!prompt.is_array()) return prompt.get<std::string>();
    std::string text;
    for (const auto& line : prompt) text += line.get<std::string>() + '\n';
    return text;
}
} // namespace

bool add_skill(Skills& skills, std::string_view manifest) {
    try {
        const auto entry = project_json::parse(manifest);
        Skill skill{entry.at("name").get<std::string>(), entry.at("version").get<std::string>(), prompt_text(entry.at("prompt")),
                    entry.value("script", std::string{}), entry.value("dependencies", std::map<std::string, std::string>{}),
                    entry.value("description", std::string{})};
        if (skill.name.empty() || skill.version.empty()) return false;
        auto name = skill.name;
        return skills.emplace(std::move(name), std::move(skill)).second;
    } catch (const project_json::BadInput&) {
        return false;
    } catch (const Json::exception&) {
        return false;
    }
}

Skills read_shipped_skills() {
    Skills skills;
    for (const auto text : shipped_skills())
        static_cast<void>(add_skill(skills, {reinterpret_cast<const char*>(text.data()), text.size()}));
    return skills;
}

std::optional<std::string> read_skill_file(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) return {};
    std::string body(max_manifest + 1, '\0');
    input.read(body.data(), static_cast<std::streamsize>(body.size()));
    if (input.bad() || input.gcount() > static_cast<std::streamsize>(max_manifest)) return {};
    body.resize(static_cast<std::size_t>(input.gcount()));
    return body;
}

std::optional<std::vector<std::filesystem::path>> project_skill_files(const std::filesystem::path& project_folder) {
    const auto folder = project_folder / ".dynamo-skills";
    std::vector<std::filesystem::path> files;
    std::error_code error;
    const auto status = std::filesystem::symlink_status(folder, error);
    if (status.type() == std::filesystem::file_type::not_found) return files;
    if (error || !std::filesystem::is_directory(status)) return {};
    for (auto item = std::filesystem::directory_iterator(folder, error);
         !error && item != std::filesystem::directory_iterator{}; item.increment(error)) {
        if (item->path().extension() != ".json") continue;
        if (!std::filesystem::is_regular_file(item->symlink_status(error)) || error || files.size() >= max_files) return {};
        files.push_back(item->path());
    }
    if (error) return {};
    std::ranges::sort(files);
    return files;
}

Skills usable_skills(const Skills& chosen) {
    // A skill counts once everything it needs counts. A circle of needs never starts.
    Skills usable;
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& [name, skill] : chosen) {
            if (usable.contains(name)) continue;
            const bool ready = std::ranges::all_of(skill.dependencies, [&](const auto& need) {
                const auto found = usable.find(need.first);
                return found != usable.end() && found->second.version == need.second;
            });
            if (ready) grew = usable.emplace(name, skill).second;
        }
    }
    return usable;
}

} // namespace foundation
