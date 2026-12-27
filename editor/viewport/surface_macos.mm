#include "surface.hpp"
#include "renderer/scene_renderer.hpp"

#include <QCoreApplication>
#include <QDebug>
#include <QGuiApplication>
#include <QWindow>
#include <cstdio>
#import <AppKit/NSView.h>
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/CATransaction.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>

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

namespace {
bool observed_layer_released = false;
}

/// Reports when the layer that owns it is released.
@interface FoundationLayerObserver : NSObject
@end

@implementation FoundationLayerObserver
- (void)dealloc {
    observed_layer_released = true;
    [super dealloc];
}
@end

namespace foundation {

QSurface::SurfaceType viewport_surface_type() noexcept {
    return QSurface::MetalSurface;
}

namespace {
/// The view that Dawn draws into. The minimal platform has none, so its windows share one that is never on the screen.
NSView* drawing_view(QWindow& window) {
    if (QGuiApplication::platformName() != QStringLiteral("minimal")) return reinterpret_cast<NSView*>(window.winId());
    static NSView* const offscreen = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)];
    return offscreen;
}
} // namespace

void update_surface_scale(QWindow& window) {
    auto* view = drawing_view(window);
    view.layer.contentsScale = window.devicePixelRatio();
}

namespace {
/// Puts the layer that Dawn draws into on the view.
CAMetalLayer* install_layer(QWindow& window) {
    auto* view = drawing_view(window);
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
    // Qt queues work for its own Metal layer after a display and does not retain that layer. The view keeps it, because
    // releasing it here would leave the queued work with a dangling pointer. A later replacement is our own layer.
    static char first_layer;
    if (!objc_getAssociatedObject(view, &first_layer))
        objc_setAssociatedObject(view, &first_layer, view.layer, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    view.layer = layer;
    return layer;
}
} // namespace

std::unique_ptr<SceneRenderer> make_renderer(QWindow& window, bool test_device_failure) {
    auto* layer = install_layer(window);
    wgpu::SurfaceSourceMetalLayer source{};
    source.layer = layer;
    wgpu::SurfaceDescriptor descriptor{};
    descriptor.nextInChain = &source;
    return std::make_unique<SceneRenderer>(descriptor, wgpu::BackendType::Metal, test_device_failure);
}

bool exercise_layer_replacement() {
    QWindow window;
    window.setSurfaceType(viewport_surface_type());
    window.resize(64, 64);
    @autoreleasepool {
        auto* view = reinterpret_cast<NSView*>(window.winId());
        CALayer* first = view.layer.sublayers.count ? view.layer.sublayers.firstObject : view.layer;
        if (![first isKindOfClass:CAMetalLayer.class] || ![view respondsToSelector:@selector(displayLayer:)]) {
            qWarning() << "The view has no Metal layer of its own";
            return false;
        }
        auto* observer = [[FoundationLayerObserver alloc] init];
        objc_setAssociatedObject(first, &observed_layer_released, observer, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [observer release];
        [first setNeedsDisplay];
        // Qt queues work for its layer here, and the first frame then replaces that layer.
        [static_cast<id<CALayerDelegate>>(view) displayLayer:first];
        install_layer(window);
    }
    [CATransaction flush];
    if (observed_layer_released) {
        qWarning() << "The replaced layer was released while Qt still used it";
        return false;
    }
    QCoreApplication::processEvents();
    window.destroy();
    qInfo("The replaced Metal layer stays valid until Qt has finished with it");
    return true;
}

}
