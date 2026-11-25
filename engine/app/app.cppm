module;
#include <SDL3/SDL.h>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

export module app;
import window;
import vfs;
import graphic;
import frameDriver;
import input;
import luau;

import osinfo;
import logger;
import Config;

import std;

export namespace app {
    class app;
}

class app::app {
   private:
    bool quit;
    static void beforeRender(app& obj);
    static void afterRender(app& obj);

    Window mainWindow;
    graphic::app renderer;
    input::handler inputHandler;

    FrameDriver frameDriver{[this] { drawOne(); }};

    luau::State luaState{luau::SecurityType::eDefault};
    std::vector<luau::Environment> scripts;

    std::chrono::steady_clock::time_point fpsStart =
        std::chrono::steady_clock::now();
    int fpsFrames = 0;
    int fps = 0;

    void drawOne();

   public:
    app()
        : renderer(mainWindow),
          inputHandler(mainWindow) {
        frameDriver.setFpsLimit(Config::getInstance().Get<int>("fpsLimit", 60));

        SDL_AddEventWatch(resizingEventWatcher, this);
        frameDriver.start();

        luau::global::registerDefaultFunctions(*luaState);
        luau::library::registerDefaultLibraries(*luaState);
        luau::object::registerDefaultObjects(*luaState);
        luau::sandbox(luaState);

        scripts.reserve(2);
        luau::Environment& script1 = scripts.emplace_back(luaState);
        luau::sandbox(script1);
        luau::Environment& script2 = scripts.emplace_back(luaState);
        luau::sandbox(script2);

        try {
            // appdata 안에서만 require할 수 있고, 스크립트가 있는 폴더가 기준이다
            VFS vfs(os::appPath);
            vfs.moveTo("asset/script");
            script1.envData->vfs = std::make_shared<VFS>(vfs);
            script2.envData->vfs = std::make_shared<VFS>(vfs);

            luau::run::runLuauFile(
                *script1, os::appPath / "asset" / "script" / "main.luau"
            );
            Logger::Log("---");
            luau::run::runLuauFile(
                *script2, os::appPath / "asset" / "script" / "2ndrankedppl.luau"
            );
        } catch (const std::exception& e) {
            Logger::Log(e.what(), "Error");
        }
    };

    ~app() {
        frameDriver.stop();

        SDL_RemoveEventWatch(resizingEventWatcher, this);
    }

    app(const app&) = delete;
    app& operator=(const app&) = delete;

    static bool resizingEventWatcher(void* userdata, SDL_Event* e);

    void run();
};

void app::app::drawOne() {
    fpsFrames++;
    auto now = std::chrono::steady_clock::now();
    if (now - fpsStart >= std::chrono::seconds(1)) {
        fps = fpsFrames;
        Logger::Logf(Logger::Level::Trace, "FPS {}", fps);
        fpsFrames = 0;
        fpsStart = now;
    }

    renderer.clearText();
    renderer.drawText(
        std::format("vkLuauRunner\nFPS: {}", fps),
        glm::vec2(16.0f, 16.0f),
        24.0f,
        glm::vec4(1.0f, 1.0f, 1.0f, 1.0f)
    );

    renderer.drawFrame();
}

void app::app::beforeRender(app& obj) {
    // TODO: impl
    // input handle
    // 구스범스바보 factos 👀

    static input::Status beforeStatus = input::Status::eNone;
    input::Status status = obj.inputHandler.getKeyStatus(input::keyboard::W);

    if (status == beforeStatus)
        return;

    beforeStatus = status;
    Logger::Log(status == input::Status::ePress ? "press" : "not press");
}

void app::app::afterRender(app& obj) {
    // TODO: impl
}

bool app::app::resizingEventWatcher(void* userdata, SDL_Event* e) {
    auto* self = static_cast<class app::app*>(userdata);

    switch (e->type) {
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: {
            if (e->window.windowID != SDL_GetWindowID(self->mainWindow))
                break;

            self->mainWindow.setPixelSize(e->window.data1, e->window.data2);

            bool due = self->frameDriver.isFrameDue();
            Logger::Logf(
                Logger::Level::Trace,
                "EV pixel {}x{} {}",
                e->window.data1,
                e->window.data2,
                due ? "draw" : "skip=throttle"
            );
            if (due)
                self->frameDriver.draw();
            break;
        }
        case SDL_EVENT_WINDOW_RESIZED:
            self->mainWindow.setFinalSize(e->window.data1, e->window.data2);
            break;
    }

    return true;
}

void app::app::run() {
    bool quit = false;
    SDL_Event e;

    while (!quit) {
        beforeRender(*this);

        luau::TaskScheduler::getInstance().drain();

        while (SDL_PollEvent(&e)) {
            switch (e.type) {
                case SDL_EVENT_QUIT:
                    quit = true;
                    break;
                case SDL_EVENT_WINDOW_RESIZED:
                    mainWindow.setFinalSize(e.window.data1, e.window.data2);
                    break;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                    mainWindow.setPixelSize(e.window.data1, e.window.data2);
                    break;
                case SDL_EVENT_WINDOW_MINIMIZED:
                    mainWindow.setMinimizedFlag(true);
                    break;
                case SDL_EVENT_WINDOW_RESTORED:
                    mainWindow.setMinimizedFlag(false);
                    break;
                default:
                    Logger::Debugf(
                        "SDL Event didn't handled. event type: {}", e.type
                    );
                    break;
            }
        }

        frameDriver.waitForNextFrame();
        frameDriver.draw();

        afterRender(*this);

        frameDriver.markLoopTick();
    }
}
