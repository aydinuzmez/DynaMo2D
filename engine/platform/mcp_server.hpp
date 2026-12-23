#pragma once

#include <filesystem>

namespace foundation {

/// Serves a project file to an agent over standard input and output: mcp PROJECT [options], or mcp --live.
[[nodiscard]] int mcp_server(int argc, char** argv);
/// Serves the open project of a running editor. Proposals become cards in its Agent panel. `folder` is where running
/// editors listen, normally agent_folder().
[[nodiscard]] int mcp_live(const std::filesystem::path& folder);

} // namespace foundation
