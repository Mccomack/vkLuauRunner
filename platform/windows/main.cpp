#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

// #include <GLFW/glfw3.h>

import std;
import osinfo;
import projinfo;
import Config;
import logger;
import app;
import profiler;
import content;
import vfs;
import luau;
import win32MenuBackend;
import win32ShortcutBackend;
import win32NotifyBackend;
import win32DialogDismisser;

namespace {
    Config& config = Config::getInstance();
}

int main(int argc, char** argv) {
    std::ios_base::sync_with_stdio(false);

    config.New();
    config.Load();

    Logger::Logf("{} v{}", project::name, project::version);
    Logger::Logf("Git hash: {}", project::gitHash);

    Logger::Logf("Current OS: {}", os::name);

    Logger::Logf(
        "Current build type: {}", (project::isDebugBuild ? "Debug" : "Release")
    );

    Logger::Logf("appData folder path: {}", os::appPath.generic_string());

    try {
        const content::Launch launch = content::init(argc, argv);
        Logger::Logf("content folder path: {}", launch.root.generic_string());

        const content::Manifest manifest =
            content::loadManifest(VFS(launch.root));
        if (!manifest.name.empty())
            Logger::Logf("content: {} {}", manifest.name, manifest.version);

        app::app app(
            launch,
            manifest,
            {.profilerAllowed = profiler::allowed(
                 project::isDebugBuild,
                 std::getenv("VKLR_PROFILER"),
                 config.Get<bool>("profiler", false)
             )},
            {.menu = std::make_unique<Win32MenuBackend>(),
             .notify = std::make_unique<Win32NotifyBackend>(),
             .shortcuts = std::make_unique<Win32ShortcutBackend>(),
             .dialogDismisser = std::make_unique<Win32DialogDismisser>()}
        );
        app.run();
    } catch (const std::exception& e) {
        Logger::Log(e.what(), "Error");

        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
