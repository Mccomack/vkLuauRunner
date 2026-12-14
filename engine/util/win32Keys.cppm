export module win32Keys;
import globalshortcut;

import std;

// windows.h 없이 테스트하려고 VK_*, MOD_* 값을 직접 적음
export namespace win32keys {
    // 모르는 키와 자판 배치에 따라 다른 문자는 0
    unsigned virtualKey(std::string_view key);

    // MOD_NOREPEAT 항상 포함
    unsigned modifiers(const globalshortcut::Accelerator& acc);
}

unsigned win32keys::virtualKey(std::string_view key) {
    if (key.size() == 1) {
        char c = key[0];
        if (c >= 'a' && c <= 'z')
            return static_cast<unsigned>(c - 'a' + 'A');
        if (c >= '0' && c <= '9')
            return static_cast<unsigned>(c);
        return 0;
    }

    static constexpr std::pair<std::string_view, unsigned> kNamed[] = {
        {"Enter", 0x0D},     {"Tab", 0x09},        {"Space", 0x20},
        {"Escape", 0x1B},    {"Backspace", 0x08},  {"Delete", 0x2E},
        {"Home", 0x24},      {"End", 0x23},        {"PageUp", 0x21},
        {"PageDown", 0x22},  {"ArrowUp", 0x26},    {"ArrowDown", 0x28},
        {"ArrowLeft", 0x25}, {"ArrowRight", 0x27}, {"F1", 0x70},
        {"F2", 0x71},        {"F3", 0x72},         {"F4", 0x73},
        {"F5", 0x74},        {"F6", 0x75},         {"F7", 0x76},
        {"F8", 0x77},        {"F9", 0x78},         {"F10", 0x79},
        {"F11", 0x7A},       {"F12", 0x7B},
    };
    for (const auto& [name, vk] : kNamed)
        if (key == name)
            return vk;
    return 0;
}

unsigned win32keys::modifiers(const globalshortcut::Accelerator& acc) {
    unsigned mods = 0x4000;
    if (acc.alt)
        mods |= 0x0001;
    if (acc.ctrl)
        mods |= 0x0002;
    if (acc.shift)
        mods |= 0x0004;
    if (acc.meta)
        mods |= 0x0008;
    return mods;
}
