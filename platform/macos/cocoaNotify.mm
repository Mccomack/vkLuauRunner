#import <Foundation/Foundation.h>
#import <UserNotifications/UserNotifications.h>

#include <atomic>

#include "cocoaNotify.h"

static VkCocoaNotifyFn gOnEvent = nullptr;
static std::atomic<int> gMode{0};

static NSString* const kCategory = @"vklr.notice";
static NSString* const kPrefix = @"vklr-";

static NSString* identifierFor(int notice) {
    return [NSString stringWithFormat:@"%@%d", kPrefix, notice];
}

static int idFrom(NSString* identifier) {
    if (![identifier hasPrefix:kPrefix])
        return 0;
    return [[identifier substringFromIndex:kPrefix.length] intValue];
}

static void report(int notice, int kind) {
    if (gOnEvent && notice > 0)
        gOnEvent(notice, kind);
}

@interface VkNotifyDelegate : NSObject <UNUserNotificationCenterDelegate>
@end

@implementation VkNotifyDelegate
- (void)userNotificationCenter:(UNUserNotificationCenter*)center
       willPresentNotification:(UNNotification*)notification
         withCompletionHandler:
             (void (^)(UNNotificationPresentationOptions))completionHandler {
    UNNotificationPresentationOptions options =
        UNNotificationPresentationOptionBanner |
        UNNotificationPresentationOptionList;
    if (notification.request.content.sound)
        options |= UNNotificationPresentationOptionSound;
    completionHandler(options);
}

- (void)userNotificationCenter:(UNUserNotificationCenter*)center
    didReceiveNotificationResponse:(UNNotificationResponse*)response
             withCompletionHandler:(void (^)(void))completionHandler {
    int notice = idFrom(response.notification.request.identifier);
    NSString* action = response.actionIdentifier;

    if ([action isEqualToString:UNNotificationDefaultActionIdentifier])
        report(notice, VK_COCOA_NOTIFY_CLICKED);
    else if ([action isEqualToString:UNNotificationDismissActionIdentifier])
        report(notice, VK_COCOA_NOTIFY_CLOSED);

    completionHandler();
}
@end

// 센터가 delegate를 약하게 잡음
static VkNotifyDelegate* gDelegate = nil;

int vkCocoaNotifyInit(VkCocoaNotifyFn onEvent) {
    gOnEvent = onEvent;

    // 번들 밖에서 currentNotificationCenter는 잡을 수 없는 예외로 종료됨
    if (![NSBundle mainBundle].bundleIdentifier) {
        gMode = VK_COCOA_NOTIFY_SCRIPT;
        return gMode;
    }

    UNUserNotificationCenter* center =
        [UNUserNotificationCenter currentNotificationCenter];
    gDelegate = [[VkNotifyDelegate alloc] init];
    center.delegate = gDelegate;

    UNNotificationCategory* category = [UNNotificationCategory
        categoryWithIdentifier:kCategory
                       actions:@[]
             intentIdentifiers:@[]
                       options:UNNotificationCategoryOptionCustomDismissAction];
    [center setNotificationCategories:[NSSet setWithObject:category]];

    gMode = VK_COCOA_NOTIFY_CENTER;

    // 서명이 없는 번들 등 센터를 쓸 수 없으면 오류가 옴. 사용자가 거부하면 오류 없이 NO
    [center requestAuthorizationWithOptions:(UNAuthorizationOptionAlert |
                                             UNAuthorizationOptionSound)
                          completionHandler:^(BOOL granted, NSError* error) {
                              if (error) {
                                  NSLog(@"vkLuauRunner: notification center "
                                        @"unavailable (%@); using osascript",
                                        error.localizedDescription);
                                  gMode = VK_COCOA_NOTIFY_SCRIPT;
                              }
                          }];
    return gMode;
}

int vkCocoaNotifyMode(void) {
    return gMode;
}

static NSString* str(const char* s) {
    NSString* out = s ? [NSString stringWithUTF8String:s] : nil;
    return out ? out : @"";
}

static int showWithScript(NSString* title, NSString* subtitle, NSString* body) {
    // 문자열은 argv로만 넘김: AppleScript 소스에 넣지 않음
    NSString* display =
        @"display notification (item 2 of argv) with title (item 1 of argv) "
        @"subtitle (item 3 of argv)";
    NSArray<NSString*>* args = @[
        @"-e", @"on run argv",
        @"-e", display,
        @"-e", @"end run",
        title, body, subtitle
    ];

    NSError* error = nil;
    NSTask* task = [NSTask
        launchedTaskWithExecutableURL:[NSURL fileURLWithPath:@"/usr/bin/osascript"]
                            arguments:args
                                error:&error
                   terminationHandler:nil];
    return task && !error ? 0 : -1;
}

int vkCocoaNotifyShow(int notice, const char* title, const char* subtitle,
                      const char* body, int silent) {
    @autoreleasepool {
        NSString* t = str(title);
        NSString* s = str(subtitle);
        NSString* b = str(body);

        if (gMode != VK_COCOA_NOTIFY_CENTER)
            return showWithScript(t, s, b);

        UNMutableNotificationContent* content =
            [[UNMutableNotificationContent alloc] init];
        content.title = t;
        content.subtitle = s;
        content.body = b;
        content.categoryIdentifier = kCategory;
        if (!silent)
            content.sound = [UNNotificationSound defaultSound];

        UNNotificationRequest* request =
            [UNNotificationRequest requestWithIdentifier:identifierFor(notice)
                                                 content:content
                                                 trigger:nil];
        [[UNUserNotificationCenter currentNotificationCenter]
            addNotificationRequest:request
             withCompletionHandler:^(NSError* error) {
                 if (error)
                     report(notice, VK_COCOA_NOTIFY_CLOSED);
             }];
        return 0;
    }
}

void vkCocoaNotifyClose(int notice) {
    if (gMode != VK_COCOA_NOTIFY_CENTER)
        return;

    @autoreleasepool {
        NSArray<NSString*>* ids = @[ identifierFor(notice) ];
        UNUserNotificationCenter* center =
            [UNUserNotificationCenter currentNotificationCenter];
        [center removePendingNotificationRequestsWithIdentifiers:ids];
        [center removeDeliveredNotificationsWithIdentifiers:ids];
    }
}
