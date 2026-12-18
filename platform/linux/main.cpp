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
import menu;
import notifySendBackend;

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

        // Linux에는 창에 붙는 네이티브 메뉴 API가 없어서 창 안에 직접 그림
        app::app app(
            launch,
            manifest,
            {.profilerAllowed = profiler::allowed(
                 project::isDebugBuild,
                 std::getenv("VKLR_PROFILER"),
                 config.Get<bool>("profiler", false)
             )},
            {.menu = std::make_unique<menu::DrawnBackend>(),
             .notify = std::make_unique<NotifySendBackend>()}
        );
        app.run();
    } catch (const std::exception& e) {
        Logger::Log(e.what(), "Error");

        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
