#include "surface.hpp"
#include "renderer/scene_renderer.hpp"

#include <QWindow>
#include <cstdio>
#import <AppKit/NSView.h>
#import <QuartzCore/CAMetalLayer.h>
#import <Metal/Metal.h>

// Opt-in diagnostics observe the same drawables that Dawn presents.
@interface FoundationTimedMetalLayer : CAMetalLayer
@end

@implementation FoundationTimedMetalLayer
- (id<CAMetalDrawable>)nextDrawable {
    id<CAMetalDrawable> drawable = [super nextDrawable];
    [drawable addPresentedHandler:^(id<MTLDrawable> presented) {
        std::fprintf(stderr, "metal_presented %.9f\n", presented.presentedTime);
    }];
    return drawable;
}
@end

namespace foundation {

QSurface::SurfaceType viewport_surface_type() noexcept {
    return QSurface::MetalSurface;
}

void update_surface_scale(QWindow& window) {
    auto* view = reinterpret_cast<NSView*>(window.winId());
    view.layer.contentsScale = window.devicePixelRatio();
}

std::unique_ptr<SceneRenderer> make_renderer(QWindow& window, bool test_device_failure) {
    auto* view = reinterpret_cast<NSView*>(window.winId());
    CAMetalLayer* layer = qEnvironmentVariableIsSet("DYNAMO_METAL_PRESENTATION_TIMING")
        ? [FoundationTimedMetalLayer layer] : [CAMetalLayer layer];
    layer.contentsScale = window.devicePixelRatio();
    view.wantsLayer = YES;
    view.layer = layer;

    wgpu::SurfaceSourceMetalLayer source{};
    source.layer = layer;
    wgpu::SurfaceDescriptor descriptor{};
    descriptor.nextInChain = &source;
    return std::make_unique<SceneRenderer>(descriptor, wgpu::BackendType::Metal, test_device_failure);
}

}
