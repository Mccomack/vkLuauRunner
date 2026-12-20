module;
#include <lua.h>

export module appServices;
import luau;
import globalshortcut;
import luauGamepadImpl;
import luauGlobalShortcutImpl;
import luauClipboardImpl;
import luauAudioImpl;
import luauPowerImpl;
import sdlDialogBackend;
import osinfo;
import eventRouter;
import window;

import std;

// 객체는 State보다 오래 살아야 해서 app의 luaState보다 먼저 선언.
// 서비스는 처음 허용된 GetService에서 만듦. 없으면 알림을 건너뜀
export class AppServices {
   private:
    luau::TaskScheduler& tasks;

    std::unique_ptr<luau::object::DialogBackend> dialogs;
    // dialogs가 SDL 구현일 때만
    SdlDialogBackend* sdl = nullptr;
    luau::service::Lazy<luau::service::DialogService> dialogService{[this] {
        return std::make_unique<luau::service::DialogService>(dialogs.get());
    }};

    LuauGamepadImpl gamepad;
    luau::service::Lazy<luau::object::GamepadObject> gamepadService{[this] {
        return std::make_unique<luau::object::GamepadObject>(gamepad);
    }};
    // shortcut보다 오래 살아야 함
    std::unique_ptr<globalshortcut::Backend> shortcutBackend;
    LuauGlobalShortcutImpl shortcut{*shortcutBackend, os::os == os::macOS};
    luau::service::Lazy<luau::object::GlobalShortcutObject> shortcutService{
        [this] {
            return std::make_unique<luau::object::GlobalShortcutObject>(
                shortcut
            );
        }
    };
    LuauClipboardImpl clipboard;
    luau::service::Lazy<luau::object::ClipboardObject> clipboardService{[this] {
        return std::make_unique<luau::object::ClipboardObject>(clipboard);
    }};
    LuauAudioImpl audio;
    luau::service::Lazy<luau::object::AudioObject> audioService{[this] {
        return std::make_unique<luau::object::AudioObject>(audio);
    }};
    // 보이스가 멈출 때마다 메인 스레드 작업을 하나만 올림
    std::atomic<bool> audioWakeQueued{false};
    void notifyAudioEnded() {
        if (audioWakeQueued.exchange(true))
            return;
        tasks.post(
            [this] {
                audioWakeQueued = false;
                if (auto* a = audioService.find())
                    a->poll();
            },
            &audio
        );
    }
    // OpenAL이 이벤트를 버려도 Ended가 늦을 뿐 사라지지 않게: 재생 중에만
    // 느리게 확인. 재생 중인 보이스가 없으면 아무것도 예약하지 않음
    static constexpr std::chrono::milliseconds kAudioSweepInterval{500};
    bool audioSweepArmed = false;
    LuauPowerImpl power;
    luau::service::Lazy<luau::object::PowerObject> powerService{[this] {
        return std::make_unique<luau::object::PowerObject>(power);
    }};
    std::chrono::steady_clock::time_point lastPowerPoll =
        std::chrono::steady_clock::now();

    void armAudioSweep() {
        if (audioSweepArmed || !busy())
            return;
        audioSweepArmed = true;
        tasks.postDelayed(
            kAudioSweepInterval,
            [this] {
                audioSweepArmed = false;
                if (auto* a = audioService.find())
                    a->poll();
            },
            &audio
        );
    }

    void pollPower(std::chrono::steady_clock::time_point now) {
        if (now - lastPowerPoll < luau::object::kPowerPollInterval)
            return;
        lastPowerPoll = now;
        if (auto* p = powerService.find())
            p->poll();
    }

   public:
    // dialogs가 비면 SDL 구현, shortcuts가 비면 Null 구현
    AppServices(
        luau::TaskScheduler& tasks,
        std::unique_ptr<luau::object::DialogBackend> dialogBackend,
        SdlDialogBackend::WindowLookup windowOf,
        std::unique_ptr<DialogDismisser> dismisser,
        std::unique_ptr<globalshortcut::Backend> shortcuts
    )
        : tasks(tasks),
          dialogs(std::move(dialogBackend)),
          shortcutBackend(
              shortcuts ? std::move(shortcuts)
                        : std::make_unique<globalshortcut::NullBackend>()
          ) {
        if (!dialogs) {
            auto backend = std::make_unique<SdlDialogBackend>(
                std::move(windowOf), std::move(dismisser)
            );
            sdl = backend.get();
            dialogs = std::move(backend);
        }
    }

    AppServices(const AppServices&) = delete;
    AppServices& operator=(const AppServices&) = delete;

    void install(lua_State* L) {
        luau::object::addService(L, "Gamepad", gamepadService.factory());
        luau::object::addService(
            L, "GlobalShortcut", shortcutService.factory()
        );
        luau::object::addService(L, "Clipboard", clipboardService.factory());
        luau::object::addService(L, "Audio", audioService.factory());
        audio.setEndedNotifier([this] { notifyAudioEnded(); });
        luau::object::addService(L, "Power", powerService.factory());
        luau::object::addService(L, "Dialog", dialogService.factory());
    }

    // 콜백이 더 불리지 않게 한 뒤 올려 둔 작업을 지움
    void closeAudio() {
        audio.close();
        tasks.cancelOwner(&audio);
    }

    void tick(std::chrono::steady_clock::time_point now) {
        pollPower(now);
        armAudioSweep();
    }

    bool busy() const {
        auto* a = audioService.find();
        return a && a->busy();
    }

    // 창이 다 닫힌 뒤의 대화상자 표시 방지
    void cancelDialogs() {
        if (sdl)
            tasks.cancelOwner(sdl);
    }

    bool windowReleased(Window& window) { return !sdl || sdl->release(window); }

    app::EventRouter::ServiceTargets eventTargets() {
        return {
            .gamepadImpl = gamepad,
            .gamepad = gamepadService,
            .clipboard = clipboardService,
            .power = powerService,
            .shortcutImpl = shortcut,
            .shortcut = shortcutService,
        };
    }
};
