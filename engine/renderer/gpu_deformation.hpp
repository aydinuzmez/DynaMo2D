#pragma once

#include <foundation/deformation.hpp>
#include "renderer/scene.hpp"
#include <webgpu/webgpu_cpp.h>

namespace foundation::render {

/// Device-owned compute pipeline. The output is a storage buffer of interleaved float32 x/y pairs.
/// Calling code owns submission and resource caching. Readback is only needed for diagnostics.
class GpuSkinning {
  public:
    explicit GpuSkinning(wgpu::Device device);
    [[nodiscard]] ProjectResult<wgpu::Buffer> encode(const wgpu::CommandEncoder& encoder,
                                                    const CompiledMesh& mesh,
                                                    std::span<const Transform2D> pose,
                                                    std::span<const Vector2> offsets = {}) const;

  private:
    wgpu::Device device_;
    wgpu::ComputePipeline pipeline_;
};

/// Batched device-owned viewport skinning writes only XY in the existing interleaved draw buffer.
class ViewportSkinning {
  public:
    explicit ViewportSkinning(wgpu::Device device);
    [[nodiscard]] std::size_t encode(const wgpu::CommandEncoder& encoder, const Geometry& geometry,
                                     const wgpu::Buffer& draw_vertices,
                                     const wgpu::PassTimestampWrites* timing = nullptr);
    [[nodiscard]] std::size_t uploaded() const noexcept { return uploaded_; }
    [[nodiscard]] std::size_t bytes() const noexcept;

  private:
    struct Buffer { wgpu::Buffer value; std::size_t capacity{}; std::vector<std::byte> previous; };
    bool write(Buffer& buffer, std::span<const std::byte> data);
    wgpu::Device device_;
    wgpu::ComputePipeline pipeline_;
    std::array<Buffer, 6> buffers_;
    std::size_t uploaded_{};
};

/// Static lattice evaluation on a device. Nested dynamic mappings use the CPU reference path.
class GpuWarp {
  public:
    explicit GpuWarp(wgpu::Device device);
    [[nodiscard]] ProjectResult<wgpu::Buffer> encode(const wgpu::CommandEncoder& encoder,
                                                    const CompiledWarp& warp,
                                                    std::span<const Vector2> controls,
                                                    double strength) const;

  private:
    wgpu::Device device_;
    wgpu::ComputePipeline pipeline_;
};

} // namespace foundation::render
