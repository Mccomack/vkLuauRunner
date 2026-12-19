module;
#include <SDL3/SDL.h>

export module resumePrompt;
import logger;

import std;

export namespace app {
    inline constexpr auto kResumeLimit = std::chrono::seconds(5);

    // 대화상자를 띄우지 못하면 중단
    bool askToKeepRunning(std::chrono::milliseconds ran) {
        constexpr int kWait = 0;
        constexpr int kStop = 1;
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT |
                 SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,
             kWait,
             "Wait"},
            {0, kStop, "Stop script"},
        };

        const std::string message = std::format(
            "A script has been running for {} seconds without yielding. "
            "It may be stuck in an infinite loop.",
            std::chrono::duration_cast<std::chrono::seconds>(ran).count()
        );
        const SDL_MessageBoxData box{
            SDL_MESSAGEBOX_WARNING,
            nullptr,
            "Script not responding",
            message.c_str(),
            static_cast<int>(std::size(buttons)),
            buttons,
            nullptr
        };

        int chosen = kStop;
        if (!SDL_ShowMessageBox(&box, &chosen)) {
            Logger::Log(
                std::string("cannot ask about a stuck script: ") +
                    SDL_GetError(),
                "Warn"
            );
            return false;
        }
        return chosen == kWait;
    }
}
