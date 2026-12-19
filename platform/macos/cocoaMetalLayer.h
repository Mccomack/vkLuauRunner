#ifndef VKLR_COCOA_METAL_LAYER_H
#define VKLR_COCOA_METAL_LAYER_H

#ifdef __cplusplus
extern "C" {
#endif

// 메인 스레드. SDL_Vulkan_CreateSurface 뒤. CAMetalLayer가 없으면 무시
void vkPinMetalLayerTopLeft(void* nsWindow);

// 메인 스레드. SDL_Vulkan_CreateSurface 뒤. 같은 창에 다시 부르면 무시
void vkPresentMetalLayerWithTransactionDuringLiveResize(void* nsWindow);

#ifdef __cplusplus
}
#endif

#endif
