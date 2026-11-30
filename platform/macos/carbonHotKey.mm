#include "carbonHotKey.h"

#include <Carbon/Carbon.h>

#include <cstring>
#include <map>
#include <string_view>

namespace {
    constexpr OSType kSignature = 'vkLR';

    VkHotKeyFn pressed = nullptr;
    EventHandlerRef handler = nullptr;
    std::map<int, EventHotKeyRef> refs;

    OSStatus onHotKey(EventHandlerCallRef, EventRef event, void*) {
        EventHotKeyID hotKey{};
        OSStatus status = GetEventParameter(
            event, kEventParamDirectObject, typeEventHotKeyID, nullptr,
            sizeof(hotKey), nullptr, &hotKey
        );
        if (status != noErr || hotKey.signature != kSignature)
            return eventNotHandledErr;
        if (pressed)
            pressed(static_cast<int>(hotKey.id));
        return noErr;
    }

    // ANSI 배열 위치 기준: 자판 배치가 달라도 같은 물리 키
    int keyCode(std::string_view key) {
        static const char kLetters[] = "abcdefghijklmnopqrstuvwxyz";
        static const int kLetterCodes[] = {
            kVK_ANSI_A, kVK_ANSI_B, kVK_ANSI_C, kVK_ANSI_D, kVK_ANSI_E,
            kVK_ANSI_F, kVK_ANSI_G, kVK_ANSI_H, kVK_ANSI_I, kVK_ANSI_J,
            kVK_ANSI_K, kVK_ANSI_L, kVK_ANSI_M, kVK_ANSI_N, kVK_ANSI_O,
            kVK_ANSI_P, kVK_ANSI_Q, kVK_ANSI_R, kVK_ANSI_S, kVK_ANSI_T,
            kVK_ANSI_U, kVK_ANSI_V, kVK_ANSI_W, kVK_ANSI_X, kVK_ANSI_Y,
            kVK_ANSI_Z,
        };
        static const int kDigitCodes[] = {
            kVK_ANSI_0, kVK_ANSI_1, kVK_ANSI_2, kVK_ANSI_3, kVK_ANSI_4,
            kVK_ANSI_5, kVK_ANSI_6, kVK_ANSI_7, kVK_ANSI_8, kVK_ANSI_9,
        };
        static const std::pair<char, int> kPunct[] = {
            {'-', kVK_ANSI_Minus},        {'=', kVK_ANSI_Equal},
            {'[', kVK_ANSI_LeftBracket},  {']', kVK_ANSI_RightBracket},
            {'\\', kVK_ANSI_Backslash},   {';', kVK_ANSI_Semicolon},
            {'\'', kVK_ANSI_Quote},       {',', kVK_ANSI_Comma},
            {'.', kVK_ANSI_Period},       {'/', kVK_ANSI_Slash},
            {'`', kVK_ANSI_Grave},
        };
        static const std::pair<std::string_view, int> kNamed[] = {
            {"Enter", kVK_Return},       {"Tab", kVK_Tab},
            {"Space", kVK_Space},        {"Escape", kVK_Escape},
            {"Backspace", kVK_Delete},   {"Delete", kVK_ForwardDelete},
            {"Home", kVK_Home},          {"End", kVK_End},
            {"PageUp", kVK_PageUp},      {"PageDown", kVK_PageDown},
            {"ArrowUp", kVK_UpArrow},    {"ArrowDown", kVK_DownArrow},
            {"ArrowLeft", kVK_LeftArrow}, {"ArrowRight", kVK_RightArrow},
            {"F1", kVK_F1},   {"F2", kVK_F2},   {"F3", kVK_F3},
            {"F4", kVK_F4},   {"F5", kVK_F5},   {"F6", kVK_F6},
            {"F7", kVK_F7},   {"F8", kVK_F8},   {"F9", kVK_F9},
            {"F10", kVK_F10}, {"F11", kVK_F11}, {"F12", kVK_F12},
        };

        if (key.size() == 1) {
            char c = key[0];
            if (const char* p = std::strchr(kLetters, c); p && c)
                return kLetterCodes[p - kLetters];
            if (c >= '0' && c <= '9')
                return kDigitCodes[c - '0'];
            for (const auto& [ch, code] : kPunct)
                if (ch == c)
                    return code;
            return -1;
        }
        for (const auto& [name, code] : kNamed)
            if (key == name)
                return code;
        return -1;
    }
}

int vkHotKeyInit(VkHotKeyFn onPressed) {
    pressed = onPressed;
    if (handler)
        return 1;

    EventTypeSpec spec{kEventClassKeyboard, kEventHotKeyPressed};
    OSStatus status = InstallApplicationEventHandler(
        NewEventHandlerUPP(onHotKey), 1, &spec, nullptr, &handler
    );
    return status == noErr;
}

int vkHotKeyRegister(int id, const char* key, unsigned modifiers) {
    if (!handler || !key)
        return 0;

    int code = keyCode(key);
    if (code < 0)
        return 0;

    UInt32 carbonMods = 0;
    if (modifiers & VK_HOTKEY_MOD_CTRL)
        carbonMods |= controlKey;
    if (modifiers & VK_HOTKEY_MOD_SHIFT)
        carbonMods |= shiftKey;
    if (modifiers & VK_HOTKEY_MOD_ALT)
        carbonMods |= optionKey;
    if (modifiers & VK_HOTKEY_MOD_META)
        carbonMods |= cmdKey;

    EventHotKeyID hotKey{kSignature, static_cast<UInt32>(id)};
    EventHotKeyRef ref = nullptr;
    OSStatus status = RegisterEventHotKey(
        static_cast<UInt32>(code), carbonMods, hotKey,
        GetApplicationEventTarget(), 0, &ref
    );
    if (status != noErr)
        return 0;

    refs[id] = ref;
    return 1;
}

void vkHotKeyUnregister(int id) {
    auto it = refs.find(id);
    if (it == refs.end())
        return;

    UnregisterEventHotKey(it->second);
    refs.erase(it);
}
