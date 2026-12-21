#include "dock_reopen_macos.hpp"

#include <QMainWindow>
#include <QPointer>
#include <QTimer>

#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>

@interface DynaMoReopenHandler : NSObject {
@public
    QPointer<QMainWindow> window;
}
- (void)handleReopen:(NSAppleEventDescriptor*)event reply:(NSAppleEventDescriptor*)reply;
@end

@implementation DynaMoReopenHandler
- (void)handleReopen:(NSAppleEventDescriptor*)event reply:(NSAppleEventDescriptor*)reply {
    Q_UNUSED(event);
    Q_UNUSED(reply);
    if (!window || !window->isVisible()) return;
    if (window->isMinimized())
        window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
    window->raise();
    window->activateWindow();
}
@end

namespace foundation {
bool is_native_window_minimized(QMainWindow& window) {
    auto* view = reinterpret_cast<NSView*>(window.winId());
    return view.window.miniaturized;
}

void install_main_window_reopen(QMainWindow& window) {
    // Install after AppKit finishes launch and registers its default handlers.
    QTimer::singleShot(0, &window, [&window] {
        auto* handler = [[DynaMoReopenHandler alloc] init];
        handler->window = &window;
        auto* manager = [NSAppleEventManager sharedAppleEventManager];
        [manager setEventHandler:handler andSelector:@selector(handleReopen:reply:)
                   forEventClass:kCoreEventClass andEventID:kAEReopenApplication];
        QObject::connect(&window, &QObject::destroyed, [manager, handler] {
            [manager removeEventHandlerForEventClass:kCoreEventClass andEventID:kAEReopenApplication];
            [handler release];
        });
    });
}
}
