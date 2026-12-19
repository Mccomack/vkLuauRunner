#ifndef VKLR_COCOA_METAL_LAYER_H
#define VKLR_COCOA_METAL_LAYER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// 메인 스레드. SDL_Vulkan_CreateSurface 뒤. CAMetalLayer가 없으면 무시
void vkPinMetalLayerTopLeft(void* nsWindow);

// 메인 스레드. SDL_Vulkan_CreateSurface 뒤. 같은 창에 다시 부르면 무시
void vkPresentMetalLayerWithTransactionDuringLiveResize(void* nsWindow);

typedef void (*VkLiveResizeFn)(void* context, uint32_t windowId, bool live);

// 메인 스레드. presentsWithTransaction은 건드리지 않고 라이브 리사이즈
// 시작과 끝에 fn을 부름. context는 창보다 오래 살아야 함.
// 같은 창에 다시 부르면 무시
void vkReportMetalLayerLiveResize(
    void* nsWindow,
    uint32_t windowId,
    VkLiveResizeFn fn,
    void* context
);

#ifdef __cplusplus
}
#endif

#endif
