#include "application_menu_macos.hpp"
#include <QMainWindow>
#include <QTimer>
#import <AppKit/AppKit.h>

namespace foundation::ui {
namespace {
NSMenu* application_menu() {
    return NSApp.mainMenu.itemArray.firstObject.submenu;
}

void limit_commands() {
    NSMenu* menu = application_menu();
    // Qt owns the application menu and merges AboutRole at the top. Keep
    // the original command targets and key equivalents during menu updates.
    for (NSMenuItem* item in menu.itemArray) {
        if (item == menu.itemArray.firstObject ||
            ([item.keyEquivalent isEqualToString:@"q"] && item.keyEquivalentModifierMask == NSEventModifierFlagCommand))
            continue;
        item.hidden = YES;
    }
}
}

void install_application_menu(QMainWindow& window) {
    QTimer::singleShot(0, &window, [] { limit_commands(); });
    auto* center = NSNotificationCenter.defaultCenter;
    id observer = [center addObserverForName:NSMenuDidBeginTrackingNotification object:nil queue:nil
                                usingBlock:^(NSNotification* notification) {
        if (notification.object == application_menu()) limit_commands();
    }];
    QObject::connect(&window, &QObject::destroyed, [center, observer] { [center removeObserver:observer]; });
}

bool exercise_application_menu() {
    NSMenu* menu = application_menu();
    [menu update];
    NSInteger count = 0;
    for (NSMenuItem* item in menu.itemArray) {
        if (item.hidden) continue;
        if (!item.enabled || item.separatorItem || ![item.title containsString:@"DynaMo"]) return false;
        if (++count == 2 && (![item.keyEquivalent isEqualToString:@"q"] ||
                             !(item.keyEquivalentModifierMask & NSEventModifierFlagCommand))) return false;
    }
    if (count != 2) return false;
    [menu performActionForItemAtIndex:0];
    return true;
}
}
