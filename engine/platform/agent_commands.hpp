#pragma once

#include "foundation/project.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace foundation {

/// The commands that a connected agent can propose, as JSON. These are new objects, new names, and changed rig parts and
/// keys. Every other command is refused in both directions, so a connection cannot delete, move files or change settings.
[[nodiscard]] ProjectResult<std::string> encode_agent_commands(std::span<const ProjectCommand> commands);
[[nodiscard]] ProjectResult<std::vector<ProjectCommand>> decode_agent_commands(std::string_view text);

inline constexpr std::size_t max_agent_commands = 512;

} // namespace foundation
