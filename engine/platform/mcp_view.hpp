#pragma once

#include "mcp_animation.hpp"

#include <filesystem>

namespace foundation::mcp {

/// A picture for the agent, with what it shows.
struct View {
    std::vector<std::uint8_t> png;
    Json report;
};
/// Draws frames of a clip side by side with one camera, from {frames, character, focus, bones}. Without a clip it draws
/// the setup of `rig`. Reads the images of the project next to `file` and writes nothing.
[[nodiscard]] View view_frames(const Project& project, const std::filesystem::path& file, ObjectId rig, ObjectId clip, const Json& request);

} // namespace foundation::mcp
