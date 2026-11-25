module;
#include <SDL3/SDL.h>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

export module app;
import window;
import vfs;
import content;
import graphic;
import frameDriver;
import luauWindowImpl;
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
    bool quit = false;
    static void beforeRender(app& obj);
    static void afterRender(app& obj);

    Window mainWindow;
    graphic::app renderer;
    input::handler inputHandler;

    FrameDriver frameDriver{[this] { drawOne(); }};

    LuauWindowImpl luauWindow{mainWindow};
    // luaState보다 먼저 선언 (종료 훅)
    luau::object::WindowObject windowObject{luauWindow};

    // scripts 먼저, luaState 나중에 해제
    luau::State luaState{luau::SecurityType::eDefault};
    std::vector<luau::Environment> scripts;

    std::chrono::steady_clock::time_point fpsStart =
        std::chrono::steady_clock::now();
    int fpsFrames = 0;
    int fps = 0;

    void drawOne();

   public:
    explicit app(const content::Manifest& manifest)
        : renderer(mainWindow),
          inputHandler(mainWindow) {
        frameDriver.setFpsLimit(Config::getInstance().Get<int>("fpsLimit", 60));

        SDL_AddEventWatch(resizingEventWatcher, this);
        frameDriver.start();

        luau::global::registerDefaultFunctions(*luaState);
        luau::library::registerDefaultLibraries(*luaState);
        luau::object::registerDefaultObjects(*luaState);

        windowObject.setOnClose([this] { quit = true; });
        luau::registerObject(*luaState, windowObject.info());
        luau::sandbox(luaState);

        scripts.reserve(1);
        luau::Environment& script = scripts.emplace_back(luaState);
        luau::sandbox(script);

        try {
            VFS vfs(content::root());

            const std::string mainPath = vfs.resolve(manifest.main).value();
            vfs.moveTo(
                std::filesystem::path(mainPath).parent_path().generic_string()
            );
            script.envData->vfs = std::make_shared<VFS>(vfs);

            auto source = vfs.readFile(mainPath);
            if (!source)
                throw std::runtime_error("cannot read " + mainPath);

            luau::run::runLuau(*script, *source, "@" + mainPath.substr(1));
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
    SDL_Event e;

    while (!quit) {
        beforeRender(*this);

        luau::TaskScheduler::getInstance().drain();

        while (SDL_PollEvent(&e)) {
            switch (e.type) {
                // SDL 자동 종료 대신 직접 처리 (BindOnClose 취소용)
                case SDL_EVENT_QUIT:
                case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                    windowObject.requestClose();
                    break;
                case SDL_EVENT_WINDOW_RESIZED:
                    mainWindow.setFinalSize(e.window.data1, e.window.data2);
                    windowObject.notifyResized(e.window.data1, e.window.data2);
                    break;
                case SDL_EVENT_WINDOW_MOVED:
                    windowObject.notifyMoved(e.window.data1, e.window.data2);
                    break;
                case SDL_EVENT_WINDOW_FOCUS_GAINED:
                    windowObject.notifyFocusChanged(true);
                    break;
                case SDL_EVENT_WINDOW_FOCUS_LOST:
                    windowObject.notifyFocusChanged(false);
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

    luau::TaskScheduler::getInstance().drain();
}
