#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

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
import menu;
import cocoaMenuBackend;
import macSystemHooks;
import cocoaNotifyBackend;
import cocoaDialogDismisser;
import cocoaTrackingTimer;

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
        Logger::Logf(
            "content folder path: {}", launch.root.generic_string()
        );

        const content::Manifest manifest =
            content::loadManifest(VFS(launch.root));
        if (!manifest.name.empty())
            Logger::Logf("content: {} {}", manifest.name, manifest.version);

        std::unique_ptr<menu::Backend> menuBackend;
        if (std::getenv("VKLR_DRAWN_MENU"))  // 1로 하면 직접 메뉴 그림
            menuBackend = std::make_unique<menu::DrawnBackend>(true);
        else
            menuBackend = std::make_unique<CocoaMenuBackend>();

        app::app app(
            launch,
            manifest,
            {.profilerAllowed = profiler::allowed(
                 project::isDebugBuild,
                 std::getenv("VKLR_PROFILER"),
                 config.Get<bool>("profiler", false)
             )},
            {.menu = std::move(menuBackend),
             .notify = std::make_unique<CocoaNotifyBackend>(),
             .shortcuts = std::make_unique<CarbonShortcutBackend>(),
             .dialogDismisser = std::make_unique<CocoaDialogDismisser>(),
             .trackingTimer = std::make_unique<CocoaTrackingTimer>()}
        );
        CocoaSleepWatcher sleepWatcher;
        app.run();
    } catch (const std::exception& e) {
        Logger::Log(e.what(), "Error");

        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
