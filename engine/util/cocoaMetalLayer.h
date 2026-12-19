#ifndef VKLR_COCOA_METAL_LAYER_H
#define VKLR_COCOA_METAL_LAYER_H

#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

// 메인 스레드. SDL_Vulkan_CreateSurface 뒤에 호출
void vkPinMetalLayerTopLeft(SDL_Window* window);
// 메인 스레드. SDL_Vulkan_CreateSurface 뒤에 호출
void vkPresentMetalLayerWithTransaction(SDL_Window* window);
// 메인 스레드
bool vkWindowInLiveResize(SDL_Window* window);

#ifdef __cplusplus
}
#endif

#endif
