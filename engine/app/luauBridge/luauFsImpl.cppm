module;
#include <SDL3/SDL.h>

export module luauFsImpl;
import luau;

import std;

export class LuauFsImpl : public luau::library::FsBackend {
   public:
    // macOS, Linux는 Process.SetEnv로 바꾼 HOME 반영
    std::optional<std::string> homeFolder() const override {
        if (const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME))
            return home;
        return std::nullopt;
    }
};
