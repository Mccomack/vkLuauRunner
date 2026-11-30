module;
#include <SDL3/SDL.h>

export module input:mouse;

import std;

export namespace input {
    enum class mouseButton { Left, Middle, Right, X1, X2, Count };

    inline constexpr std::array<std::string_view, 5> mouseButtonNames = {
        "Left", "Middle", "Right", "X1", "X2"
    };

    constexpr std::string_view mouseButtonName(mouseButton button) {
        return mouseButtonNames[static_cast<size_t>(button)];
    }

    constexpr std::optional<mouseButton> mouseButtonFromName(
        std::string_view name
    ) {
        for (size_t i = 0; i < mouseButtonNames.size(); i++)
            if (mouseButtonNames[i] == name)
                return static_cast<mouseButton>(i);
        return std::nullopt;
    }

    // SDL_BUTTON_LEFT(1)부터 X2(5)까지만 대응
    constexpr std::optional<mouseButton> mouseButtonFromSDL(Uint8 button) {
        if (button < SDL_BUTTON_LEFT || button > SDL_BUTTON_X2)
            return std::nullopt;
        return static_cast<mouseButton>(button - SDL_BUTTON_LEFT);
    }
}
