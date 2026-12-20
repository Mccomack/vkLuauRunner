module;
#ifdef VK_HAS_LIBHV
#include <hloop.h>
#include <hsocket.h>
#include <http_parser.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <csignal>
#include <netdb.h>
#include <pthread.h>
#endif
#endif

export module net;

import std;

export namespace net {
    using Id = std::uint64_t;
    using Headers = std::vector<std::pair<std::string, std::string>>;
    using Millis = std::chrono::milliseconds;

    struct FetchSpec {
        std::string url;
        std::string method = "GET";
        Headers headers;
        std::string body;
        Millis timeout{30'000};
        std::size_t maxBytes = 32 * 1024 * 1024;
        int maxRedirects = 5;
    };

    struct Response {
        int status = 0;
        Headers headers;
        std::string body;
        std::string url;
    };

    struct Request {
        std::string method;
        std::string path;
        std::string query;
        Headers headers;
        std::string body;
        std::string remoteHost;
    };

    struct Reply {
        int status = 200;
        Headers headers;
        std::string body;
    };

    namespace event {
        struct Fetched {
            Response response;
        };
        // connect, webSocket, fetch의 실패. 이 id의 마지막 이벤트
        struct Failed {
            std::string error;
        };
        // start() 전까지 이 id의 데이터는 오지 않음
        struct Connected {
            std::string host;
            int port = 0;
        };
        struct Data {
            std::string bytes;
        };
        struct Message {
            std::string bytes;
            bool binary = false;
        };
        struct Datagram {
            std::string bytes;
            std::string host;
            int port = 0;
        };
        // 열렸던 id의 마지막 이벤트. error가 비면 정상 종료
        struct Closed {
            int code = 0;
            std::string reason;
            std::string error;
        };
        struct Accepted {
            Id id = 0;
            std::string host;
            int port = 0;
        };
        struct WebSocketAccepted {
            Id id = 0;
            Request request;
        };
        // id로 reply()
        struct Incoming {
            Id id = 0;
            Request request;
        };
    }

    using Event = std::variant<
        event::Fetched,
        event::Failed,
        event::Connected,
        event::Data,
        event::Message,
        event::Datagram,
        event::Closed,
        event::Accepted,
        event::WebSocketAccepted,
        event::Incoming>;

    // IO 스레드에서 호출. Session을 부르거나 오래 막지 말 것
    using Sink = std::function<void(Id, Event)>;

    struct Bound {
        Id id = 0;
        int port = 0;
    };

    bool available();

    // 내장 CA 번들에 더함. 첫 Session 전에만 반영
    void addTrustedCa(std::string pem);

    inline constexpr std::size_t kMaxSendBuffer = 8 * 1024 * 1024;
    inline constexpr std::size_t kMaxUnconsumed = 1024 * 1024;
    inline constexpr std::size_t kMaxMessage = 16 * 1024 * 1024;

    // 메서드는 한 스레드에서. 소멸 후 sink 호출 없음
    class Session {
       public:
        explicit Session(Sink sink);
        ~Session();

        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        Id fetch(FetchSpec spec);
        Id webSocket(std::string url, Headers headers, Millis timeout);
        Id connect(std::string host, int port, bool tls, Millis timeout);

        std::expected<Bound, std::string> listen(const std::string& ip, int port);
        std::expected<Bound, std::string> udp(const std::string& ip, int port);
        std::expected<Bound, std::string>
        serve(const std::string& ip, int port, bool webSocket);

        // Connected, Accepted, WebSocketAccepted로 받은 id의 읽기 시작
        void start(Id id);
        // false: 닫혔거나 송신 버퍼가 참
        bool write(Id id, std::string bytes);
        bool send(Id id, std::string bytes, bool binary);
        bool sendTo(Id id, std::string bytes, std::string host, int port);
        // Data, Message, Datagram을 처리한 만큼. 밀리면 읽기가 멈춤
        void consumed(Id id, std::size_t bytes);
        void reply(Id id, Reply reply);
        void close(Id id, int code = 1000, std::string reason = {});

       private:
        struct Impl;
        std::shared_ptr<Impl> impl;
    };
}

#ifndef VK_HAS_LIBHV

namespace {
    constexpr const char* kUnavailable =
        "networking is not available in this build";
}

struct net::Session::Impl {
    Sink sink;
    Id next = 1;

    Id fail() {
        Id id = next++;
        sink(id, event::Failed{kUnavailable});
        return id;
    }
};

bool net::available() {
    return false;
}

void net::addTrustedCa(std::string) {}

net::Session::Session(Sink sink)
    : impl(std::make_shared<Impl>(std::move(sink))) {}

net::Session::~Session() = default;

net::Id net::Session::fetch(FetchSpec) {
    return impl->fail();
}
net::Id net::Session::webSocket(std::string, Headers, Millis) {
    return impl->fail();
}
net::Id net::Session::connect(std::string, int, bool, Millis) {
    return impl->fail();
}
std::expected<net::Bound, std::string>
net::Session::listen(const std::string&, int) {
    return std::unexpected(kUnavailable);
}
std::expected<net::Bound, std::string>
net::Session::udp(const std::string&, int) {
    return std::unexpected(kUnavailable);
}
std::expected<net::Bound, std::string>
net::Session::serve(const std::string&, int, bool) {
    return std::unexpected(kUnavailable);
}
void net::Session::start(Id) {}
bool net::Session::write(Id, std::string) {
    return false;
}
bool net::Session::send(Id, std::string, bool) {
    return false;
}
bool net::Session::sendTo(Id, std::string, std::string, int) {
    return false;
}
void net::Session::consumed(Id, std::size_t) {}
void net::Session::reply(Id, Reply) {}
void net::Session::close(Id, int, std::string) {}

#else

namespace {
    using namespace net;
    using Clock = std::chrono::steady_clock;

    constexpr unsigned char kCaBundle[] = {
#embed "../../external/cacert/cacert.pem"
    };

    std::mutex extraCaMutex;
    std::string extraCa;

    constexpr std::size_t kMaxRequestBody = 16 * 1024 * 1024;
    constexpr std::size_t kMaxHeaderBytes = 64 * 1024;
    constexpr int kRequestTimeoutMs = 30'000;
    constexpr int kReplyTimeoutMs = 60'000;
    constexpr int kWsCloseTimeoutMs = 3'000;
    constexpr int kNextAddressTimeoutMs = 10'000;
    constexpr int kLastAddressTimeoutMs = 86'400'000;
    constexpr std::size_t kMaxServerConnections = 128;
    constexpr std::size_t kMaxServerBuffered = 64 * 1024 * 1024;
    constexpr int kMaxUdpLookups = 16;
    constexpr std::size_t kMaxDatagram = 65536;

    std::atomic<Id> nextId{1};

    std::string lower(std::string s) {
        for (char& c : s)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        return s;
    }

    const std::string* findHeader(const Headers& headers, std::string_view name) {
        for (const auto& [k, v] : headers)
            if (lower(k) == name)
                return &v;
        return nullptr;
    }

    bool hasToken(const std::string* value, std::string_view token) {
        if (!value)
            return false;
        std::string v = lower(*value);
        for (auto part : std::views::split(v, ',')) {
            std::string_view t(part.begin(), part.end());
            while (!t.empty() && (t.front() == ' ' || t.front() == '\t'))
                t.remove_prefix(1);
            while (!t.empty() && (t.back() == ' ' || t.back() == '\t'))
                t.remove_suffix(1);
            if (t == token)
                return true;
        }
        return false;
    }

    struct Url {
        std::string scheme;
        std::string host;
        int port = 0;
        std::string target;

        bool tls() const { return scheme == "https" || scheme == "wss"; }
        int defaultPort() const { return tls() ? 443 : 80; }

        std::string authority() const {
            std::string h = host.contains(':') ? "[" + host + "]" : host;
            if (port != defaultPort())
                h += ":" + std::to_string(port);
            return h;
        }
        std::string str() const {
            return scheme + "://" + authority() + target;
        }
        bool sameOrigin(const Url& o) const {
            return scheme == o.scheme && lower(host) == lower(o.host) &&
                   port == o.port;
        }
    };

    std::expected<Url, std::string>
    parseUrl(std::string_view s, std::initializer_list<std::string_view> schemes) {
        auto bad = [&](std::string_view why) {
            return std::unexpected(std::format("invalid URL '{}': {}", s, why));
        };
        for (char c : s)
            if (static_cast<unsigned char>(c) <= 0x20 || c == 0x7f)
                return bad("whitespace or control character");

        std::size_t sep = s.find("://");
        if (sep == std::string_view::npos)
            return bad("missing scheme");
        Url url;
        url.scheme = lower(std::string(s.substr(0, sep)));
        if (std::ranges::find(schemes, url.scheme) == schemes.end())
            return bad("unsupported scheme");

        std::string_view rest = s.substr(sep + 3);
        if (auto hash = rest.find('#'); hash != std::string_view::npos)
            rest = rest.substr(0, hash);
        std::size_t end = rest.find_first_of("/?");
        std::string_view auth = rest.substr(0, end);
        std::string_view target =
            end == std::string_view::npos ? "" : rest.substr(end);
        if (auth.contains('@') || auth.contains('\\'))
            return bad("userinfo is not supported");

        std::string_view portText;
        if (auth.starts_with('[')) {
            std::size_t close = auth.find(']');
            if (close == std::string_view::npos)
                return bad("unterminated IPv6 address");
            url.host = auth.substr(1, close - 1);
            std::string_view after = auth.substr(close + 1);
            if (!after.empty()) {
                if (!after.starts_with(':'))
                    return bad("unexpected text after IPv6 address");
                portText = after.substr(1);
            }
        } else {
            std::size_t colon = auth.find(':');
            url.host = auth.substr(0, colon);
            if (colon != std::string_view::npos)
                portText = auth.substr(colon + 1);
        }
        if (url.host.empty())
            return bad("missing host");

        url.port = url.defaultPort();
        if (!portText.empty()) {
            auto [p, ec] = std::from_chars(
                portText.data(), portText.data() + portText.size(), url.port
            );
            if (ec != std::errc{} || p != portText.data() + portText.size() ||
                url.port < 1 || url.port > 65535)
                return bad("invalid port");
        }
        url.target = target;
        if (url.target.empty() || url.target.front() == '?')
            url.target.insert(0, "/");
        return url;
    }

    std::expected<Url, std::string>
    resolveLocation(const Url& base, const std::string& location) {
        if (location.contains("://"))
            return parseUrl(location, {"http", "https"});
        if (location.starts_with("//"))
            return parseUrl(base.scheme + ":" + location, {"http", "https"});

        std::string origin = base.scheme + "://" + base.authority();
        if (location.starts_with('/'))
            return parseUrl(origin + location, {"http", "https"});

        std::string path = base.target.substr(0, base.target.find('?'));
        if (location.starts_with('?'))
            return parseUrl(origin + path + location, {"http", "https"});
        path.resize(path.rfind('/') + 1);
        return parseUrl(origin + path + location, {"http", "https"});
    }

    struct Address {
        sockaddr_u addr{};
    };
    using Addresses = std::vector<Address>;

    std::expected<Addresses, std::string>
    lookup(const std::string& host, int port, int family, int socktype) {
        addrinfo hints{};
        hints.ai_family = family;
        hints.ai_socktype = socktype;
        addrinfo* list = nullptr;
        int rc = getaddrinfo(
            host.c_str(), std::to_string(port).c_str(), &hints, &list
        );
        if (rc != 0)
            return std::unexpected(
                std::format("cannot resolve '{}': {}", host, gai_strerror(rc))
            );
        Addresses out;
        for (addrinfo* a = list; a; a = a->ai_next) {
            if (a->ai_family != AF_INET && a->ai_family != AF_INET6)
                continue;
            Address address;
            std::memcpy(&address.addr, a->ai_addr, a->ai_addrlen);
            out.push_back(address);
        }
        freeaddrinfo(list);
        if (out.empty())
            return std::unexpected(std::format("cannot resolve '{}'", host));
        return out;
    }

    bool isIpLiteral(const std::string& s);

    bool certificateMatches(SSL* ssl, const std::string& host) {
        if (SSL_get_verify_result(ssl) != X509_V_OK)
            return false;
        X509* cert = SSL_get1_peer_certificate(ssl);
        if (!cert)
            return false;
        int ok = isIpLiteral(host)
                     ? X509_check_ip_asc(cert, host.c_str(), 0)
                     : X509_check_host(cert, host.data(), host.size(), 0, nullptr);
        X509_free(cert);
        return ok == 1;
    }

    bool isIpLiteral(const std::string& s) {
        unsigned char buf[16];
        return inet_pton(AF_INET, s.c_str(), buf) == 1 ||
               inet_pton(AF_INET6, s.c_str(), buf) == 1;
    }

    std::pair<std::string, int> describe(const sockaddr* sa) {
        char text[INET6_ADDRSTRLEN]{};
        if (sa->sa_family == AF_INET6) {
            auto* a = reinterpret_cast<const sockaddr_in6*>(sa);
            inet_ntop(AF_INET6, &a->sin6_addr, text, sizeof(text));
            return {text, ntohs(a->sin6_port)};
        }
        auto* a = reinterpret_cast<const sockaddr_in*>(sa);
        inet_ntop(AF_INET, &a->sin_addr, text, sizeof(text));
        return {text, ntohs(a->sin_port)};
    }

    int boundPort(int fd) {
        sockaddr_u addr{};
        socklen_t len = sizeof(addr);
        if (getsockname(fd, &addr.sa, &len) != 0)
            return 0;
        return describe(&addr.sa).second;
    }

    SSL_CTX* makeClientContext() {
        SSL_CTX* ctx = SSL_CTX_new(TLS_client_method());
        if (!ctx)
            return nullptr;
        SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
        SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
        SSL_CTX_set_mode(ctx, SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);

        std::string pem(
            reinterpret_cast<const char*>(kCaBundle), sizeof(kCaBundle)
        );
        {
            std::scoped_lock lock(extraCaMutex);
            pem += "\n" + extraCa;
        }
        BIO* bio = BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size()));
        X509_STORE* store = SSL_CTX_get_cert_store(ctx);
        while (X509* cert = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr)) {
            X509_STORE_add_cert(store, cert);
            X509_free(cert);
        }
        BIO_free(bio);
        return ctx;
    }

    class Loop;
    class Object;

    // Session과 IO 스레드가 나눠 갖는 상태
    struct Owner {
        struct SendBuffer {
            std::atomic<std::size_t> queued{0};
            std::atomic<std::size_t> buffered{0};
        };

        std::mutex sinkMutex;
        Sink sink;
        bool dead = false;

        std::mutex buffersMutex;
        std::unordered_map<Id, std::shared_ptr<SendBuffer>> buffers;

        void emit(Id id, Event e) {
            std::scoped_lock lock(sinkMutex);
            if (!dead)
                sink(id, std::move(e));
        }

        std::shared_ptr<SendBuffer> open(Id id) {
            std::scoped_lock lock(buffersMutex);
            return buffers[id] = std::make_shared<SendBuffer>();
        }
        std::shared_ptr<SendBuffer> find(Id id) {
            std::scoped_lock lock(buffersMutex);
            auto it = buffers.find(id);
            return it == buffers.end() ? nullptr : it->second;
        }
        void drop(Id id) {
            std::scoped_lock lock(buffersMutex);
            buffers.erase(id);
        }
    };

    class Loop : public std::enable_shared_from_this<Loop> {
       public:
        static std::shared_ptr<Loop> acquire() {
            static std::mutex m;
            static std::weak_ptr<Loop> current;
            std::scoped_lock lock(m);
            auto loop = current.lock();
            if (!loop) {
                loop = std::make_shared<Loop>();
                current = loop;
            }
            return loop;
        }

        Loop()
            : loop(hloop_new(0)),
              tls(makeClientContext()) {
            thread = std::thread([this] {
#ifndef _WIN32
                // OpenSSL의 write()는 MSG_NOSIGNAL 없음
                sigset_t set;
                sigemptyset(&set);
                sigaddset(&set, SIGPIPE);
                pthread_sigmask(SIG_BLOCK, &set, nullptr);
#endif
                hloop_run(loop);
            });
        }

        // IO 스레드가 아닌 곳에서 소멸할 것
        ~Loop() {
            post([this] { hloop_stop(loop); });
            thread.join();
            objects.clear();
            hloop_free(&loop);
            if (tls)
                SSL_CTX_free(tls);
        }

        void post(std::function<void()> fn) {
            std::scoped_lock lock(m);
            queue.push_back(std::move(fn));
            if (queue.size() > 1)
                return;
            hevent_t ev{};
            ev.cb = [](hevent_t* e) {
                static_cast<Loop*>(hevent_userdata(e))->drain();
            };
            ev.userdata = this;
            hloop_post_event(loop, &ev);
        }

        hloop_t* raw() const { return loop; }
        SSL_CTX* clientTls() const { return tls; }

        // 아래는 IO 스레드에서만
        std::unordered_map<Id, std::shared_ptr<Object>> objects;

       private:
        hloop_t* loop;
        SSL_CTX* tls;
        std::thread thread;
        std::mutex m;
        std::vector<std::function<void()>> queue;

        void drain() {
            std::vector<std::function<void()>> batch;
            {
                std::scoped_lock lock(m);
                batch.swap(queue);
            }
            // 예외가 libhv의 C 프레임을 넘으면 terminate
            for (auto& fn : batch) {
                try {
                    fn();
                } catch (...) {
                }
            }
        }
    };

    // IO 스레드에서만 접근
    class Object : public std::enable_shared_from_this<Object> {
       public:
        const Id id;
        const std::shared_ptr<Owner> owner;
        Loop& loop;

        Object(Id id, std::shared_ptr<Owner> owner, Loop& loop)
            : id(id),
              owner(std::move(owner)),
              loop(loop) {}
        virtual ~Object() { clearTimer(); }

        virtual void start() {}
        virtual void write(std::string) {}
        virtual void send(std::string, bool) {}
        virtual void sendTo(std::string, std::string, int) {}
        virtual void consumed(std::size_t) {}
        virtual void reply(Reply) {}
        virtual void close(int code, std::string reason) = 0;

       protected:
        void emit(Event e) { owner->emit(id, std::move(e)); }

        void remove() {
            owner->drop(id);
            clearTimer();
            loop.objects.erase(id);
        }

        void setTimer(Millis after) {
            clearTimer();
            auto ms = std::clamp<long long>(after.count(), 1, 0x7fffffff);
            timer = htimer_add(
                loop.raw(),
                [](htimer_t* t) {
                    auto* self = static_cast<Object*>(hevent_userdata(t));
                    // 1회 타이머는 콜백 뒤 libhv가 해제
                    self->timer = nullptr;
                    auto keep = self->shared_from_this();
                    self->onTimer();
                },
                static_cast<std::uint32_t>(ms),
                1
            );
            hevent_set_userdata(timer, this);
        }
        void clearTimer() {
            if (timer)
                htimer_del(timer);
            timer = nullptr;
        }
        virtual void onTimer() {}

       private:
        htimer_t* timer = nullptr;
    };

    // TCP 또는 TLS 연결 하나를 가진 Object
    class Stream : public Object {
       public:
        using Object::Object;
        ~Stream() override { detachIo(); }

        void attachBuffer(std::shared_ptr<Owner::SendBuffer> b) {
            buffer = std::move(b);
        }

        void adopt(hio_t* accepted) {
            io = accepted;
            bindIo();
            opened = true;
        }

        hio_t* releaseIo() {
            hio_t* out = io;
            if (io)
                hio_set_context(io, nullptr);
            io = nullptr;
            return out;
        }

       protected:
        hio_t* io = nullptr;
        bool opened = false;
        std::shared_ptr<Owner::SendBuffer> buffer;

        virtual void onOpen() {}
        virtual void onBytes(const char* data, std::size_t size) = 0;
        virtual void onClosed(std::string error) = 0;

        void dial(const std::string& host, int port, bool tls) {
            dialHost = host;
            dialTls = tls;
            addresses.clear();
            nextAddress = 0;
            opened = false;
            std::uint64_t attempt = ++generation;
            std::thread([weak = weak_from_this(),
                         loopRef = loop.weak_from_this(),
                         host,
                         port,
                         attempt] {
                auto result = lookup(host, port, AF_UNSPEC, SOCK_STREAM);
                auto l = loopRef.lock();
                if (!l)
                    return;
                l->post([weak, attempt, result = std::move(result)]() mutable {
                    auto base = weak.lock();
                    if (!base)
                        return;
                    auto& self = static_cast<Stream&>(*base);
                    if (self.generation != attempt)
                        return;
                    if (!result)
                        return self.onClosed(result.error());
                    self.addresses = std::move(*result);
                    self.tryNext();
                });
            }).detach();
        }

        void startReading() {
            reading = true;
            if (io && unconsumed < kMaxUnconsumed)
                hio_read(io);
        }
        bool isReading() const { return reading; }
        void stopReading() {
            reading = false;
            if (io)
                hio_read_stop(io);
        }
        void delivered(std::size_t n) {
            unconsumed += n;
            if (io && unconsumed >= kMaxUnconsumed)
                hio_read_stop(io);
        }

        void consumed(std::size_t n) override {
            bool wasFull = unconsumed >= kMaxUnconsumed;
            unconsumed -= std::min(n, unconsumed);
            if (io && reading && wasFull && unconsumed < kMaxUnconsumed)
                hio_read(io);
        }

        void writeRaw(std::string_view bytes) {
            if (!io || bytes.empty())
                return;
            hio_t* current = io;
            hio_write(current, bytes.data(), bytes.size());
            if (buffer && io == current)
                buffer->buffered = hio_write_bufsize(current);
        }

        // 쓰기 큐를 비운 뒤 닫힘. onClosed는 부르지 않음
        void detachIo() {
            ++generation;
            if (hio_t* old = releaseIo())
                hio_close(old);
        }

        // onClosed로 이어짐
        void closeIo() {
            if (io)
                hio_close(io);
        }

       private:
        std::string dialHost;
        bool dialTls = false;
        Addresses addresses;
        std::size_t nextAddress = 0;
        std::uint64_t generation = 0;
        std::size_t unconsumed = 0;
        bool reading = false;

        void tryNext() {
            Address& address = addresses[nextAddress++];
            int fd = static_cast<int>(
                socket(address.addr.sa.sa_family, SOCK_STREAM, 0)
            );
            if (fd < 0)
                return onClosed("cannot create socket");
            io = hio_get(loop.raw(), fd);
            hio_set_peeraddr(
                io, &address.addr.sa, sockaddr_len(&address.addr)
            );
            if (dialTls) {
                hio_set_ssl_ctx(io, loop.clientTls());
                hio_enable_ssl(io);
                hio_set_hostname(io, dialHost.c_str());
            }
            // 전체 제한 시간은 Object 타이머가 담당
            hio_set_connect_timeout(
                io,
                nextAddress < addresses.size() ? kNextAddressTimeoutMs
                                               : kLastAddressTimeoutMs
            );
            bindIo();
            hio_setcb_connect(io, [](hio_t* h) {
                auto* self = static_cast<Stream*>(hio_context(h));
                if (!self)
                    return;
                auto keep = self->shared_from_this();
                if (self->dialTls &&
                    !certificateMatches(
                        static_cast<SSL*>(hio_get_ssl(h)), self->dialHost
                    ))
                    return self->closeIo();
                self->opened = true;
                self->onOpen();
            });
            hio_connect(io);
        }

        void bindIo() {
            hio_set_context(io, this);
            hio_set_max_write_bufsize(io, 64u * 1024 * 1024);
            hio_setcb_read(io, [](hio_t* h, void* data, int n) {
                auto* self = static_cast<Stream*>(hio_context(h));
                if (!self || n <= 0)
                    return;
                auto keep = self->shared_from_this();
                self->onBytes(
                    static_cast<const char*>(data), static_cast<std::size_t>(n)
                );
            });
            hio_setcb_write(io, [](hio_t* h, const void*, int) {
                auto* self = static_cast<Stream*>(hio_context(h));
                if (self && self->buffer)
                    self->buffer->buffered = hio_write_bufsize(h);
            });
            hio_setcb_close(io, [](hio_t* h) {
                auto* self = static_cast<Stream*>(hio_context(h));
                if (!self)
                    return;
                auto keep = self->shared_from_this();
                int code = hio_error(h);
                hio_set_context(h, nullptr);
                self->io = nullptr;
                if (!self->opened && self->nextAddress < self->addresses.size())
                    return self->tryNext();

                std::string error;
                if (!self->opened)
                    error = std::format(
                        "cannot connect to '{}'{}",
                        self->dialHost,
                        self->dialTls ? " (connection or TLS handshake failed)"
                                      : ""
                    );
                else if (code != 0)
                    error = std::format("connection error {}", code);
                self->onClosed(std::move(error));
            });
        }
    };

    class TcpConnection : public Stream {
       public:
        using Stream::Stream;

        void open(const std::string& host, int port, bool tls, Millis timeout) {
            setTimer(timeout);
            dial(host, port, tls);
        }

        void start() override { startReading(); }

        void write(std::string bytes) override { writeRaw(bytes); }

        void close(int, std::string) override {
            bool wasOpen = opened;
            detachIo();
            if (wasOpen)
                emit(event::Closed{});
            remove();
        }

       protected:
        void onOpen() override {
            clearTimer();
            auto [host, port] = describe(hio_peeraddr(io));
            emit(event::Connected{host, port});
        }

        void onBytes(const char* data, std::size_t size) override {
            delivered(size);
            emit(event::Data{std::string(data, size)});
        }

        void onClosed(std::string error) override {
            if (opened)
                emit(event::Closed{0, {}, std::move(error)});
            else
                emit(event::Failed{std::move(error)});
            remove();
        }

        void onTimer() override {
            detachIo();
            emit(event::Failed{"timed out"});
            remove();
        }
    };

    struct ParsedMessage {
        std::string url;
        Headers headers;
        std::string body;
        int status = 0;
        std::string method;
        bool complete = false;
        bool tooLarge = false;
    };

    // http_parser 래퍼. 헤더 이름은 소문자, 중복은 ", "로 이음
    class MessageParser {
       public:
        ParsedMessage message;
        std::size_t maxBody = 0;
        bool headRequest = false;

        explicit MessageParser(http_parser_type type)
            : type(type) {
            http_parser_init(&parser, type);
            parser.data = this;
        }

        // 반환: 소비한 바이트. 실패면 nullopt
        std::optional<std::size_t> feed(const char* data, std::size_t size) {
            std::size_t n = http_parser_execute(&parser, &settings(), data, size);
            auto err = HTTP_PARSER_ERRNO(&parser);
            if (err != HPE_OK && err != HPE_PAUSED)
                return std::nullopt;
            return n;
        }

        bool upgraded() const { return parser.upgrade != 0; }

       private:
        http_parser parser{};
        http_parser_type type;
        std::string field, value;
        bool inValue = false;
        std::size_t headerBytes = 0;

        static MessageParser& of(http_parser* p) {
            return *static_cast<MessageParser*>(p->data);
        }

        void flushHeader() {
            if (field.empty())
                return;
            std::string name = lower(std::move(field));
            auto it = std::ranges::find(
                message.headers, name, &std::pair<std::string, std::string>::first
            );
            if (it == message.headers.end())
                message.headers.emplace_back(std::move(name), std::move(value));
            else
                it->second += ", " + value;
            field.clear();
            value.clear();
            inValue = false;
        }

        static const http_parser_settings& settings() {
            static const http_parser_settings s = [] {
                http_parser_settings s{};
                s.on_message_begin = [](http_parser* p) {
                    auto& self = of(p);
                    self.message = {};
                    self.headerBytes = 0;
                    return 0;
                };
                s.on_url = [](http_parser* p, const char* at, std::size_t n) {
                    auto& self = of(p);
                    self.headerBytes += n;
                    if (self.headerBytes > kMaxHeaderBytes)
                        return -1;
                    self.message.url.append(at, n);
                    return 0;
                };
                s.on_header_field =
                    [](http_parser* p, const char* at, std::size_t n) {
                        auto& self = of(p);
                        if (self.inValue)
                            self.flushHeader();
                        self.headerBytes += n;
                        if (self.headerBytes > kMaxHeaderBytes)
                            return -1;
                        self.field.append(at, n);
                        return 0;
                    };
                s.on_header_value =
                    [](http_parser* p, const char* at, std::size_t n) {
                        auto& self = of(p);
                        self.inValue = true;
                        self.headerBytes += n;
                        if (self.headerBytes > kMaxHeaderBytes)
                            return -1;
                        self.value.append(at, n);
                        return 0;
                    };
                s.on_headers_complete = [](http_parser* p) {
                    auto& self = of(p);
                    self.flushHeader();
                    if (self.type == HTTP_REQUEST)
                        self.message.method = http_method_str(
                            static_cast<enum http_method>(p->method)
                        );
                    else
                        self.message.status = p->status_code;
                    return self.headRequest && p->status_code >= 200 ? 1 : 0;
                };
                s.on_body = [](http_parser* p, const char* at, std::size_t n) {
                    auto& self = of(p);
                    if (self.message.body.size() + n > self.maxBody) {
                        self.message.tooLarge = true;
                        return -1;
                    }
                    self.message.body.append(at, n);
                    return 0;
                };
                s.on_message_complete = [](http_parser* p) {
                    auto& self = of(p);
                    bool interim = self.type == HTTP_RESPONSE &&
                                   p->status_code >= 100 &&
                                   p->status_code < 200 && p->status_code != 101;
                    if (interim)
                        return 0;
                    self.message.complete = true;
                    http_parser_pause(p, 1);
                    return 0;
                };
                return s;
            }();
            return s;
        }
    };

    std::string headerLines(const Headers& headers) {
        std::string out;
        for (const auto& [k, v] : headers)
            out += k + ": " + v + "\r\n";
        return out;
    }

    class FetchOperation : public Stream {
       public:
        using Stream::Stream;

        void open(FetchSpec s) {
            spec = std::move(s);
            setTimer(spec.timeout);
            auto parsed = parseUrl(spec.url, {"http", "https"});
            if (!parsed)
                return fail(parsed.error());
            url = std::move(*parsed);
            begin();
        }

        void close(int, std::string) override {
            detachIo();
            remove();
        }

       protected:
        void onOpen() override {
            Headers headers = spec.headers;
            if (!findHeader(headers, "host"))
                headers.emplace_back("Host", url.authority());
            if (!findHeader(headers, "user-agent"))
                headers.emplace_back("User-Agent", "vkLuauRunner");
            if (!spec.body.empty() || spec.method == "POST" ||
                spec.method == "PUT" || spec.method == "PATCH")
                headers.emplace_back(
                    "Content-Length", std::to_string(spec.body.size())
                );
            headers.emplace_back("Connection", "close");

            writeRaw(
                spec.method + " " + url.target + " HTTP/1.1\r\n" +
                headerLines(headers) + "\r\n" + spec.body
            );
            startReading();
        }

        void onBytes(const char* data, std::size_t size) override {
            if (!parser->feed(data, size))
                return fail(
                    parser->message.tooLarge ? "response body exceeds MaxBytes"
                                             : "malformed HTTP response"
                );
            if (parser->message.complete)
                finish();
        }

        void onClosed(std::string error) override {
            if (!opened || !error.empty())
                return fail(std::move(error));
            // 길이 없는 응답은 연결 종료가 본문 끝
            parser->feed(nullptr, 0);
            if (parser->message.complete)
                return finish();
            fail("connection closed before the response was complete");
        }

        void onTimer() override { fail("timed out"); }

       private:
        FetchSpec spec;
        Url url;
        std::unique_ptr<MessageParser> parser;
        int redirects = 0;

        void begin() {
            parser = std::make_unique<MessageParser>(HTTP_RESPONSE);
            parser->maxBody = spec.maxBytes;
            parser->headRequest = spec.method == "HEAD";
            dial(url.host, url.port, url.tls());
        }

        void fail(std::string error) {
            detachIo();
            emit(event::Failed{std::move(error)});
            remove();
        }

        void finish() {
            detachIo();
            ParsedMessage& m = parser->message;
            const std::string* location = findHeader(m.headers, "location");
            int s = m.status;
            bool redirect = location && spec.maxRedirects > 0 &&
                            (s == 301 || s == 302 || s == 303 || s == 307 ||
                             s == 308);
            if (!redirect) {
                emit(event::Fetched{
                    {s, std::move(m.headers), std::move(m.body), url.str()}
                });
                return remove();
            }

            if (++redirects > spec.maxRedirects)
                return fail("too many redirects");
            auto next = resolveLocation(url, *location);
            if (!next)
                return fail(next.error());

            bool toGet = (s == 303 && spec.method != "HEAD") ||
                         ((s == 301 || s == 302) && spec.method == "POST");
            if (toGet) {
                spec.method = "GET";
                spec.body.clear();
                std::erase_if(spec.headers, [](const auto& h) {
                    return lower(h.first).starts_with("content-");
                });
            }
            if (!next->sameOrigin(url))
                std::erase_if(spec.headers, [](const auto& h) {
                    std::string k = lower(h.first);
                    return k == "authorization" || k == "cookie" ||
                           k == "proxy-authorization" || k == "host";
                });
            url = std::move(*next);
            begin();
        }
    };

    std::string websocketAccept(const std::string& key) {
        std::string input = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
        unsigned char digest[SHA_DIGEST_LENGTH];
        SHA1(
            reinterpret_cast<const unsigned char*>(input.data()),
            input.size(),
            digest
        );
        unsigned char out[4 * ((SHA_DIGEST_LENGTH + 2) / 3) + 1];
        EVP_EncodeBlock(out, digest, SHA_DIGEST_LENGTH);
        return reinterpret_cast<const char*>(out);
    }

    class WebSocket : public Stream {
       public:
        using Stream::Stream;

        void open(const std::string& text, Headers extra, Millis timeout) {
            client = true;
            setTimer(timeout);
            auto parsed = parseUrl(text, {"ws", "wss"});
            if (!parsed)
                return fail(parsed.error());
            url = std::move(*parsed);
            headers = std::move(extra);
            parser = std::make_unique<MessageParser>(HTTP_RESPONSE);
            dial(url.host, url.port, url.tls());
        }

        void accept(hio_t* upgraded, const std::string& key, std::string rest) {
            adopt(upgraded);
            established = true;
            input = std::move(rest);
            writeRaw(
                "HTTP/1.1 101 Switching Protocols\r\n"
                "Upgrade: websocket\r\nConnection: Upgrade\r\n"
                "Sec-WebSocket-Accept: " +
                websocketAccept(key) + "\r\n\r\n"
            );
        }

        void start() override {
            startReading();
            process();
        }

        void send(std::string bytes, bool binary) override {
            if (established && !closeSent)
                frame(binary ? 0x2 : 0x1, bytes);
        }

        void close(int code, std::string reason) override {
            if (!established) {
                detachIo();
                return remove();
            }
            if (closeSent)
                return;
            sendClose(code, reason);
            closeCode = code;
            closeReason = std::move(reason);
            startReading();
            setTimer(Millis(kWsCloseTimeoutMs));
            process();
        }

       protected:
        void onOpen() override {
            unsigned char nonce[16];
            RAND_bytes(nonce, sizeof(nonce));
            unsigned char encoded[25];
            EVP_EncodeBlock(encoded, nonce, sizeof(nonce));
            key = reinterpret_cast<const char*>(encoded);

            Headers h = headers;
            if (!findHeader(h, "host"))
                h.emplace_back("Host", url.authority());
            h.emplace_back("Upgrade", "websocket");
            h.emplace_back("Connection", "Upgrade");
            h.emplace_back("Sec-WebSocket-Key", key);
            h.emplace_back("Sec-WebSocket-Version", "13");
            writeRaw(
                "GET " + url.target + " HTTP/1.1\r\n" + headerLines(h) + "\r\n"
            );
            startReading();
        }

        void onBytes(const char* data, std::size_t size) override {
            if (established) {
                input.append(data, size);
                // SSL은 읽기를 멈춘 뒤에도 콜백이 올 수 있음
                if (isReading())
                    process();
                return;
            }

            auto used = parser->feed(data, size);
            if (!used)
                return fail("malformed handshake response");
            if (!parser->message.complete && !parser->upgraded())
                return;

            const ParsedMessage& m = parser->message;
            if (m.status != 101)
                return fail(
                    std::format("server refused the upgrade (status {})", m.status)
                );
            const std::string* accept =
                findHeader(m.headers, "sec-websocket-accept");
            if (!hasToken(findHeader(m.headers, "upgrade"), "websocket") ||
                !accept || *accept != websocketAccept(key))
                return fail("invalid handshake response");

            clearTimer();
            established = true;
            input.assign(data + *used, size - *used);
            stopReading();
            auto [host, port] = describe(hio_peeraddr(io));
            emit(event::Connected{host, port});
        }

        void onClosed(std::string error) override {
            if (!established) {
                emit(event::Failed{
                    error.empty() ? "connection closed during handshake"
                                  : std::move(error)
                });
                return remove();
            }
            if (closeCode == 0) {
                closeCode = 1006;
                if (error.empty())
                    error = "connection closed without a close frame";
            } else {
                error.clear();
            }
            emit(event::Closed{closeCode, closeReason, std::move(error)});
            remove();
        }

        void onTimer() override {
            if (!established)
                return fail("timed out");
            finish();
        }

       private:
        bool client = false;
        bool established = false;
        bool closeSent = false;
        Url url;
        Headers headers;
        std::string key;
        std::unique_ptr<MessageParser> parser;
        std::string input;
        std::string message;
        int messageOpcode = 0;
        int closeCode = 0;
        std::string closeReason;

        void fail(std::string error) {
            detachIo();
            emit(event::Failed{std::move(error)});
            remove();
        }

        void finish() {
            detachIo();
            emit(event::Closed{closeCode ? closeCode : 1006, closeReason, {}});
            remove();
        }

        void frame(int opcode, std::string_view payload) {
            std::string out;
            out.reserve(payload.size() + 14);
            out += static_cast<char>(0x80 | opcode);
            char maskBit = client ? '\x80' : '\0';
            std::uint64_t n = payload.size();
            if (n < 126) {
                out += static_cast<char>(maskBit | static_cast<char>(n));
            } else if (n <= 0xffff) {
                out += static_cast<char>(maskBit | 126);
                out += static_cast<char>(n >> 8);
                out += static_cast<char>(n);
            } else {
                out += static_cast<char>(maskBit | 127);
                for (int shift = 56; shift >= 0; shift -= 8)
                    out += static_cast<char>(n >> shift);
            }
            if (client) {
                unsigned char mask[4];
                RAND_bytes(mask, sizeof(mask));
                out.append(reinterpret_cast<char*>(mask), 4);
                std::size_t at = out.size();
                out += payload;
                for (std::size_t i = 0; i < payload.size(); ++i)
                    out[at + i] = static_cast<char>(out[at + i] ^ mask[i & 3]);
            } else {
                out += payload;
            }
            writeRaw(out);
        }

        void sendClose(int code, std::string_view reason) {
            closeSent = true;
            std::string payload;
            payload += static_cast<char>(code >> 8);
            payload += static_cast<char>(code);
            payload += reason.substr(0, 123);
            frame(0x8, payload);
        }

        bool abortWith(int code, std::string reason) {
            if (!closeSent)
                sendClose(code, reason);
            closeCode = code;
            closeReason = std::move(reason);
            finish();
            return false;
        }

        void process() {
            std::size_t offset = 0;
            while (io && step(offset)) {
            }
            if (io)
                input.erase(0, offset);
        }

        // false: 바이트 부족이거나 연결 종료
        bool step(std::size_t& offset) {
            std::string_view in = std::string_view(input).substr(offset);
            if (in.size() < 2)
                return false;
            auto b0 = static_cast<unsigned char>(in[0]);
            auto b1 = static_cast<unsigned char>(in[1]);
            bool fin = b0 & 0x80;
            int opcode = b0 & 0x0f;
            bool masked = b1 & 0x80;
            std::uint64_t length = b1 & 0x7f;
            std::size_t header = 2;

            if ((b0 & 0x70) || masked == client)
                return abortWith(1002, "protocol error");
            if (length == 126) {
                if (in.size() < 4)
                    return false;
                length = (std::uint64_t(static_cast<unsigned char>(in[2])) << 8) |
                         static_cast<unsigned char>(in[3]);
                header = 4;
            } else if (length == 127) {
                if (in.size() < 10)
                    return false;
                length = 0;
                for (int i = 2; i < 10; ++i)
                    length = (length << 8) | static_cast<unsigned char>(in[i]);
                header = 10;
            }

            bool control = opcode >= 0x8;
            if (control && (!fin || length > 125))
                return abortWith(1002, "protocol error");
            if (!control && length > kMaxMessage - message.size())
                return abortWith(1009, "message too big");

            std::size_t maskAt = header;
            if (masked)
                header += 4;
            if (in.size() < header || in.size() - header < length)
                return false;

            std::string payload(in.substr(header, length));
            if (masked)
                for (std::size_t i = 0; i < payload.size(); ++i)
                    payload[i] =
                        static_cast<char>(payload[i] ^ in[maskAt + (i & 3)]);
            offset += header + length;

            switch (opcode) {
                case 0x0:
                    if (messageOpcode == 0)
                        return abortWith(1002, "protocol error");
                    break;
                case 0x1:
                case 0x2:
                    if (messageOpcode != 0)
                        return abortWith(1002, "protocol error");
                    messageOpcode = opcode;
                    break;
                case 0x8: {
                    if (payload.size() >= 2) {
                        closeCode = (static_cast<unsigned char>(payload[0]) << 8) |
                                    static_cast<unsigned char>(payload[1]);
                        closeReason = payload.substr(2);
                    } else {
                        closeCode = 1005;
                    }
                    if (!closeSent)
                        sendClose(closeCode == 1005 ? 1000 : closeCode, {});
                    finish();
                    return false;
                }
                case 0x9:
                    if (!closeSent)
                        frame(0xA, payload);
                    return true;
                case 0xA:
                    return true;
                default:
                    return abortWith(1002, "protocol error");
            }

            message += payload;
            if (fin) {
                delivered(message.size());
                emit(event::Message{
                    std::exchange(message, {}), messageOpcode == 0x2
                });
                messageOpcode = 0;
            }
            return true;
        }
    };

    class HttpServer;

    // 요청 하나를 받아 응답하거나 WebSocket으로 넘기는 연결
    class ServerConnection : public Stream {
       public:
        using Stream::Stream;
        ~ServerConnection() override {
            if (budget)
                *budget -= received;
        }

        Id server = 0;
        bool allowWebSocket = false;
        bool loopbackOnly = false;
        std::shared_ptr<std::size_t> budget;

        void begin(hio_t* accepted) {
            adopt(accepted);
            parser.maxBody = kMaxRequestBody;
            setTimer(Millis(kRequestTimeoutMs));
            startReading();
        }

        void reply(Reply r) override {
            std::string out = std::format("HTTP/1.1 {} \r\n", r.status);
            std::erase_if(r.headers, [](const auto& h) {
                std::string k = lower(h.first);
                return k == "content-length" || k == "connection" ||
                       k == "transfer-encoding";
            });
            out += headerLines(r.headers);
            bool bodyless = r.status == 204 || r.status == 304;
            if (!bodyless)
                out += std::format("Content-Length: {}\r\n", r.body.size());
            out += "Connection: close\r\n\r\n";
            if (!bodyless && !head)
                out += r.body;
            writeRaw(out);
            detachIo();
            remove();
        }

        void close(int, std::string) override {
            detachIo();
            remove();
        }

       protected:
        void onBytes(const char* data, std::size_t size) override {
            if (dispatched)
                return;
            received += size;
            *budget += size;
            if (*budget > kMaxServerBuffered)
                return reject(503);
            auto used = parser.feed(data, size);
            if (!used)
                return reject(parser.message.tooLarge ? 413 : 400);
            if (!parser.message.complete && !parser.upgraded())
                return;

            dispatched = true;
            ParsedMessage& m = parser.message;
            head = m.method == "HEAD";
            Request request;
            request.method = std::move(m.method);
            std::size_t q = m.url.find('?');
            request.path = m.url.substr(0, q);
            if (q != std::string::npos)
                request.query = m.url.substr(q + 1);
            request.headers = std::move(m.headers);
            request.body = std::move(m.body);
            request.remoteHost = describe(hio_peeraddr(io)).first;
            if (loopbackOnly && !hasLoopbackHost(request))
                return reject(403);

            bool wantsWebSocket =
                parser.upgraded() && request.method == "GET" &&
                hasToken(findHeader(request.headers, "upgrade"), "websocket");
            if (wantsWebSocket && allowWebSocket)
                return upgrade(
                    std::move(request), std::string(data + *used, size - *used)
                );

            stopReading();
            setTimer(Millis(kReplyTimeoutMs));
            owner->emit(server, event::Incoming{id, std::move(request)});
        }

        void onClosed(std::string) override { remove(); }

        void onTimer() override { reject(dispatched ? 503 : 408); }

       private:
        MessageParser parser{HTTP_REQUEST};
        bool dispatched = false;
        bool head = false;
        std::size_t received = 0;

        // DNS rebinding 방지
        static bool hasLoopbackHost(const Request& request) {
            const std::string* header = findHeader(request.headers, "host");
            if (!header)
                return true;
            std::string name = lower(*header);
            if (name.starts_with('['))
                name.resize(std::min(name.find(']'), name.size() - 1) + 1);
            else
                name.resize(std::min(name.find(':'), name.size()));
            return name == "127.0.0.1" || name == "localhost" ||
                   name == "[::1]";
        }

        void reject(int status) {
            dispatched = true;
            reply(Reply{status, {}, {}});
        }

        static bool sameOriginAsHost(const Request& request) {
            const std::string* origin = findHeader(request.headers, "origin");
            if (!origin)
                return true;
            const std::string* host = findHeader(request.headers, "host");
            std::size_t sep = origin->find("://");
            return host && sep != std::string::npos &&
                   lower(origin->substr(sep + 3)) == lower(*host);
        }

        void upgrade(Request request, std::string rest) {
            // 브라우저의 다른 사이트가 로컬 서버에 붙는 것 방지
            if (!sameOriginAsHost(request))
                return reject(403);
            const std::string* key =
                findHeader(request.headers, "sec-websocket-key");
            const std::string* version =
                findHeader(request.headers, "sec-websocket-version");
            if (!key || !version || *version != "13")
                return reject(400);

            Id wsId = nextId++;
            auto ws = std::make_shared<WebSocket>(wsId, owner, loop);
            ws->attachBuffer(owner->open(wsId));
            loop.objects.emplace(wsId, ws);
            stopReading();
            ws->accept(releaseIo(), *key, std::move(rest));
            owner->emit(
                server, event::WebSocketAccepted{wsId, std::move(request)}
            );
            remove();
        }
    };

    class Listener : public Object {
       public:
        using Object::Object;
        ~Listener() override { detach(); }

        bool http = false;
        bool allowWebSocket = false;
        bool loopbackOnly = false;

        void begin(int fd) {
            io = haccept(loop.raw(), fd, [](hio_t* accepted) {
                auto* self = static_cast<Listener*>(hevent_userdata(accepted));
                if (self)
                    self->onAccept(accepted);
                else
                    hio_close(accepted);
            });
            if (io)
                hevent_set_userdata(io, this);
        }

        void close(int, std::string) override {
            detach();
            std::vector<std::shared_ptr<Object>> pending;
            for (auto& [_, object] : loop.objects)
                if (auto* c = dynamic_cast<ServerConnection*>(object.get());
                    c && c->server == id)
                    pending.push_back(object);
            for (auto& c : pending)
                c->close(0, {});
            emit(event::Closed{});
            remove();
        }

       private:
        hio_t* io = nullptr;
        std::shared_ptr<std::size_t> budget = std::make_shared<std::size_t>(0);

        std::size_t pendingRequests() const {
            return std::ranges::count_if(loop.objects, [&](const auto& entry) {
                auto* c = dynamic_cast<ServerConnection*>(entry.second.get());
                return c && c->server == id;
            });
        }

        void detach() {
            if (!io)
                return;
            hevent_set_userdata(io, nullptr);
            hio_close(std::exchange(io, nullptr));
        }

        void onAccept(hio_t* accepted) {
            Id childId = nextId++;
            if (http) {
                if (pendingRequests() >= kMaxServerConnections) {
                    hio_close(accepted);
                    return;
                }
                auto c = std::make_shared<ServerConnection>(childId, owner, loop);
                c->budget = budget;
                c->loopbackOnly = loopbackOnly;
                c->server = id;
                c->allowWebSocket = allowWebSocket;
                loop.objects.emplace(childId, c);
                return c->begin(accepted);
            }
            auto c = std::make_shared<TcpConnection>(childId, owner, loop);
            c->attachBuffer(owner->open(childId));
            loop.objects.emplace(childId, c);
            c->adopt(accepted);
            auto [host, port] = describe(hio_peeraddr(accepted));
            emit(event::Accepted{childId, host, port});
        }
    };

    class UdpSocket : public Object {
       public:
        using Object::Object;
        ~UdpSocket() override { detach(); }

        std::shared_ptr<Owner::SendBuffer> buffer;

        void begin(int fd, int socketFamily) {
            family = socketFamily;
            io = hio_get(loop.raw(), fd);
            hio_set_type(io, HIO_TYPE_UDP);
            // loop 공용 버퍼는 8KB라 큰 datagram이 잘림
            hio_set_readbuf(io, readBuffer.data(), readBuffer.size());
            hio_set_context(io, this);
            hio_setcb_read(io, [](hio_t* h, void* data, int n) {
                auto* self = static_cast<UdpSocket*>(hio_context(h));
                if (!self || n < 0)
                    return;
                auto size = static_cast<std::size_t>(n);
                if (self->unconsumed + size > kMaxUnconsumed)
                    return;
                self->unconsumed += size;
                auto [host, port] = describe(hio_peeraddr(h));
                self->emit(event::Datagram{
                    std::string(static_cast<const char*>(data), size), host, port
                });
            });
            hio_setcb_close(io, [](hio_t* h) {
                auto* self = static_cast<UdpSocket*>(hio_context(h));
                if (!self)
                    return;
                auto keep = self->shared_from_this();
                int code = hio_error(h);
                self->io = nullptr;
                self->emit(event::Closed{
                    0, {}, code ? std::format("socket error {}", code) : ""
                });
                self->remove();
            });
        }

        void start() override {
            if (io)
                hio_read(io);
        }

        void consumed(std::size_t n) override {
            unconsumed -= std::min(n, unconsumed);
        }

        void sendTo(std::string bytes, std::string host, int port) override {
            if (isIpLiteral(host)) {
                auto resolved = lookup(host, port, family, SOCK_DGRAM);
                if (resolved)
                    transmit(bytes, resolved->front());
                return;
            }
            if (lookups->fetch_add(1) >= kMaxUdpLookups) {
                lookups->fetch_sub(1);
                return;
            }
            std::thread([weak = weak_from_this(),
                         lookups = lookups,
                         loopRef = loop.weak_from_this(),
                         bytes = std::move(bytes),
                         host = std::move(host),
                         port,
                         family = family]() mutable {
                auto resolved = lookup(host, port, family, SOCK_DGRAM);
                lookups->fetch_sub(1);
                auto l = loopRef.lock();
                if (!l || !resolved)
                    return;
                l->post([weak,
                         bytes = std::move(bytes),
                         address = resolved->front()]() mutable {
                    if (auto self = weak.lock())
                        static_cast<UdpSocket&>(*self).transmit(bytes, address);
                });
            }).detach();
        }

        void close(int, std::string) override {
            detach();
            emit(event::Closed{});
            remove();
        }

       private:
        hio_t* io = nullptr;
        int family = AF_INET;
        std::size_t unconsumed = 0;
        std::vector<char> readBuffer = std::vector<char>(kMaxDatagram);
        std::shared_ptr<std::atomic<int>> lookups =
            std::make_shared<std::atomic<int>>(0);

        void detach() {
            if (!io)
                return;
            // 닫기가 지연돼도 readBuffer로 읽지 않게
            hio_read_stop(io);
            hio_set_context(io, nullptr);
            hio_close(std::exchange(io, nullptr));
        }

        void transmit(const std::string& bytes, Address& address) {
            if (io)
                hio_sendto(io, bytes.data(), bytes.size(), &address.addr.sa);
        }
    };

    template <class Fn>
    auto runOn(Loop& loop, Fn fn) {
        using Result = decltype(fn());
        std::promise<Result> promise;
        auto future = promise.get_future();
        loop.post([&promise, fn = std::move(fn)]() mutable {
            try {
                if constexpr (std::is_void_v<Result>) {
                    fn();
                    promise.set_value();
                } else {
                    promise.set_value(fn());
                }
            } catch (...) {
                promise.set_exception(std::current_exception());
            }
        });
        return future.get();
    }
}

struct net::Session::Impl {
    std::shared_ptr<Loop> loop = Loop::acquire();
    std::shared_ptr<Owner> owner = std::make_shared<Owner>();

    template <class T>
    std::shared_ptr<T> make(Id id) {
        return std::make_shared<T>(id, owner, *loop);
    }

    // open 중 예외면 Failed 없이 id가 끝나지 않음
    template <class T, class Fn>
    void open(std::shared_ptr<T> object, Fn fn) {
        loop->post([l = loop.get(),
                    object = std::move(object),
                    fn = std::move(fn)]() mutable {
            l->objects.emplace(object->id, object);
            try {
                fn(*object);
            } catch (const std::exception& e) {
                object->close(1006, {});
                object->owner->emit(object->id, event::Failed{e.what()});
            }
        });
    }

    template <class Fn>
    void with(Id id, Fn fn) {
        loop->post([l = loop.get(), id, fn = std::move(fn)]() mutable {
            auto it = l->objects.find(id);
            if (it == l->objects.end())
                return;
            std::shared_ptr<Object> keep = it->second;
            fn(*keep);
        });
    }

    template <class Fn>
    bool enqueue(Id id, std::size_t size, Fn fn) {
        auto buffer = owner->find(id);
        if (!buffer || buffer->queued + buffer->buffered > kMaxSendBuffer)
            return false;
        buffer->queued += size;
        with(id, [buffer, size, fn = std::move(fn)](Object& o) mutable {
            fn(o);
            buffer->queued -= size;
        });
        return true;
    }
};

bool net::available() {
    return true;
}

void net::addTrustedCa(std::string pem) {
    std::scoped_lock lock(extraCaMutex);
    extraCa += pem;
}

net::Session::Session(Sink sink)
    : impl(std::make_shared<Impl>()) {
    impl->owner->sink = std::move(sink);
}

net::Session::~Session() {
    {
        std::scoped_lock lock(impl->owner->sinkMutex);
        impl->owner->dead = true;
        impl->owner->sink = nullptr;
    }
    // 반환 시점에 listen 포트까지 닫혀 있어야 함
    runOn(*impl->loop, [l = impl->loop.get(), owner = impl->owner] {
        std::vector<std::shared_ptr<Object>> mine;
        for (auto& [_, object] : l->objects)
            if (object->owner == owner)
                mine.push_back(object);
        for (auto& object : mine)
            object->close(1001, {});
        std::erase_if(l->objects, [&](const auto& entry) {
            return entry.second->owner == owner;
        });
    });
}

net::Id net::Session::fetch(FetchSpec spec) {
    Id id = nextId++;
    impl->open(
        impl->make<FetchOperation>(id),
        [spec = std::move(spec)](FetchOperation& op) mutable {
            op.open(std::move(spec));
        }
    );
    return id;
}

net::Id net::Session::webSocket(std::string url, Headers headers, Millis timeout) {
    Id id = nextId++;
    auto ws = impl->make<WebSocket>(id);
    ws->attachBuffer(impl->owner->open(id));
    impl->open(
        std::move(ws),
        [url = std::move(url), headers = std::move(headers), timeout](
            WebSocket& ws
        ) mutable { ws.open(url, std::move(headers), timeout); }
    );
    return id;
}

net::Id
net::Session::connect(std::string host, int port, bool tls, Millis timeout) {
    Id id = nextId++;
    auto c = impl->make<TcpConnection>(id);
    c->attachBuffer(impl->owner->open(id));
    impl->open(
        std::move(c),
        [host = std::move(host), port, tls, timeout](TcpConnection& c) {
            c.open(host, port, tls, timeout);
        }
    );
    return id;
}

namespace {
    std::expected<int, std::string>
    bindSocket(const std::string& ip, int port, int type) {
        if (!isIpLiteral(ip))
            return std::unexpected(
                std::format("Host must be an IP address, got '{}'", ip)
            );
        int fd = type == SOCK_STREAM ? Listen(port, ip.c_str())
                                     : Bind(port, ip.c_str(), type);
        if (fd < 0)
            return std::unexpected(
                std::format("cannot bind to {}:{}", ip, port)
            );
        return fd;
    }

    template <class T, class Fn>
    std::expected<Bound, std::string> bindObject(
        Loop& loop,
        std::shared_ptr<T> object,
        const std::string& ip,
        int port,
        int type,
        Fn begin
    ) {
        auto fd = bindSocket(ip, port, type);
        if (!fd)
            return std::unexpected(fd.error());
        Bound bound{object->id, boundPort(*fd)};
        runOn(loop, [&] {
            loop.objects.emplace(object->id, object);
            begin(*object, *fd);
        });
        return bound;
    }
}

std::expected<net::Bound, std::string>
net::Session::listen(const std::string& ip, int port) {
    return bindObject(
        *impl->loop,
        impl->make<Listener>(nextId++),
        ip,
        port,
        SOCK_STREAM,
        [](Listener& l, int fd) { l.begin(fd); }
    );
}

std::expected<net::Bound, std::string>
net::Session::serve(const std::string& ip, int port, bool webSocket) {
    return bindObject(
        *impl->loop,
        impl->make<Listener>(nextId++),
        ip,
        port,
        SOCK_STREAM,
        [webSocket, loopback = ip == "::1" || ip.starts_with("127.")](
            Listener& l, int fd
        ) {
            l.loopbackOnly = loopback;
            l.http = true;
            l.allowWebSocket = webSocket;
            l.begin(fd);
        }
    );
}

std::expected<net::Bound, std::string>
net::Session::udp(const std::string& ip, int port) {
    Id id = nextId++;
    auto socket = impl->make<UdpSocket>(id);
    socket->buffer = impl->owner->open(id);
    int family = ip.contains(':') ? AF_INET6 : AF_INET;
    auto bound = bindObject(
        *impl->loop,
        std::move(socket),
        ip,
        port,
        SOCK_DGRAM,
        [family](UdpSocket& s, int fd) { s.begin(fd, family); }
    );
    if (!bound)
        impl->owner->drop(id);
    return bound;
}

void net::Session::start(Id id) {
    impl->with(id, [](Object& o) { o.start(); });
}

bool net::Session::write(Id id, std::string bytes) {
    std::size_t size = bytes.size();
    return impl->enqueue(id, size, [bytes = std::move(bytes)](Object& o) mutable {
        o.write(std::move(bytes));
    });
}

bool net::Session::send(Id id, std::string bytes, bool binary) {
    std::size_t size = bytes.size();
    return impl->enqueue(
        id,
        size,
        [bytes = std::move(bytes), binary](Object& o) mutable {
            o.send(std::move(bytes), binary);
        }
    );
}

bool net::Session::sendTo(Id id, std::string bytes, std::string host, int port) {
    std::size_t size = bytes.size();
    return impl->enqueue(
        id,
        size,
        [bytes = std::move(bytes), host = std::move(host), port](
            Object& o
        ) mutable { o.sendTo(std::move(bytes), std::move(host), port); }
    );
}

void net::Session::consumed(Id id, std::size_t bytes) {
    impl->with(id, [bytes](Object& o) { o.consumed(bytes); });
}

void net::Session::reply(Id id, Reply reply) {
    impl->with(id, [reply = std::move(reply)](Object& o) mutable {
        o.reply(std::move(reply));
    });
}

void net::Session::close(Id id, int code, std::string reason) {
    impl->with(id, [code, reason = std::move(reason)](Object& o) mutable {
        o.close(code, std::move(reason));
    });
}

#endif
