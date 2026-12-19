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
// 아무 스레드. 런루프 없는 스레드의 암묵 트랜잭션은 커밋되지 않아
// present가 화면에 오르지 않음. begin마다 commit 한 번
void vkBeginPresentTransaction(void);
void vkCommitPresentTransaction(void);

#ifdef __cplusplus
}
#endif

#endif
