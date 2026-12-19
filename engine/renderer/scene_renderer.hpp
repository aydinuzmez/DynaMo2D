#pragma once

#include "renderer/gpu_scene.hpp"

#include <chrono>
#include <cstdint>
#include <memory>

namespace foundation {

enum class FrameResult { waiting, presented, lost, failed };

/// One opt-in resize measurement, delivered by event polling on the presentation thread.
struct ResizeTiming {
    std::chrono::steady_clock::time_point requested_at;
    std::int64_t draw_start_ns{};
    std::int64_t surface_ns{};
    std::optional<std::int64_t> completion_ns;
    bool submitted{};
    bool failed{};
};

/// Owns the Dawn resources for one native surface. Use from the presentation thread.
class SceneRenderer {
  public:
    /// The opt-in smoke test requests an unsupported device limit.
    SceneRenderer(const wgpu::SurfaceDescriptor& surface, wgpu::BackendType backend,
                  bool test_device_failure = false);
    explicit SceneRenderer(wgpu::BackendType backend);
    [[nodiscard]] bool ready() const noexcept { return ready_; }
    ~SceneRenderer();
    SceneRenderer(const SceneRenderer&) = delete;
    SceneRenderer& operator=(const SceneRenderer&) = delete;

    /// Pumps initialization and draws one frame at the supplied physical pixel size.
    [[nodiscard]] FrameResult draw(std::uint32_t width, std::uint32_t height,
                                   const render::Geometry& geometry, const render::Camera& camera,
                                   const render::Images& images, wgpu::Color background,
                                   const std::shared_ptr<ResizeTiming>& resize_timing = {});

    [[nodiscard]] const render::FrameStats& stats() const noexcept { return scene_.stats(); }

    using Capture = std::function<void(render::Image)>;
    /// Render an initialized scene to a texture without acquiring a drawable.
    /// Poll with poll_capture until callback receives straight-alpha sRGB RGBA.
    [[nodiscard]] bool render_offscreen(std::uint32_t width, std::uint32_t height,
        const render::Geometry& geometry, const render::Camera& camera,
        const render::Images& images, wgpu::Color background, Capture callback);
    /// A nonzero trace ID correlates capture diagnostics across submission and mapping.
    void capture(Capture callback, std::uint64_t trace_id = 0);
    [[nodiscard]] bool capture_pending() const noexcept;
    /// Test-only independent compute dispatch of an actual viewport skin input.
    [[nodiscard]] std::optional<std::vector<Vector2>> verify_skin_positions(const render::Item& item);

    /// Deliver callbacks for an already submitted readback without acquiring a drawable.
    /// Returns true while the readback still needs event polling.
    [[nodiscard]] bool poll_capture();
    [[nodiscard]] std::optional<double> gpu_ms() const noexcept;
    [[nodiscard]] std::optional<double> deformation_gpu_ms() const noexcept;
    void gpu_deformation(bool enabled) noexcept { gpu_deformation_ = enabled; }
    [[nodiscard]] double submit_ms() const noexcept { return submit_ms_; }
    void poll_resize_timing() { instance_.ProcessEvents(); }
    void profile(bool enabled) noexcept { profiling_ = enabled; }
    void simulate_loss() {
        if (device_)
            device_.Destroy();
    }

  private:
    SceneRenderer(const wgpu::SurfaceDescriptor* surface, wgpu::BackendType backend, bool test_device_failure);
    struct Initialization;
    [[nodiscard]] bool request_pipeline();
    void configure(std::uint32_t width, std::uint32_t height);

    std::shared_ptr<Initialization> initialization_;
    wgpu::Instance instance_;
    wgpu::Surface surface_;
    wgpu::Device device_;
    render::GpuScene scene_;
    wgpu::Texture stencil_;
    bool ready_ = false;
    wgpu::TextureFormat view_format_ = wgpu::TextureFormat::Undefined;
    wgpu::TextureFormat format_ = wgpu::TextureFormat::Undefined;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    wgpu::QuerySet queries_;
    wgpu::Buffer query_result_;
    bool copy_source_ = false;
    bool profiling_ = false;
    bool gpu_deformation_ = true;
    double submit_ms_{};
    bool reconfigure_ = false;
    bool test_device_failure_;
};

} // namespace foundation
