module;
#include <lua.h>
#include <lualib.h>

export module luau:object.event;
import :common;
import :taskScheduler;
import :library.task;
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
    // 그 State의 스케줄러에 묶인 Event만 정리
    void releaseEventsFor(lua_State* main);

    class Event {
       public:
        using Pusher = std::function<int(lua_State*)>;

        struct Impl;

       private:
        std::shared_ptr<Impl> impl;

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

        template <typename... Args>
        static Pusher pusher(Args... args) {
            std::tuple<Stored<Args>...> tup(store(std::move(args))...);
            return [tup = std::move(tup)](lua_State* L) {
                std::apply([L](const auto&... v) { (pushArg(L, v), ...); }, tup);
                return static_cast<int>(sizeof...(Args));
            };
        }

        static void post(const std::weak_ptr<Impl>& weak, Pusher push);

       public:
        Event();
        // 연결, 실행은 scheduler를 drain하는 스레드에서만
        explicit Event(TaskScheduler& scheduler);
        ~Event();

        Event(const Event&) = delete;
        Event& operator=(const Event&) = delete;

        template <typename... Args>
        void fire(Args... args) const {
            post(impl, pusher(std::move(args)...));
        }

        // 아무 스레드에서 호출 가능. Event가 사라진 뒤의 호출은 무시
        template <typename... Args>
        std::function<void(Args...)> firer() const {
            return [weak = std::weak_ptr<Impl>(impl)](Args... args) {
                post(weak, pusher(std::move(args)...));
            };
        }

        // 핸들러 수 (실행 전 Wait 포함)
        std::size_t handlerCount() const;

        // 메인 스레드, GC 소멸자 안 금지(lua_unref)
        void disconnectAll() const;
        // 앞서 보낸 fire가 실행된 뒤 끊음. 새 Connect, Wait은 바로 거부
        void disconnectAllLater() const;

        // State마다 하나만: objRegInfo::events 경유로만 호출
        void pushLuau(
            lua_State* L,
            std::string_view name,
            SecurityType connectLevel,
            Capability connectCap = Capability::eNone
        ) const;
    };

    template <typename... Args>
    typename SafeSignal<Args...>::Connection relay(
        SafeSignal<Args...>& signal,
        const Event& e
    ) {
        return signal.connect(e.firer<Args...>());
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
        // Wait: 다른 yield로 넘어간 스레드를 재개하지 않도록 비교
        const void* frame = nullptr;
    };

    // 생성 뒤 불변
    TaskScheduler* scheduler = nullptr;

    // scheduler를 drain하는 스레드에서만 접근
    std::vector<Handler> handlers;
    bool tracked = false;
    // 다른 스레드의 firer가 잠시 잡은 Impl이 소멸 뒤에 실행되지 않도록
    bool destroyed = false;
    std::atomic<bool> closed{false};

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

            // 예외가 나도 main 스택을 되돌리고 남은 핸들러 계속
            const int top = lua_gettop(h.main);
            try {
                if (h.isThread) {
                    lua_getref(h.main, h.ref);
                    lua_State* th = lua_tothread(h.main, -1);
                    lua_pop(h.main, 1);

                    if (lua_status(th) == LUA_YIELD &&
                        luau::takeWait(th, h.ref) &&
                        luau::library::task_frameFunc(th) == h.frame) {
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
            } catch (const std::exception& e) {
                lua_settop(h.main, top);
                if (h.isThread)
                    remove(h.id);
                Logger::Log(e.what(), "Error");
            }
        }
    }
};

luau::Event::Event()
    : Event(TaskScheduler::getInstance()) {}

luau::Event::Event(TaskScheduler& scheduler)
    : impl(std::make_shared<Impl>()) {
    impl->scheduler = &scheduler;
}

luau::Event::~Event() {
    impl->destroyed = true;
}

std::size_t luau::Event::handlerCount() const {
    return impl->count.load();
}

void luau::Event::disconnectAll() const {
    while (!impl->handlers.empty())
        impl->remove(impl->handlers.back().id);
}

void luau::Event::disconnectAllLater() const {
    impl->closed = true;
    if (impl->count.load() == 0)
        return;

    impl->scheduler->post(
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

void luau::Event::post(const std::weak_ptr<Impl>& weak, Pusher push) {
    std::uint64_t limit;
    TaskScheduler* scheduler;
    {
        auto self = weak.lock();
        if (!self || self->count.load() == 0)
            return;
        limit = self->nextId.load();
        scheduler = self->scheduler;
    }

    scheduler->post(
        [weak, limit, push = std::move(push)] {
            auto self = weak.lock();
            if (self && !self->destroyed)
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
    TaskScheduler* scheduler = &schedulerOf(main);
    std::vector<std::shared_ptr<Event::Impl>> alive;
    {
        std::scoped_lock lock(liveMutex);
        for (const auto& w : liveImpls())
            if (auto impl = w.lock(); impl && impl->scheduler == scheduler)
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
        if (!impl || impl->closed)
            luaL_error(L, "event '%s' is no longer valid", h.name.c_str());
        if (impl->scheduler != &luau::schedulerOf(L))
            luaL_error(
                L, "event '%s' belongs to another thread", h.name.c_str()
            );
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
        hd.frame = luau::library::task_frameFunc(L);

        track(impl);
        impl->add(hd);
        luau::markWait(L, hd.ref);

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
