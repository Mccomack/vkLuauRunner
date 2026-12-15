#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;

using namespace std::chrono_literals;
using luau::Capability;
using luau::kDefaultCapabilities;

namespace {
    // Logger 접두어("<시각> [파일:줄]: ") 제거
    std::string strip(const std::string& s) {
        static const std::regex prefix(R"(\d{4}-\d\d-\d\dT[\d:.]+Z \[[^\]]*\]: )");
        return std::regex_replace(s, prefix, "");
    }

    struct Fixture {
        std::unique_ptr<luau::State> main;
        std::vector<luau::Environment> scripts;

        explicit Fixture(Capability caps = kDefaultCapabilities)
            : main(std::make_unique<luau::State>(caps)) {
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::sandbox(*main);
        }

        // 스크립트마다 별도 Environment, 끝까지 유지
        std::string run(const std::string& src) {
            luau::Environment& env = scripts.emplace_back(*main);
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
                run(src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        static std::string pump() {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + 2s;
            while (s.hasPending() && std::chrono::steady_clock::now() < end)
                s.drain();
            return strip(testing::internal::GetCapturedStdout());
        }
    };
}

TEST(Ipc, SameNameSharesChannelAcrossScripts) {
    Fixture f;
    f.run(R"(
        Ipc.Channel("chat").Message:Connect(function(v) print("a got", v) end)
    )");
    f.run(R"(
        Ipc.Channel("chat").Message:Connect(function(v) print("b got", v) end)
        Ipc.Channel("other").Message:Connect(function(v) print("wrong", v) end)
    )");
    EXPECT_EQ(f.run(R"(
        local c = Ipc.Channel("chat")
        print(c.Name)
        c:Send("hi")
    )"), "chat\n");
    EXPECT_EQ(Fixture::pump(), "a got\thi\nb got\thi\n");
    EXPECT_EQ(luau::ipc::channelCount(**f.main), 2u);
}

TEST(Ipc, DeliveryIsDeferred) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local c = Ipc.Channel("d")
            c.Message:Connect(function(v)
                print("got", v)
                if v < 3 then c:Send(v + 1) end
            end)
            c:Send(1)
            print("sent")
        )"),
        "sent\n"
    );
    EXPECT_EQ(Fixture::pump(), "got\t1\ngot\t2\ngot\t3\n");
}

TEST(Ipc, TablesAreDeepCopiedPerHandler) {
    Fixture f;
    f.run(R"(
        local c = Ipc.Channel("t")
        c.Message:Connect(function(v)
            v.inner.s = "changed"
            v[1] = 99
        end)
        c.Message:Connect(function(v)
            print(v[1], v[2], v.n, v.inner.s, v.inner.b, v.inner.deep.x)
        end)
        local original = { 5, "two", n = 1.5,
            inner = { s = "orig", b = true, deep = { x = -1 } } }
        c:Send(original)
        c.Message:Once(function()
            print("sender", original[1], original.inner.s)
        end)
        c:Send(original)
        original.inner.s = "after send"
    )");
    EXPECT_EQ(
        Fixture::pump(),
        "5\ttwo\t1.5\torig\ttrue\t-1\n"
        "5\ttwo\t1.5\torig\ttrue\t-1\n"
        "sender\t5\tafter send\n"
    );
}

TEST(Ipc, ScalarsAndNil) {
    Fixture f;
    f.run(R"(
        local c = Ipc.Channel("s")
        c.Message:Connect(function(v) print(type(v), v) end)
        c:Send(nil)
        c:Send(false)
        c:Send(42)
        c:Send("")
    )");
    EXPECT_EQ(
        Fixture::pump(),
        "nil\tnil\nboolean\tfalse\nnumber\t42\nstring\t\n"
    );
}

TEST(Ipc, SharedSubtableWithoutCycleIsAllowed) {
    Fixture f;
    f.run(R"(
        local c = Ipc.Channel("dag")
        c.Message:Connect(function(v) print(v.a.x, v.b.x, v.a == v.b) end)
        local shared = { x = 1 }
        c:Send({ a = shared, b = shared })
    )");
    EXPECT_EQ(Fixture::pump(), "1\t1\tfalse\n");
}

TEST(Ipc, RejectsUnsupportedValues) {
    Fixture f;
    auto send = [&](const std::string& value) {
        return f.error(
            "local c = Ipc.Channel('r')\nc.Message:Connect(function() "
            "print('delivered') end)\nc:Send(" + value + ")"
        );
    };
    EXPECT_NE(send("function() end").find("type 'function'"), std::string::npos);
    EXPECT_NE(send("{ f = print }").find("type 'function'"), std::string::npos);
    EXPECT_NE(send("Ipc.Channel('x')").find("type 'userdata'"), std::string::npos);
    EXPECT_NE(send("coroutine.create(print)").find("type 'thread'"), std::string::npos);
    EXPECT_NE(send("{ [true] = 1 }").find("keys must be strings or numbers"), std::string::npos);
    EXPECT_NE(send("{ [{}] = 1 }").find("keys must be strings or numbers"), std::string::npos);
    EXPECT_NE(
        send("(function() local t = {} t.self = t return t end)()").find("cyclic"),
        std::string::npos
    );
    EXPECT_NE(
        send("(function() local t = {} local a = { b = { t } } t.a = a return a end)()")
            .find("cyclic"),
        std::string::npos
    );
    EXPECT_NE(
        send("(function() local t = 1 for i = 1, 40 do t = { t } end return t end)()")
            .find("nest too deeply"),
        std::string::npos
    );
    EXPECT_NE(
        send("table.create(70000, 1)").find("too many entries"),
        std::string::npos
    );
    EXPECT_NE(
        send("string.rep('a', 9 * 1024 * 1024)").find("too large"),
        std::string::npos
    );
    EXPECT_EQ(Fixture::pump(), "");
}

TEST(Ipc, DepthLimitBoundary) {
    Fixture f;
    f.run(R"(
        local c = Ipc.Channel("depth")
        c.Message:Connect(function(v)
            local n = 0
            while type(v) == "table" do v = v[1] n += 1 end
            print(n, v)
        end)
        local t = "leaf"
        for i = 1, 32 do t = { t } end
        c:Send(t)
    )");
    EXPECT_EQ(Fixture::pump(), "32\tleaf\n");
}

TEST(Ipc, ChannelNameAndCountLimits) {
    Fixture f;
    EXPECT_NE(f.error("Ipc.Channel('')").find("1 to 128"), std::string::npos);
    EXPECT_NE(f.error("Ipc.Channel(string.rep('a', 129))").find("1 to 128"), std::string::npos);
    EXPECT_NE(f.error("Ipc.Channel(5)").find("must be a string"), std::string::npos);
    EXPECT_EQ(f.error("Ipc.Channel(string.rep('a', 128))"), "");

    EXPECT_EQ(f.error("for i = 2, 256 do Ipc.Channel('c' .. i) end"), "");
    EXPECT_EQ(luau::ipc::channelCount(**f.main), 256u);
    EXPECT_NE(f.error("Ipc.Channel('one more')").find("too many channels"), std::string::npos);
    EXPECT_EQ(f.error("Ipc.Channel('c2')"), "");
}

TEST(Ipc, RequiresIpcCapability) {
    Fixture f(Capability::eNone);
    EXPECT_NE(f.error("Ipc.Channel('x')").find("Cannot access"), std::string::npos);
    EXPECT_EQ(luau::ipc::channelCount(**f.main), 0u);
}

TEST(Ipc, ChannelsArePerStateAndFreedOnClose) {
    auto a = std::make_unique<Fixture>();
    Fixture b;
    a->run(R"(Ipc.Channel("x").Message:Connect(function(v) print("a", v) end))");
    b.run(R"(
        Ipc.Channel("x").Message:Connect(function(v) print("b", v) end)
        Ipc.Channel("x"):Send(1)
    )");
    EXPECT_EQ(Fixture::pump(), "b\t1\n");

    lua_State* aMain = **a->main;
    a.reset();
    EXPECT_EQ(luau::ipc::channelCount(aMain), 0u);
    EXPECT_EQ(luau::ipc::channelCount(**b.main), 1u);
}

TEST(Ipc, ChannelIsReadOnly) {
    Fixture f;
    EXPECT_NE(f.error("Ipc.Channel('x').Name = 'y'").find("read-only"), std::string::npos);
    EXPECT_NE(f.error("Ipc.Channel('x').Send = nil").find("cannot assign"), std::string::npos);
}
