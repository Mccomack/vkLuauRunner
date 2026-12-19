module;
#include <SDL3/SDL.h>

#include "cocoaMetalLayer.h"

export module cocoaSurfaceHooks;
import app;
import logger;

import std;

export class CocoaSurfaceHooks : public app::SurfaceHooks {
    std::function<void(SDL_WindowID, bool)> liveResizeListener;
    const bool immediateDuringLiveResize = [] {
        const char* value = std::getenv("VKLR_RESIZE_IMMEDIATE");
        return value && std::string_view(value) == "1";
    }();

    static void onLiveResize(void* context, uint32_t windowId, bool live) {
        auto* self = static_cast<CocoaSurfaceHooks*>(context);
        if (self->liveResizeListener)
            self->liveResizeListener(windowId, live);
    }

   public:
    CocoaSurfaceHooks() {
        if (immediateDuringLiveResize)
            Logger::Log(
                "VKLR_RESIZE_IMMEDIATE=1: IMMEDIATE present without "
                "presentsWithTransaction during live resize"
            );
    }

    void setLiveResizeListener(
        std::function<void(SDL_WindowID, bool)> listener
    ) override {
        liveResizeListener = std::move(listener);
    }

    void configure(SDL_Window* window) override {
        void* ns = SDL_GetPointerProperty(
            SDL_GetWindowProperties(window),
            SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,
            nullptr
        );
        if (!ns)
            return;

        vkPinMetalLayerTopLeft(ns);
        if (immediateDuringLiveResize)
            vkReportMetalLayerLiveResize(
                ns, SDL_GetWindowID(window), onLiveResize, this
            );
        else
            vkPresentMetalLayerWithTransactionDuringLiveResize(ns);
    }
};
