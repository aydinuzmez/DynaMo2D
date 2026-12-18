#pragma once
#include "renderer/gpu_deformation.hpp"
#include <map>
#include <webgpu/webgpu_cpp.h>

namespace foundation::render {

/// Immutable decoded, straight-alpha sRGB bytes in top-to-bottom RGBA order.
struct Image {
    std::uint32_t width, height;
    std::vector<std::uint8_t> rgba;
};
using Images = std::map<TextureKey, std::shared_ptr<const Image>>;

struct FrameStats {
    std::uint64_t frames = 0;
    std::size_t draws = 0, vertices = 0, triangles = 0, textures = 0, uploaded = 0, bytes = 0, pipelines = 0;
    double cpu_ms = 0;
    std::size_t skinned_vertices = 0;
    double deformation_cpu_ms = 0;
};

/// Device-owned texture cache, shared buffers and blend pipelines.
class GpuScene {
  public:
    bool initialize(wgpu::Device device, wgpu::TextureFormat format);
    bool prepare(const wgpu::CommandEncoder& encoder, const Geometry& geometry,
                 const wgpu::PassTimestampWrites* timing, bool gpu_deformation);
    bool encode(const wgpu::RenderPassEncoder& pass, const Geometry& geometry, const Camera& camera,
                const Images& images);
    [[nodiscard]] const FrameStats& stats() const noexcept { return stats_; }

  private:
    struct Texture {
        std::shared_ptr<const Image> source;
        std::array<wgpu::BindGroup, 2> groups;
    };
    bool texture(TextureKey key, std::shared_ptr<const Image> image);
    bool reserve(wgpu::Buffer& buffer, std::size_t& capacity, std::size_t size, wgpu::BufferUsage usage,
                 const char* label);
    wgpu::Device device_;
    wgpu::Queue queue_;
    wgpu::BindGroupLayout layout_;
    std::array<wgpu::RenderPipeline, 4> pipelines_, clipped_pipelines_;
    wgpu::RenderPipeline mask_pipeline_;
    std::array<wgpu::Sampler, 2> samplers_;
    wgpu::Buffer vertices_, indices_, uniform_;
    std::size_t vertex_capacity_ = 0, index_capacity_ = 0;
    std::vector<UploadIndex> previous_indices_;
    std::map<TextureKey, Texture> textures_;
    FrameStats stats_;
    std::optional<ViewportSkinning> skinning_;
};
} // namespace foundation::render
