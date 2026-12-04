module;
#include <lua.h>

export module luau:object.instance.luauStore;
import :common;
import :taskScheduler;
import :object.event;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.store;

import std;

namespace luau::instance {
    // 공통 이벤트 뒤에 ClassInfo::events 순서
    enum class EventSlot : std::size_t {
        ChildAdded,
        ChildRemoved,
        Destroying,
        Changed,
        Class
    };

    // 이벤트마다 스크립트가 처음 읽을 때 만들어 신호에 연결
    struct InstEvents {
        // EventSlot 순서. 아직 안 만든 칸은 null
        std::vector<std::unique_ptr<luau::Event>> events;
        // Event보다 먼저 끊기도록 뒤에 선언
        std::vector<std::shared_ptr<void>> links;

        template <typename F>
        void forEach(F&& f) {
            for (auto& e : events)
                if (e)
                    f(*e);
        }
    };

    // State마다 하나. 마지막 userdata가 사라질 때까지 남음(lua_close 중 소멸자)
    struct Binding : std::enable_shared_from_this<Binding> {
        lua_State* main = nullptr;
        Store store;
        // store보다 먼저 사라지도록 뒤에 선언
        std::unordered_map<const Inst*, std::unique_ptr<InstEvents>> events;
    };

    // 정적 소멸 순서 문제 회피로 해제 안 함
    std::unordered_map<lua_State*, std::shared_ptr<Binding>>& contexts();
    Binding& bindingFor(lua_State* L);

    // 지연 이벤트 인자: 실행 전 수거 방지
    struct Pin {
        std::shared_ptr<Binding> binding;
        Inst* inst;

        Pin(Binding& b, Inst& i)
            : binding(b.shared_from_this()),
              inst(&i) {
            inst->refs++;
        }
        ~Pin() {
            inst->refs--;
            requestSweep(binding->store);
        }
        Pin(const Pin&) = delete;
        Pin& operator=(const Pin&) = delete;
    };

    struct InstRef {
        std::shared_ptr<Pin> pin;
    };

    inline InstRef refOf(Binding& b, Inst& i) {
        return InstRef{std::make_shared<Pin>(b, i)};
    }

    // proxy.cppm에 정의
    void pushInst(lua_State* L, Inst& i);

    // Event::fire가 ADL로 찾음
    inline void pushArg(lua_State* L, const InstRef& r) {
        pushInst(L, *r.pin->inst);
    }

    // slot은 EventSlot 값 또는 Class + 클래스 이벤트 순번
    luau::Event& eventOf(Binding& b, Inst& i, std::size_t slot);
}

namespace luau::instance {
    namespace {
        void closeBinding(lua_State* main) {
            auto it = contexts().find(main);
            if (it == contexts().end())
                return;
            std::shared_ptr<Binding> b = std::move(it->second);
            contexts().erase(it);
            luau::removeStateCloseHook(b.get());
            closeStore(b->store);
        }
    }

    std::unordered_map<lua_State*, std::shared_ptr<Binding>>& contexts() {
        static auto* m =
            new std::unordered_map<lua_State*, std::shared_ptr<Binding>>;
        return *m;
    }
    luau::Event& eventOf(Binding& b, Inst& i, std::size_t slot) {
        auto& owned = b.events[&i];
        if (!owned)
            owned = std::make_unique<InstEvents>();
        InstEvents& e = *owned;
        if (e.events.size() <= slot)
            e.events.resize(slot + 1);
        if (e.events[slot])
            return *e.events[slot];

        e.events[slot] = std::make_unique<luau::Event>();
        const luau::Event& ev = *e.events[slot];
        auto keep = [&e](auto c) {
            e.links.push_back(std::make_shared<decltype(c)>(std::move(c)));
        };
        auto inst = [&b, &ev](Inst& k) { ev.fire(refOf(b, k)); };
        auto point = [&ev](float x, float y) { ev.fire(x, y); };
        auto plain = [&ev] { ev.fire(); };

        constexpr auto kClass = std::to_underlying(EventSlot::Class);
        switch (slot) {
            case std::to_underlying(EventSlot::ChildAdded):
                keep(i.childAdded.connect(inst));
                break;
            case std::to_underlying(EventSlot::ChildRemoved):
                keep(i.childRemoved.connect(inst));
                break;
            case std::to_underlying(EventSlot::Destroying):
                keep(i.destroying.connect(plain));
                break;
            case std::to_underlying(EventSlot::Changed):
                keep(i.changed.connect([&ev](std::string_view p) {
                    ev.fire(p);
                }));
                break;
            default: {
                ButtonSignals& s = *i.buttons;
                switch (static_cast<ButtonEvent>(slot - kClass)) {
                    case ButtonEvent::Click:
                        keep(s.click.connect(plain));
                        break;
                    case ButtonEvent::Down:
                        keep(s.down.connect(point));
                        break;
                    case ButtonEvent::Up:
                        keep(s.up.connect(point));
                        break;
                    case ButtonEvent::Enter:
                        keep(s.enter.connect(point));
                        break;
                    case ButtonEvent::Leave:
                        keep(s.leave.connect(point));
                        break;
                    case ButtonEvent::Activated:
                        keep(s.activated.connect(plain));
                        break;
                }
            }
        }
        return *e.events[slot];
    }

    Binding& bindingFor(lua_State* L) {
        lua_State* main = lua_mainthread(L);
        auto& map = contexts();
        if (auto it = map.find(main); it != map.end())
            return *it->second;

        auto b = std::make_shared<Binding>();
        b->main = main;
        Store& st = b->store;
        st.scheduleSweep = [weak = std::weak_ptr(b), main] {
            luau::TaskScheduler::getInstance().post(
                [weak] {
                    if (auto self = weak.lock())
                        sweep(self->store);
                },
                main
            );
        };
        Binding* raw = b.get();
        st.onDestroyed = [raw](Inst& i) {
            if (auto it = raw->events.find(&i); it != raw->events.end())
                it->second->forEach([](luau::Event& e) {
                    e.disconnectAllLater();
                });
        };
        st.onRemoved = [raw](Inst& i) {
            auto it = raw->events.find(&i);
            if (it == raw->events.end())
                return;
            it->second->forEach([](luau::Event& e) { e.disconnectAll(); });
            raw->events.erase(it);
        };
        map.emplace(main, b);
        luau::addStateCloseHook(b.get(), [main](lua_State* closing) {
            if (closing == main)
                closeBinding(main);
        });
        return *b;
    }
}
