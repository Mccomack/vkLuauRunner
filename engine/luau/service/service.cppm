module;
#include <lua.h>

export module luau:service;
export import :service.log;
export import :service.dialog;
import :common;

import std;

export namespace luau::service {
    struct Requirement {
        std::string_view name;
        SecurityType level = SecurityType::eNone;
        Capability cap = Capability::eNone;
    };

    // GetService가 검사. 멤버별 검사는 객체 쪽에 그대로 둠
    constexpr Requirement kServices[] = {
        {"Clipboard", SecurityType::eDefault},
        {"Power", SecurityType::eNone},
        {"GlobalShortcut", SecurityType::ePlugin, Capability::eShortcut},
        {"Gamepad", SecurityType::eNone},
        {"Notification", SecurityType::eNone},
        {"Log", SecurityType::eNone},
        {"Dialog", SecurityType::eDefault},
    };
}
