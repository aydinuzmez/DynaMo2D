#include <foundation/animation.hpp>
#include <foundation/runtime_package.hpp>
#include <foundation/skeleton.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

#if defined(_WIN32)
#define DYNAMO_HOST_API __declspec(dllexport)
#else
#define DYNAMO_HOST_API __attribute__((visibility("default")))
#endif

// Validation entry point for hosts that supply the complete package bytes.
// Returns the bone count, or zero when decoding, compilation or sampling fails.
extern "C" DYNAMO_HOST_API std::size_t dynamo_runtime_validate(const char* bytes, std::size_t length,
                                                              int binary, std::int64_t tick) noexcept {
    if (!bytes || !length || (binary != 0 && binary != 1)) return 0;
    try {
        using namespace foundation;
        auto package = RuntimePackage::decode(std::string_view(bytes, length),
            binary ? RuntimeEncoding::binary : RuntimeEncoding::json);
        if (!package) return 0;
        const auto rig = compile_rig(*package->project, package->rig);
        if (!rig) return 0;
        RigPose pose(*rig);
        if (!package->clips.empty()) {
            const auto clip = compile_animation(*package->project, package->clips.front());
            if (!clip) return 0;
            const AnimationLayer layer{clip->get(), tick};
            AnimationMixer mixer;
            if (!mixer.sample(pose, std::span{&layer, 1})) return 0;
        }
        return pose.world().size();
    } catch (...) {
        return 0;
    }
}

// The host reports decoded PNG dimensions, keeping texture loading platform-owned.
using DynamoPageDimensions = int (*)(const char*, std::uint32_t*, std::uint32_t*);
extern "C" DYNAMO_HOST_API std::size_t dynamo_runtime_validate_atlas(
    const char* bytes, std::size_t length, int binary,
    const char* manifest, std::size_t manifest_length, DynamoPageDimensions dimensions) noexcept {
    if (!bytes || !length || !manifest || !manifest_length || !dimensions || (binary != 0 && binary != 1)) return 0;
    try {
        using namespace foundation;
        const auto package = RuntimePackage::decode(std::string_view(bytes, length),
            binary ? RuntimeEncoding::binary : RuntimeEncoding::json);
        if (!package) return 0;
        const auto regions = package->resolve_atlas(std::string_view(manifest, manifest_length),
            [dimensions](std::string_view page) -> std::optional<std::pair<std::uint32_t, std::uint32_t>> {
                const std::string name(page);
                std::uint32_t width{}, height{};
                if (!dimensions(name.c_str(), &width, &height)) return {};
                return std::pair{width, height};
            });
        return regions ? regions->size() : 0;
    } catch (...) {
        return 0;
    }
}

// Samples the single-region host test fixture. The caller supplies storage for
// the two world coordinates and receives success only for an atlas-bound region.
using DynamoBindRegion = int (*)(const char*, std::uint32_t, std::uint32_t,
                                 std::uint32_t, std::uint32_t, int);
extern "C" DYNAMO_HOST_API int dynamo_runtime_sample_bound_region_fixture(
    const char* bytes, std::size_t length, int binary, std::int64_t tick,
    const char* manifest, std::size_t manifest_length, double* xy, DynamoPageDimensions dimensions, DynamoBindRegion bind) noexcept {
    if (!bytes || !length || !manifest || !manifest_length || !xy || (binary != 0 && binary != 1)) return 0;
    try {
        using namespace foundation;
        const auto package = RuntimePackage::decode(std::string_view(bytes, length),
            binary ? RuntimeEncoding::binary : RuntimeEncoding::json);
        if (!package || package->clips.size() != 1) return 0;
        RuntimePackage::AtlasPageSize page_size;
        if (dimensions) {
            page_size = [dimensions](std::string_view page) -> std::optional<std::pair<std::uint32_t, std::uint32_t>> {
                const std::string name(page);
                std::uint32_t width{}, height{};
                if (!dimensions(name.c_str(), &width, &height)) return {};
                return std::pair{width, height};
            };
        }
        const auto atlas = package->resolve_atlas(std::string_view(manifest, manifest_length), page_size);
        const auto clip = compile_animation(*package->project, package->clips.front());
        const auto rig = compile_rig(*package->project, package->rig);
        if (!atlas || !clip || !rig) return 0;
        RigPose pose(*rig);
        const AnimationLayer layer{clip->get(), tick};
        AnimationMixer mixer;
        if (!mixer.sample(pose, std::span{&layer, 1}) || pose.regions().size() != 1) return 0;
        const auto& region = pose.regions().front();
        const auto mapped = atlas->find(region.asset);
        if (mapped == atlas->end()) return 0;
        const auto& rect = mapped->second;
        if (bind && !bind(rect.page.c_str(), rect.x, rect.y, rect.width, rect.height, rect.rotated_clockwise))
            return 0;
        xy[0] = region.world.translation.x;
        xy[1] = region.world.translation.y;
        return 1;
    } catch (...) {
        return 0;
    }
}

extern "C" DYNAMO_HOST_API int dynamo_runtime_sample_region_fixture(
    const char* bytes, std::size_t length, int binary, std::int64_t tick,
    const char* manifest, std::size_t manifest_length, double* xy) noexcept {
    return dynamo_runtime_sample_bound_region_fixture(
        bytes, length, binary, tick, manifest, manifest_length, xy, nullptr, nullptr);
}
