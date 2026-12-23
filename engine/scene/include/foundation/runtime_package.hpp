#pragma once

#include "foundation/project.hpp"
#include <functional>

namespace foundation {

enum class RuntimeEncoding { json, binary };
/// Version one has no audio. A clip with sound is refused, or written without it.
enum class RuntimeAudio { refuse, leave_out };

struct RuntimeAtlasRegion {
    std::string page;
    std::uint32_t x, y, width, height;
    std::uint32_t source_width, source_height, trim_x, trim_y, trim_width, trim_height;
    bool rotated_clockwise;
};

/// Version-one immutable payload. Atlas paths are relative to the package directory.
struct RuntimePackage {
    static constexpr unsigned version = 1;
    std::unique_ptr<Project> project;
    ObjectId rig;
    std::vector<ObjectId> clips;
    std::string atlas;

    /// Resolve package asset IDs to portable page names and trimmed rectangles.
    /// Page names are relative to the manifest directory. A host can supply
    /// dimensions from decoded PNG pages to validate every referenced rectangle.
    using AtlasPageSize = std::function<std::optional<std::pair<std::uint32_t, std::uint32_t>>(std::string_view)>;
    [[nodiscard]] ProjectResult<std::map<AssetId, RuntimeAtlasRegion>> resolve_atlas(std::string_view manifest, const AtlasPageSize& page_size = {}) const;

    [[nodiscard]] static ProjectResult<std::string> encode(const Project& source, ObjectId rig,
        std::string_view atlas, RuntimeEncoding encoding, RuntimeAudio audio = RuntimeAudio::refuse);
    [[nodiscard]] static ProjectResult<RuntimePackage> decode(std::string_view bytes, RuntimeEncoding encoding);
};

} // namespace foundation
