module;
#include <cstdlib>

export module resizeToggles;

import std;

// macOS 외에서는 모두 꺼짐
export namespace resizeToggles {
    struct Flags {
        bool immediate = false;
        bool transaction = false;
        bool wait = false;
    };

    const Flags& flags();
    // 켜진 토글 이름을 공백으로 이음. 모두 꺼지면 빈 문자열
    std::string describe();

    // 메인 스레드가 쓰고 그리기 스레드가 읽음
    void setLiveResizing(bool value);
    bool liveResizing();
}

namespace {
    bool envOn(const char* name) {
        const char* value = std::getenv(name);
        return value && std::string_view(value) == "1";
    }

    std::atomic<bool> liveResizingNow{false};
}

const resizeToggles::Flags& resizeToggles::flags() {
#if defined(__APPLE__)
    static const Flags value{
        .immediate = envOn("VKLR_RESIZE_IMMEDIATE"),
        .transaction = envOn("VKLR_RESIZE_TRANSACTION"),
        .wait = envOn("VKLR_RESIZE_WAIT"),
    };
#else
    static const Flags value{};
#endif
    return value;
}

std::string resizeToggles::describe() {
    const Flags& f = flags();
    std::string names;
    for (auto [on, name] : {
             std::pair{f.immediate, "IMMEDIATE"},
             std::pair{f.transaction, "TRANSACTION"},
             std::pair{f.wait, "WAIT"},
         }) {
        if (!on)
            continue;
        if (!names.empty())
            names += ' ';
        names += name;
    }
    return names;
}

void resizeToggles::setLiveResizing(bool value) {
    liveResizingNow.store(value, std::memory_order_relaxed);
}

bool resizeToggles::liveResizing() {
    return liveResizingNow.load(std::memory_order_relaxed);
}
