#include "surface.hpp"
#include "renderer/scene_renderer.hpp"

#include <QWindow>
#include <windows.h>

namespace foundation {

QSurface::SurfaceType viewport_surface_type() noexcept {
    return QSurface::Direct3DSurface;
}

void update_surface_scale(QWindow&) {}

std::unique_ptr<SceneRenderer> make_renderer(QWindow& window, bool test_device_failure) {
    wgpu::SurfaceSourceWindowsHWND source{};
    source.hinstance = GetModuleHandleW(nullptr);
    source.hwnd = reinterpret_cast<HWND>(window.winId());
    wgpu::SurfaceDescriptor descriptor{};
    descriptor.nextInChain = &source;
    return std::make_unique<SceneRenderer>(descriptor, wgpu::BackendType::D3D12, test_device_failure);
}

}
