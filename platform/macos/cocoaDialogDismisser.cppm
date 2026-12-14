module;
#include <SDL3/SDL.h>

#include "cocoaDialog.h"

export module cocoaDialogDismisser;
import sdlDialogBackend;

import std;

// SDL은 beginSheetModalForWindow로 띄움. 시트를 끝내면 SDL 완료 블록이 불림
export class CocoaDialogDismisser : public DialogDismisser {
   public:
    void dismiss(SDL_Window* parent) override {
        void* ns = SDL_GetPointerProperty(
            SDL_GetWindowProperties(parent),
            SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,
            nullptr
        );
        if (ns)
            vkCocoaEndSheet(ns);
    }
};
