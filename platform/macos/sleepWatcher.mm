#include "sleepWatcher.h"

#import <AppKit/AppKit.h>

@interface VkSleepObserver : NSObject
@property(nonatomic) VkSleepFn callback;
@end

@implementation VkSleepObserver
- (void)willSleep:(NSNotification*)note {
    (void)note;
    if (self.callback)
        self.callback(1);
}
- (void)didWake:(NSNotification*)note {
    (void)note;
    if (self.callback)
        self.callback(0);
}
@end

VkSleepWatcher vkSleepWatcherStart(VkSleepFn onChange) {
    VkSleepObserver* observer = [[VkSleepObserver alloc] init];
    observer.callback = onChange;

    NSNotificationCenter* center = [[NSWorkspace sharedWorkspace] notificationCenter];
    [center addObserver:observer
               selector:@selector(willSleep:)
                   name:NSWorkspaceWillSleepNotification
                 object:nil];
    [center addObserver:observer
               selector:@selector(didWake:)
                   name:NSWorkspaceDidWakeNotification
                 object:nil];

    return (__bridge_retained void*)observer;
}

void vkSleepWatcherStop(VkSleepWatcher watcher) {
    if (!watcher)
        return;

    VkSleepObserver* observer = (__bridge_transfer VkSleepObserver*)watcher;
    [[[NSWorkspace sharedWorkspace] notificationCenter] removeObserver:observer];
    observer.callback = nullptr;
}
