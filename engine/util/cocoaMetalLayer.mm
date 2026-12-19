#include "cocoaMetalLayer.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/CATransaction.h>

static NSWindow* cocoaWindowOf(SDL_Window* window) {
    return (__bridge NSWindow*)SDL_GetPointerProperty(
        SDL_GetWindowProperties(window),
        SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,
        nullptr
    );
}

// KosmicKrisp는 present gravity 미지원: 기본값(resize)이면 창 크기와 다른
// 이전 drawable이 늘어남. "top"은 최대 Y, SDL 뷰는 뒤집히지 않아 화면 위쪽
void vkPinMetalLayerTopLeft(SDL_Window* window) {
    for (NSView* view in cocoaWindowOf(window).contentView.subviews) {
        if ([view.layer isKindOfClass:[CAMetalLayer class]])
            view.layer.contentsGravity = kCAGravityTopLeft;
    }
}

// Apple 문서는 메인 스레드에서 waitUntilScheduled 뒤 drawable present를
// 요구하나 KosmicKrisp는 presentDrawable:를 쓰고 타이머 스레드도 그림
void vkPresentMetalLayerWithTransaction(SDL_Window* window) {
    for (NSView* view in cocoaWindowOf(window).contentView.subviews) {
        if ([view.layer isKindOfClass:[CAMetalLayer class]])
            ((CAMetalLayer*)view.layer).presentsWithTransaction = YES;
    }
}

void vkBeginPresentTransaction(void) {
    [CATransaction begin];
}

void vkCommitPresentTransaction(void) {
    [CATransaction commit];
}
