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
export import :service.audio;
export import :service.luauAudio;
import :common;

import std;

export namespace luau::service {
    constexpr std::string_view kServices[] = {
        "Clipboard",
        "Power",
        "GlobalShortcut",
        "Gamepad",
        "Notification",
        "Log",
        "Dialog",
        "Tray",
        "Audio",
    };
}
