#pragma once

#include "renderer/scene_renderer.hpp"
#include <QElapsedTimer>
#include <thread>

namespace foundation {

inline std::optional<render::Image> offline_frame(SceneRenderer& renderer, const render::Geometry& geometry,
                                         const render::Camera& camera, const render::Images& images,
                                         std::uint32_t width, std::uint32_t height, wgpu::Color background) {
    auto frame = std::make_shared<std::optional<render::Image>>();
    if (!renderer.render_offscreen(width, height, geometry, camera, images, background,
                                   [frame](render::Image image) { *frame = std::move(image); }))
        return {};
    QElapsedTimer timer;
    timer.start();
    while (!*frame && timer.elapsed() < 2000) {
        static_cast<void>(renderer.poll_capture());
        if (!*frame) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (!*frame || (*frame)->width != width || (*frame)->height != height) return {};
    return std::move(**frame);
}

inline std::unique_ptr<SceneRenderer> make_offscreen_renderer() {
#ifdef Q_OS_MACOS
    constexpr auto backend = wgpu::BackendType::Metal;
#else
    constexpr auto backend = wgpu::BackendType::D3D12;
#endif
    auto renderer = std::make_unique<SceneRenderer>(backend);
    const render::Camera camera;
    QElapsedTimer deadline;
    deadline.start();
    const render::Geometry geometry;
    const render::Images images;
    while (deadline.elapsed() < 5000) {
        const auto state = renderer->draw(0, 0, geometry, camera, images, {});
        if (state == FrameResult::failed || state == FrameResult::lost) return {};
        if (renderer->ready()) return renderer;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return {};
}

} // namespace foundation
