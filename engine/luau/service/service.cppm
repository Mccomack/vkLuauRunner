module;
#include <lua.h>

export module luau:service;
export import :service.power;
export import :service.luauPower;
export import :service.clipboard;
export import :service.luauClipboard;
export import :service.globalShortcut;
export import :service.luauGlobalShortcut;
export import :service.gamepad;
export import :service.luauGamepad;
export import :service.notification;
export import :service.luauNotification;
export import :service.luauLog;
export import :service.dialog;
export import :service.luauDialog;
export import :service.tray;
export import :service.luauTray;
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
        {"Tray", SecurityType::eDefault},
    };
}
