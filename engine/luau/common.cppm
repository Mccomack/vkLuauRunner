module;
#include <lua.h>
#include <lualib.h>

#define SECURITY_TYPE_LIST \
    X(eNone)               \
    X(eUntrusted)          \
    X(eDefault)            \
    X(ePlugin)             \
    X(eEngineScript)

export module luau:common;
export import :object._enum;
import property;
import logger;
import vfs;

import std;


namespace luau {
#define X(name) name,
    export enum SecurityType { SECURITY_TYPE_LIST };
#undef X

    // 레벨이 모자라도 선언한 능력이면 허용 (docs/permissions.md)
    export enum class Capability : std::uint32_t {
        eNone = 0,
        eProcess = 1u << 0,
        eEnv = 1u << 1,
        eShortcut = 1u << 2,
    };

    export std::optional<Capability> capabilityByName(std::string_view name);
    export std::string_view capabilityName(Capability cap);

    // 모르는 이름은 unknown에 모으고 무시
    export std::uint32_t capabilitiesFromNames(
        std::span<const std::string> names,
        std::vector<std::string>& unknown
    );

    struct environmentContext {
        SecurityType secType = SecurityType::eNone;
        std::uint32_t capabilities = 0;

        std::shared_ptr<VFS> vfs;
    };

    export struct funcRegInfo {
        std::string_view name;
        SecurityType reqLevel = SecurityType::eDefault;
        lua_CFunction func;
        Capability cap = Capability::eNone;
    };

    export template <typename T>
    struct prop {
        std::string name;
        SecurityType readLevel = SecurityType::eDefault;
        SecurityType writeLevel = SecurityType::eDefault;
        Property<T>* value = nullptr;

        bool readOnly = false;
    };

    export using anyProp = std::variant<
        prop<std::string>,
        prop<short>,
        prop<int>,
        prop<long long>,
        prop<float>,
        prop<double>,
        prop<bool>,
        prop<EnumItem> >;

    struct libRegInfo {
        std::string_view name;

        std::span<const funcRegInfo> methods;
    };

    export class Event;

    export struct eventProp {
        std::string name;
        SecurityType connectLevel = SecurityType::eDefault;
        Event* event = nullptr;
        Capability connectCap = Capability::eNone;
    };

    export struct objRegInfo {
        std::string name;

        void* instance = nullptr;

        std::vector<funcRegInfo> methods;
        std::vector<anyProp> properties;
        std::vector<eventProp> events;
    };

    std::vector<objRegInfo*>& getDefaultObjects();

    // State 수명 복사본. 같은 내용이면 같은 포인터, 없으면 nullptr
    environmentContext* internContext(lua_State* L);

    void resumeThread(lua_State* th, int nargs);

    // task.wait 대기 표시. resumeThread 재개 뒤엔 false
    // onCancel은 cancelWait가 부름. 대기가 끝나면 부르지 않고 버림
    void markWait(lua_State* th, int token, std::function<void()> onCancel = {});
    bool takeWait(lua_State* th, int token);
    // task.cancel 용. 표시를 지우고 onCancel 실행
    void cancelWait(lua_State* th);

    // resumeThread 경유만 감시. GC되면 호출 안 됨(unwatchThread로 정리)
    using ThreadDone = std::function<void(lua_State* th, int status)>;
    void watchThread(lua_State* th, ThreadDone done);
    void unwatchThread(lua_State* th);

    using StateCloseHook = std::function<void(lua_State* main)>;
    void addStateCloseHook(const void* key, StateCloseHook hook);
    void removeStateCloseHook(const void* key);
    void runStateCloseHooks(lua_State* main);

    void markMutableGlobal(std::string_view name);
    std::vector<std::string> mutableGlobalNames();

    bool canAccess(lua_State* L, SecurityType required, Capability cap);

    // securityWrapper 첫 upvalue. 하위 8비트 레벨, 나머지 능력
    int encodeRequirement(SecurityType required, Capability cap);
    int securityWrapper(lua_State* L);
    void registerFunction(
        lua_State* L,
        std::string_view name,
        lua_CFunction func,
        SecurityType requiredLevel
    );
    void registerLibrary(lua_State* L, const libRegInfo& regInfo);

    // objInfo는 State 수명 동안 유지
    export void registerObject(lua_State* L, const objRegInfo& objInfo);
    // 전역 등록 없이 userdata만 스택 맨 위에 올림. 수명 조건은 같음
    export void pushObject(lua_State* L, const objRegInfo& objInfo);
}

std::vector<luau::objRegInfo*>& luau::getDefaultObjects() {
    static std::vector<objRegInfo*> defaultObjects;
    return defaultObjects;
}

namespace {
    struct CapabilityEntry {
        std::string_view name;
        luau::Capability cap;
    };

    constexpr CapabilityEntry kCapabilities[] = {
        {"process", luau::Capability::eProcess},
        {"env", luau::Capability::eEnv},
        {"shortcut", luau::Capability::eShortcut},
    };
}

std::optional<luau::Capability> luau::capabilityByName(std::string_view name) {
    for (const CapabilityEntry& e : kCapabilities)
        if (e.name == name)
            return e.cap;
    return std::nullopt;
}

std::string_view luau::capabilityName(Capability cap) {
    for (const CapabilityEntry& e : kCapabilities)
        if (e.cap == cap)
            return e.name;
    return {};
}

std::uint32_t luau::capabilitiesFromNames(
    std::span<const std::string> names,
    std::vector<std::string>& unknown
) {
    std::uint32_t mask = 0;
    for (const std::string& n : names) {
        if (auto cap = capabilityByName(n))
            mask |= static_cast<std::uint32_t>(*cap);
        else
            unknown.push_back(n);
    }
    return mask;
}

bool luau::canAccess(lua_State* L, SecurityType required, Capability cap) {
    auto* env = static_cast<environmentContext*>(lua_getthreaddata(L));
    if (!env)
        return required <= SecurityType::eNone;
    if (env->secType >= required)
        return true;
    // 능력은 eDefault 미만 스크립트를 올려 주지 않음
    if (env->secType < SecurityType::eDefault)
        return false;
    auto bits = static_cast<std::uint32_t>(cap);
    return bits != 0 && (env->capabilities & bits) == bits;
}

int luau::encodeRequirement(SecurityType required, Capability cap) {
    return static_cast<int>(required) |
           static_cast<int>(static_cast<std::uint32_t>(cap) << 8);
}

int luau::securityWrapper(lua_State* L) {
    int encoded = lua_tointeger(L, lua_upvalueindex(1));
    auto requiredLevel = static_cast<SecurityType>(encoded & 0xff);
    auto cap =
        static_cast<Capability>(static_cast<std::uint32_t>(encoded) >> 8);

    if (!canAccess(L, requiredLevel, cap)) {
        auto* envData =
            static_cast<struct environmentContext*>(lua_getthreaddata(L));
        int currentLevel = envData ? static_cast<int>(envData->secType) : 0;
        std::string_view perm = capabilityName(cap);
        luaL_error(
            L,
            "Cannot access. required level: %d, current level: %d. %s%s%s",
            static_cast<int>(requiredLevel),
            currentLevel,
            perm.empty() ? "" : "permission: \"",
            perm.empty() ? "" : perm.data(),
            perm.empty() ? "" : "\""
        );
    }

    lua_CFunction func = lua_tocfunction(L, lua_upvalueindex(2));
    return func(L);
}

void luau::registerFunction(
    lua_State* L,
    std::string_view name,
    lua_CFunction func,
    luau::SecurityType requiredLevel
) {
    lua_pushinteger(L, static_cast<int>(requiredLevel));
    lua_pushcfunction(L, func, name.data());
    lua_pushcclosure(L, &luau::securityWrapper, name.data(), 2);
    lua_setglobal(L, name.data());
}

void luau::registerLibrary(lua_State* L, const libRegInfo& libInfo) {
    lua_newtable(L);

    for (const luau::funcRegInfo& funcInfo : libInfo.methods) {
        lua_pushinteger(L, encodeRequirement(funcInfo.reqLevel, funcInfo.cap));
        lua_pushcfunction(L, funcInfo.func, funcInfo.name.data());
        lua_pushcclosure(L, &luau::securityWrapper, funcInfo.name.data(), 2);
        lua_setfield(L, -2, funcInfo.name.data());
    }

    lua_setreadonly(L, -1, true);
    lua_setglobal(L, libInfo.name.data());
}

namespace {
    struct MutableGlobals {
        std::mutex mutex;
        std::set<std::string, std::less<>> names;
    };

    MutableGlobals& mutableGlobals() {
        static MutableGlobals g;
        return g;
    }
}

void luau::markMutableGlobal(std::string_view name) {
    MutableGlobals& g = mutableGlobals();
    std::scoped_lock lock(g.mutex);
    if (!g.names.contains(name))
        g.names.emplace(name);
}

std::vector<std::string> luau::mutableGlobalNames() {
    MutableGlobals& g = mutableGlobals();
    std::scoped_lock lock(g.mutex);
    return {g.names.begin(), g.names.end()};
}

namespace {
    struct ThreadWatchers {
        std::mutex mutex;
        std::unordered_map<lua_State*, luau::ThreadDone> map;
    };

    ThreadWatchers& threadWatchers() {
        static ThreadWatchers w;
        return w;
    }

    struct CloseHooks {
        std::mutex mutex;
        std::vector<std::pair<const void*, luau::StateCloseHook>> hooks;
    };

    CloseHooks& closeHooks() {
        static CloseHooks h;
        return h;
    }

    struct WaitCancel {
        lua_State* main;
        std::function<void()> fn;
    };

    // 메인 스레드에서만 접근
    std::unordered_map<lua_State*, WaitCancel>& waitCancels() {
        static std::unordered_map<lua_State*, WaitCancel> m;
        return m;
    }
}

void luau::watchThread(lua_State* th, ThreadDone done) {
    ThreadWatchers& w = threadWatchers();
    std::scoped_lock lock(w.mutex);
    w.map[th] = std::move(done);
}

void luau::unwatchThread(lua_State* th) {
    ThreadWatchers& w = threadWatchers();
    std::scoped_lock lock(w.mutex);
    w.map.erase(th);
}

void luau::addStateCloseHook(const void* key, StateCloseHook hook) {
    CloseHooks& h = closeHooks();
    std::scoped_lock lock(h.mutex);
    h.hooks.emplace_back(key, std::move(hook));
}

void luau::removeStateCloseHook(const void* key) {
    CloseHooks& h = closeHooks();
    std::scoped_lock lock(h.mutex);
    std::erase_if(h.hooks, [&](const auto& e) { return e.first == key; });
}

void luau::runStateCloseHooks(lua_State* main) {
    std::erase_if(waitCancels(), [&](const auto& e) {
        return e.second.main == main;
    });

    std::vector<StateCloseHook> copy;
    {
        CloseHooks& h = closeHooks();
        std::scoped_lock lock(h.mutex);
        for (const auto& e : h.hooks)
            copy.push_back(e.second);
    }

    for (const StateCloseHook& hook : copy)
        hook(main);
}

namespace {
    constexpr const char* kWaitKey = "__vkluau_waits";

    // 성공 시 대기 표 하나 push. 끝났거나 오류 난 스레드도 안전
    bool pushWaits(lua_State* th) {
        if (!lua_checkstack(th, 3))
            return false;
        lua_getfield(th, LUA_REGISTRYINDEX, kWaitKey);
        if (lua_istable(th, -1))
            return true;
        lua_pop(th, 1);
        return false;
    }

    void clearWait(lua_State* th) {
        waitCancels().erase(th);
        if (!pushWaits(th))
            return;
        lua_pushthread(th);
        lua_pushnil(th);
        lua_rawset(th, -3);
        lua_pop(th, 1);
    }
}

void luau::markWait(lua_State* th, int token, std::function<void()> onCancel) {
    luaL_checkstack(th, 3, "task.wait");
    if (!pushWaits(th)) {
        lua_newtable(th);
        lua_pushvalue(th, -1);
        lua_setfield(th, LUA_REGISTRYINDEX, kWaitKey);
    }
    lua_pushthread(th);
    lua_pushinteger(th, token);
    lua_rawset(th, -3);
    lua_pop(th, 1);

    if (onCancel)
        waitCancels()[th] = {lua_mainthread(th), std::move(onCancel)};
    else
        waitCancels().erase(th);
}

void luau::cancelWait(lua_State* th) {
    std::function<void()> fn;
    if (auto it = waitCancels().find(th); it != waitCancels().end()) {
        fn = std::move(it->second.fn);
        waitCancels().erase(it);
    }
    clearWait(th);
    if (fn)
        fn();
}

bool luau::takeWait(lua_State* th, int token) {
    if (!pushWaits(th))
        return false;
    lua_pushthread(th);
    lua_rawget(th, -2);
    bool current = lua_isnumber(th, -1) && lua_tointeger(th, -1) == token;
    lua_pop(th, 2);

    if (current)
        clearWait(th);
    return current;
}

void luau::resumeThread(lua_State* th, int nargs) {
    // 인자보다 위에서 push, pop
    clearWait(th);

    int status = lua_resume(th, nullptr, nargs);

    if (status == LUA_YIELD || status == LUA_BREAK)
        return;

    if (status != LUA_OK) {
        const char* msg = lua_tostring(th, -1);
        std::string err = msg ? msg : "unknown error";
        const char* trace = lua_debugtrace(th);

        Logger::Log(err + "\n" + (trace ? trace : ""), "Error");
    }

    ThreadDone done;
    {
        ThreadWatchers& w = threadWatchers();
        std::scoped_lock lock(w.mutex);
        auto it = w.map.find(th);
        if (it != w.map.end()) {
            done = std::move(it->second);
            w.map.erase(it);
        }
    }
    if (done)
        done(th, status);
}

namespace {
    constexpr const char* kContextPoolKey = "__vkluau_context_pool";
    constexpr int kContextPoolTag = 94;

    void destroyPooledContext(lua_State*, void* p) {
        std::destroy_at(static_cast<luau::environmentContext*>(p));
    }
}

luau::environmentContext* luau::internContext(lua_State* L) {
    auto* cur = static_cast<environmentContext*>(lua_getthreaddata(L));
    if (!cur)
        return nullptr;

    lua_getfield(L, LUA_REGISTRYINDEX, kContextPoolKey);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, LUA_REGISTRYINDEX, kContextPoolKey);
    }
    const int pool = lua_gettop(L);

    const int n = lua_objlen(L, pool);
    for (int i = 1; i <= n; i++) {
        lua_rawgeti(L, pool, i);
        auto* c = static_cast<environmentContext*>(
            lua_touserdatatagged(L, -1, kContextPoolTag)
        );
        lua_pop(L, 1);

        if (c && c->secType == cur->secType &&
            c->capabilities == cur->capabilities && c->vfs == cur->vfs) {
            lua_pop(L, 1);
            return c;
        }
    }

    lua_setuserdatadtor(L, kContextPoolTag, destroyPooledContext);
    auto* copy = std::construct_at(
        static_cast<environmentContext*>(lua_newuserdatatagged(
            L, sizeof(environmentContext), kContextPoolTag
        )),
        *cur
    );
    lua_rawseti(L, pool, n + 1);
    lua_pop(L, 1);

    return copy;
}
