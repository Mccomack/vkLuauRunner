#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;

using namespace std::chrono_literals;

namespace {
    struct Fixture {
        std::optional<luau::Event> fired{std::in_place};
        luau::Event guarded;
        luau::objRegInfo info;
        luau::State main;
        std::optional<luau::Environment> holder;

        explicit Fixture(
            luau::SecurityType level = luau::SecurityType::eDefault
        )
            : main(level) {
            luau::TaskScheduler::getInstance().drain();

            info = luau::objRegInfo{
                .name = "Thing",
                .events = {
                    luau::eventProp{"Fired", luau::SecurityType::eNone, &*fired},
                    luau::eventProp{"Guarded", luau::SecurityType::ePlugin, &guarded},
                }
            };

            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            luau::registerObject(*main, info);
            luau::sandbox(main);
            freshEnv();
        }

        void freshEnv() {
            holder.emplace(main);
            luau::sandbox(*holder);
        }

        std::string run(const std::string& src) {
            freshEnv();
            return runHere(src);
        }

        std::string runHere(const std::string& src) {
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(**holder, src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return testing::internal::GetCapturedStdout();
        }

        std::string error(const std::string& src) {
            try {
                run(src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        static std::string pump(std::chrono::milliseconds limit = 10000ms) {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (s.hasPending() && std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(1ms);
            }
            return testing::internal::GetCapturedStdout();
        }
    };

    std::size_t count(const std::string& s, const std::string& sub) {
        std::size_t n = 0;
        for (auto p = s.find(sub); p != std::string::npos;
             p = s.find(sub, p + 1))
            n++;
        return n;
    }
}

TEST(Event, HandlerReceivesArguments) {
    Fixture f;

    f.run(
        "Thing.Fired:Connect(function(a, b, c, d) "
        "print('args=' .. a .. ',' .. b .. ',' .. tostring(c) .. ',' .. d) end)"
    );
    f.fired->fire(1, std::string("s"), true, 2.5);

    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("args=1,s,true,2.5"));
}

TEST(Event, CStringAndStringViewArgumentsAreCopied) {
    Fixture f;

    f.run("Thing.Fired:Connect(function(s) print('s=' .. s .. ';') end)");
    char buf[8] = "abc";
    f.fired->fire(static_cast<const char*>(buf));
    f.fired->fire(std::string_view(buf, 3));
    std::memcpy(buf, "zzz", 4);

    EXPECT_EQ(count(Fixture::pump(), "s=abc;"), 2u);
}

TEST(Event, NullCStringArgumentIsNil) {
    Fixture f;

    f.run(
        "Thing.Fired:Connect(function(...) "
        "print('n=' .. select('#', ...) .. ':' .. type((...)) .. ';') end)"
    );
    f.fired->fire(static_cast<const char*>(nullptr));

    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("n=1:nil;"));
}

TEST(Event, FireIsDeferred) {
    Fixture f;

    f.run("Thing.Fired:Connect(function() print('handlerran') end)");

    testing::internal::CaptureStdout();
    f.fired->fire();
    std::string before = testing::internal::GetCapturedStdout();
    EXPECT_THAT(before, testing::Not(testing::HasSubstr("handlerran")));

    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("handlerran"));
}

TEST(Event, HandlersRunInConnectionOrder) {
    Fixture f;

    f.run(
        "Thing.Fired:Connect(function() print('first') end) "
        "Thing.Fired:Connect(function() print('second') end) "
        "Thing.Fired:Connect(function() print('third') end)"
    );
    f.fired->fire();

    std::string out = Fixture::pump();
    auto a = out.find("first"), b = out.find("second"), c = out.find("third");
    ASSERT_NE(a, std::string::npos);
    ASSERT_NE(b, std::string::npos);
    ASSERT_NE(c, std::string::npos);
    EXPECT_LT(a, b);
    EXPECT_LT(b, c);
}

TEST(Event, FiresKeepOrder) {
    Fixture f;

    f.run("Thing.Fired:Connect(function(n) print('n=' .. n .. ';') end)");
    f.fired->fire(1);
    f.fired->fire(2);
    f.fired->fire(3);

    std::string out = Fixture::pump();
    auto a = out.find("n=1;"), b = out.find("n=2;"), c = out.find("n=3;");
    ASSERT_NE(a, std::string::npos);
    ASSERT_NE(b, std::string::npos);
    ASSERT_NE(c, std::string::npos);
    EXPECT_LT(a, b);
    EXPECT_LT(b, c);
}

TEST(Event, OnceRunsOnlyForTheFirstFire) {
    Fixture f;

    f.run("Thing.Fired:Once(function() print('once') end)");
    EXPECT_EQ(f.fired->handlerCount(), 1u);

    f.fired->fire();
    f.fired->fire();

    EXPECT_EQ(count(Fixture::pump(), "once"), 1u);
    EXPECT_EQ(f.fired->handlerCount(), 0u);
}

TEST(Event, DisconnectStopsHandler) {
    Fixture f;

    std::string out = f.run(
        "conn = Thing.Fired:Connect(function() print('ran') end) "
        "print('c1=' .. tostring(conn.Connected) .. ',' .. typeof(conn)) "
        "conn:Disconnect() "
        "print('c2=' .. tostring(conn.Connected)) "
        "conn:Disconnect()"
    );
    EXPECT_THAT(out, testing::HasSubstr("c1=true,Connection"));
    EXPECT_THAT(out, testing::HasSubstr("c2=false"));
    EXPECT_EQ(f.fired->handlerCount(), 0u);

    f.fired->fire();
    EXPECT_THAT(Fixture::pump(), testing::Not(testing::HasSubstr("ran")));
}

TEST(Event, DisconnectedBeforeDispatchIsSkipped) {
    Fixture f;

    f.run("c = Thing.Fired:Connect(function() print('ran') end)");
    f.fired->fire();
    f.runHere("c:Disconnect()");

    EXPECT_THAT(Fixture::pump(), testing::Not(testing::HasSubstr("ran")));
}

TEST(Event, HandlerCanDisconnectLaterHandler) {
    Fixture f;

    f.run(
        "local b "
        "Thing.Fired:Connect(function() print('a') b:Disconnect() end) "
        "b = Thing.Fired:Connect(function() print('bbb') end)"
    );
    f.fired->fire();

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("bbb")));
}

TEST(Event, ConnectDuringDispatchWaitsForNextFire) {
    Fixture f;

    f.run(
        "Thing.Fired:Connect(function() "
        "print('outer;') "
        "Thing.Fired:Connect(function() print('inner;') end) end)"
    );

    f.fired->fire();
    std::string first = Fixture::pump();
    EXPECT_EQ(count(first, "outer;"), 1u);
    EXPECT_EQ(count(first, "inner;"), 0u);

    f.fired->fire();
    std::string second = Fixture::pump();
    EXPECT_EQ(count(second, "inner;"), 1u);
}

TEST(Event, HandlerConnectedAfterFireBeforeDispatchIsNotCalled) {
    Fixture f;

    f.run("Thing.Fired:Connect(function() end)");
    f.fired->fire();
    f.run("Thing.Fired:Connect(function() print('late') end)");

    EXPECT_THAT(Fixture::pump(), testing::Not(testing::HasSubstr("late")));
}

TEST(Event, HandlerErrorDoesNotStopOthers) {
    Fixture f;

    f.run(
        "Thing.Fired:Connect(function() error('handlerboom') end) "
        "Thing.Fired:Connect(function() print('stillruns') end)"
    );
    f.fired->fire();

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("stillruns"));
}

TEST(Event, HandlerCanYield) {
    Fixture f;

    f.run(
        "Thing.Fired:Connect(function() "
        "print('before;') task.wait(0.01) print('after;') end) "
        "Thing.Fired:Connect(function() print('other;') end)"
    );
    f.fired->fire();

    std::string out = Fixture::pump();
    auto before = out.find("before;"), other = out.find("other;"),
         after = out.find("after;");
    ASSERT_NE(before, std::string::npos);
    ASSERT_NE(other, std::string::npos);
    ASSERT_NE(after, std::string::npos);
    EXPECT_LT(other, after);
}

TEST(Event, WaitResumesWithArguments) {
    Fixture f;

    std::string early = f.run(
        "local a, b = Thing.Fired:Wait() print('got=' .. a .. ',' .. b)"
    );
    EXPECT_THAT(early, testing::Not(testing::HasSubstr("got=")));
    EXPECT_EQ(f.fired->handlerCount(), 1u);

    f.fired->fire(7, std::string("x"));

    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("got=7,x"));
    EXPECT_EQ(f.fired->handlerCount(), 0u);
}

TEST(Event, WaitOnlyTakesTheNextFire) {
    Fixture f;

    f.run("Thing.Fired:Wait() print('woke;')");

    f.fired->fire();
    f.fired->fire();

    EXPECT_EQ(count(Fixture::pump(), "woke;"), 1u);
}

TEST(Event, WaitInsideSpawnedThread) {
    Fixture f;

    f.run(
        "task.spawn(function() local v = Thing.Fired:Wait() print('v=' .. v) end) "
        "print('main;')"
    );
    f.fired->fire(3);

    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("v=3"));
}

TEST(Event, CancelledWaitIsSkipped) {
    Fixture f;

    f.run(
        "local t = task.spawn(function() Thing.Fired:Wait() print('shouldnotrun') end) "
        "task.cancel(t)"
    );
    EXPECT_EQ(f.fired->handlerCount(), 1u);
    f.fired->fire();

    EXPECT_THAT(Fixture::pump(), testing::Not(testing::HasSubstr("shouldnotrun")));
    EXPECT_EQ(f.fired->handlerCount(), 0u);
}

TEST(Event, ConnectLevelIsEnforced) {
    Fixture low(luau::SecurityType::eDefault);
    EXPECT_THAT(
        low.error("Thing.Guarded:Connect(function() end)"),
        testing::HasSubstr("Cannot connect")
    );
    EXPECT_THAT(low.error("Thing.Guarded:Once(function() end)"), testing::HasSubstr("Cannot connect"));
    EXPECT_THAT(low.error("Thing.Guarded:Wait()"), testing::HasSubstr("Cannot connect"));

    Fixture high(luau::SecurityType::ePlugin);
    EXPECT_NO_THROW(high.run("Thing.Guarded:Connect(function() end)"));
    EXPECT_EQ(high.guarded.handlerCount(), 1u);
}

TEST(Event, FireFromAnotherThread) {
    Fixture f;

    f.run("Thing.Fired:Connect(function(n) print('t=' .. n) end)");

    {
        std::jthread t([&] { f.fired->fire(42); });
    }

    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("t=42"));
}

TEST(Event, FireWithoutHandlersPostsNothing) {
    Fixture f;
    ASSERT_FALSE(luau::TaskScheduler::getInstance().hasPending());

    f.fired->fire(1, 2, 3);

    EXPECT_FALSE(luau::TaskScheduler::getInstance().hasPending());
}

TEST(Event, EventDestroyedBeforeDispatchIsSafe) {
    Fixture f;

    f.run("Thing.Fired:Connect(function() print('ghost') end)");
    f.fired->fire();
    f.fired.reset();

    EXPECT_THAT(Fixture::pump(), testing::Not(testing::HasSubstr("ghost")));
}

TEST(Event, HandleOfDestroyedEventErrors) {
    Fixture f;

    f.fired.reset();

    EXPECT_THAT(
        f.error("Thing.Fired:Connect(function() end)"),
        testing::HasSubstr("no longer valid")
    );
}

TEST(Event, SameHandleEachAccess) {
    Fixture f;

    std::string out = f.run(
        "print('same=' .. tostring(Thing.Fired == Thing.Fired) .. ',' .. typeof(Thing.Fired))"
    );

    EXPECT_THAT(out, testing::HasSubstr("same=true,Event"));
}

TEST(Event, EventAndItsHandleCannotBeAssigned) {
    Fixture f;

    EXPECT_THAT(f.error("Thing.Fired = 1"), testing::HasSubstr("cannot assign to event"));
    EXPECT_THAT(f.error("Thing.Fired.Extra = 1"), testing::HasSubstr("read-only"));
}

TEST(Event, ConnectRequiresFunction) {
    Fixture f;

    EXPECT_THAT(f.error("Thing.Fired:Connect(1)"), testing::HasSubstr("function expected"));
    EXPECT_THAT(f.error("Thing.Fired.Connect(1, function() end)"), testing::HasSubstr("Event expected"));
}

TEST(Event, HandlerSurvivesItsEnvironmentBeingDestroyed) {
    Fixture f(luau::SecurityType::eDefault);

    f.run("Thing.Fired:Connect(function() printSecurityLevel() end)");
    f.holder.reset();
    f.fired->fire();

    EXPECT_THAT(
        Fixture::pump(),
        testing::HasSubstr(std::format(
            "Current level: {}", static_cast<int>(luau::SecurityType::eDefault)
        ))
    );
}

TEST(Event, ClosingStateDropsItsHandlersAndTasks) {
    luau::Event ev;
    luau::objRegInfo info{
        .name = "Thing",
        .events = {luau::eventProp{"Fired", luau::SecurityType::eNone, &ev}}
    };

    {
        luau::State main(luau::SecurityType::eDefault);
        luau::global::registerDefaultFunctions(*main);
        luau::library::registerDefaultLibraries(*main);
        luau::registerObject(*main, info);
        luau::sandbox(main);
        luau::Environment env(main);
        luau::sandbox(env);

        luau::run::runLuau(
            *env,
            "Thing.Fired:Connect(function() print('ghost') end) "
            "task.wait(60) print('ghost2')"
        );

        EXPECT_EQ(ev.handlerCount(), 1u);
        EXPECT_TRUE(luau::TaskScheduler::getInstance().hasPending());

        ev.fire();
    }

    EXPECT_EQ(ev.handlerCount(), 0u);
    EXPECT_THAT(Fixture::pump(200ms), testing::Not(testing::HasSubstr("ghost")));
    EXPECT_FALSE(luau::TaskScheduler::getInstance().hasPending());
}

TEST(Event, TwoStatesDoNotAffectEachOther) {
    luau::Event ev;
    luau::objRegInfo info{
        .name = "Thing",
        .events = {luau::eventProp{"Fired", luau::SecurityType::eNone, &ev}}
    };

    luau::State a(luau::SecurityType::eDefault);
    luau::global::registerDefaultFunctions(*a);
    luau::registerObject(*a, info);
    luau::sandbox(a);
    luau::Environment envA(a);
    luau::sandbox(envA);

    {
        luau::State b(luau::SecurityType::eDefault);
        luau::global::registerDefaultFunctions(*b);
        luau::registerObject(*b, info);
        luau::sandbox(b);
        luau::Environment envB(b);
        luau::sandbox(envB);

        luau::run::runLuau(*envA, "Thing.Fired:Connect(function() print('fromA') end)");
        luau::run::runLuau(*envB, "Thing.Fired:Connect(function() print('fromB') end)");
        EXPECT_EQ(ev.handlerCount(), 2u);
    }

    EXPECT_EQ(ev.handlerCount(), 1u);

    ev.fire();
    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("fromA"));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("fromB")));
}

TEST(Event, HandlerSurvivesGC) {
    Fixture f;

    f.run(
        "Thing.Fired:Connect(function() print('handler;') end) "
        "task.spawn(function() Thing.Fired:Wait() print('waiter;') end)"
    );
    f.holder.reset();
    lua_gc(*f.main, LUA_GCCOLLECT, 0);
    f.fired->fire();

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("handler;"));
    EXPECT_THAT(out, testing::HasSubstr("waiter;"));
}

TEST(Event, HandlerDisconnectingItselfDoesNotSkipNext) {
    Fixture f;

    f.run(
        "local a "
        "a = Thing.Fired:Connect(function() print('a;') a:Disconnect() end) "
        "Thing.Fired:Connect(function() print('b;') end)"
    );
    f.fired->fire();

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("a;"));
    EXPECT_THAT(out, testing::HasSubstr("b;"));
    EXPECT_EQ(f.fired->handlerCount(), 1u);
}

TEST(Event, ConcurrentFireWhileDraining) {
    Fixture f;

    f.run("Thing.Fired:Connect(function() print('hit;') end)");

    constexpr int kThreads = 4;
    constexpr int kPerThread = 200;
    std::atomic<int> running = kThreads;
    std::string out;
    {
        std::vector<std::jthread> threads;
        for (int i = 0; i < kThreads; i++)
            threads.emplace_back([&] {
                for (int j = 0; j < kPerThread; j++)
                    f.fired->fire(j);
                running--;
            });

        while (running > 0) {
            out += Fixture::pump(5ms);
            f.runHere("Thing.Fired:Connect(function() end)");
        }
    }
    out += Fixture::pump();

    EXPECT_EQ(count(out, "hit;"), std::size_t{kThreads * kPerThread});
}

TEST(Event, WaitDoesNotWakeThreadThatMovedOnToTaskWait) {
    Fixture f;

    f.run(
        "local co = coroutine.create(function() "
        "  Thing.Fired:Wait() print('resumedbyhand;') "
        "  task.wait(0.8) print('late;') "
        "end) "
        "coroutine.resume(co) "
        "task.spawn(co)"
    );
    f.fired->fire();

    std::string early = Fixture::pump(100ms);
    EXPECT_THAT(early, testing::Not(testing::HasSubstr("late;")));
    EXPECT_EQ(f.fired->handlerCount(), 0u);

    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("late;"));
}

TEST(Event, WaitDoesNotWakeThreadThatYieldedElsewhere) {
    Fixture f;

    f.run(
        "co = coroutine.create(function() "
        "  Thing.Fired:Wait() print('resumedbyhand;') "
        "  coroutine.yield() print('wrongwake;') "
        "end) "
        "coroutine.resume(co) "
        "coroutine.resume(co)"
    );
    f.fired->fire();

    EXPECT_THAT(
        Fixture::pump(), testing::Not(testing::HasSubstr("wrongwake;"))
    );
}

TEST(Event, ClosedEventRejectsNewConnectionsAndWaits) {
    Fixture f;

    f.fired->disconnectAllLater();

    EXPECT_THAT(
        f.error("Thing.Fired:Connect(function() end)"),
        testing::HasSubstr("no longer valid")
    );
    EXPECT_THAT(
        f.error("Thing.Fired:Wait()"), testing::HasSubstr("no longer valid")
    );
    EXPECT_EQ(f.fired->handlerCount(), 0u);
}
