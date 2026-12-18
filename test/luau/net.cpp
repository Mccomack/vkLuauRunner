#include <gtest/gtest.h>
#include <lua.h>
// TlsServer가 POSIX 소켓을 직접 씀
#if defined(VK_HAS_LIBHV) && !defined(_WIN32)
#define VK_NET_TLS_TESTS
#endif
#ifdef VK_NET_TLS_TESTS
#include <arpa/inet.h>
#include <netinet/in.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
import std;
import luau;
import net;

using namespace std::chrono_literals;
using luau::Capability;

namespace {
    std::string strip(const std::string& s) {
        static const std::regex prefix(R"(\d{4}-\d\d-\d\dT[\d:.]+Z \[[^\]]*\]: )");
        std::string out = std::regex_replace(s, prefix, "");
        std::ranges::replace(out, '\t', ' ');
        return out;
    }

    struct Fixture {
        std::unique_ptr<luau::State> main;

        explicit Fixture(Capability caps = luau::kAllCapabilities)
            : main(std::make_unique<luau::State>(caps)) {
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::sandbox(*main);
        }

        std::string start(const std::string& src) {
            luau::Environment env(*main);
            luau::sandbox(env);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(*env, src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return strip(testing::internal::GetCapturedStdout());
        }

        std::string error(const std::string& src) {
            try {
                start(src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        // 요청과 소켓이 모두 끝나고 전달할 작업이 없을 때까지
        static std::string pump(std::chrono::milliseconds limit = 15s) {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (std::chrono::steady_clock::now() < end) {
                s.drain();
                if (luau::library::netLiveObjects() == 0 && !s.hasPending())
                    break;
                std::this_thread::sleep_for(1ms);
            }
            return strip(testing::internal::GetCapturedStdout());
        }

        std::string run(const std::string& src) {
            std::string out = start(src);
            return out + pump();
        }
    };

    class NetTest : public testing::Test {
       protected:
        void SetUp() override {
            if (!net::available())
                GTEST_SKIP() << "built without libhv";
        }

        void TearDown() override {
            EXPECT_EQ(luau::library::netLiveObjects(), 0u);
        }
    };

    bool contains(const std::string& haystack, std::string_view needle) {
        return haystack.find(needle) != std::string::npos;
    }
}

TEST_F(NetTest, OutboundNeedsNetPermission) {
    Fixture f(luau::kDefaultCapabilities | Capability::eListen);
    for (const char* call :
         {R"(Net.FetchAsync("http://127.0.0.1:1/"))",
          R"(Net.WebSocketAsync("ws://127.0.0.1:1/"))",
          R"(Net.ConnectAsync("127.0.0.1", 1))",
          R"(Net.Udp())"})
        EXPECT_TRUE(contains(f.error(call), "permission: \"net\"")) << call;
}

TEST_F(NetTest, InboundNeedsListenPermission) {
    Fixture f(luau::kDefaultCapabilities | Capability::eNet);
    for (const char* call :
         {"Net.Listen({ Port = 0 })",
          "Net.Serve({ Port = 0 }, function() end)",
          "Net.Udp({ Port = 0 })",
          "Net.Udp({ Host = '127.0.0.1' })"})
        EXPECT_TRUE(contains(f.error(call), "permission: \"listen\"")) << call;
}

TEST_F(NetTest, FetchFromServe) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server = assert(Net.Serve({ Port = 0 }, function(req)
                return {
                    Status = 201,
                    Headers = { ["x-echo"] = req.Headers["x-test"] },
                    Body = req.Method .. " " .. req.Path .. " " .. req.Query.q .. " " .. req.Body,
                }
            end))
            task.spawn(function()
                local res, err = Net.FetchAsync(
                    "http://127.0.0.1:" .. server.Port .. "/items?q=a%20b",
                    { Method = "POST", Headers = { ["X-Test"] = "yes" }, Body = "payload" }
                )
                print(err, res.Status, res.Headers["x-echo"], res.Body)
                server:Close()
            end)
        )"),
        "nil 201 yes POST /items a b payload\n"
    );
}

TEST_F(NetTest, HandlerCanYieldAndTakeBuffers) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server = assert(Net.Serve({ Port = 0 }, function(req)
                task.wait(0.05)
                return { Body = buffer.fromstring("late") }
            end))
            task.spawn(function()
                local res = assert(Net.FetchAsync("http://127.0.0.1:" .. server.Port))
                print(res.Status, res.Body)
                server:Close()
            end)
        )"),
        "200 late\n"
    );
}

TEST_F(NetTest, HandlerErrorIs500) {
    Fixture f;
    std::string out = f.run(R"(
        local server = assert(Net.Serve({ Port = 0 }, function(req)
            error("boom")
        end))
        task.spawn(function()
            local res = assert(Net.FetchAsync("http://127.0.0.1:" .. server.Port))
            print("status", res.Status)
            server:Close()
        end)
    )");
    EXPECT_TRUE(contains(out, "boom"));
    EXPECT_TRUE(contains(out, "status 500"));
}

TEST_F(NetTest, LargeBodiesAndMaxBytes) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local big = string.rep("x", 3 * 1024 * 1024)
            local server = assert(Net.Serve({ Port = 0 }, function(req)
                return { Body = big }
            end))
            task.spawn(function()
                local url = "http://127.0.0.1:" .. server.Port
                local res = assert(Net.FetchAsync(url))
                print(#res.Body == #big)
                print(Net.FetchAsync(url, { MaxBytes = 1024 }))
                server:Close()
            end)
        )"),
        "true\nnil response body exceeds MaxBytes\n"
    );
}

TEST_F(NetTest, HeadHasNoBody) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server = assert(Net.Serve({ Port = 0 }, function(req)
                return { Body = "hidden" }
            end))
            task.spawn(function()
                local res = assert(Net.FetchAsync("http://127.0.0.1:" .. server.Port, { Method = "HEAD" }))
                print(res.Status, #res.Body, res.Headers["content-length"])
                server:Close()
            end)
        )"),
        "200 0 6\n"
    );
}

TEST_F(NetTest, RedirectKeepsCredentialsOnSameOrigin) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server = assert(Net.Serve({ Port = 0 }, function(req)
                if req.Path == "/start" then
                    return { Status = 302, Headers = { location = "/end" } }
                end
                return { Body = req.Method .. " " .. tostring(req.Headers.authorization) }
            end))
            task.spawn(function()
                local res = assert(Net.FetchAsync(
                    "http://127.0.0.1:" .. server.Port .. "/start",
                    { Method = "POST", Body = "x", Headers = { Authorization = "secret" } }
                ))
                print(res.Body, res.Url:match("/end$"))
                server:Close()
            end)
        )"),
        "GET secret /end\n"
    );
}

TEST_F(NetTest, RedirectDropsCredentialsAcrossOrigins) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local other = assert(Net.Serve({ Port = 0 }, function(req)
                return { Body = tostring(req.Headers.authorization) .. " " .. tostring(req.Headers.cookie) }
            end))
            local server = assert(Net.Serve({ Port = 0 }, function(req)
                return { Status = 307, Headers = { location = "http://127.0.0.1:" .. other.Port .. "/" } }
            end))
            task.spawn(function()
                local res = assert(Net.FetchAsync(
                    "http://127.0.0.1:" .. server.Port,
                    { Headers = { Authorization = "secret", Cookie = "session=1" } }
                ))
                print(res.Body)
                server:Close()
                other:Close()
            end)
        )"),
        "nil nil\n"
    );
}

TEST_F(NetTest, RedirectLimit) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server = assert(Net.Serve({ Port = 0 }, function(req)
                return { Status = 302, Headers = { location = "/again" } }
            end))
            task.spawn(function()
                local url = "http://127.0.0.1:" .. server.Port
                print(Net.FetchAsync(url, { MaxRedirects = 2 }))
                print(assert(Net.FetchAsync(url, { MaxRedirects = 0 })).Status)
                server:Close()
            end)
        )"),
        "nil too many redirects\n302\n"
    );
}

TEST_F(NetTest, FetchFailuresAreValues) {
    Fixture f;
    std::string out = f.run(R"(
        task.spawn(function()
            print(Net.FetchAsync("ftp://example.invalid/"))
            print(Net.FetchAsync("http://127.0.0.1:1/", { Timeout = 5 }))
            print(Net.FetchAsync("http://user:pw@127.0.0.1/"))
        end)
    )");
    EXPECT_TRUE(contains(out, "unsupported scheme")) << out;
    EXPECT_TRUE(contains(out, "cannot connect to '127.0.0.1'")) << out;
    EXPECT_TRUE(contains(out, "userinfo is not supported")) << out;
}

TEST_F(NetTest, FetchTimeout) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local listener = assert(Net.Listen({ Port = 0 }))
            task.spawn(function()
                print(Net.FetchAsync("http://127.0.0.1:" .. listener.Port, { Timeout = 0.2 }))
                listener:Close()
            end)
        )"),
        "nil timed out\n"
    );
}

TEST_F(NetTest, MisuseIsAnError) {
    Fixture f;
    auto in = [&](const std::string& call) {
        return f.start("task.spawn(function() print(pcall(function() " + call +
                       " end)) end)") +
               Fixture::pump();
    };
    EXPECT_TRUE(contains(in(R"(Net.FetchAsync("http://x", { Tiemout = 1 }))"), "unknown option 'Tiemout'"));
    EXPECT_TRUE(contains(in(R"(Net.FetchAsync("http://x", { Headers = { a = "b\r\nc: d" } }))"), "must not contain CR, LF or NUL"));
    EXPECT_TRUE(contains(in(R"(Net.FetchAsync("http://x", { Headers = { ["a b"] = "c" } }))"), "invalid header name"));
    EXPECT_TRUE(contains(in(R"(Net.FetchAsync("http://x", { Method = "GET /\r\n" }))"), "invalid method"));
    EXPECT_TRUE(contains(in(R"(Net.FetchAsync("http://x", { Headers = { ["Content-Length"] = "1" } }))"), "is set by Net"));
    EXPECT_TRUE(contains(in(R"(Net.ConnectAsync("127.0.0.1", 70000))"), "port must be an integer"));
    EXPECT_TRUE(contains(in(R"(Net.Listen({}))"), "Port is required"));
    EXPECT_TRUE(contains(in(R"(Net.Serve({ Port = 0, WebSocket = 1 }, function() end))"), "WebSocket must be a function"));
}

TEST_F(NetTest, BindNeedsIpAddress) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(print(Net.Listen({ Port = 0, Host = "localhost" })))"),
        "nil Host must be an IP address, got 'localhost'\n"
    );
}

TEST_F(NetTest, TcpEcho) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local listener = assert(Net.Listen({ Port = 0 }))
            listener.Connection:Connect(function(conn)
                conn.Data:Connect(function(chunk)
                    conn:Write("echo:" .. chunk)
                end)
                conn.Closed:Connect(function(err)
                    print("server saw close", err)
                    listener:Close()
                end)
            end)
            task.spawn(function()
                local conn = assert(Net.ConnectAsync("127.0.0.1", listener.Port))
                print("connected", conn.RemoteHost, conn.RemotePort == listener.Port)
                conn.Data:Connect(function(chunk)
                    print(chunk)
                    conn:Close()
                    print("write after close", conn:Write("x"))
                end)
                conn:Write(buffer.fromstring("hi"))
            end)
        )"),
        "connected 127.0.0.1 true\necho:hi\nwrite after close false\n"
        "server saw close nil\n"
    );
}

TEST_F(NetTest, TcpDataSentBeforeAcceptHandlerRuns) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local listener = assert(Net.Listen({ Port = 0 }))
            listener.Connection:Connect(function(conn)
                local received = ""
                conn.Data:Connect(function(chunk)
                    received ..= chunk
                    if #received == 2 * 1024 * 1024 then
                        print("all received")
                        conn:Close()
                        listener:Close()
                    end
                end)
            end)
            task.spawn(function()
                local conn = assert(Net.ConnectAsync("127.0.0.1", listener.Port))
                conn:Write(string.rep("a", 2 * 1024 * 1024))
            end)
        )"),
        "all received\n"
    );
}

TEST_F(NetTest, UdpRoundTrip) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server = assert(Net.Udp({ Port = 0 }))
            local client = assert(Net.Udp())
            server.Message:Connect(function(data, host, port)
                server:Send("pong:" .. data, host, port)
            end)
            client.Message:Connect(function(data, host, port)
                print(data, port == server.Port)
                client:Close()
                server:Close()
            end)
            client:Send("ping", "127.0.0.1", server.Port)
        )"),
        "pong:ping true\n"
    );
}

TEST_F(NetTest, UdpLargeDatagramIsNotTruncated) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server = assert(Net.Udp({ Port = 0 }))
            local client = assert(Net.Udp())
            server.Message:Connect(function(data)
                print(#data)
                client:Close()
                server:Close()
            end)
            client:Send(string.rep("u", 9000), "127.0.0.1", server.Port)
        )"),
        "9000\n"
    );
}

TEST_F(NetTest, LoopbackServerRejectsForeignHost) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server = assert(Net.Serve({ Port = 0 }, function() return {} end))
            task.spawn(function()
                local url = "http://127.0.0.1:" .. server.Port
                for _, host in { "evil.example", "localhost:1234", "127.0.0.1" } do
                    local res = assert(Net.FetchAsync(url, { Headers = { Host = host } }))
                    print(host, res.Status)
                end
                server:Close()
            end)
        )"),
        "evil.example 403\nlocalhost:1234 200\n127.0.0.1 200\n"
    );
}

TEST_F(NetTest, ServeLimitsPendingConnections) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server = assert(Net.Serve({ Port = 0 }, function() return {} end))
            task.spawn(function()
                local open, dropped = {}, 0
                for i = 1, 140 do
                    local conn = assert(Net.ConnectAsync("127.0.0.1", server.Port))
                    conn.Closed:Connect(function() dropped += 1 end)
                    table.insert(open, conn)
                end
                task.wait(1)
                print(dropped)
                for _, conn in open do
                    conn:Close()
                end
                server:Close()
            end)
        )"),
        "12\n"
    );
}

TEST_F(NetTest, WebSocketTextBinaryAndClose) {
    Fixture f;
    std::string out = f.run(R"(
        local server
        server = assert(Net.Serve({
            Port = 0,
            WebSocket = function(socket, request)
                print("server open", request.Path, request.Query.room)
                socket.Message:Connect(function(data)
                    socket:Send(data)
                end)
                socket.Closed:Connect(function(code, reason)
                    print("server closed", code, reason)
                    server:Close()
                end)
            end,
        }, function() return { Status = 404 } end))
        task.spawn(function()
            local socket = assert(Net.WebSocketAsync("ws://127.0.0.1:" .. server.Port .. "/live?room=1"))
            local seen = 0
            socket.Message:Connect(function(data)
                seen += 1
                if type(data) == "string" then
                    print("text", #data)
                else
                    print("binary", buffer.len(data))
                end
                if seen == 3 then
                    socket:Close(3000, "bye")
                end
            end)
            socket.Closed:Connect(function(code, reason)
                print("client closed", code)
            end)
            socket:Send("hello")
            socket:Send(buffer.create(300))
            socket:Send(string.rep("z", 100000))
        end)
    )");
    EXPECT_TRUE(contains(out, "server open /live 1\ntext 5\nbinary 300\ntext 100000\n")) << out;
    EXPECT_TRUE(contains(out, "server closed 3000 bye")) << out;
    EXPECT_TRUE(contains(out, "client closed 3000")) << out;
}

TEST_F(NetTest, WebSocketServerSpeaksFirst) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server
            server = assert(Net.Serve({
                Port = 0,
                WebSocket = function(socket)
                    socket:Send("welcome")
                    socket.Closed:Connect(function() server:Close() end)
                end,
            }, function() return {} end))
            task.spawn(function()
                local socket = assert(Net.WebSocketAsync("ws://127.0.0.1:" .. server.Port))
                socket.Message:Connect(function(data)
                    print(data)
                    socket:Close()
                end)
            end)
        )"),
        "welcome\n"
    );
}

TEST_F(NetTest, WebSocketRefusedWithoutHandler) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server = assert(Net.Serve({ Port = 0 }, function() return { Status = 404 } end))
            task.spawn(function()
                print(Net.WebSocketAsync("ws://127.0.0.1:" .. server.Port))
                server:Close()
            end)
        )"),
        "nil server refused the upgrade (status 404)\n"
    );
}

TEST_F(NetTest, WebSocketRejectsForeignOrigin) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local server = assert(Net.Serve({
                Port = 0,
                WebSocket = function() print("must not open") end,
            }, function() return {} end))
            task.spawn(function()
                print(Net.WebSocketAsync("ws://127.0.0.1:" .. server.Port, {
                    Headers = { Origin = "https://evil.example" },
                }))
                server:Close()
            end)
        )"),
        "nil server refused the upgrade (status 403)\n"
    );
}

TEST_F(NetTest, CancelledFetchLeavesNothing) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local listener = assert(Net.Listen({ Port = 0 }))
            local waiting = task.spawn(function()
                Net.FetchAsync("http://127.0.0.1:" .. listener.Port)
                print("must not resume")
            end)
            task.delay(0.1, function()
                task.cancel(waiting)
                listener:Close()
                print("cancelled")
            end)
        )"),
        "cancelled\n"
    );
}

TEST_F(NetTest, ClosingTheStateReleasesPorts) {
    int port = 0;
    {
        Fixture f;
        std::string out = f.start(R"(
            local server = assert(Net.Serve({ Port = 0 }, function() return {} end))
            print(server.Port)
            task.spawn(function()
                Net.FetchAsync("http://127.0.0.1:" .. server.Port)
            end)
        )");
        port = std::stoi(out);
    }
    EXPECT_EQ(luau::library::netLiveObjects(), 0u);

    Fixture again;
    EXPECT_EQ(
        again.run(std::format(R"(
            local listener = assert(Net.Listen({{ Port = {} }}))
            print("rebound")
            listener:Close()
        )", port)),
        "rebound\n"
    );
}

#ifdef VK_NET_TLS_TESTS
namespace {
    using KeyPtr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
    using CertPtr = std::unique_ptr<X509, decltype(&X509_free)>;

    CertPtr makeCertificate(
        EVP_PKEY* key,
        const char* name,
        X509* issuer,
        EVP_PKEY* issuerKey,
        std::initializer_list<std::pair<int, const char*>> extensions
    ) {
        CertPtr cert(X509_new(), X509_free);
        X509_set_version(cert.get(), 2);
        ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), issuer ? 2 : 1);
        X509_gmtime_adj(X509_getm_notBefore(cert.get()), -60);
        X509_gmtime_adj(X509_getm_notAfter(cert.get()), 3600);
        X509_set_pubkey(cert.get(), key);

        X509_NAME* subject = X509_NAME_new();
        X509_NAME_add_entry_by_txt(
            subject, "CN", MBSTRING_ASC,
            reinterpret_cast<const unsigned char*>(name), -1, -1, 0
        );
        X509_set_subject_name(cert.get(), subject);
        X509_set_issuer_name(
            cert.get(), issuer ? X509_get_subject_name(issuer) : subject
        );
        X509_NAME_free(subject);

        X509V3_CTX ctx;
        X509V3_set_ctx(
            &ctx, issuer ? issuer : cert.get(), cert.get(), nullptr, nullptr, 0
        );
        for (auto [nid, value] : extensions) {
            X509_EXTENSION* ext = X509V3_EXT_conf_nid(nullptr, &ctx, nid, value);
            X509_add_ext(cert.get(), ext, -1);
            X509_EXTENSION_free(ext);
        }
        X509_sign(cert.get(), issuerKey, EVP_sha256());
        return cert;
    }

    std::string toPem(X509* cert) {
        BIO* bio = BIO_new(BIO_s_mem());
        PEM_write_bio_X509(bio, cert);
        char* data = nullptr;
        long size = BIO_get_mem_data(bio, &data);
        std::string out(data, static_cast<std::size_t>(size));
        BIO_free(bio);
        return out;
    }

    // 연결 하나를 받아 본문 크기가 bodySize인 200을 돌려주는 HTTPS 서버
    class TlsServer {
       public:
        int port = 0;

        TlsServer(X509* cert, EVP_PKEY* key, std::size_t bodySize) {
            listener = socket(AF_INET, SOCK_STREAM, 0);
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            bind(listener, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
            listen(listener, 1);
            socklen_t len = sizeof(addr);
            getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &len);
            port = ntohs(addr.sin_port);

            ctx = SSL_CTX_new(TLS_server_method());
            SSL_CTX_use_certificate(ctx, cert);
            SSL_CTX_use_PrivateKey(ctx, key);
            thread = std::thread([this, bodySize] { serve(bodySize); });
        }

        ~TlsServer() {
            thread.join();
            ::close(listener);
            SSL_CTX_free(ctx);
        }

       private:
        int listener = -1;
        SSL_CTX* ctx = nullptr;
        std::thread thread;

        void serve(std::size_t bodySize) {
            int fd = accept(listener, nullptr, nullptr);
            if (fd < 0)
                return;
#ifdef SO_NOSIGPIPE
            int on = 1;
            setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
            SSL* ssl = SSL_new(ctx);
            SSL_set_fd(ssl, fd);
            if (SSL_accept(ssl) == 1) {
                char buf[2048];
                if (SSL_read(ssl, buf, sizeof(buf)) > 0) {
                    std::string out = std::format(
                        "HTTP/1.1 200 OK\r\nContent-Length: {}\r\n\r\n", bodySize
                    );
                    out.append(bodySize, 't');
                    SSL_write(ssl, out.data(), static_cast<int>(out.size()));
                    while (SSL_read(ssl, buf, sizeof(buf)) > 0) {
                    }
                }
            }
            SSL_free(ssl);
            ::close(fd);
        }
    };

    struct Pki {
        const char* san = "DNS:localhost,IP:127.0.0.1";
        KeyPtr caKey{EVP_RSA_gen(2048), EVP_PKEY_free};
        KeyPtr leafKey{EVP_RSA_gen(2048), EVP_PKEY_free};
        CertPtr ca = makeCertificate(
            caKey.get(), "vkLuauRunner test CA", nullptr, caKey.get(),
            {{NID_basic_constraints, "critical,CA:TRUE"}}
        );
        CertPtr leaf = makeCertificate(
            leafKey.get(), "localhost", ca.get(), caKey.get(),
            {{NID_basic_constraints, "CA:FALSE"},
             {NID_subject_alt_name, san},
             {NID_ext_key_usage, "serverAuth"}}
        );
    };
}

TEST_F(NetTest, HttpsWithTrustedCertificate) {
    Pki pki;
    net::addTrustedCa(toPem(pki.ca.get()));
    TlsServer server(pki.leaf.get(), pki.leafKey.get(), 700'000);
    Fixture f;
    EXPECT_EQ(
        f.run(std::format(R"(
            task.spawn(function()
                local res, err = Net.FetchAsync("https://127.0.0.1:{}/")
                print(err, res and res.Status, res and #res.Body)
            end)
        )", server.port)),
        "nil 200 700000\n"
    );
}

TEST_F(NetTest, HttpsWithUntrustedCertificate) {
    Pki pki;
    TlsServer server(pki.leaf.get(), pki.leafKey.get(), 1);
    Fixture f;
    std::string out = f.run(std::format(R"(
        task.spawn(function()
            print(Net.FetchAsync("https://127.0.0.1:{}/"))
        end)
    )", server.port));
    EXPECT_TRUE(contains(out, "nil cannot connect to '127.0.0.1' (connection or TLS handshake failed)")) << out;
}

TEST_F(NetTest, HttpsWithCertificateForAnotherName) {
    Pki pki{.san = "DNS:other.test,IP:192.0.2.1"};
    net::addTrustedCa(toPem(pki.ca.get()));
    TlsServer server(pki.leaf.get(), pki.leafKey.get(), 1);
    Fixture f;
    std::string out = f.run(std::format(R"(
        task.spawn(function()
            print(Net.FetchAsync("https://127.0.0.1:{}/", {{ Timeout = 5 }}))
        end)
    )", server.port));
    EXPECT_TRUE(contains(out, "nil cannot connect to '127.0.0.1'")) << out;
}
#endif
