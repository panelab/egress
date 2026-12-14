// Sparkle 2 updates for the macOS app. The framework sits in Contents/Frameworks (put there by
// tools/package-macos.sh) and is loaded at run time: nothing links it, so a development build
// without it starts normally and has no updater. Info.plist carries SUFeedURL and SUPublicEDKey
// (the key every release's DMG is signed with); Sparkle checks once a day by itself and asks
// before installing. "Check for Updates…" goes in the app menu, under About.

#include "Updater.h"

#include <QTimer>

#import <AppKit/AppKit.h>

// The parts of SPUStandardUpdaterController used here.
@protocol EgressSparkleController <NSObject>
- (instancetype)initWithStartingUpdater:(BOOL)startUpdater
                        updaterDelegate:(id)updaterDelegate
                     userDriverDelegate:(id)userDriverDelegate;
- (void)checkForUpdates:(id)sender;
@end

static id g_controller = nil;

static void addMenuItem()
{
    NSMenu *appMenu = NSApp.mainMenu.numberOfItems > 0 ? [NSApp.mainMenu itemAtIndex:0].submenu : nil;
    if (!appMenu || !g_controller)
        return;
    for (NSMenuItem *item in appMenu.itemArray)
        if (item.action == @selector(checkForUpdates:))
            return;
    // Qt keeps a hidden About item unless a QMenuBar asks for one: show it as the standard
    // panel (icon, name, version and copyright from Info.plist), or add one.
    NSMenuItem *about = nil;
    for (NSMenuItem *item in appMenu.itemArray)
        if (item.action == @selector(orderFrontStandardAboutPanel:))
            about = item;
    if (!about) {
        about = [[NSMenuItem alloc] initWithTitle:@"" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
        [appMenu insertItem:about atIndex:0];
    }
    about.title = @"About Egress";
    about.target = NSApp;
    about.hidden = NO;
    about.enabled = YES;
    NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:@"Check for Updates…"
                                                  action:@selector(checkForUpdates:)
                                           keyEquivalent:@""];
    item.target = g_controller;
    [appMenu insertItem:item atIndex:[appMenu indexOfItem:about] + 1];
}

void startUpdater()
{
    @autoreleasepool {
        NSString *path = [[[NSBundle mainBundle] privateFrameworksPath]
            stringByAppendingPathComponent:@"Sparkle.framework"];
        if (![[NSFileManager defaultManager] fileExistsAtPath:path])
            return; // development build
        NSBundle *bundle = [NSBundle bundleWithPath:path];
        NSError *error = nil;
        if (!bundle || ![bundle loadAndReturnError:&error]) {
            NSLog(@"Egress: Sparkle didn't load: %@", error);
            return;
        }
        Class cls = NSClassFromString(@"SPUStandardUpdaterController");
        if (!cls)
            return;
        g_controller = [(id<EgressSparkleController>)[cls alloc] initWithStartingUpdater:YES
                                                                          updaterDelegate:nil
                                                                       userDriverDelegate:nil];
    }
    // Qt builds the app menu once the event loop runs.
    QTimer::singleShot(0, [] { addMenuItem(); });
    QTimer::singleShot(1000, [] { addMenuItem(); });
}
