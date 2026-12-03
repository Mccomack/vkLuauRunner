module;
#include <SDL3/SDL.h>
#include <lua.h>

export module desktopServices;
import luau;
import luauTrayImpl;
import notify;

import std;

// 알림과 트레이. 객체는 State보다 오래 살아야 해서 app의 luaState보다 먼저 선언
export class DesktopServices {
   public:
    static constexpr std::size_t kMaxLiveTrays = 8;
    static constexpr std::size_t kMaxTrays = 64;

   private:
    struct TrayEntry {
        LuauTrayImpl impl;
        luau::object::TrayObject object;

        TrayEntry(const luau::object::TrayObject::Spec& spec)
            : impl(spec.icon, spec.tooltip, callbacks()),
              object(impl, spec.tooltip) {}

        // object는 impl 뒤에 생김: 콜백은 호출될 때만 object에 접근
        LuauTrayImpl::Callbacks callbacks() {
            return {
                [this] { object.notifyClicked(); },
                [this](int tag) { object.notifyMenuTag(tag); },
            };
        }
    };

    notify::Center center;
    luau::object::NotificationObject notification{center};
    // 파괴된 트레이도 State가 끝날 때까지 남김: 스크립트가 핸들을 쥐고 있음
    std::list<TrayEntry> trays;

    luau::object::TrayObject& createTray(
        const luau::object::TrayObject::Spec& spec
    ) {
        std::size_t live = std::ranges::count_if(trays, [](const TrayEntry& t) {
            return t.object.isAlive();
        });
        if (live >= kMaxLiveTrays)
            throw std::runtime_error(
                std::format("at most {} trays can exist at once", kMaxLiveTrays)
            );
        if (trays.size() >= kMaxTrays)
            throw std::runtime_error(
                std::format("at most {} trays can be created", kMaxTrays)
            );

        return trays.emplace_back(spec).object;
    }

   public:
    explicit DesktopServices(std::unique_ptr<notify::Backend> notifier)
        : center(std::move(notifier)) {}

    ~DesktopServices() { luau::object::TrayObject::setFactory({}); }

    DesktopServices(const DesktopServices&) = delete;
    DesktopServices& operator=(const DesktopServices&) = delete;

    void install(lua_State* L) {
        luau::object::addService(L, notification.info());
        luau::object::TrayObject::registerLibrary(L);
        luau::object::TrayObject::setFactory([this](const auto& spec) -> auto& {
            return createTray(spec);
        });
    }

    // 알림 이벤트면 처리하고 true
    bool handleEvent(const SDL_Event& e) {
        if (e.type != notify::eventType())
            return false;

        auto kind = static_cast<notify::EventKind>(
            reinterpret_cast<std::intptr_t>(e.user.data1)
        );
        notification.notifyEvent(e.user.code, kind);
        return true;
    }
};
