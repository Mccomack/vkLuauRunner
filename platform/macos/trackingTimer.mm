#include "trackingTimer.h"

#import <CoreFoundation/CoreFoundation.h>

namespace {
    struct TrackingTimer {
        VkTrackingFn fn;
        void* context;
        CFRunLoopTimerRef timer;
    };

    bool inDefaultMode() {
        CFRunLoopMode mode = CFRunLoopCopyCurrentMode(CFRunLoopGetMain());
        if (!mode)
            return false;
        bool result = CFEqual(mode, kCFRunLoopDefaultMode);
        CFRelease(mode);
        return result;
    }

    // 기본 모드는 SDL 이벤트 폴링: 정상 루프가 직접 그림
    void onFire(CFRunLoopTimerRef, void* info) {
        if (inDefaultMode())
            return;
        auto* state = static_cast<TrackingTimer*>(info);
        state->fn(state->context);
    }
}

VkTrackingTimer vkTrackingTimerStart(
    double intervalSeconds,
    VkTrackingFn fn,
    void* context
) {
    auto* state = new TrackingTimer{fn, context, nullptr};
    CFRunLoopTimerContext timerContext{0, state, nullptr, nullptr, nullptr};
    state->timer = CFRunLoopTimerCreate(
        kCFAllocatorDefault,
        CFAbsoluteTimeGetCurrent() + intervalSeconds,
        intervalSeconds,
        0,
        0,
        onFire,
        &timerContext
    );
    if (!state->timer) {
        delete state;
        return nullptr;
    }
    CFRunLoopAddTimer(CFRunLoopGetMain(), state->timer, kCFRunLoopCommonModes);
    return state;
}

void vkTrackingTimerStop(VkTrackingTimer timer) {
    if (!timer)
        return;
    auto* state = static_cast<TrackingTimer*>(timer);
    CFRunLoopTimerInvalidate(state->timer);
    CFRelease(state->timer);
    delete state;
}
