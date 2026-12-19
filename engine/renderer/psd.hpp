#pragma once

#include "renderer/gpu_scene.hpp"

#include <algorithm>
#include <bit>
#include <expected>
#include <optional>
#include <string_view>

namespace foundation::render {

struct PsdLayer {
    std::string name;
    std::int32_t left{}, top{};
    bool visible{};
    Image image;
    std::optional<std::uint32_t> source_id{};
};

struct PsdDocument {
    std::uint32_t width{}, height{};
    std::vector<PsdLayer> layers; // Topmost first.
};

namespace psd_detail {

struct Invalid { const char* reason; };

class Reader {
  public:
    explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
    std::span<const std::uint8_t> take(std::size_t count) {
        if (count > bytes_.size()) throw Invalid{"Truncated PSD data."};
        const auto result = bytes_.first(count);
        bytes_ = bytes_.subspan(count);
        return result;
    }
    std::uint32_t number(std::size_t count) {
        std::uint32_t value = 0;
        for (const auto byte : take(count)) value = (value << 8) | byte;
        return value;
    }
    std::string_view tag() {
        const auto bytes = take(4);
        return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    }
    Reader block() { return Reader(take(number(4))); }
    std::size_t size() const { return bytes_.size(); }
  private:
    std::span<const std::uint8_t> bytes_;
};

inline void channel(Reader data, std::uint32_t width, std::uint32_t height,
                    std::vector<std::uint8_t>& rgba, std::size_t component) {
    const auto compression = data.number(2);
    if (compression > 1) throw Invalid{"PSD layer compression must be raw or PackBits."};
    std::vector<std::uint32_t> row_sizes;
    if (compression == 1) {
        row_sizes.reserve(height);
        for (std::uint32_t y = 0; y < height; ++y) row_sizes.push_back(data.number(2));
    }
    for (std::uint32_t y = 0; y < height; ++y) {
        std::size_t index = static_cast<std::size_t>(y) * width;
        const auto end = index + width;
        const auto put = [&](std::uint8_t byte) {
            if (index >= end) throw Invalid{"PSD PackBits row exceeds its width."};
            rgba[index++ * 4 + component] = byte;
        };
        if (compression == 0) {
            for (const auto byte : data.take(width)) put(byte);
        } else {
            Reader row(data.take(row_sizes[y]));
            while (row.size()) {
                const auto control = row.number(1);
                if (control < 128) {
                    for (const auto byte : row.take(control + 1)) put(byte);
                } else if (control > 128) {
                    const auto byte = static_cast<std::uint8_t>(row.number(1));
                    for (auto count = 257 - control; count > 0; --count) put(byte);
                }
            }
            if (index != end) throw Invalid{"PSD PackBits row is incomplete."};
        }
    }
    if (data.size()) throw Invalid{"Unexpected data in PSD channel."};
}

} // namespace psd_detail

/// Decode flat, normally blended 8-bit RGB PSD raster layers.
/// Uses the layer records, independent of the flattened preview.
inline std::expected<PsdDocument, std::string> decode_psd(std::span<const std::uint8_t> bytes) {
    using namespace psd_detail;
    constexpr std::size_t budget = 256 * 1024 * 1024;
    try {
        if (bytes.size() > budget) throw Invalid{"PSD input exceeds its size limit."};
        Reader file(bytes);
        if (file.tag() != "8BPS" || file.number(2) != 1) throw Invalid{"Expected a PSD version 1 file."};
        if (std::ranges::any_of(file.take(6), [](auto byte) { return byte != 0; }))
            throw Invalid{"Invalid PSD header."};
        const auto channels = file.number(2);
        const auto height = file.number(4);
        const auto width = file.number(4);
        if (channels < 3 || channels > 4 || !width || !height || width > 8192 || height > 8192 ||
            file.number(2) != 8 || file.number(2) != 3)
            throw Invalid{"Expected an 8-bit RGB or RGBA PSD within the canvas size limit."};
        if (file.block().size()) throw Invalid{"Unexpected PSD color mode data."};
        auto resources = file.block();
        while (resources.size()) {
            if (resources.tag() != "8BIM") throw Invalid{"Invalid PSD image resource."};
            const auto id = resources.number(2);
            const auto length = resources.number(1);
            resources.take(length + ((length + 1) % 2));
            const auto size = resources.number(4);
            resources.take(size);
            if (size % 2) resources.take(1);
            if (id == 1039) throw Invalid{"Embedded PSD color profiles are unsupported."};
        }
        auto mask_info = file.block();
        auto info = mask_info.block();
        if (mask_info.size() && mask_info.block().size()) throw Invalid{"PSD global masks are unsupported."};
        if (mask_info.size()) throw Invalid{"Unsupported global PSD layer metadata."};
        const auto count = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(info.number(2)));
        const auto layer_count = static_cast<std::size_t>(count < 0 ? -count : count);
        if (!layer_count || layer_count > 256) throw Invalid{"PSD must have 1 to 256 raster layers."};
        struct Plane { std::size_t component; std::uint32_t size; };
        struct LayerData { std::vector<Plane> planes; std::uint32_t opacity; };
        PsdDocument document{width, height, {}};
        std::vector<LayerData> records;
        std::size_t decoded_bytes = 0;
        for (std::size_t n = 0; n < layer_count; ++n) {
            const auto top = std::bit_cast<std::int32_t>(info.number(4));
            const auto left = std::bit_cast<std::int32_t>(info.number(4));
            const auto bottom = std::bit_cast<std::int32_t>(info.number(4));
            const auto right = std::bit_cast<std::int32_t>(info.number(4));
            const auto w = static_cast<std::int64_t>(right) - left;
            const auto h = static_cast<std::int64_t>(bottom) - top;
            if (w <= 0 || h <= 0 || w > 8192 || h > 8192) throw Invalid{"Invalid PSD raster layer bounds."};
            const auto pixels = static_cast<std::size_t>(w * h);
            if (pixels > (budget - decoded_bytes) / 4) throw Invalid{"PSD decoded layers exceed their memory budget."};
            decoded_bytes += pixels * 4;
            const auto plane_count = info.number(2);
            if (plane_count < 3 || plane_count > 4) throw Invalid{"PSD layer masks or extra channels are unsupported."};
            LayerData record{{}, 0};
            unsigned seen = 0;
            for (std::uint32_t plane = 0; plane < plane_count; ++plane) {
                const auto id = info.number(2);
                const auto size = info.number(4);
                if (id > 2 && id != 65535) throw Invalid{"Unsupported PSD layer channel."};
                const auto component = id == 65535 ? 3U : id;
                if (seen & (1U << component)) throw Invalid{"Duplicate PSD layer channel."};
                seen |= 1U << component;
                record.planes.push_back({component, size});
            }
            if ((seen & 7U) != 7U || info.tag() != "8BIM" || info.tag() != "norm")
                throw Invalid{"PSD layers must use RGB channels and Normal blend."};
            record.opacity = info.number(1);
            if (info.number(1)) throw Invalid{"PSD clipping layers are unsupported."};
            const auto flags = info.number(1);
            if ((flags & 24U) == 24U || info.number(1)) throw Invalid{"Unsupported PSD layer flags."};
            auto extra = info.block();
            if (extra.block().size() || extra.block().size()) throw Invalid{"PSD layer masks or blend ranges are unsupported."};
            const auto name_size = extra.number(1);
            auto name_bytes = extra.take(name_size);
            extra.take((4 - ((name_size + 1) % 4)) % 4);
            std::string name;
            for (auto byte : name_bytes) name.push_back(byte >= 32 && byte < 127 ? static_cast<char>(byte) : '_');
            std::optional<std::uint32_t> source_id;
            while (extra.size()) {
                if (extra.tag() != "8BIM") throw Invalid{"Invalid PSD layer metadata."};
                const auto key = extra.tag();
                const auto size = extra.number(4);
                const auto payload = extra.take(size);
                if (key == "lyid") {
                    if (size != 4 || source_id) throw Invalid{"Invalid PSD layer identity."};
                    Reader identity(payload);
                    source_id = identity.number(4);
                }
                if (size % 2) extra.take(1);
                if (key != "luni" && key != "lyid" && key != "lclr")
                    throw Invalid{"Unsupported PSD layer metadata, effect, or group."};
            }
            if (name.empty()) name = "Layer " + std::to_string(n + 1);
            document.layers.push_back({std::move(name), left, top, !(flags & 2U),
                {static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h), std::vector<std::uint8_t>(pixels * 4, 255)}, source_id});
            records.push_back(std::move(record));
        }
        for (std::size_t i = 0; i < records.size(); ++i) {
            auto& image = document.layers[i].image;
            for (const auto& plane : records[i].planes)
                channel(Reader(info.take(plane.size)), image.width, image.height, image.rgba, plane.component);
            for (std::size_t pixel = 3; pixel < image.rgba.size(); pixel += 4)
                image.rgba[pixel] = static_cast<std::uint8_t>((image.rgba[pixel] * records[i].opacity + 127U) / 255U);
        }
        if (info.size() > 1 || (info.size() && info.number(1))) throw Invalid{"Unexpected trailing PSD layer data."};
        return document;
    } catch (const Invalid& error) {
        return std::unexpected(error.reason);
    }
}

} // namespace foundation::render
