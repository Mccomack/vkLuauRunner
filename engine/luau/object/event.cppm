module;
#include <lua.h>
#include <lualib.h>

export module luau:object.event;
import :common;
import :taskScheduler;
import logger;
import signal_safe;

import std;

export namespace luau {
    inline void pushArg(lua_State* L, bool v) {
        lua_pushboolean(L, v);
    }
    inline void pushArg(lua_State* L, const char* v) {
        lua_pushstring(L, v);
    }
    inline void pushArg(lua_State* L, std::string_view v) {
        lua_pushlstring(L, v.data(), v.size());
    }
    inline void pushArg(lua_State* L, const std::string& v) {
        lua_pushlstring(L, v.data(), v.size());
    }
    inline void pushArg(lua_State* L, const std::optional<std::string>& v) {
        if (v)
            pushArg(L, *v);
        else
            lua_pushnil(L);
    }
    template <typename T>
        requires(std::is_arithmetic_v<T> && !std::is_same_v<T, bool>)
    void pushArg(lua_State* L, T v) {
        lua_pushnumber(L, static_cast<double>(v));
    }
    inline void pushArg(lua_State* L, EnumItem v) {
        pushEnumItem(L, v);
    }
    template <MappedEnum E>
    void pushArg(lua_State* L, E v) {
        pushEnum(L, v);
    }

    // State 닫기 전 호출: 핸들러 제거. 함수 ref는 해제 안 함
    void releaseEventsFor(lua_State* main);

    class Event {
       public:
        using Pusher = std::function<int(lua_State*)>;

        struct Impl;

       private:
        std::shared_ptr<Impl> impl;

        void post(Pusher push) const;

        template <typename T>
        static constexpr bool isCString =
            std::is_pointer_v<T> &&
            std::is_same_v<std::remove_cv_t<std::remove_pointer_t<T>>, char>;

        // 문자열 포인터, 뷰는 지연 실행 전 소유 복사. 널 포인터는 nil
        template <typename T>
        using Stored = std::conditional_t<
            isCString<T>,
            std::optional<std::string>,
            std::conditional_t<
                std::is_convertible_v<T, std::string_view>,
                std::string,
                T>>;

        template <typename T>
        static Stored<T> store(T v) {
            if constexpr (isCString<T>)
                return v ? std::optional<std::string>(v) : std::nullopt;
            else
                return Stored<T>(std::move(v));
        }

       public:
        Event();
        ~Event();

        Event(const Event&) = delete;
        Event& operator=(const Event&) = delete;

        template <typename... Args>
        void fire(Args... args) const {
            post([tup = std::tuple<Stored<Args>...>(store(std::move(args))...)](
                     lua_State* L
                 ) {
                std::apply([L](const auto&... v) { (pushArg(L, v), ...); }, tup);
                return static_cast<int>(sizeof...(Args));
            });
        }

        // 핸들러 수 (실행 전 Wait 포함)
        std::size_t handlerCount() const;

        // 메인 스레드, GC 소멸자 안 금지(lua_unref)
        void disconnectAll() const;
        // 앞서 보낸 fire가 실행된 뒤 끊음
        void disconnectAllLater() const;

        // State마다 하나만: objRegInfo::events 경유로만 호출
        void pushLuau(
            lua_State* L,
            std::string_view name,
            SecurityType connectLevel,
            Capability connectCap = Capability::eNone
        ) const;
    };

    // 연결이 e보다 먼저 끊겨야 함
    template <typename... Args>
    typename SafeSignal<Args...>::Connection relay(
        SafeSignal<Args...>& signal,
        const Event& e
    ) {
        return signal.connect([&e](Args... args) {
            e.fire(std::move(args)...);
        });
    }
}

struct luau::Event::Impl {
    struct Handler {
        std::uint64_t id = 0;
        bool isThread = false;
        bool once = false;
        lua_State* main = nullptr;
        int ref = 0;
        environmentContext* ctx = nullptr;
    };

    // 메인 스레드에서만 접근
    std::vector<Handler> handlers;
    bool tracked = false;

    // 다른 스레드에서 fire: 원자적
    std::atomic<std::uint64_t> nextId{1};
    std::atomic<std::size_t> count{0};

    std::uint64_t add(Handler h) {
        h.id = nextId.fetch_add(1);
        handlers.push_back(h);
        count = handlers.size();
        return h.id;
    }

    bool has(std::uint64_t id) const {
        return std::ranges::any_of(handlers, [&](const Handler& h) {
            return h.id == id;
        });
    }

    bool remove(std::uint64_t id) {
        auto it = std::ranges::find(handlers, id, &Handler::id);
        if (it == handlers.end())
            return false;

        lua_unref(it->main, it->ref);
        handlers.erase(it);
        count = handlers.size();
        return true;
    }

    void dropState(lua_State* main) {
        std::erase_if(handlers, [&](const Handler& h) { return h.main == main; });
        count = handlers.size();
    }

    void dispatch(std::uint64_t limit, const Pusher& push) {
        // 순회 중 연결/해제 대비 복사
        std::vector<Handler> snapshot;
        for (const Handler& h : handlers)
            if (h.id < limit)
                snapshot.push_back(h);

        for (const Handler& h : snapshot) {
            if (!has(h.id))
                continue;

            if (h.isThread) {
                lua_getref(h.main, h.ref);
                lua_State* th = lua_tothread(h.main, -1);
                lua_pop(h.main, 1);

                if (lua_status(th) == LUA_YIELD) {
                    int n = push(th);
                    luau::resumeThread(th, n);
                }

                remove(h.id);
                continue;
            }

            lua_State* th = lua_newthread(h.main);
            lua_setthreaddata(th, h.ctx);

            lua_getref(h.main, h.ref);
            lua_xmove(h.main, th, 1);

            if (h.once)
                remove(h.id);

            int n = push(th);
            luau::resumeThread(th, n);

            lua_pop(h.main, 1);
        }
    }
};

luau::Event::Event()
    : impl(std::make_shared<Impl>()) {}

luau::Event::~Event() = default;

std::size_t luau::Event::handlerCount() const {
    return impl->count.load();
}

void luau::Event::disconnectAll() const {
    while (!impl->handlers.empty())
        impl->remove(impl->handlers.back().id);
}

void luau::Event::disconnectAllLater() const {
    if (impl->count.load() == 0)
        return;

    TaskScheduler::getInstance().post(
        [weak = std::weak_ptr<Impl>(impl), limit = impl->nextId.load()] {
            auto self = weak.lock();
            if (!self)
                return;
            std::vector<std::uint64_t> ids;
            for (const Impl::Handler& h : self->handlers)
                if (h.id < limit)
                    ids.push_back(h.id);
            for (std::uint64_t id : ids)
                self->remove(id);
        }
    );
}

void luau::Event::post(Pusher push) const {
    if (impl->count.load() == 0)
        return;

    TaskScheduler::getInstance().post(
        [weak = std::weak_ptr<Impl>(impl),
         limit = impl->nextId.load(),
         push = std::move(push)] {
            if (auto self = weak.lock())
                self->dispatch(limit, push);
        }
    );
}

namespace {
    std::mutex liveMutex;

    std::vector<std::weak_ptr<luau::Event::Impl>>& liveImpls() {
        static std::vector<std::weak_ptr<luau::Event::Impl>> v;
        return v;
    }

    void track(const std::shared_ptr<luau::Event::Impl>& impl) {
        if (impl->tracked)
            return;
        impl->tracked = true;

        std::scoped_lock lock(liveMutex);
        std::erase_if(liveImpls(), [](const auto& w) { return w.expired(); });
        liveImpls().push_back(impl);
    }
}

void luau::releaseEventsFor(lua_State* main) {
    std::vector<std::shared_ptr<Event::Impl>> alive;
    {
        std::scoped_lock lock(liveMutex);
        for (const auto& w : liveImpls())
            if (auto impl = w.lock())
                alive.push_back(std::move(impl));
    }

    for (auto& impl : alive)
        impl->dropState(main);
}

namespace {
    constexpr int kEventTag = 92;
    constexpr int kConnectionTag = 93;

    struct EventHandle {
        std::weak_ptr<luau::Event::Impl> impl;
        luau::SecurityType connectLevel;
        luau::Capability connectCap;
        std::string name;
    };

    struct ConnectionHandle {
        std::weak_ptr<luau::Event::Impl> impl;
        std::uint64_t id;
    };

    void destroyEventHandle(lua_State*, void* p) {
        std::destroy_at(static_cast<EventHandle*>(p));
    }

    void destroyConnectionHandle(lua_State*, void* p) {
        std::destroy_at(static_cast<ConnectionHandle*>(p));
    }

    EventHandle& checkEvent(lua_State* L, int idx) {
        auto* h =
            static_cast<EventHandle*>(lua_touserdatatagged(L, idx, kEventTag));
        if (!h)
            luaL_typeerror(L, idx, "Event");
        return *h;
    }

    ConnectionHandle& checkConnection(lua_State* L, int idx) {
        auto* h = static_cast<ConnectionHandle*>(
            lua_touserdatatagged(L, idx, kConnectionTag)
        );
        if (!h)
            luaL_typeerror(L, idx, "Connection");
        return *h;
    }

    int currentLevel(lua_State* L) {
        auto* env =
            static_cast<luau::environmentContext*>(lua_getthreaddata(L));
        return env ? static_cast<int>(env->secType) : 0;
    }

    std::shared_ptr<luau::Event::Impl> lockEvent(lua_State* L, EventHandle& h) {
        if (!luau::canAccess(L, h.connectLevel, h.connectCap)) {
            std::string_view perm = luau::capabilityName(h.connectCap);
            luaL_error(
                L,
                "Cannot connect to '%s'. required level: %d, current level: "
                "%d. %s%s%s",
                h.name.c_str(),
                static_cast<int>(h.connectLevel),
                currentLevel(L),
                perm.empty() ? "" : "permission: \"",
                perm.empty() ? "" : perm.data(),
                perm.empty() ? "" : "\""
            );
        }

        auto impl = h.impl.lock();
        if (!impl)
            luaL_error(L, "event '%s' is no longer valid", h.name.c_str());
        return impl;
    }

    int connectImpl(lua_State* L, bool once) {
        EventHandle& h = checkEvent(L, 1);
        luaL_checktype(L, 2, LUA_TFUNCTION);
        auto impl = lockEvent(L, h);

        luau::Event::Impl::Handler hd;
        hd.once = once;
        hd.main = lua_mainthread(L);
        hd.ref = lua_ref(L, 2);
        hd.ctx = luau::internContext(L);

        track(impl);
        std::uint64_t id = impl->add(hd);

        lua_setuserdatadtor(L, kConnectionTag, destroyConnectionHandle);
        auto* c = std::construct_at(
            static_cast<ConnectionHandle*>(lua_newuserdatatagged(
                L, sizeof(ConnectionHandle), kConnectionTag
            )),
            ConnectionHandle{impl, id}
        );
        (void)c;

        if (luaL_newmetatable(L, "luau.Connection")) {
            lua_pushcfunction(
                L,
                [](lua_State* L) -> int {
                    ConnectionHandle& c = checkConnection(L, 1);
                    const char* key = luaL_checkstring(L, 2);

                    if (std::strcmp(key, "Connected") == 0) {
                        auto impl = c.impl.lock();
                        lua_pushboolean(L, impl && impl->has(c.id));
                        return 1;
                    }
                    if (std::strcmp(key, "Disconnect") == 0) {
                        lua_pushcfunction(
                            L,
                            [](lua_State* L) -> int {
                                ConnectionHandle& c = checkConnection(L, 1);
                                if (auto impl = c.impl.lock())
                                    impl->remove(c.id);
                                return 0;
                            },
                            "Disconnect"
                        );
                        return 1;
                    }

                    luaL_error(L, "'%s' is not a valid member of Connection", key);
                    return 0;
                },
                "__index"
            );
            lua_setfield(L, -2, "__index");

            lua_pushcfunction(
                L,
                [](lua_State* L) -> int {
                    luaL_error(L, "Connection is read-only");
                    return 0;
                },
                "__newindex"
            );
            lua_setfield(L, -2, "__newindex");

            lua_pushstring(L, "Connection");
            lua_setfield(L, -2, "__type");
            lua_pushstring(L, "The metatable is locked");
            lua_setfield(L, -2, "__metatable");
            lua_setreadonly(L, -1, true);
        }
        lua_setmetatable(L, -2);

        return 1;
    }

    int eventConnect(lua_State* L) {
        return connectImpl(L, false);
    }

    int eventOnce(lua_State* L) {
        return connectImpl(L, true);
    }

    int eventWait(lua_State* L) {
        EventHandle& h = checkEvent(L, 1);
        auto impl = lockEvent(L, h);

        if (!lua_isyieldable(L))
            luaL_error(L, "Event:Wait: cannot yield from here");

        luau::Event::Impl::Handler hd;
        hd.isThread = true;
        hd.once = true;
        hd.main = lua_mainthread(L);
        lua_pushthread(L);
        hd.ref = lua_ref(L, -1);
        lua_pop(L, 1);
        hd.ctx = luau::internContext(L);

        track(impl);
        impl->add(hd);

        return lua_yield(L, 0);
    }
}

void luau::Event::pushLuau(
    lua_State* L,
    std::string_view name,
    SecurityType connectLevel,
    Capability connectCap
) const {
    lua_setuserdatadtor(L, kEventTag, destroyEventHandle);
    std::construct_at(
        static_cast<EventHandle*>(
            lua_newuserdatatagged(L, sizeof(EventHandle), kEventTag)
        ),
        EventHandle{impl, connectLevel, connectCap, std::string(name)}
    );

    if (luaL_newmetatable(L, "luau.Event")) {
        lua_newtable(L);
        lua_pushcfunction(L, eventConnect, "Connect");
        lua_setfield(L, -2, "Connect");
        lua_pushcfunction(L, eventOnce, "Once");
        lua_setfield(L, -2, "Once");
        lua_pushcfunction(L, eventWait, "Wait");
        lua_setfield(L, -2, "Wait");
        lua_setreadonly(L, -1, true);
        lua_setfield(L, -2, "__index");

        lua_pushcfunction(
            L,
            [](lua_State* L) -> int {
                luaL_error(L, "Event is read-only");
                return 0;
            },
            "__newindex"
        );
        lua_setfield(L, -2, "__newindex");

        lua_pushstring(L, "Event");
        lua_setfield(L, -2, "__type");
        lua_pushstring(L, "The metatable is locked");
        lua_setfield(L, -2, "__metatable");
        lua_setreadonly(L, -1, true);
    }
    lua_setmetatable(L, -2);
}
