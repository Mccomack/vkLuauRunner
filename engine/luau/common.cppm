module;
#include <lua.h>
#include <lualib.h>

export module luau:common;
export import :object._enum;
import :taskScheduler;
import property;
import ui;
import logger;
import profiler;
import vfs;

import std;


namespace luau {
    export enum class Capability : std::uint32_t {
        eNone = 0,
        eProcess = 1u << 0,
        eEnv = 1u << 1,
        eShortcut = 1u << 2,
        eWindow = 1u << 3,
        eClipboard = 1u << 4,
        eNotification = 1u << 5,
        eDialog = 1u << 6,
        eTray = 1u << 7,
        eInput = 1u << 8,
        eWorker = 1u << 9,
        eIpc = 1u << 10,
        eInstance = 1u << 11,
        eEngine = 1u << 12,
        eRequire = 1u << 13,
        eNet = 1u << 14,
        eListen = 1u << 15,
        eStorage = 1u << 16,
        eFsRead = 1u << 17,
        eFsWrite = 1u << 18,
        eAudio = 1u << 19,
    };

    export constexpr Capability operator|(Capability a, Capability b) {
        return static_cast<Capability>(
            std::to_underlying(a) | std::to_underlying(b)
        );
    }

    export constexpr Capability operator&(Capability a, Capability b) {
        return static_cast<Capability>(
            std::to_underlying(a) & std::to_underlying(b)
        );
    }

    export constexpr Capability& operator|=(Capability& a, Capability b) {
        return a = a | b;
    }

    export inline constexpr Capability kAllCapabilities =
        static_cast<Capability>((1u << 20) - 1);

    // 정의된 비트 밖은 0
    export constexpr Capability operator~(Capability a) {
        return static_cast<Capability>(~std::to_underlying(a)) &
               kAllCapabilities;
    }

    export inline constexpr Capability kDefaultCapabilities =
        kAllCapabilities &
        ~(Capability::eProcess | Capability::eEnv | Capability::eShortcut |
          Capability::eNet | Capability::eListen | Capability::eFsRead |
          Capability::eFsWrite);

    // node_modules 아래 스크립트의 상한. 계산과 UI 트리 구성까지만
    inline constexpr Capability kPackageCapabilities =
        Capability::eRequire | Capability::eInstance;

    export constexpr bool hasAll(Capability held, Capability required) {
        return (held & required) == required;
    }

    // 하위 스크립트 마스크. 부모에 없는 능력은 얻지 못함
    export constexpr Capability narrow(Capability parent, Capability requested) {
        return parent & requested;
    }

    export std::optional<Capability> capabilityByName(std::string_view name);

    // 모르는 이름은 unknown에 모으고 무시
    export Capability capabilitiesFromNames(
        std::span<const std::string> names,
        std::vector<std::string>& unknown
    );

    export namespace object {
        class WindowObject;
        struct WindowSpec;
        // 실패하면 예외, 스크립트에서 오류가 됨. 돌려준 객체는 State보다
        // 오래 살아야 함
        using WindowFactory =
            std::function<WindowObject&(const WindowSpec&)>;
    }

    // lua_callbacks(L)->userdata. State보다 오래 살아야 함
    export struct Host {
        TaskScheduler* scheduler = nullptr;
        std::function<void(const std::string& message, const std::string& trace)>
            errorSink;
        std::atomic<bool> terminate{false};

        // 0이면 제한 없음. 아래는 전부 State의 스레드에서만 접근
        std::chrono::milliseconds resumeLimit{0};
        // 마감을 넘기면 호출. false거나 비어 있으면 재개를 끊음
        std::function<bool(std::chrono::milliseconds ran)> keepRunning;

        struct Resume {
            std::chrono::steady_clock::time_point start;
            std::chrono::steady_clock::time_point deadline;
            // 계속할 때마다 두 배: 긴 작업 중 반복 질문 방지
            std::chrono::milliseconds grant;
            bool stopped = false;
        };
        std::optional<Resume> resume;
        std::uint32_t interruptCount = 0;

        // Instance.new("Window")와 Clone이 부름. 비면 오류. 팩토리가 쓰는
        // 자원보다 먼저 비울 것
        object::WindowFactory windowFactory;
    };

    export void setHost(lua_State* L, Host* host);
    export Host* hostOf(lua_State* L);
    // host를 설치하고 yield 없이 limit를 넘긴 재개를 keepRunning에 맡김
    // interrupt 콜백을 차지하므로 워커 State에는 쓰지 말 것
    export void limitResumeTime(
        lua_State* L,
        Host& host,
        std::chrono::milliseconds limit
    );
    // 호스트나 스케줄러가 없으면 메인 스케줄러
    export TaskScheduler& schedulerOf(lua_State* L);

    struct environmentContext {
        Capability capabilities = Capability::eNone;

        std::shared_ptr<VFS> vfs;
    };

    struct threadContext;

    // 스레드 데이터와 지연 호출 핸들러가 나눠 갖는 소유권
    // refcount는 원자적이지 않음: State의 스레드에서만 접근
    class ContextRef {
        threadContext* p = nullptr;

       public:
        ContextRef() = default;
        explicit ContextRef(threadContext* p);
        ContextRef(const ContextRef& other);
        ContextRef(ContextRef&& other) noexcept
            : p(std::exchange(other.p, nullptr)) {}
        ContextRef& operator=(ContextRef other) noexcept {
            std::swap(p, other.p);
            return *this;
        }
        ~ContextRef();

        environmentContext* get() const;
        threadContext* detach() { return std::exchange(p, nullptr); }
    };

    export struct funcRegInfo {
        std::string_view name;
        Capability cap = Capability::eNone;
        lua_CFunction func;
    };

    export template <typename T>
    struct prop {
        std::string name;
        Capability readCap = Capability::eNone;
        Capability writeCap = Capability::eNone;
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
        prop<EnumItem>,
        prop<ui::Vec2> >;

    struct libRegInfo {
        std::string_view name;

        std::span<const funcRegInfo> methods;
    };

    export class Event;

    export struct eventProp {
        std::string name;
        Capability connectCap = Capability::eNone;
        Event* event = nullptr;
    };

    export struct objRegInfo {
        std::string name;

        void* instance = nullptr;

        std::vector<funcRegInfo> methods;
        std::vector<anyProp> properties;
        std::vector<eventProp> events;
    };

    // 소유자가 내용을 바꿀 수 있는 context
    ContextRef newContext(const environmentContext& init);
    // 내용이 바뀌지 않는 context
    ContextRef newFrozenContext(const environmentContext& init);
    // L의 현재 내용. Lua 할당 없음: userthread 콜백에서 호출 가능
    ContextRef snapshotContext(lua_State* L);
    // lua_setthreaddata 직접 호출 금지: refcount가 어긋남
    void setContext(lua_State* th, ContextRef context);

    // 살아 있는 context 수. 테스트용
    export std::size_t liveContexts();

    // from: 동기 중첩 재개 시 C 호출 깊이를 이어받을 호출 쪽
    void resumeThread(lua_State* th, int nargs, lua_State* from = nullptr);

    // 재개 한 번의 프로파일러 구간. 이름은 기록 중일 때만 만듦
    // 이름 예: dir/a.luau:12 f
    // 생성 시점에 th가 재개 가능 상태이고 인자가 th 맨 위에 있어야 함
    class ResumeSpan {
        std::optional<profiler::Scope> scope;

       public:
        ResumeSpan(lua_State* th, int nargs);
    };

    // 가장 바깥 재개만 마감 시각을 정함. 중첩 재개는 같은 시각을 공유
    class ResumeDeadline {
        Host* armed = nullptr;

       public:
        explicit ResumeDeadline(lua_State* L);
        ~ResumeDeadline();

        ResumeDeadline(const ResumeDeadline&) = delete;
        ResumeDeadline& operator=(const ResumeDeadline&) = delete;
    };

    // task.wait 대기 표시. resumeThread 재개 뒤엔 false
    // onCancel은 cancelWait가 부름. 대기가 끝나면 부르지 않고 버림
    void markWait(lua_State* th, int token, std::function<void()> onCancel = {});
    bool takeWait(lua_State* th, int token);
    // task.cancel 용. 표시를 지우고 onCancel 실행
    void cancelWait(lua_State* th);

    // resumeThread 경유만 감시. GC되면 호출 없이 지움
    using ThreadDone = std::function<void(lua_State* th, int status)>;
    void watchThread(lua_State* th, ThreadDone done);
    void unwatchThread(lua_State* th);
    // 스레드 해제 시 (userthread 콜백). 같은 주소의 새 스레드 오인 방지
    void forgetThread(lua_State* th);

    using StateCloseHook = std::function<void(lua_State* main)>;
    // anyThread: 자기 스케줄러가 있는 격리 State의 닫기에서도 실행. 그 State의
    // 스레드에서 불리므로 공유 자료는 직접 잠가야 함
    void addStateCloseHook(
        const void* key,
        StateCloseHook hook,
        bool anyThread = false
    );
    void removeStateCloseHook(const void* key);
    void runStateCloseHooks(lua_State* main, bool isolated = false);
    void forgetWaitsOf(lua_State* main);

    void markMutableGlobal(std::string_view name);
    std::vector<std::string> mutableGlobalNames();

    // env 없는 스레드는 eNone만
    bool canAccess(lua_State* L, Capability required);
    // 예: Cannot access. permission: "window"
    [[noreturn]] void accessDenied(lua_State* L, Capability required);
    // 예: Cannot get service 'Tray'. permission: "tray"
    [[noreturn]] void accessDenied(
        lua_State* L,
        Capability required,
        std::string_view action,
        std::string_view target
    );

    // securityWrapper 첫 upvalue
    int encodeRequirement(Capability required);
    int securityWrapper(lua_State* L);
    void registerFunction(
        lua_State* L,
        std::string_view name,
        lua_CFunction func,
        Capability required
    );
    void registerLibrary(lua_State* L, const libRegInfo& regInfo);

    // objInfo는 State 수명 동안 유지
    export void registerObject(lua_State* L, const objRegInfo& objInfo);
    // 전역 등록 없이 userdata만 스택 맨 위에 올림. 수명 조건은 같음
    // keepAlive: userdata가 GC될 때까지 objInfo 소유자를 붙잡음
    // 소유자가 사라질 객체는 forgetObject 필수: 주소 재사용 시 낡은 메타테이블
    export void pushObject(
        lua_State* L,
        const objRegInfo& objInfo,
        std::shared_ptr<void> keepAlive = {}
    );
    // pushObject가 레지스트리에 둔 메타테이블을 뺌. 올린 userdata는 유지
    export void forgetObject(lua_State* L, const objRegInfo& objInfo);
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
        {"window", luau::Capability::eWindow},
        {"clipboard", luau::Capability::eClipboard},
        {"notification", luau::Capability::eNotification},
        {"dialog", luau::Capability::eDialog},
        {"tray", luau::Capability::eTray},
        {"input", luau::Capability::eInput},
        {"worker", luau::Capability::eWorker},
        {"ipc", luau::Capability::eIpc},
        {"instance", luau::Capability::eInstance},
        {"engine", luau::Capability::eEngine},
        {"require", luau::Capability::eRequire},
        {"net", luau::Capability::eNet},
        {"listen", luau::Capability::eListen},
        {"storage", luau::Capability::eStorage},
        {"fs-read", luau::Capability::eFsRead},
        {"fs-write", luau::Capability::eFsWrite},
        {"audio", luau::Capability::eAudio},
    };

    // 예: "window", "tray"
    std::string capabilityNames(luau::Capability caps) {
        std::string out;
        for (const CapabilityEntry& e : kCapabilities) {
            if (!luau::hasAll(caps, e.cap))
                continue;
            if (!out.empty())
                out += ", ";
            out += '"';
            out += e.name;
            out += '"';
        }
        return out;
    }
}

std::optional<luau::Capability> luau::capabilityByName(std::string_view name) {
    for (const CapabilityEntry& e : kCapabilities)
        if (e.name == name)
            return e.cap;
    return std::nullopt;
}

luau::Capability luau::capabilitiesFromNames(
    std::span<const std::string> names,
    std::vector<std::string>& unknown
) {
    Capability mask = Capability::eNone;
    for (const std::string& n : names) {
        if (auto cap = capabilityByName(n))
            mask |= *cap;
        else
            unknown.push_back(n);
    }
    return mask;
}

bool luau::canAccess(lua_State* L, Capability required) {
    auto* env = static_cast<environmentContext*>(lua_getthreaddata(L));
    if (!env)
        return required == Capability::eNone;
    return hasAll(env->capabilities, required);
}

void luau::accessDenied(lua_State* L, Capability required) {
    // lua_error 전 std::string 소멸 필요
    {
        std::string names = capabilityNames(required);
        lua_pushfstring(L, "Cannot access. permission: %s", names.c_str());
    }
    lua_error(L);
}

void luau::accessDenied(
    lua_State* L,
    Capability required,
    std::string_view action,
    std::string_view target
) {
    // 스크립트 키의 NUL 뒤는 오류 싱크에서 어차피 잘림
    target = target.substr(0, target.find('\0'));
    // lua_error 전 std::string 소멸 필요
    {
        std::string message = std::format(
            "Cannot {} '{}'. permission: {}",
            action,
            target,
            capabilityNames(required)
        );
        lua_pushlstring(L, message.data(), message.size());
    }
    lua_error(L);
}

int luau::encodeRequirement(Capability required) {
    return static_cast<int>(std::to_underlying(required));
}

int luau::securityWrapper(lua_State* L) {
    auto required = static_cast<Capability>(
        static_cast<std::uint32_t>(lua_tointeger(L, lua_upvalueindex(1)))
    );
    if (!canAccess(L, required))
        accessDenied(L, required);

    lua_CFunction func = lua_tocfunction(L, lua_upvalueindex(2));
    return func(L);
}

void luau::registerFunction(
    lua_State* L,
    std::string_view name,
    lua_CFunction func,
    luau::Capability required
) {
    lua_pushinteger(L, encodeRequirement(required));
    lua_pushcfunction(L, func, name.data());
    lua_pushcclosure(L, &luau::securityWrapper, name.data(), 2);
    lua_setglobal(L, name.data());
}

void luau::registerLibrary(lua_State* L, const libRegInfo& libInfo) {
    lua_newtable(L);

    for (const luau::funcRegInfo& funcInfo : libInfo.methods) {
        lua_pushinteger(L, encodeRequirement(funcInfo.cap));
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

    // 해제 안 함: 정적 State의 lua_close가 종료 중에 forgetThread 호출
    ThreadWatchers& threadWatchers() {
        static auto* w = new ThreadWatchers;
        return *w;
    }

    struct CloseHook {
        const void* key;
        luau::StateCloseHook fn;
        bool anyThread;
    };

    struct CloseHooks {
        std::mutex mutex;
        std::vector<CloseHook> hooks;
    };

    CloseHooks& closeHooks() {
        static CloseHooks h;
        return h;
    }

    struct WaitCancel {
        lua_State* main;
        std::function<void()> fn;
    };

    struct WaitCancels {
        std::mutex mutex;
        std::unordered_map<lua_State*, WaitCancel> map;
    };

    // 해제 안 함(threadWatchers와 같은 이유). fn은 락 밖에서 파괴
    WaitCancels& waitCancels() {
        static auto* w = new WaitCancels;
        return *w;
    }

    void eraseWaitCancel(lua_State* th) {
        WaitCancels& w = waitCancels();
        decltype(w.map)::node_type dropped;
        std::scoped_lock lock(w.mutex);
        dropped = w.map.extract(th);
    }
}

void luau::setHost(lua_State* L, Host* host) {
    lua_callbacks(L)->userdata = host;
}

luau::Host* luau::hostOf(lua_State* L) {
    return static_cast<Host*>(lua_callbacks(L)->userdata);
}

namespace {
    // safepoint마다 시계를 읽지 않기 위한 간격
    constexpr std::uint32_t kInterruptsPerClockRead = 64;
    // 끊는 오류를 pcall로 받은 스크립트의 정리 시간
    constexpr auto kStopGrace = std::chrono::milliseconds(250);

    bool grantMoreTime(luau::Host& host) {
        luau::Host::Resume& resume = *host.resume;
        if (resume.stopped || !host.keepRunning)
            return false;

        const auto ran = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - resume.start
        );
        // 예외의 Luau 프레임 통과 금지
        try {
            if (!host.keepRunning(ran))
                return false;
        } catch (...) {
            return false;
        }

        resume.grant *= 2;
        resume.deadline = std::chrono::steady_clock::now() + resume.grant;
        return true;
    }

    // 유예 뒤에는 safepoint마다 던짐: pcall이 잡아도 바깥에서 다시 걸림
    void interruptOverdueResume(lua_State* L, int gc) {
        if (gc >= 0)
            return;
        luau::Host* host = luau::hostOf(L);
        if (!host || !host->resume)
            return;
        if (host->interruptCount++ % kInterruptsPerClockRead != 0)
            return;
        if (std::chrono::steady_clock::now() < host->resume->deadline)
            return;
        if (grantMoreTime(*host))
            return;
        luau::Host::Resume& resume = *host->resume;
        if (resume.stopped) {
            host->interruptCount = 0;
        } else {
            resume.stopped = true;
            resume.deadline = std::chrono::steady_clock::now() + kStopGrace;
        }
        lua_rawcheckstack(L, 1);
        luaL_error(
            L,
            "script stopped after running for more than %d ms without yielding",
            static_cast<int>(host->resumeLimit.count())
        );
    }
}

void luau::limitResumeTime(
    lua_State* L,
    Host& host,
    std::chrono::milliseconds limit
) {
    host.resumeLimit = limit;
    setHost(L, &host);
    lua_callbacks(L)->interrupt = interruptOverdueResume;
}

luau::ResumeDeadline::ResumeDeadline(lua_State* L) {
    Host* host = hostOf(L);
    if (!host || host->resumeLimit.count() <= 0 || host->resume)
        return;
    const auto now = std::chrono::steady_clock::now();
    host->resume = Host::Resume{now, now + host->resumeLimit, host->resumeLimit};
    host->interruptCount = 1;
    armed = host;
}

luau::ResumeDeadline::~ResumeDeadline() {
    if (armed)
        armed->resume.reset();
}

luau::TaskScheduler& luau::schedulerOf(lua_State* L) {
    Host* host = hostOf(L);
    return host && host->scheduler ? *host->scheduler
                                   : TaskScheduler::getInstance();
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

void luau::forgetThread(lua_State* th) {
    unwatchThread(th);
    eraseWaitCancel(th);
}

void luau::addStateCloseHook(
    const void* key,
    StateCloseHook hook,
    bool anyThread
) {
    CloseHooks& h = closeHooks();
    std::scoped_lock lock(h.mutex);
    h.hooks.push_back({key, std::move(hook), anyThread});
}

void luau::removeStateCloseHook(const void* key) {
    CloseHooks& h = closeHooks();
    std::scoped_lock lock(h.mutex);
    std::erase_if(h.hooks, [&](const CloseHook& e) { return e.key == key; });
}

void luau::forgetWaitsOf(lua_State* main) {
    std::vector<WaitCancel> dropped;
    WaitCancels& w = waitCancels();
    std::scoped_lock lock(w.mutex);
    std::erase_if(w.map, [&](auto& e) {
        if (e.second.main != main)
            return false;
        dropped.push_back(std::move(e.second));
        return true;
    });
}

void luau::runStateCloseHooks(lua_State* main, bool isolated) {
    forgetWaitsOf(main);

    std::vector<StateCloseHook> copy;
    {
        CloseHooks& h = closeHooks();
        std::scoped_lock lock(h.mutex);
        for (const CloseHook& e : h.hooks)
            if (!isolated || e.anyThread)
                copy.push_back(e.fn);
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
        eraseWaitCancel(th);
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

    if (!onCancel) {
        eraseWaitCancel(th);
        return;
    }
    WaitCancel replaced{lua_mainthread(th), std::move(onCancel)};
    WaitCancels& w = waitCancels();
    std::scoped_lock lock(w.mutex);
    std::swap(w.map[th], replaced);
}

void luau::cancelWait(lua_State* th) {
    std::function<void()> fn;
    {
        WaitCancels& w = waitCancels();
        std::scoped_lock lock(w.mutex);
        if (auto node = w.map.extract(th))
            fn = std::move(node.mapped().fn);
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

namespace {
    constexpr std::string_view kUnnamedScript = "(script)";
    // 영구 보관: Span이 string_view만 가짐. 한도 뒤엔 공통 이름
    constexpr std::size_t kMaxInterned = 4096;

    struct NameHash {
        using is_transparent = void;
        std::size_t operator()(std::string_view s) const {
            return std::hash<std::string_view>{}(s);
        }
    };

    std::string_view internName(std::string_view name) {
        static std::mutex mutex;
        static std::unordered_set<std::string, NameHash, std::equal_to<>> names;
        std::scoped_lock lock(mutex);
        if (auto it = names.find(name); it != names.end())
            return *it;
        if (names.size() >= kMaxInterned)
            return kUnnamedScript;
        return *names.emplace(name).first;
    }

    std::string_view lastTwoComponents(std::string_view path) {
        std::size_t last = path.rfind('/');
        if (last == std::string_view::npos || last == 0)
            return path;
        std::size_t prev = path.rfind('/', last - 1);
        return prev == std::string_view::npos ? path : path.substr(prev + 1);
    }

    // 막 시작할 함수: 새 스레드는 인자 아래, yield한 스레드는 가장 바깥 프레임
    bool baseFunctionInfo(lua_State* th, int nargs, lua_Debug& ar) {
        if (lua_status(th) == LUA_YIELD) {
            int level = 0;
            while (lua_getinfo(th, level + 1, "s", &ar))
                level++;
            return lua_getinfo(th, level, "sn", &ar);
        }
        if (lua_gettop(th) <= nargs || !lua_isfunction(th, -nargs - 1))
            return false;
        return lua_getinfo(th, -nargs - 1, "sn", &ar);
    }

    std::string_view resumeName(lua_State* th, int nargs) {
        lua_Debug ar;
        if (!baseFunctionInfo(th, nargs, ar) || !ar.short_src)
            return kUnnamedScript;
        std::array<char, 383> buf;
        std::size_t size = 0;
        auto append = [&](std::string_view part) {
            part = part.substr(0, buf.size() - size);
            std::ranges::copy(part, buf.begin() + size);
            size += part.size();
        };
        append(lastTwoComponents(ar.short_src));
        const bool lua = ar.what && std::string_view(ar.what) != "C";
        if (lua && ar.linedefined > 0) {
            std::array<char, 16> digits;
            auto end = std::to_chars(
                digits.data(), digits.data() + digits.size(), ar.linedefined
            );
            append(":");
            append({digits.data(), end.ptr});
        }
        if (ar.name) {
            append(" ");
            append(ar.name);
        }
        return internName({buf.data(), size});
    }
}

luau::ResumeSpan::ResumeSpan(lua_State* th, int nargs) {
    if (profiler::recording())
        scope.emplace(resumeName(th, nargs), true);
}

void luau::resumeThread(lua_State* th, int nargs, lua_State* from) {
    // 인자보다 위에서 push, pop
    clearWait(th);

    // 오류로 빠져도 닫힘
    ResumeSpan span(th, nargs);

    int status;
    {
        ResumeDeadline deadline(th);
        status = lua_resume(th, from, nargs);
    }

    if (status == LUA_YIELD || status == LUA_BREAK)
        return;

    if (status != LUA_OK) {
        const char* msg = lua_tostring(th, -1);
        std::string err = msg ? msg : "unknown error";
        const char* trace = lua_debugtrace(th);

        std::string traceback = trace ? trace : "";
        Host* host = hostOf(th);
        if (host && host->errorSink)
            host->errorSink(err, traceback);
        else
            Logger::Log(err + "\n" + traceback, "Error");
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
    std::atomic<std::size_t> liveContextCount{0};
}

struct luau::threadContext : luau::environmentContext {
    std::size_t refs = 0;
    bool frozen;
    ContextRef snapshot;

    threadContext(const environmentContext& init, bool frozen)
        : environmentContext(init),
          frozen(frozen) {
        liveContextCount++;
    }
    ~threadContext() { liveContextCount--; }
};

std::size_t luau::liveContexts() {
    return liveContextCount.load();
}

luau::ContextRef::ContextRef(threadContext* p)
    : p(p) {
    if (p)
        p->refs++;
}

luau::ContextRef::ContextRef(const ContextRef& other)
    : ContextRef(other.p) {}

luau::ContextRef::~ContextRef() {
    if (p && --p->refs == 0)
        delete p;
}

luau::environmentContext* luau::ContextRef::get() const {
    return p;
}

namespace {
    luau::threadContext* contextOf(lua_State* L) {
        return static_cast<luau::threadContext*>(
            static_cast<luau::environmentContext*>(lua_getthreaddata(L))
        );
    }
}

luau::ContextRef luau::newContext(const environmentContext& init) {
    return ContextRef(new threadContext(init, false));
}

luau::ContextRef luau::newFrozenContext(const environmentContext& init) {
    return ContextRef(new threadContext(init, true));
}

luau::ContextRef luau::snapshotContext(lua_State* L) {
    threadContext* cur = contextOf(L);
    if (!cur || cur->frozen)
        return ContextRef(cur);

    const environmentContext* last = cur->snapshot.get();
    if (!last || last->capabilities != cur->capabilities ||
        last->vfs != cur->vfs)
        cur->snapshot = newFrozenContext(*cur);
    return cur->snapshot;
}

void luau::setContext(lua_State* th, ContextRef context) {
    // 이전 소유권은 스코프 끝에서 해제
    ContextRef previous;
    if (threadContext* old = contextOf(th)) {
        previous = ContextRef(old);
        old->refs--;
    }
    threadContext* next = context.detach();
    lua_setthreaddata(th, static_cast<environmentContext*>(next));
}
