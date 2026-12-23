#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace foundation {

/// Written guidance for an agent, from a JSON manifest.
struct Skill {
    std::string name, version, prompt;
    /// Trusted Python. Only the headless host can run it, and only when its operator names the skill.
    std::string script{};
    /// Names and exact versions of other skills.
    std::map<std::string, std::string> dependencies{};
    /// One sentence for lists.
    std::string description{};
    bool operator==(const Skill&) const = default;
};
/// Limits for the manifest files of a project.
inline constexpr std::size_t max_skill_file = 64 * 1024, max_project_skills = 64;
using Skills = std::map<std::string, Skill>;

/// Adds the skill of a manifest. False when it cannot be read or the name is taken.
[[nodiscard]] bool add_skill(Skills& skills, std::string_view manifest);
/// The manifests of mcp/skills, built into the program.
[[nodiscard]] std::span<const std::span<const unsigned char>> shipped_skills();
/// The same skills, ready to use.
[[nodiscard]] Skills read_shipped_skills();
/// The text of a manifest file of at most 64 KiB.
[[nodiscard]] std::optional<std::string> read_skill_file(const std::filesystem::path& file);
/// The manifests in the .dynamo-skills folder of a project, in the order of their names. Links are not followed. Empty
/// without the folder, and nothing when the folder is a link, cannot be read, or has a linked file or more than 64 files.
[[nodiscard]] std::optional<std::vector<std::filesystem::path>> project_skill_files(const std::filesystem::path& project_folder);
/// The skills in `chosen` whose needs are chosen too, with the right versions.
[[nodiscard]] Skills usable_skills(const Skills& chosen);

} // namespace foundation
