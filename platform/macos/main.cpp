#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

// #include <GLFW/glfw3.h>

import std;
import osinfo;
import projinfo;
import Config;
import logger;
import app;
import luau;

namespace {
    Config& config = Config::getInstance();
}

int main() {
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
        app::app app;
        app.run();
    } catch (const std::exception& e) {
        Logger::Log(e.what(), "Error");

        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
