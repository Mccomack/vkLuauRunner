#ifndef VKLR_TRACKING_TIMER_H
#define VKLR_TRACKING_TIMER_H

#ifdef __cplusplus
extern "C" {
#endif

// 메인 run loop 타이머. 기본 모드 밖(창 끌기, 크기 조절, 메뉴 추적,
// 모달 패널)에서만 fn 호출. fn은 예외를 던지면 안 됨
typedef void* VkTrackingTimer;
typedef void (*VkTrackingFn)(void* context);

// 메인 스레드
VkTrackingTimer vkTrackingTimerStart(
    double intervalSeconds,
    VkTrackingFn fn,
    void* context
);
void vkTrackingTimerStop(VkTrackingTimer timer);

#ifdef __cplusplus
}
#endif

#endif
