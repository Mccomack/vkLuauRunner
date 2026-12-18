module;
#include <lua.h>
#include <luacode.h>
#include <lualib.h>

export module luau:library.net;
import :common;
import :taskScheduler;
import :object.event;
import :library.task;
import :library.wait;
import logger;
import net;

import std;

export namespace luau::library {
    // 전역 Net. 같은 State에 한 번만
    void registerNet(lua_State* L);

    // 모든 State에서 아직 끝나지 않은 요청, 열린 소켓과 서버 수
    std::size_t netLiveObjects();
}

namespace luau::library::netdetail {
    struct HandleState;

    struct Payload {
        std::string bytes;
        bool binary;
    };

    void pushArg(lua_State* L, const Payload& p) {
        if (!p.binary)
            return lua_pushlstring(L, p.bytes.data(), p.bytes.size());
        void* out = lua_newbuffer(L, p.bytes.size());
        if (!p.bytes.empty())
            std::memcpy(out, p.bytes.data(), p.bytes.size());
    }

    void pushHandle(lua_State* L, const std::shared_ptr<HandleState>& h);

    struct HandleArg {
        std::shared_ptr<HandleState> handle;
    };

    void pushArg(lua_State* L, const HandleArg& a) {
        pushHandle(L, a.handle);
    }
}

namespace {
    using luau::Capability;
    using luau::TaskScheduler;
    using luau::library::netdetail::HandleArg;
    using luau::library::netdetail::HandleState;
    using luau::library::netdetail::Payload;
    namespace ev = net::event;

    constexpr Capability kNet = Capability::eNet;
    constexpr Capability kListen = Capability::eListen;
    constexpr std::size_t kMaxObjects = 1024;

    std::atomic<std::size_t> liveObjects{0};

    enum class Kind { WebSocket, Connection, Listener, Udp, HttpServer };

    struct StateNet;

    struct Callback {
        int ref = LUA_NOREF;
        luau::ContextRef ctx;
    };

    // yield 중인 FetchAsync, WebSocketAsync, ConnectAsync
    struct Waiting : luau::library::Waiting {
        // 성공했을 때 만들 핸들. 비면 Fetch
        std::shared_ptr<HandleState> handle;
    };

    struct Served {
        Callback handler;
        std::optional<Callback> webSocket;
    };
}

struct luau::library::netdetail::HandleState {
    Kind kind;
    Capability cap;
    net::Id id = 0;
    std::weak_ptr<StateNet> state;

    // 아래는 State의 스레드에서만 접근
    bool open = true;
    std::string url;
    std::string remoteHost;
    int port = 0;

    luau::Event message;
    luau::Event data;
    luau::Event closed;
    luau::Event connection;

    HandleState(Kind kind, Capability cap, TaskScheduler& s)
        : kind(kind),
          cap(cap),
          message(s),
          data(s),
          closed(s),
          connection(s) {}
};

namespace {
    struct Entry {
        std::variant<Waiting, std::shared_ptr<HandleState>> value;
        std::optional<Served> served;
    };

    // State 하나의 요청과 소켓. State의 스레드에서만 접근
    struct StateNet : std::enable_shared_from_this<StateNet> {
        lua_State* main;
        TaskScheduler* scheduler;
        std::unique_ptr<net::Session> session;
        std::unordered_map<net::Id, Entry> entries;
        int runnerRef = LUA_NOREF;
        bool keepingAlive = false;

        StateNet(lua_State* main, TaskScheduler& s)
            : main(main),
              scheduler(&s) {}

        void open() {
            session = std::make_unique<net::Session>(
                [weak = weak_from_this(), s = scheduler, owner = this](
                    net::Id id, net::Event e
                ) {
                    s->post(
                        [weak, id, e = std::move(e)]() mutable {
                            if (auto self = weak.lock())
                                self->dispatch(id, std::move(e));
                        },
                        owner
                    );
                }
            );
        }

        void add(net::Id id, Entry entry) {
            if (entries.insert_or_assign(id, std::move(entry)).second)
                liveObjects++;
            keepAlive();
        }

        void erase(net::Id id) {
            auto it = entries.find(id);
            if (it == entries.end())
                return;
            if (auto& served = it->second.served) {
                lua_unref(main, served->handler.ref);
                if (served->webSocket)
                    lua_unref(main, served->webSocket->ref);
            }
            entries.erase(it);
            liveObjects--;
        }

        // 창 없는 앱이 열린 소켓보다 먼저 끝나지 않게 예약 작업 유지
        void keepAlive() {
            if (keepingAlive || entries.empty())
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

        std::shared_ptr<HandleState> handle(net::Id id) {
            auto it = entries.find(id);
            if (it == entries.end())
                return nullptr;
            auto* h =
                std::get_if<std::shared_ptr<HandleState>>(&it->second.value);
            return h ? *h : nullptr;
        }

        std::shared_ptr<HandleState> makeHandle(Kind kind, Capability cap) {
            auto h = std::make_shared<HandleState>(kind, cap, *scheduler);
            h->state = weak_from_this();
            return h;
        }

        void consumedLater(net::Id id, std::size_t bytes) {
            // fire가 넣은 전달 작업 뒤에 실행
            scheduler->post(
                [weak = weak_from_this(), id, bytes] {
                    if (auto self = weak.lock())
                        self->session->consumed(id, bytes);
                },
                this
            );
        }

        void dispatch(net::Id id, net::Event e) {
            std::visit([&](auto& event) { on(id, event); }, e);
        }

        template <class Push>
        void resume(net::Id id, const Waiting& w, Push push) {
            if (!luau::library::finishWait(main, w, push))
                session->close(id);
        }

        Waiting takeWaiting(net::Id id) {
            auto it = entries.find(id);
            if (it == entries.end())
                return {};
            auto* w = std::get_if<Waiting>(&it->second.value);
            return w ? std::move(*w) : Waiting{};
        }

        void on(net::Id id, ev::Fetched& e);
        void on(net::Id id, ev::Failed& e);
        void on(net::Id id, ev::Connected& e);
        void on(net::Id id, ev::Accepted& e);
        void on(net::Id id, ev::WebSocketAccepted& e);
        void on(net::Id id, ev::Incoming& e);

        void on(net::Id id, ev::Data& e) {
            auto h = handle(id);
            if (!h)
                return;
            std::size_t size = e.bytes.size();
            h->data.fire(std::move(e.bytes));
            consumedLater(id, size);
        }

        void on(net::Id id, ev::Message& e) {
            auto h = handle(id);
            if (!h)
                return;
            std::size_t size = e.bytes.size();
            h->message.fire(Payload{std::move(e.bytes), e.binary});
            consumedLater(id, size);
        }

        void on(net::Id id, ev::Datagram& e) {
            auto h = handle(id);
            if (!h)
                return;
            std::size_t size = e.bytes.size();
            h->message.fire(std::move(e.bytes), std::move(e.host), e.port);
            consumedLater(id, size);
        }

        void on(net::Id id, ev::Closed& e) {
            auto h = handle(id);
            if (!h)
                return;
            h->open = false;
            if (h->kind == Kind::WebSocket)
                h->closed.fire(e.code, std::move(e.reason));
            else if (h->kind == Kind::Connection)
                h->closed.fire(
                    e.error.empty() ? std::optional<std::string>{}
                                    : std::optional(std::move(e.error))
                );
            erase(id);
            // 앞선 fire는 전달됨. 핸들러가 잡은 핸들 순환 해제
            scheduler->post(
                [h] {
                    for (const luau::Event* event :
                         {&h->message, &h->data, &h->closed, &h->connection}) {
                        event->disconnectAll();
                        event->disconnectAllLater();
                    }
                },
                this
            );
        }
    };

    std::mutex statesMutex;

    std::unordered_map<lua_State*, std::shared_ptr<StateNet>>& states() {
        static std::unordered_map<lua_State*, std::shared_ptr<StateNet>> map;
        return map;
    }

    std::shared_ptr<StateNet> findState(lua_State* main) {
        std::scoped_lock lock(statesMutex);
        auto it = states().find(main);
        return it == states().end() ? nullptr : it->second;
    }

    void closeStateNet(lua_State* main) {
        std::shared_ptr<StateNet> s;
        {
            std::scoped_lock lock(statesMutex);
            auto it = states().find(main);
            if (it == states().end())
                return;
            s = std::move(it->second);
            states().erase(it);
        }
        s->session.reset();
        s->scheduler->cancelOwner(s.get());
        liveObjects -= s->entries.size();
        s->entries.clear();
    }

    StateNet& stateOf(lua_State* L) {
        static const int key = 0;
        [[maybe_unused]] static const bool hooked = [] {
            luau::addStateCloseHook(&key, closeStateNet, true);
            return true;
        }();

        lua_State* main = lua_mainthread(L);
        std::scoped_lock lock(statesMutex);
        auto& slot = states()[main];
        if (!slot) {
            slot = std::make_shared<StateNet>(main, luau::schedulerOf(L));
            slot->open();
        }
        return *slot;
    }

    [[noreturn]] void invalid(std::string message) {
        throw std::invalid_argument(std::move(message));
    }

    std::string bytesArg(lua_State* L, int idx, const std::string& what) {
        std::size_t size;
        if (lua_type(L, idx) == LUA_TSTRING) {
            const char* s = lua_tolstring(L, idx, &size);
            return std::string(s, size);
        }
        if (lua_type(L, idx) == LUA_TBUFFER) {
            void* b = lua_tobuffer(L, idx, &size);
            return std::string(static_cast<const char*>(b), size);
        }
        invalid(what + " must be a string or a buffer");
    }

    std::string stringArg(lua_State* L, int idx, const std::string& what) {
        if (lua_type(L, idx) != LUA_TSTRING)
            invalid(what + " must be a string");
        std::size_t size;
        const char* s = lua_tolstring(L, idx, &size);
        return std::string(s, size);
    }

    long long integerArg(
        lua_State* L,
        int idx,
        const std::string& what,
        long long min,
        long long max
    ) {
        if (lua_type(L, idx) != LUA_TNUMBER)
            invalid(what + " must be a number");
        double v = lua_tonumber(L, idx);
        if (!(v >= double(min) && v <= double(max)) || v != std::floor(v))
            invalid(std::format("{} must be an integer from {} to {}", what, min, max));
        return static_cast<long long>(v);
    }

    net::Millis timeoutArg(lua_State* L, int idx) {
        if (lua_type(L, idx) != LUA_TNUMBER)
            invalid("Timeout must be a number");
        double seconds = lua_tonumber(L, idx);
        if (!(seconds > 0 && seconds <= 86400))
            invalid("Timeout must be a positive number of seconds");
        return net::Millis(static_cast<long long>(std::ceil(seconds * 1000)));
    }

    bool isToken(std::string_view s) {
        constexpr std::string_view kSymbols = "!#$%&'*+-.^_`|~";
        return !s.empty() && std::ranges::all_of(s, [&](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                   (c >= 'A' && c <= 'Z') || kSymbols.contains(c);
        });
    }

    net::Headers headersArg(lua_State* L, int idx) {
        idx = lua_absindex(L, idx);
        if (lua_type(L, idx) != LUA_TTABLE)
            invalid("Headers must be a table");
        net::Headers out;
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            std::string name = stringArg(L, -2, "Headers key");
            if (!isToken(name))
                invalid(std::format("invalid header name '{}'", name));
            std::string value =
                stringArg(L, -1, std::format("Headers['{}']", name));
            // 헤더 주입 방지
            if (value.find_first_of(std::string_view("\r\n\0", 3)) !=
                std::string::npos)
                invalid(std::format(
                    "header '{}' must not contain CR, LF or NUL", name
                ));
            out.emplace_back(std::move(name), std::move(value));
            lua_pop(L, 1);
        }
        return out;
    }

    void rejectManagedHeaders(const net::Headers& headers) {
        for (const auto& [name, _] : headers) {
            std::string k = name;
            for (char& c : k)
                if (c >= 'A' && c <= 'Z')
                    c = static_cast<char>(c - 'A' + 'a');
            for (std::string_view managed :
                 {"content-length", "transfer-encoding", "connection", "upgrade"})
                if (k == managed)
                    invalid(std::format("header '{}' is set by Net", name));
        }
    }

    // fn(key): 값은 스택 맨 위. 모르는 키면 false
    template <class Fn>
    void eachOption(lua_State* L, int idx, Fn fn) {
        if (lua_isnoneornil(L, idx))
            return;
        if (lua_type(L, idx) != LUA_TTABLE)
            invalid("options must be a table");
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            if (lua_type(L, -2) != LUA_TSTRING)
                invalid("option names must be strings");
            std::string key = lua_tostring(L, -2);
            if (!fn(key))
                invalid(std::format("unknown option '{}'", key));
            lua_pop(L, 1);
        }
    }

    void checkCapacity(const StateNet& s) {
        if (s.entries.size() >= kMaxObjects)
            throw std::runtime_error("Net: too many open sockets and requests");
    }

    void pushString(lua_State* L, std::string_view s) {
        lua_pushlstring(L, s.data(), s.size());
    }

    void pushHeaders(lua_State* L, const net::Headers& headers) {
        lua_createtable(L, 0, static_cast<int>(headers.size()));
        for (const auto& [k, v] : headers) {
            pushString(L, k);
            pushString(L, v);
            lua_rawset(L, -3);
        }
    }

    std::string percentDecode(std::string_view s) {
        auto hex = [](char c) {
            if (c >= '0' && c <= '9')
                return c - '0';
            if (c >= 'a' && c <= 'f')
                return c - 'a' + 10;
            if (c >= 'A' && c <= 'F')
                return c - 'A' + 10;
            return -1;
        };
        std::string out;
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '+') {
                out += ' ';
            } else if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 &&
                       hex(s[i + 2]) >= 0) {
                out += static_cast<char>(hex(s[i + 1]) * 16 + hex(s[i + 2]));
                i += 2;
            } else {
                out += s[i];
            }
        }
        return out;
    }

    void pushRequest(lua_State* L, const net::Request& r) {
        lua_createtable(L, 0, 6);
        pushString(L, r.method);
        lua_setfield(L, -2, "Method");
        pushString(L, r.path);
        lua_setfield(L, -2, "Path");
        lua_newtable(L);
        for (auto part : std::views::split(std::string_view(r.query), '&')) {
            std::string_view pair(part.begin(), part.end());
            if (pair.empty())
                continue;
            std::size_t eq = pair.find('=');
            pushString(L, percentDecode(pair.substr(0, eq)));
            pushString(
                L,
                eq == std::string_view::npos ? ""
                                             : percentDecode(pair.substr(eq + 1))
            );
            lua_rawset(L, -3);
        }
        lua_setfield(L, -2, "Query");
        pushHeaders(L, r.headers);
        lua_setfield(L, -2, "Headers");
        pushString(L, r.body);
        lua_setfield(L, -2, "Body");
        pushString(L, r.remoteHost);
        lua_setfield(L, -2, "RemoteHost");
    }

    // 실패하면 이유
    std::string readReply(lua_State* L, int idx, net::Reply& out) {
        if (lua_type(L, idx) != LUA_TTABLE)
            return std::format(
                "handler must return a table, got {}", luaL_typename(L, idx)
            );
        try {
            eachOption(L, idx, [&](const std::string& key) {
                if (key == "Status")
                    out.status = int(integerArg(L, -1, "Status", 200, 599));
                else if (key == "Headers")
                    out.headers = headersArg(L, -1);
                else if (key == "Body")
                    out.body = bytesArg(L, -1, "Body");
                else
                    return false;
                return true;
            });
        } catch (const std::invalid_argument& e) {
            return e.what();
        }
        return {};
    }

    // upvalue 1: main lightuserdata, 2: 요청 id. 인자: pcall의 결과
    int finishRequest(lua_State* L) {
        auto* main =
            static_cast<lua_State*>(lua_tolightuserdata(L, lua_upvalueindex(1)));
        auto id = static_cast<net::Id>(lua_tonumber(L, lua_upvalueindex(2)));
        auto s = findState(main);
        if (!s)
            return 0;

        net::Reply reply;
        std::string error;
        if (lua_toboolean(L, 1)) {
            error = readReply(L, 2, reply);
        } else {
            const char* message = lua_tostring(L, 2);
            error = message ? message : "handler raised a non-string error";
        }
        if (!error.empty()) {
            luau::Host* host = luau::hostOf(L);
            std::string text = "Net.Serve: " + error;
            if (host && host->errorSink)
                host->errorSink(text, "");
            else
                Logger::Log(text, "Error");
            reply = net::Reply{500, {}, {}};
        }
        s->session->reply(id, std::move(reply));
        return 0;
    }

    void pushRunner(StateNet& s, lua_State* L) {
        if (s.runnerRef == LUA_NOREF) {
            constexpr std::string_view kSource =
                "local handler, request, done = ...\n"
                "done(pcall(handler, request))\n";
            std::size_t size = 0;
            char* code =
                luau_compile(kSource.data(), kSource.size(), nullptr, &size);
            int status = luau_load(s.main, "=Net.Serve", code, size, 0);
            std::free(code);
            if (status != 0)
                throw std::runtime_error("Net.Serve: cannot load runner");
            s.runnerRef = lua_ref(s.main, -1);
            lua_pop(s.main, 1);
        }
        lua_getref(L, s.runnerRef);
    }

    void StateNet::on(net::Id id, ev::Fetched& e) {
        Waiting w = takeWaiting(id);
        erase(id);
        if (!w.thread)
            return;
        resume(id, std::move(w), [&](lua_State* th) {
            lua_createtable(th, 0, 4);
            lua_pushinteger(th, e.response.status);
            lua_setfield(th, -2, "Status");
            pushHeaders(th, e.response.headers);
            lua_setfield(th, -2, "Headers");
            pushString(th, e.response.body);
            lua_setfield(th, -2, "Body");
            pushString(th, e.response.url);
            lua_setfield(th, -2, "Url");
            return 1;
        });
    }

    void StateNet::on(net::Id id, ev::Failed& e) {
        Waiting w = takeWaiting(id);
        erase(id);
        if (!w.thread)
            return;
        resume(id, std::move(w), [&](lua_State* th) {
            lua_pushnil(th);
            pushString(th, e.error);
            return 2;
        });
    }

    void StateNet::on(net::Id id, ev::Connected& e) {
        Waiting w = takeWaiting(id);
        if (!w.thread)
            return;
        std::shared_ptr<HandleState> h = w.handle;
        h->id = id;
        h->remoteHost = std::move(e.host);
        if (h->kind == Kind::Connection)
            h->port = e.port;
        add(id, Entry{h, {}});
        resume(id, std::move(w), [&](lua_State* th) {
            luau::library::netdetail::pushHandle(th, h);
            return 1;
        });
        // 재개된 코루틴이 Connect할 기회를 준 뒤 읽기 시작
        session->start(id);
    }

    void StateNet::on(net::Id id, ev::Accepted& e) {
        auto listener = handle(id);
        if (!listener || !listener->open || entries.size() >= kMaxObjects) {
            session->close(e.id);
            return;
        }
        auto h = makeHandle(Kind::Connection, kListen);
        h->id = e.id;
        h->remoteHost = std::move(e.host);
        h->port = e.port;
        add(e.id, Entry{h, {}});
        listener->connection.fire(HandleArg{h});
        scheduler->post(
            [weak = weak_from_this(), child = e.id] {
                if (auto self = weak.lock())
                    self->session->start(child);
            },
            this
        );
    }

    void StateNet::on(net::Id id, ev::WebSocketAccepted& e) {
        auto it = entries.find(id);
        if (it == entries.end() || !it->second.served ||
            !it->second.served->webSocket || entries.size() >= kMaxObjects ||
            !lua_checkstack(main, 2)) {
            session->close(e.id, 1013);
            session->start(e.id);
            return;
        }
        Callback callback = *it->second.served->webSocket;
        auto h = makeHandle(Kind::WebSocket, kListen);
        h->id = e.id;
        h->url = e.request.path;
        add(e.id, Entry{h, {}});

        lua_State* th = lua_newthread(main);
        luau::setContext(th, std::move(callback.ctx));
        lua_getref(th, callback.ref);
        luau::library::netdetail::pushHandle(th, h);
        pushRequest(th, e.request);
        luau::resumeThread(th, 2);
        lua_pop(main, 1);
        session->start(e.id);
    }

    void StateNet::on(net::Id id, ev::Incoming& e) {
        auto it = entries.find(id);
        if (it == entries.end() || !it->second.served ||
            !lua_checkstack(main, 2)) {
            session->reply(e.id, net::Reply{503, {}, {}});
            return;
        }
        Callback callback = it->second.served->handler;
        lua_State* th = lua_newthread(main);
        luau::setContext(th, std::move(callback.ctx));
        pushRunner(*this, th);
        lua_getref(th, callback.ref);
        pushRequest(th, e.request);
        lua_pushlightuserdata(th, main);
        lua_pushnumber(th, static_cast<double>(e.id));
        lua_pushcclosure(th, finishRequest, "done", 2);
        luau::resumeThread(th, 3);
        lua_pop(main, 1);
    }

    // 호출자는 반환 직후 lua_yield
    void beginWait(
        lua_State* L,
        StateNet& s,
        net::Id id,
        std::shared_ptr<HandleState> handle
    ) {
        Waiting w{
            luau::library::beginWait(
                L,
                [weak = s.weak_from_this(), id](int ref) {
                    auto self = weak.lock();
                    if (!self)
                        return;
                    self->session->close(id);
                    self->erase(id);
                    lua_unref(self->main, ref);
                }
            ),
            std::move(handle)
        };
        s.add(id, Entry{std::move(w), {}});
    }

    void requireYieldable(lua_State* L, const char* name) {
        if (!lua_isyieldable(L))
            throw std::runtime_error(
                std::format("Net.{}: cannot yield from here", name)
            );
    }

    void startFetch(lua_State* L) {
        requireYieldable(L, "FetchAsync");
        net::FetchSpec spec;
        spec.url = stringArg(L, 1, "url");
        eachOption(L, 2, [&](const std::string& key) {
            if (key == "Method") {
                spec.method = stringArg(L, -1, "Method");
                if (!isToken(spec.method))
                    invalid(std::format("invalid method '{}'", spec.method));
            } else if (key == "Headers") {
                spec.headers = headersArg(L, -1);
                rejectManagedHeaders(spec.headers);
            } else if (key == "Body") {
                spec.body = bytesArg(L, -1, "Body");
            } else if (key == "Timeout") {
                spec.timeout = timeoutArg(L, -1);
            } else if (key == "MaxBytes") {
                spec.maxBytes = static_cast<std::size_t>(
                    integerArg(L, -1, "MaxBytes", 0, 1LL << 40)
                );
            } else if (key == "MaxRedirects") {
                spec.maxRedirects = int(integerArg(L, -1, "MaxRedirects", 0, 100));
            } else {
                return false;
            }
            return true;
        });

        StateNet& s = stateOf(L);
        checkCapacity(s);
        beginWait(L, s, s.session->fetch(std::move(spec)), nullptr);
    }

    void startWebSocket(lua_State* L) {
        requireYieldable(L, "WebSocketAsync");
        std::string url = stringArg(L, 1, "url");
        net::Headers headers;
        net::Millis timeout{30'000};
        eachOption(L, 2, [&](const std::string& key) {
            if (key == "Headers") {
                headers = headersArg(L, -1);
                rejectManagedHeaders(headers);
            } else if (key == "Timeout") {
                timeout = timeoutArg(L, -1);
            } else {
                return false;
            }
            return true;
        });

        StateNet& s = stateOf(L);
        checkCapacity(s);
        auto h = s.makeHandle(Kind::WebSocket, kNet);
        h->url = url;
        net::Id id = s.session->webSocket(std::move(url), std::move(headers), timeout);
        beginWait(L, s, id, std::move(h));
    }

    void startConnect(lua_State* L) {
        requireYieldable(L, "ConnectAsync");
        std::string host = stringArg(L, 1, "host");
        if (host.empty() || host.contains('\0'))
            invalid("host must be a non-empty string without NUL");
        int port = int(integerArg(L, 2, "port", 1, 65535));
        bool tls = false;
        net::Millis timeout{30'000};
        eachOption(L, 3, [&](const std::string& key) {
            if (key == "Tls") {
                if (lua_type(L, -1) != LUA_TBOOLEAN)
                    invalid("Tls must be a boolean");
                tls = lua_toboolean(L, -1) != 0;
            } else if (key == "Timeout") {
                timeout = timeoutArg(L, -1);
            } else {
                return false;
            }
            return true;
        });

        StateNet& s = stateOf(L);
        checkCapacity(s);
        auto h = s.makeHandle(Kind::Connection, kNet);
        beginWait(L, s, s.session->connect(std::move(host), port, tls, timeout), std::move(h));
    }

    // lua_yield는 start의 지역 객체가 모두 소멸한 뒤에
    int lFetchAsync(lua_State* L) {
        startFetch(L);
        return lua_yield(L, 0);
    }
    int lWebSocketAsync(lua_State* L) {
        startWebSocket(L);
        return lua_yield(L, 0);
    }
    int lConnectAsync(lua_State* L) {
        startConnect(L);
        return lua_yield(L, 0);
    }

    struct BindOptions {
        std::string host = "127.0.0.1";
        int port = 0;
        bool hasPort = false;
        bool hasHost = false;
        int webSocketIdx = 0;
    };

    // WebSocket 함수는 스택에 남김
    BindOptions bindOptions(lua_State* L, int idx, bool allowWebSocket) {
        BindOptions o;
        if (!lua_isnoneornil(L, idx) && lua_type(L, idx) != LUA_TTABLE)
            invalid("options must be a table");
        if (lua_istable(L, idx) && allowWebSocket) {
            lua_rawgetfield(L, idx, "WebSocket");
            if (lua_isfunction(L, -1))
                o.webSocketIdx = lua_gettop(L);
            else if (lua_isnil(L, -1))
                lua_pop(L, 1);
            else
                invalid("WebSocket must be a function");
        }
        eachOption(L, idx, [&](const std::string& key) {
            if (key == "Port") {
                o.port = int(integerArg(L, -1, "Port", 0, 65535));
                o.hasPort = true;
            } else if (key == "Host") {
                o.host = stringArg(L, -1, "Host");
                o.hasHost = true;
            } else {
                return allowWebSocket && key == "WebSocket";
            }
            return true;
        });
        return o;
    }

    int pushBound(
        lua_State* L,
        StateNet& s,
        Kind kind,
        Capability cap,
        const std::expected<net::Bound, std::string>& bound,
        std::optional<Served> served
    ) {
        if (!bound) {
            if (served) {
                lua_unref(s.main, served->handler.ref);
                if (served->webSocket)
                    lua_unref(s.main, served->webSocket->ref);
            }
            lua_pushnil(L);
            pushString(L, bound.error());
            return 2;
        }
        auto h = s.makeHandle(kind, cap);
        h->id = bound->id;
        h->port = bound->port;
        s.add(bound->id, Entry{h, std::move(served)});
        luau::library::netdetail::pushHandle(L, h);
        return 1;
    }

    int lListen(lua_State* L) {
        BindOptions o = bindOptions(L, 1, false);
        if (!o.hasPort)
            invalid("Net.Listen: Port is required");
        StateNet& s = stateOf(L);
        checkCapacity(s);
        return pushBound(
            L, s, Kind::Listener, kListen, s.session->listen(o.host, o.port), {}
        );
    }

    int lServe(lua_State* L) {
        luaL_checkstack(L, 8, "Net.Serve");
        if (!lua_isfunction(L, 2))
            invalid("Net.Serve: handler must be a function");
        BindOptions o = bindOptions(L, 1, true);
        if (!o.hasPort)
            invalid("Net.Serve: Port is required");
        StateNet& s = stateOf(L);
        checkCapacity(s);

        Served served;
        served.handler = {lua_ref(L, 2), luau::snapshotContext(L)};
        if (o.webSocketIdx)
            served.webSocket =
                Callback{lua_ref(L, o.webSocketIdx), luau::snapshotContext(L)};
        auto bound = s.session->serve(o.host, o.port, o.webSocketIdx != 0);
        return pushBound(
            L, s, Kind::HttpServer, kListen, bound, std::move(served)
        );
    }

    int lUdp(lua_State* L) {
        BindOptions o = bindOptions(L, 1, false);
        bool listens = o.hasPort || o.hasHost;
        Capability required = listens ? kListen : kNet;
        if (!luau::canAccess(L, required))
            luau::accessDenied(L, required);
        if (!listens)
            o.host = "0.0.0.0";
        StateNet& s = stateOf(L);
        checkCapacity(s);
        auto bound = s.session->udp(o.host, o.port);
        int results = pushBound(
            L, s, Kind::Udp, listens ? kListen : kNet, bound, {}
        );
        if (bound) {
            s.scheduler->post(
                [weak = s.weak_from_this(), id = bound->id] {
                    if (auto self = weak.lock())
                        self->session->start(id);
                },
                &s
            );
        }
        return results;
    }

    constexpr const char* kindName(Kind kind) {
        switch (kind) {
            case Kind::WebSocket:
                return "WebSocket";
            case Kind::Connection:
                return "Connection";
            case Kind::Listener:
                return "Listener";
            case Kind::Udp:
                return "UdpSocket";
            case Kind::HttpServer:
                return "HttpServer";
        }
        return "";
    }

    constexpr const char* kHandleMeta = "vkluau.Net.Handle";

    struct Handle {
        std::shared_ptr<HandleState> state;
    };

    HandleState& checkHandle(lua_State* L, Kind kind) {
        auto* h = static_cast<Handle*>(luaL_checkudata(L, 1, kHandleMeta));
        if (h->state->kind != kind)
            luaL_typeerror(L, 1, kindName(kind));
        if (!luau::canAccess(L, h->state->cap))
            luau::accessDenied(L, h->state->cap);
        return *h->state;
    }

    int webSocketSend(lua_State* L) {
        HandleState& h = checkHandle(L, Kind::WebSocket);
        bool binary = lua_type(L, 2) == LUA_TBUFFER;
        std::string data = bytesArg(L, 2, "WebSocket:Send: data");
        if (data.size() > net::kMaxMessage)
            invalid("WebSocket:Send: message exceeds 16MB");
        auto s = h.state.lock();
        lua_pushboolean(
            L, h.open && s && s->session->send(h.id, std::move(data), binary)
        );
        return 1;
    }

    int webSocketClose(lua_State* L) {
        HandleState& h = checkHandle(L, Kind::WebSocket);
        int code = 1000;
        if (!lua_isnoneornil(L, 2)) {
            code = int(integerArg(L, 2, "code", 1000, 4999));
            if (code != 1000 && code < 3000)
                invalid("WebSocket:Close: code must be 1000 or from 3000 to 4999");
        }
        std::string reason;
        if (!lua_isnoneornil(L, 3))
            reason = stringArg(L, 3, "reason");
        if (reason.size() > 123)
            invalid("WebSocket:Close: reason must be at most 123 bytes");
        auto s = h.state.lock();
        if (h.open && s)
            s->session->close(h.id, code, std::move(reason));
        h.open = false;
        return 0;
    }

    int connectionWrite(lua_State* L) {
        HandleState& h = checkHandle(L, Kind::Connection);
        std::string data = bytesArg(L, 2, "Connection:Write: data");
        auto s = h.state.lock();
        lua_pushboolean(
            L, h.open && s && s->session->write(h.id, std::move(data))
        );
        return 1;
    }

    int udpSend(lua_State* L) {
        HandleState& h = checkHandle(L, Kind::Udp);
        std::string data = bytesArg(L, 2, "UdpSocket:Send: data");
        std::string host = stringArg(L, 3, "host");
        if (host.empty() || host.contains('\0'))
            invalid("host must be a non-empty string without NUL");
        int port = int(integerArg(L, 4, "port", 1, 65535));
        auto s = h.state.lock();
        lua_pushboolean(
            L,
            h.open && s &&
                s->session->sendTo(h.id, std::move(data), std::move(host), port)
        );
        return 1;
    }

    template <Kind K>
    int closeHandle(lua_State* L) {
        HandleState& h = checkHandle(L, K);
        auto s = h.state.lock();
        if (h.open && s)
            s->session->close(h.id);
        h.open = false;
        return 0;
    }

    struct Method {
        Kind kind;
        const char* name;
        lua_CFunction func;
    };

    constexpr Method kHandleMethods[] = {
        {Kind::WebSocket, "Send", webSocketSend},
        {Kind::WebSocket, "Close", webSocketClose},
        {Kind::Connection, "Write", connectionWrite},
        {Kind::Connection, "Close", closeHandle<Kind::Connection>},
        {Kind::Listener, "Close", closeHandle<Kind::Listener>},
        {Kind::Udp, "Send", udpSend},
        {Kind::Udp, "Close", closeHandle<Kind::Udp>},
        {Kind::HttpServer, "Close", closeHandle<Kind::HttpServer>},
    };

    bool pushProperty(lua_State* L, HandleState& h, std::string_view key) {
        Kind k = h.kind;
        if (key == "Open" && (k == Kind::WebSocket || k == Kind::Connection))
            lua_pushboolean(L, h.open);
        else if (key == "Url" && k == Kind::WebSocket)
            pushString(L, h.url);
        else if (key == "RemoteHost" && k == Kind::Connection)
            pushString(L, h.remoteHost);
        else if (key == "RemotePort" && k == Kind::Connection)
            lua_pushinteger(L, h.port);
        else if (key == "Port" &&
                 (k == Kind::Listener || k == Kind::Udp || k == Kind::HttpServer))
            lua_pushinteger(L, h.port);
        else if (key == "Message" && (k == Kind::WebSocket || k == Kind::Udp))
            h.message.pushLuau(L, "Message", h.cap);
        else if (key == "Data" && k == Kind::Connection)
            h.data.pushLuau(L, "Data", h.cap);
        else if (key == "Closed" && (k == Kind::WebSocket || k == Kind::Connection))
            h.closed.pushLuau(L, "Closed", h.cap);
        else if (key == "Connection" && k == Kind::Listener)
            h.connection.pushLuau(L, "Connection", h.cap);
        else
            return false;
        return true;
    }

    int handleIndex(lua_State* L) {
        auto* handle = static_cast<Handle*>(luaL_checkudata(L, 1, kHandleMeta));
        const char* key = luaL_checkstring(L, 2);
        HandleState& h = *handle->state;
        if (pushProperty(L, h, key))
            return 1;
        for (const Method& m : kHandleMethods) {
            if (m.kind == h.kind && std::strcmp(m.name, key) == 0) {
                lua_pushcfunction(L, m.func, m.name);
                return 1;
            }
        }
        luaL_error(L, "'%s' is not a valid member of %s", key, kindName(h.kind));
    }

    void destroyHandle(lua_State*, void* p) {
        std::destroy_at(static_cast<Handle*>(p));
    }
}

void luau::library::netdetail::pushHandle(
    lua_State* L,
    const std::shared_ptr<HandleState>& h
) {
    std::construct_at(
        static_cast<Handle*>(
            lua_newuserdatadtor(L, sizeof(Handle), destroyHandle)
        ),
        Handle{h}
    );
    if (luaL_newmetatable(L, kHandleMeta)) {
        lua_pushcfunction(L, handleIndex, "__index");
        lua_setfield(L, -2, "__index");
        lua_pushcfunction(
            L,
            [](lua_State* L) -> int {
                luaL_error(L, "Net handles are read-only");
            },
            "__newindex"
        );
        lua_setfield(L, -2, "__newindex");
        lua_pushcfunction(
            L,
            [](lua_State* L) -> int {
                auto* handle =
                    static_cast<Handle*>(luaL_checkudata(L, 1, kHandleMeta));
                lua_pushstring(L, kindName(handle->state->kind));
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

std::size_t luau::library::netLiveObjects() {
    return liveObjects.load();
}

void luau::library::registerNet(lua_State* L) {
    static constexpr funcRegInfo kMethods[] = {
        {"FetchAsync", kNet, lFetchAsync},
        {"WebSocketAsync", kNet, lWebSocketAsync},
        {"ConnectAsync", kNet, lConnectAsync},
        {"Udp", Capability::eNone, lUdp},
        {"Listen", kListen, lListen},
        {"Serve", kListen, lServe},
    };

    lua_newtable(L);
    for (const auto& f : kMethods) {
        lua_pushinteger(L, luau::encodeRequirement(f.cap));
        lua_pushcfunction(L, f.func, f.name.data());
        lua_pushcclosure(L, &luau::securityWrapper, f.name.data(), 2);
        lua_setfield(L, -2, f.name.data());
    }
    lua_setreadonly(L, -1, true);
    lua_setglobal(L, "Net");
}
