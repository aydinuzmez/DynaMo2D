#pragma once

#include <span>

namespace foundation {

/// The skill manifests of mcp/skills, built into the program.
[[nodiscard]] std::span<const std::span<const unsigned char>> shipped_skills();

} // namespace foundation
