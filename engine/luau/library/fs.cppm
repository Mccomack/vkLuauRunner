module;
#include <lua.h>
#include <lualib.h>

export module luau:library.fs;
import :common;
import :taskScheduler;
import :object._enum;
import :library.wait;
import :library.path;
import fsio;
import logger;

import std;

export namespace luau::library {
    struct FsRoots {
        // Fs.App, app:/. 비면 쓸 때 오류
        std::optional<std::filesystem::path> app;
        // Fs.Data, data:/. 처음 쓸 때 생성. 비면 app.json에 id가 없다는 오류
        std::optional<std::filesystem::path> data;
        // app 기준으로 숨길 경로 (fsio::Place::hidden)
        std::vector<std::string> appHidden;

        struct Refused {
            // 스크립트가 받는 메시지
            std::string message;
            // 로그에만 남김. 다른 앱의 설치 경로 포함 가능
            std::string detail;
        };
        // 처음 Data를 쓰기 직전 I/O 스레드에서 한 번.
        // 값이면 모든 Data 작업 거절
        // 던지면 이번 작업만 Io, 다음 작업에서 다시 시도
        std::function<std::optional<Refused>()> claimData;
    };

    // State 하나에서 I/O 큐에 들어간 작업의 상한. 넘으면 바로 TooLarge
    inline constexpr std::size_t kMaxQueuedOps = 1024;
    inline constexpr std::size_t kMaxQueuedBytes = std::size_t{256} << 20;

    // 모든 State 공용. 다음 호출부터 반영
    void setFsRoots(FsRoots roots);

    // 모든 State의 스레드에서 동시에 불림
    class FsBackend {
       public:
        virtual ~FsBackend() = default;
        // UTF-8
        virtual std::optional<std::string> homeFolder() const = 0;
    };

    // 모든 State보다 오래 살아야 함
    void setFsBackend(FsBackend* backend);

    // 전역 Fs. 같은 State에 한 번만
    void registerFs(lua_State* L);

    // 모든 State에서 아직 끝나지 않은 Fs 작업 수
    std::size_t fsPendingOps();
}

namespace {
    using luau::Capability;
    using luau::TaskScheduler;
    namespace pd = luau::library::pathdetail;

    constexpr int kFsTag = 110;
    constexpr const char* kFsMeta = "vkluau.Fs";
    constexpr const char* kAppKey = "__vkluau_fs_app";
    constexpr const char* kDataKey = "__vkluau_fs_data";

    std::atomic<std::size_t> pendingOps{0};

    enum class Scope : std::uint8_t { Raw, App, Data };

    constexpr const char* scopeName(Scope s) {
        switch (s) {
            case Scope::App:
                return "Fs.App";
            case Scope::Data:
                return "Fs.Data";
            default:
                return "Fs";
        }
    }

    constexpr std::string_view rootName(Scope s) {
        return s == Scope::App ? "app:/" : "data:/";
    }

    enum class Op { Read, Write, Append, List, Stat, MakeDir, Rename, Remove };

    constexpr const char* opName(Op op) {
        switch (op) {
            case Op::Read:
                return "ReadAsync";
            case Op::Write:
                return "WriteAsync";
            case Op::Append:
                return "AppendAsync";
            case Op::List:
                return "ListAsync";
            case Op::Stat:
                return "StatAsync";
            case Op::MakeDir:
                return "MakeDirAsync";
            case Op::Rename:
                return "RenameAsync";
            case Op::Remove:
                return "RemoveAsync";
        }
        return "";
    }

    constexpr bool modifies(Op op) {
        return op != Op::Read && op != Op::List && op != Op::Stat;
    }

    std::mutex rootsMutex;

    luau::library::FsRoots& roots() {
        static luau::library::FsRoots r;
        return r;
    }

    luau::library::FsRoots currentRoots() {
        std::scoped_lock lock(rootsMutex);
        return roots();
    }

    // setFsRoots마다 새로. 결과는 그 뒤 모든 Data 작업이 공유
    struct DataClaim {
        std::function<std::optional<luau::library::FsRoots::Refused>()> check;
        std::once_flag once;
        std::optional<luau::library::FsRoots::Refused> refused;

        // I/O 스레드에서만
        std::optional<fsio::Failure> verdict() {
            std::call_once(once, [this] {
                refused = check();
                if (refused)
                    Logger::Log(refused->detail, "Warn");
            });
            if (!refused)
                return std::nullopt;
            return fsio::Failure{fsio::Error::Denied, refused->message};
        }
    };

    std::shared_ptr<DataClaim>& claimSlot() {
        static std::shared_ptr<DataClaim> claim;
        return claim;
    }

    std::shared_ptr<DataClaim> currentClaim() {
        std::scoped_lock lock(rootsMutex);
        return claimSlot();
    }

    [[noreturn]] void invalid(std::string message) {
        throw std::invalid_argument(std::move(message));
    }

    // 실제 경로는 능력 확인 뒤에 붙임
    struct Target {
        Scope scope;
        std::vector<std::string> parts;
        // ..로 루트 위를 가리킴
        bool escapes = false;
        std::string shown;
    };

    Target contained(Scope scope, std::string_view rel) {
        Target t{scope};
        std::size_t i = 0;
        while (i <= rel.size()) {
            std::size_t j = i;
            while (j < rel.size() && !pd::isSeparator(rel[j]))
                j++;
            std::string_view part = rel.substr(i, j - i);
            i = j + 1;
            if (part.empty() || part == ".")
                continue;
            if (part != "..")
                t.parts.emplace_back(part);
            else if (t.parts.empty())
                t.escapes = true;
            else
                t.parts.pop_back();
        }
        t.shown = std::string(rootName(scope));
        if (t.escapes) {
            t.shown += rel;
            return t;
        }
        for (std::size_t k = 0; k < t.parts.size(); ++k) {
            if (k > 0)
                t.shown += '/';
            t.shown += t.parts[k];
        }
        return t;
    }

    std::string relativeHint(std::string_view path) {
        return std::format(
            "relative path '{}'. use 'data:/{}', Fs.Data, or an absolute path "
            "(Path.Resolve)",
            path,
            pd::normalized(path)
        );
    }

    Target targetOf(std::string_view path, Scope self, Op op) {
        pd::Split split = pd::splitPrefix(path);
        if (self != Scope::Raw) {
            if (split.prefix != pd::Prefix::None || pd::isAbsolute(path))
                invalid(std::format(
                    "{}:{}: takes a path relative to {}, got '{}'",
                    scopeName(self),
                    opName(op),
                    rootName(self),
                    path
                ));
            return contained(self, path);
        }
        switch (split.prefix) {
            case pd::Prefix::App:
                return contained(Scope::App, split.rest);
            case pd::Prefix::Data:
                return contained(Scope::Data, split.rest);
            case pd::Prefix::Unknown:
                invalid(std::format(
                    "unknown path prefix in '{}'. use 'app:/' or 'data:/'", path
                ));
            case pd::Prefix::Malformed: {
                std::size_t colon = path.find(':');
                invalid(std::format(
                    "'{}' needs '/' after the prefix: '{}:/{}'",
                    path,
                    path.substr(0, colon),
                    path.substr(colon + 1)
                ));
            }
            case pd::Prefix::None:
                break;
        }
        if (!pd::isAbsolute(path))
            invalid(relativeHint(path));
        return Target{Scope::Raw, {}, false, std::string(path)};
    }

    std::string_view stringAt(lua_State* L, int idx, const std::string& what) {
        if (lua_type(L, idx) != LUA_TSTRING)
            invalid(what + " must be a string");
        std::size_t len;
        const char* s = lua_tolstring(L, idx, &len);
        return {s, len};
    }

    Target pathArg(lua_State* L, int idx, Scope self, Op op) {
        std::string_view path = stringAt(
            L, idx, std::format("{}:{}: path", scopeName(self), opName(op))
        );
        if (path.contains('\0'))
            invalid("path must not contain NUL");
        if (self == Scope::Raw && path.empty())
            invalid(relativeHint(path));
        return targetOf(path, self, op);
    }

    Capability requiredFor(Scope scope, Op op) {
        if (scope != Scope::Raw)
            return Capability::eStorage;
        return modifies(op) ? Capability::eFsWrite : Capability::eFsRead;
    }

    fsio::Place placeOf(const Target& t) {
        if (t.scope == Scope::Raw)
            return fsio::rawPlace(t.shown);
        luau::library::FsRoots r = currentRoots();
        if (t.scope == Scope::App) {
            if (!r.app)
                throw std::runtime_error("Fs.App: no content folder");
            return fsio::Place{
                *r.app, t.parts, true, false, t.shown, r.appHidden
            };
        }
        if (!r.data)
            throw std::runtime_error(
                "Fs.Data: this app has no data folder. add \"id\" to app.json, "
                "e.g. \"id\": \"com.example.game\""
            );
        return fsio::Place{*r.data, t.parts, true, true, t.shown};
    }

    std::optional<fsio::Failure> refusal(const Target& t, Op op) {
        if (t.escapes)
            return fsio::Failure{
                fsio::Error::Denied,
                std::format("{}: leaves {}", t.shown, rootName(t.scope))
            };
        if (t.scope == Scope::App && modifies(op))
            return fsio::Failure{
                fsio::Error::Denied,
                std::format("{}: app:/ is read-only", t.shown)
            };
        return std::nullopt;
    }

    struct Job {
        Op op;
        std::vector<fsio::Place> places;
        std::optional<fsio::Failure> refused;
        std::string data;
        bool recursive = false;
        bool touchesRoot = false;
        // Data를 건드리면 소유 확인
        std::shared_ptr<DataClaim> claim;
    };

    using Outcome = std::variant<
        fsio::Failure,
        std::monostate,
        std::string,
        std::vector<fsio::Entry>,
        fsio::Info>;

    template <class T>
    Outcome toOutcome(std::expected<T, fsio::Failure> r) {
        if (!r)
            return std::move(r.error());
        if constexpr (std::is_void_v<T>)
            return std::monostate{};
        else
            return std::move(*r);
    }

    // I/O 스레드에서 실행
    Outcome perform(const Job& j) {
        if (j.refused)
            return *j.refused;
        if (j.claim)
            if (auto refused = j.claim->verdict())
                return *refused;
        const fsio::Place& p = j.places.front();
        switch (j.op) {
            case Op::Read:
                return toOutcome(fsio::read(p));
            case Op::Write:
                return toOutcome(fsio::write(p, j.data));
            case Op::Append:
                return toOutcome(fsio::append(p, j.data));
            case Op::List:
                return toOutcome(fsio::list(p));
            case Op::Stat:
                return toOutcome(fsio::stat(p));
            case Op::MakeDir:
                return toOutcome(fsio::makeDir(p));
            case Op::Rename:
                return toOutcome(fsio::rename(p, j.places[1]));
            case Op::Remove:
                return toOutcome(fsio::remove(p, j.recursive));
        }
        return fsio::Failure{fsio::Error::Io, "unknown operation"};
    }

    void pushString(lua_State* L, std::string_view s) {
        // 빈 string_view의 data()는 nullptr일 수 있음
        lua_pushlstring(L, s.empty() ? "" : s.data(), s.size());
    }

    int pushOutcome(lua_State* L, Op op, const Outcome& out) {
        if (auto* f = std::get_if<fsio::Failure>(&out)) {
            if (op == Op::Read || op == Op::List || op == Op::Stat)
                lua_pushnil(L);
            else
                lua_pushboolean(L, false);
            luau::pushEnum(L, f->error);
            pushString(L, f->message);
            return 3;
        }
        if (auto* s = std::get_if<std::string>(&out)) {
            pushString(L, *s);
        } else if (auto* list = std::get_if<std::vector<fsio::Entry>>(&out)) {
            lua_createtable(L, static_cast<int>(list->size()), 0);
            int i = 1;
            for (const fsio::Entry& e : *list) {
                lua_createtable(L, 0, 2);
                pushString(L, e.name);
                lua_setfield(L, -2, "Name");
                luau::pushEnum(L, e.kind);
                lua_setfield(L, -2, "Kind");
                lua_rawseti(L, -2, i++);
            }
        } else if (auto* info = std::get_if<fsio::Info>(&out)) {
            lua_createtable(L, 0, 3);
            luau::pushEnum(L, info->kind);
            lua_setfield(L, -2, "Kind");
            lua_pushnumber(L, static_cast<double>(info->size));
            lua_setfield(L, -2, "Size");
            lua_pushnumber(L, static_cast<double>(info->modified));
            lua_setfield(L, -2, "Modified");
        } else {
            lua_pushboolean(L, true);
        }
        return 1;
    }

    // State 하나의 진행 중 작업. pending, keepingAlive는 State의 스레드에서만
    struct StateFs : std::enable_shared_from_this<StateFs> {
        lua_State* main;
        TaskScheduler* scheduler;
        std::size_t pending = 0;
        bool keepingAlive = false;
        std::size_t queuedOps = 0;
        std::size_t queuedBytes = 0;

        // I/O 스레드의 post와 State 닫기 사이
        std::mutex deliverMutex;
        bool open = true;

        StateFs(lua_State* main, TaskScheduler& s)
            : main(main),
              scheduler(&s) {}

        void deliver(TaskScheduler::Task fn) {
            std::scoped_lock lock(deliverMutex);
            if (open)
                scheduler->post(std::move(fn), this);
        }

        // 창 없는 앱이 작업보다 먼저 끝나지 않게 예약 작업 유지
        void keepAlive() {
            if (keepingAlive || pending == 0)
                return;
            keepingAlive = true;
            scheduler->postDelayed(
                std::chrono::milliseconds(50),
                [weak = weak_from_this()] {
                    if (auto self = weak.lock()) {
                        self->keepingAlive = false;
                        self->keepAlive();
                    }
                },
                this
            );
        }
    };

    std::mutex statesMutex;

    std::unordered_map<lua_State*, std::shared_ptr<StateFs>>& states() {
        static std::unordered_map<lua_State*, std::shared_ptr<StateFs>> map;
        return map;
    }

    // 이미 넘긴 작업은 계속 실행. 재개만 버림
    void closeStateFs(lua_State* main) {
        std::shared_ptr<StateFs> s;
        {
            std::scoped_lock lock(statesMutex);
            auto it = states().find(main);
            if (it == states().end())
                return;
            s = std::move(it->second);
            states().erase(it);
        }
        {
            std::scoped_lock lock(s->deliverMutex);
            s->open = false;
        }
        s->scheduler->cancelOwner(s.get());
    }

    StateFs& stateOf(lua_State* L) {
        static const int key = 0;
        [[maybe_unused]] static const bool hooked = [] {
            luau::addStateCloseHook(&key, closeStateFs, true);
            return true;
        }();

        lua_State* main = lua_mainthread(L);
        std::scoped_lock lock(statesMutex);
        auto& slot = states()[main];
        if (!slot)
            slot = std::make_shared<StateFs>(main, luau::schedulerOf(L));
        return *slot;
    }

    // State의 스레드에서 실행할 완료 처리. queuedBytes: 큐 계산에서 뺄 크기
    TaskScheduler::Task completion(
        std::weak_ptr<StateFs> weak,
        luau::library::Waiting w,
        Op op,
        Outcome out,
        std::optional<std::size_t> queuedBytes
    ) {
        return [weak, w, op, out = std::move(out), queuedBytes] {
            auto self = weak.lock();
            if (!self)
                return;
            self->pending--;
            if (queuedBytes) {
                self->queuedOps--;
                self->queuedBytes -= *queuedBytes;
            }
            luau::library::finishWait(self->main, w, [&](lua_State* th) {
                return pushOutcome(th, op, out);
            });
        };
    }

    std::optional<fsio::Failure> queueRefusal(
        const StateFs& s,
        std::size_t bytes
    ) {
        if (bytes > fsio::kMaxRead)
            return fsio::Failure{
                fsio::Error::TooLarge, "data larger than 64MB"
            };
        if (s.queuedOps >= luau::library::kMaxQueuedOps ||
            s.queuedBytes + bytes > luau::library::kMaxQueuedBytes)
            return fsio::Failure{
                fsio::Error::TooLarge, "too many pending file operations"
            };
        return std::nullopt;
    }

    // 호출자는 반환 직후 lua_yield. 거절된 작업은 I/O 없이 바로 완료
    void submit(lua_State* L, StateFs& s, Job job) {
        luau::library::Waiting w = luau::library::beginWait(L);
        s.pending++;
        s.keepAlive();
        auto weak = s.weak_from_this();
        const Op op = job.op;

        if (job.refused) {
            s.deliver(completion(weak, w, op, *job.refused, std::nullopt));
            return;
        }

        const std::size_t bytes = job.data.size();
        s.queuedOps++;
        s.queuedBytes += bytes;
        pendingOps++;
        fsio::Queue queue =
            job.touchesRoot ? fsio::Queue::Contained : fsio::Queue::Raw;
        bool accepted = fsio::submit(
            queue,
            [weak, w, op, bytes, job = std::move(job)] {
                Outcome out;
                try {
                    out = perform(job);
                } catch (const std::exception& e) {
                    out = fsio::Failure{fsio::Error::Io, e.what()};
                }
                if (auto self = weak.lock())
                    self->deliver(
                        completion(weak, w, op, std::move(out), bytes)
                    );
                pendingOps--;
            }
        );
        if (!accepted) {
            pendingOps--;
            s.deliver(completion(
                weak,
                w,
                op,
                fsio::Failure{fsio::Error::Io, "file system is shutting down"},
                bytes
            ));
        }
    }

    Scope selfOf(lua_State* L, Op op) {
        auto* self = static_cast<Scope*>(lua_touserdatatagged(L, 1, kFsTag));
        if (!self)
            invalid(std::format(
                "Fs:{0}: call it with ':', e.g. Fs.Data:{0}(...)", opName(op)
            ));
        return *self;
    }

    // 스택에 값이 남아 있는 동안만 유효. 큐에 넣을 때만 복사
    std::string_view bytesArg(lua_State* L, int idx, Scope self, Op op) {
        std::size_t size;
        if (lua_type(L, idx) == LUA_TSTRING) {
            const char* s = lua_tolstring(L, idx, &size);
            return {s, size};
        }
        if (lua_type(L, idx) == LUA_TBUFFER) {
            void* b = lua_tobuffer(L, idx, &size);
            return {static_cast<const char*>(b), size};
        }
        invalid(std::format(
            "{}:{}: data must be a string or a buffer",
            scopeName(self),
            opName(op)
        ));
    }

    bool recursiveOption(lua_State* L, int idx) {
        if (lua_isnoneornil(L, idx))
            return false;
        if (lua_type(L, idx) != LUA_TTABLE)
            invalid("RemoveAsync: options must be a table");
        bool recursive = false;
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            if (lua_type(L, -2) != LUA_TSTRING ||
                std::strcmp(lua_tostring(L, -2), "Recursive") != 0)
                invalid(std::format(
                    "RemoveAsync: unknown option '{}'",
                    lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "?"
                ));
            if (lua_type(L, -1) != LUA_TBOOLEAN)
                invalid("RemoveAsync: Recursive must be a boolean");
            recursive = lua_toboolean(L, -1) != 0;
            lua_pop(L, 1);
        }
        return recursive;
    }

    std::vector<Target> targetsOf(lua_State* L, Scope self, Op op) {
        if (op == Op::Rename)
            return {pathArg(L, 2, self, op), pathArg(L, 3, self, op)};
        if (op == Op::List && self != Scope::Raw && lua_isnoneornil(L, 2))
            return {contained(self, "")};
        return {pathArg(L, 2, self, op)};
    }

    // 능력이 없으면 그 능력을 반환하고 아무것도 시작하지 않음
    Capability start(lua_State* L, Op op) {
        Scope self = selfOf(L, op);
        Job job{op};
        std::vector<Target> targets = targetsOf(L, self, op);
        std::string_view data;
        if (op == Op::Write || op == Op::Append)
            data = bytesArg(L, 3, self, op);
        if (op == Op::Remove)
            job.recursive = recursiveOption(L, 3);

        for (const Target& t : targets) {
            Capability need = requiredFor(t.scope, op);
            if (!luau::canAccess(L, need))
                return need;
        }
        if (!lua_isyieldable(L))
            throw std::runtime_error(std::format(
                "{}:{}: cannot yield from here", scopeName(self), opName(op)
            ));
        for (const Target& t : targets) {
            job.places.push_back(placeOf(t));
            if (!job.refused)
                job.refused = refusal(t, op);
            job.touchesRoot |= t.scope != Scope::Raw;
            if (t.scope == Scope::Data && !job.claim)
                job.claim = currentClaim();
        }
        StateFs& s = stateOf(L);
        if (!job.refused)
            job.refused = queueRefusal(s, data.size());
        if (!job.refused)
            job.data = std::string(data);
        submit(L, s, std::move(job));
        return Capability::eNone;
    }

    // lua_yield, accessDenied는 start의 지역 객체가 모두 소멸한 뒤에
    template <Op op>
    int lAsync(lua_State* L) {
        Capability missing = start(L, op);
        if (missing != Capability::eNone)
            luau::accessDenied(L, missing);
        return lua_yield(L, 0);
    }

    int lPath(lua_State* L) {
        auto* self = static_cast<Scope*>(lua_touserdatatagged(L, 1, kFsTag));
        if (!self || *self == Scope::Raw)
            invalid("Path: call it on Fs.App or Fs.Data with ':'");
        std::string_view path =
            stringAt(L, 2, std::format("{}:Path: path", scopeName(*self)));
        if (path.contains('\0'))
            invalid("path must not contain NUL");
        if (pd::splitPrefix(path).prefix != pd::Prefix::None ||
            pd::isAbsolute(path))
            invalid(std::format(
                "{}:Path: takes a path relative to {}, got '{}'",
                scopeName(*self),
                rootName(*self),
                path
            ));
        Target t = contained(*self, path);
        if (t.escapes)
            invalid(std::format(
                "{}:Path: '{}' leaves {}",
                scopeName(*self),
                path,
                rootName(*self)
            ));
        pushString(L, t.shown);
        return 1;
    }

    // 루트("/", "C:/")가 아니면 끝 구분자 제거
    std::string displayPath(const std::filesystem::path& p) {
        std::u8string u = p.generic_u8string();
        std::string s(u.begin(), u.end());
        std::size_t root = p.root_path().generic_u8string().size();
        while (s.size() > std::max<std::size_t>(root, 1) && s.back() == '/')
            s.pop_back();
        return s;
    }

    constinit std::atomic<luau::library::FsBackend*> fsBackend{nullptr};

    int pushHomePath(lua_State* L) {
        std::optional<std::string> home = fsBackend.load()->homeFolder();
        if (!home) {
            lua_pushnil(L);
            return 1;
        }
        pushString(
            L,
            displayPath(std::filesystem::path(std::u8string_view(
                reinterpret_cast<const char8_t*>(home->data()), home->size()
            )))
        );
        return 1;
    }

    int pushTempPath(lua_State* L) {
        std::error_code ec;
        std::filesystem::path temp = std::filesystem::temp_directory_path(ec);
        if (ec)
            lua_pushnil(L);
        else
            pushString(L, displayPath(temp));
        return 1;
    }

    struct Method {
        const char* name;
        lua_CFunction func;
    };

    constexpr Method kMethods[] = {
        {"ReadAsync", lAsync<Op::Read>},
        {"WriteAsync", lAsync<Op::Write>},
        {"AppendAsync", lAsync<Op::Append>},
        {"ListAsync", lAsync<Op::List>},
        {"StatAsync", lAsync<Op::Stat>},
        {"MakeDirAsync", lAsync<Op::MakeDir>},
        {"RenameAsync", lAsync<Op::Rename>},
        {"RemoveAsync", lAsync<Op::Remove>},
    };

    int fsIndex(lua_State* L) {
        Scope self = *static_cast<Scope*>(lua_touserdatatagged(L, 1, kFsTag));
        const char* key = luaL_checkstring(L, 2);
        for (const Method& m : kMethods) {
            if (std::strcmp(m.name, key) == 0) {
                lua_pushcfunction(L, m.func, m.name);
                return 1;
            }
        }
        if (self != Scope::Raw) {
            if (std::strcmp(key, "Path") == 0) {
                lua_pushcfunction(L, lPath, "Path");
                return 1;
            }
        } else if (std::strcmp(key, "App") == 0) {
            lua_getfield(L, LUA_REGISTRYINDEX, kAppKey);
            return 1;
        } else if (std::strcmp(key, "Data") == 0) {
            lua_getfield(L, LUA_REGISTRYINDEX, kDataKey);
            return 1;
        } else if (std::strcmp(key, "HomePath") == 0 ||
                   std::strcmp(key, "TempPath") == 0) {
            if (!luau::canAccess(L, Capability::eFsRead))
                luau::accessDenied(L, Capability::eFsRead);
            return key[0] == 'H' ? pushHomePath(L) : pushTempPath(L);
        }
        luaL_error(L, "'%s' is not a valid member of %s", key, scopeName(self));
    }

    void pushFs(lua_State* L, Scope scope) {
        *static_cast<Scope*>(lua_newuserdatatagged(L, sizeof(Scope), kFsTag)) =
            scope;
        if (luaL_newmetatable(L, kFsMeta)) {
            lua_pushcfunction(L, fsIndex, "__index");
            lua_setfield(L, -2, "__index");
            lua_pushcfunction(
                L,
                [](lua_State* L) -> int { luaL_error(L, "Fs is read-only"); },
                "__newindex"
            );
            lua_setfield(L, -2, "__newindex");
            lua_pushcfunction(
                L,
                [](lua_State* L) -> int {
                    auto* s = static_cast<Scope*>(
                        lua_touserdatatagged(L, 1, kFsTag)
                    );
                    lua_pushstring(L, s ? scopeName(*s) : "Fs");
                    return 1;
                },
                "__tostring"
            );
            lua_setfield(L, -2, "__tostring");
            lua_pushstring(L, "The metatable is locked");
            lua_setfield(L, -2, "__metatable");
            lua_setreadonly(L, -1, true);
        }
        lua_setmetatable(L, -2);
    }
}

void luau::library::setFsRoots(FsRoots r) {
    std::shared_ptr<DataClaim> claim;
    if (r.claimData) {
        claim = std::make_shared<DataClaim>();
        claim->check = r.claimData;
    }
    std::scoped_lock lock(rootsMutex);
    roots() = std::move(r);
    claimSlot() = std::move(claim);
}

void luau::library::setFsBackend(FsBackend* backend) {
    fsBackend = backend;
}

std::size_t luau::library::fsPendingOps() {
    return pendingOps.load();
}

void luau::library::registerFs(lua_State* L) {
    if (!fsBackend.load())
        throw std::logic_error("registerFs: setFsBackend not called");
    // Fs.HomePath 같은 import가 로드 때 고정되지 않게
    luau::markMutableGlobal("Fs");
    pushFs(L, Scope::App);
    lua_setfield(L, LUA_REGISTRYINDEX, kAppKey);
    pushFs(L, Scope::Data);
    lua_setfield(L, LUA_REGISTRYINDEX, kDataKey);
    pushFs(L, Scope::Raw);
    lua_setglobal(L, "Fs");
}
