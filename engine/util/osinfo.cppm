module;
#define OS_LIST \
    X(Windows)  \
    X(macOS)    \
    X(Linux)    \
    X(Unknown)

export module osinfo;
import projinfo;

import std;

namespace fs = std::filesystem;

export namespace os {
#define X(name) name,
    enum OS { OS_LIST };
#undef X

#define X(name) #name,
    std::string_view OSname[] = {OS_LIST};
#undef X

#if defined(_WIN32)
    inline OS os = Windows;
#elif defined(__linux__)
    inline OS os = Linux;
#elif defined(__APPLE__)
    inline OS os = macOS;
#else
    inline OS os = Unknown;
#endif

    inline std::string_view name = OSname[os];

    // 정적 초기화 중이라 예외 금지: main 전에 terminate
    inline fs::path appPath = []() -> fs::path {
        std::error_code ec;
        fs::path cwd = fs::current_path(ec);
#ifndef NDEBUG
        return cwd;
#endif

        auto env = [](const char* key) -> std::string {
            const char* v = std::getenv(key);
            return v ? v : "";
        };

        fs::path base;
        fs::path sub;
        switch (os) {
            case Windows:
                base = env("LOCALAPPDATA");
                break;
            case Linux:
                base = env("XDG_DATA_HOME");
                if (base.empty()) {
                    base = env("HOME");
                    sub = ".local/share";
                }
                break;
            case macOS:
                base = env("HOME");
                sub = "Library/Application Support";
                break;
            default:
                return fs::path("/");
        }

        if (base.empty())
            return cwd;

        fs::path path = base / sub / project::name / "";
        fs::create_directories(path, ec);
        return path;
    }();
}