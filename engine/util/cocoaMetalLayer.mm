#include "cocoaMetalLayer.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/CAMetalLayer.h>

// KosmicKrisp는 present gravity 미지원: 기본값(resize)이면 창 크기와 다른
// 이전 drawable이 늘어남. "top"은 최대 Y, SDL 뷰는 뒤집히지 않아 화면 위쪽
void vkPinMetalLayerTopLeft(SDL_Window* window) {
    NSWindow* nswindow = (__bridge NSWindow*)SDL_GetPointerProperty(
        SDL_GetWindowProperties(window),
        SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,
        nullptr
    );
    for (NSView* view in nswindow.contentView.subviews) {
        if ([view.layer isKindOfClass:[CAMetalLayer class]])
            view.layer.contentsGravity = kCAGravityTopLeft;
    }
}
