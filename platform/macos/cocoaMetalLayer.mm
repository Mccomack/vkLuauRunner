#import <Cocoa/Cocoa.h>
#import <QuartzCore/CAMetalLayer.h>

#include "cocoaMetalLayer.h"

// KosmicKrisp는 present gravity 미지원: 기본값(resize)이면 창 크기와 다른
// 이전 drawable이 늘어남. "top"은 최대 Y, SDL 뷰는 뒤집히지 않아 화면 위쪽
void vkPinMetalLayerTopLeft(void* nsWindow) {
    NSWindow* window = (__bridge NSWindow*)nsWindow;
    for (NSView* view in window.contentView.subviews) {
        if ([view.layer isKindOfClass:[CAMetalLayer class]])
            view.layer.contentsGravity = kCAGravityTopLeft;
    }
}
