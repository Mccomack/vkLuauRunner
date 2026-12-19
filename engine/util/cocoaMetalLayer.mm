#include "cocoaMetalLayer.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/CAMetalLayer.h>

// KosmicKrisp는 present gravity 미지원: 기본값(resize)이면 창 크기와 다른
// 이전 drawable이 늘어남. "top"은 최대 Y, SDL 뷰는 뒤집히지 않아 화면 위쪽
static NSWindow* cocoaWindowOf(SDL_Window* window) {
    return (__bridge NSWindow*)SDL_GetPointerProperty(
        SDL_GetWindowProperties(window),
        SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,
        nullptr
    );
}

void vkPinMetalLayerTopLeft(SDL_Window* window) {
    for (NSView* view in cocoaWindowOf(window).contentView.subviews) {
        if ([view.layer isKindOfClass:[CAMetalLayer class]])
            view.layer.contentsGravity = kCAGravityTopLeft;
    }
}

// 드라이버가 presentDrawable:를 쓰면 화면이 갱신되지 않을 수 있음
// (Apple 문서는 waitUntilScheduled 뒤 drawable present를 요구)
void vkPresentMetalLayerWithTransaction(SDL_Window* window) {
    for (NSView* view in cocoaWindowOf(window).contentView.subviews) {
        if ([view.layer isKindOfClass:[CAMetalLayer class]])
            ((CAMetalLayer*)view.layer).presentsWithTransaction = YES;
    }
}

bool vkWindowInLiveResize(SDL_Window* window) {
    return cocoaWindowOf(window).inLiveResize;
}
