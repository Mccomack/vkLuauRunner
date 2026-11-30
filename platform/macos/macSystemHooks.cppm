module;
#include "carbonHotKey.h"
#include "sleepWatcher.h"

export module macSystemHooks;
import globalshortcut;
import luauPowerImpl;

import std;

export class CarbonShortcutBackend : public globalshortcut::Backend {
    bool ready = false;

   public:
    CarbonShortcutBackend()
        : ready(vkHotKeyInit(&globalshortcut::postTrigger) != 0) {}

    bool supported() const override { return ready; }

    bool registerKey(int id, const globalshortcut::Accelerator& acc) override {
        unsigned mods = (acc.ctrl ? VK_HOTKEY_MOD_CTRL : 0) |
                        (acc.shift ? VK_HOTKEY_MOD_SHIFT : 0) |
                        (acc.alt ? VK_HOTKEY_MOD_ALT : 0) |
                        (acc.meta ? VK_HOTKEY_MOD_META : 0);
        return ready && vkHotKeyRegister(id, acc.key.c_str(), mods) != 0;
    }

    void unregister(int id) override { vkHotKeyUnregister(id); }
};

// SDL 이벤트 서브시스템이 켜진 뒤(app 생성 뒤)에 만들어야 함
export class CocoaSleepWatcher {
    VkSleepWatcher handle;

    static void onChange(int willSleep) {
        power::post(willSleep ? power::kSuspend : power::kResume);
    }

   public:
    CocoaSleepWatcher()
        : handle(vkSleepWatcherStart(&CocoaSleepWatcher::onChange)) {}
    ~CocoaSleepWatcher() { vkSleepWatcherStop(handle); }

    CocoaSleepWatcher(const CocoaSleepWatcher&) = delete;
    CocoaSleepWatcher& operator=(const CocoaSleepWatcher&) = delete;
};
