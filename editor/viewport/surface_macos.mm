#include "surface.hpp"
#include "renderer/scene_renderer.hpp"

#include <QWindow>
#include <cstdio>
#import <AppKit/NSView.h>
#import <QuartzCore/CAMetalLayer.h>
#import <Metal/Metal.h>

// Opt-in diagnostics observe the same drawables that Dawn presents.
@interface FoundationTimedMetalLayer : CAMetalLayer {
    BOOL loggedUnavailable_;
    unsigned tracedDrawables_;
}
@property BOOL logFirstFrame;
@property BOOL logAllPresentations;
@end

@implementation FoundationTimedMetalLayer
- (id<CAMetalDrawable>)nextDrawable {
    id<CAMetalDrawable> drawable = [super nextDrawable];
    if (self.logFirstFrame && !drawable && !loggedUnavailable_) {
        loggedUnavailable_ = YES;
        std::fprintf(stderr, "First-frame Metal drawable unavailable layer=%p host_time=%.9f\n",
                     (__bridge void*)self, CACurrentMediaTime());
    }
    const unsigned sample = self.logFirstFrame && drawable && tracedDrawables_ < 4 ? ++tracedDrawables_ : 0;
    if (sample)
        std::fprintf(stderr, "First-frame Metal drawable acquired layer=%p sample=%u host_time=%.9f\n",
                     (__bridge void*)self, sample, CACurrentMediaTime());
    if (self.logAllPresentations || sample) {
        const BOOL logAll = self.logAllPresentations;
        const void* layerIdentity = (__bridge void*)self;
        [drawable addPresentedHandler:^(id<MTLDrawable> presented) {
            if (logAll) std::fprintf(stderr, "metal_presented %.9f\n", presented.presentedTime);
            if (sample)
                std::fprintf(stderr, "First-frame Metal drawable %s layer=%p sample=%u host_time=%.9f\n",
                             presented.presentedTime > 0 ? "presented" : "without presentation timestamp",
                             layerIdentity, sample, presented.presentedTime);
        }];
    }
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
    const auto traceFirst = qEnvironmentVariableIsSet("DYNAMO_TRACE_FIRST_FRAME");
    const auto traceAll = qEnvironmentVariableIsSet("DYNAMO_METAL_PRESENTATION_TIMING");
    CAMetalLayer* layer = nullptr;
    if (traceFirst || traceAll) {
        auto* traced = [FoundationTimedMetalLayer layer];
        traced.logFirstFrame = traceFirst;
        traced.logAllPresentations = traceAll;
        layer = traced;
        if (traceFirst)
            std::fprintf(stderr, "First-frame Metal layer=%p viewport=%p host_time=%.9f\n",
                         (__bridge void*)layer, static_cast<void*>(&window), CACurrentMediaTime());
    } else {
        layer = [CAMetalLayer layer];
    }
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
