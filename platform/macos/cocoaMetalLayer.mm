#import <Cocoa/Cocoa.h>
#import <QuartzCore/CAMetalLayer.h>
#import <objc/runtime.h>

#include "cocoaMetalLayer.h"

namespace {
    void setPresentsWithTransaction(NSWindow* window, BOOL enabled) {
        for (NSView* view in window.contentView.subviews) {
            if ([view.layer isKindOfClass:[CAMetalLayer class]])
                ((CAMetalLayer*)view.layer).presentsWithTransaction = enabled;
        }
    }

    const char liveResizeObserverKey = 0;
}

// Apple 문서는 메인 스레드에서 waitUntilScheduled 뒤 drawable present를
// 요구하나 KosmicKrisp는 presentDrawable:를 쓰고 타이머 스레드도 그림.
// 평상시에 켜 두면 drawable이 곧바로 순환해 화면 갱신마다 한 장씩 버려짐.
// 줌 애니메이션은 라이브 리사이즈 알림이 없어 꺼진 채로 남음
@interface VkLiveResizeObserver : NSObject {
   @public
    VkLiveResizeFn report;
    void* context;
    uint32_t windowId;
}
@end

@implementation VkLiveResizeObserver
- (void)willStartLiveResize:(NSNotification*)note {
    if (report)
        report(context, windowId, true);
    else
        setPresentsWithTransaction(note.object, YES);
}
- (void)didEndLiveResize:(NSNotification*)note {
    if (report)
        report(context, windowId, false);
    else
        setPresentsWithTransaction(note.object, NO);
}
- (void)willClose:(NSNotification*)note {
    (void)note;
    [[NSNotificationCenter defaultCenter] removeObserver:self];
}
@end

// KosmicKrisp는 present gravity 미지원: 기본값(resize)이면 창 크기와 다른
// 이전 drawable이 늘어남. "top"은 최대 Y, SDL 뷰는 뒤집히지 않아 화면 위쪽
void vkPinMetalLayerTopLeft(void* nsWindow) {
    NSWindow* window = (__bridge NSWindow*)nsWindow;
    for (NSView* view in window.contentView.subviews) {
        if ([view.layer isKindOfClass:[CAMetalLayer class]])
            view.layer.contentsGravity = kCAGravityTopLeft;
    }
}

namespace {
    // 관찰자 수명은 창의 연관 객체: 창이 닫히면 알림에서 빠지고 창과 함께
    // 해제
    VkLiveResizeObserver* observeLiveResize(NSWindow* window) {
        if (objc_getAssociatedObject(window, &liveResizeObserverKey))
            return nil;

        VkLiveResizeObserver* observer = [[VkLiveResizeObserver alloc] init];
        objc_setAssociatedObject(
            window,
            &liveResizeObserverKey,
            observer,
            OBJC_ASSOCIATION_RETAIN_NONATOMIC
        );

        NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
        [center addObserver:observer
                   selector:@selector(willStartLiveResize:)
                       name:NSWindowWillStartLiveResizeNotification
                     object:window];
        [center addObserver:observer
                   selector:@selector(didEndLiveResize:)
                       name:NSWindowDidEndLiveResizeNotification
                     object:window];
        [center addObserver:observer
                   selector:@selector(willClose:)
                       name:NSWindowWillCloseNotification
                     object:window];
        return observer;
    }
}

void vkPresentMetalLayerWithTransactionDuringLiveResize(void* nsWindow) {
    observeLiveResize((__bridge NSWindow*)nsWindow);
}

void vkReportMetalLayerLiveResize(
    void* nsWindow,
    uint32_t windowId,
    VkLiveResizeFn fn,
    void* context
) {
    VkLiveResizeObserver* observer =
        observeLiveResize((__bridge NSWindow*)nsWindow);
    if (!observer)
        return;
    observer->report = fn;
    observer->context = context;
    observer->windowId = windowId;
}
