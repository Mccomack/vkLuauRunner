module;
#include <SDL3/SDL.h>

#include "cocoaMetalLayer.h"

export module cocoaSurfaceHooks;
import app;

export class CocoaSurfaceHooks : public app::SurfaceHooks {
   public:
    void configure(SDL_Window* window) override {
        void* ns = SDL_GetPointerProperty(
            SDL_GetWindowProperties(window),
            SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,
            nullptr
        );
        if (!ns)
            return;

        vkPinMetalLayerTopLeft(ns);
        vkPresentMetalLayerWithTransactionDuringLiveResize(ns);
    }
};
