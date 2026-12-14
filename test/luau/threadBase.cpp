#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace {
    int record(lua_State* L) {
        auto* log = static_cast<std::vector<std::string>*>(
            lua_tolightuserdata(L, lua_upvalueindex(1))
        );
        log->emplace_back(luaL_checkstring(L, 1));
        return 0;
    }

    // isolated면 자기 스케줄러를 쓰는 워커 State. 아니면 메인 State
    struct Runner {
        luau::TaskScheduler own;
        luau::Host host;
        luau::Event fired;
        luau::objRegInfo info;
        std::vector<std::string> log;
        std::optional<luau::State> state;
        std::optional<luau::Environment> env;

        explicit Runner(
            bool isolated,
            luau::TaskScheduler* eventScheduler = nullptr
        )
            : fired(
                  eventScheduler ? *eventScheduler
                  : isolated     ? own
                                 : luau::TaskScheduler::getInstance()
              ) {
            state.emplace(luau::SecurityType::eDefault);
            if (isolated) {
                host.scheduler = &own;
                luau::setHost(*state, &host);
            }

            info = luau::objRegInfo{
                .name = "Thing",
                .events = {
                    luau::eventProp{"Fired", luau::SecurityType::eNone, &fired}
                }
            };

            lua_State* L = *state;
            luau::global::registerDefaultFunctions(L);
            luau::library::registerDefaultLibraries(L);
            luau::registerObject(L, info);
            lua_pushlightuserdata(L, &log);
            lua_pushcclosure(L, record, "record", 1);
            lua_setglobal(L, "record");
            luau::sandbox(*state);
        }

        luau::TaskScheduler& scheduler() { return luau::schedulerOf(*state); }

        void run(const std::string& src) {
            env.emplace(*state);
            luau::sandbox(*env);
            luau::run::runLuau(**env, src);
        }

        bool pumpUntil(
            const std::function<bool()>& done,
            Clock::time_point deadline = Clock::now() + 10s
        ) {
            luau::TaskScheduler& s = scheduler();
            while (!done()) {
                if (Clock::now() >= deadline)
                    return false;
                s.waitUntil(deadline);
                s.drain();
            }
            return true;
        }

        void close() {
            env.reset();
            state.reset();
        }
    };

    std::vector<std::string> sorted(std::vector<std::string> v) {
        std::ranges::sort(v);
        return v;
    }

    constexpr const char* kBusyScript = R"(
        Thing.Fired:Connect(function(v) record('fired ' .. v) end)
        task.spawn(function() record('spawn') end)
        task.delay(0.01, function() record('delay') end)
        task.cancel(task.delay(0.01, function() record('no delay') end))
        task.cancel(task.spawn(function() task.wait(10) record('no wait') end))
        task.spawn(function()
            for i = 1, 200 do
                task.cancel(task.spawn(function() task.wait(10) end))
                task.wait()
            end
            record('waited')
        end)
    )";

    const std::vector<std::string> kBusyExpected{
        "delay", "fired 1", "fired 2", "fired 3", "spawn", "waited"
    };

    bool runBusy(Runner& r) {
        r.run(kBusyScript);
        for (int i = 1; i <= 3; i++)
            r.fired.fire(i);
        return r.pumpUntil([&] {
            return r.log.size() >= kBusyExpected.size();
        });
    }
}

TEST(TaskSchedulerWait, TimesOutWithoutWork) {
    luau::TaskScheduler s;
    auto start = Clock::now();

    EXPECT_FALSE(s.waitUntil(start + 20ms));
    EXPECT_GE(Clock::now() - start, 20ms);
}

TEST(TaskSchedulerWait, ReturnsAtOnceWhenReady) {
    luau::TaskScheduler s;
    s.post([] {});
    auto start = Clock::now();

    EXPECT_TRUE(s.waitUntil(start + 10s));
    EXPECT_LT(Clock::now() - start, 1s);
}

TEST(TaskSchedulerWait, PostFromOtherThreadWakesWaiter) {
    luau::TaskScheduler s;
    auto start = Clock::now();
    std::thread poster([&] {
        std::this_thread::sleep_for(20ms);
        s.post([] {});
    });

    EXPECT_TRUE(s.waitUntil(start + 10s));
    EXPECT_LT(Clock::now() - start, 1s);
    poster.join();
    EXPECT_EQ(s.drain(), 1u);
}

TEST(TaskSchedulerWait, WakeFromOtherThreadEndsWait) {
    luau::TaskScheduler s;
    auto start = Clock::now();
    std::thread waker([&] {
        std::this_thread::sleep_for(20ms);
        s.wake();
    });

    EXPECT_TRUE(s.waitUntil(start + 10s));
    EXPECT_LT(Clock::now() - start, 1s);
    waker.join();
    EXPECT_FALSE(s.hasPending());
}

TEST(TaskSchedulerWait, WakeBeforeWaitIsKeptOnce) {
    luau::TaskScheduler s;
    s.wake();

    EXPECT_TRUE(s.waitUntil(Clock::now() + 10s));
    EXPECT_FALSE(s.waitUntil(Clock::now() + 20ms));
}

TEST(TaskSchedulerWait, DueTimerEndsWait) {
    luau::TaskScheduler s;
    auto start = Clock::now();
    s.postDelayed(20ms, [] {});

    EXPECT_TRUE(s.waitUntil(start + 10s));
    auto elapsed = Clock::now() - start;
    EXPECT_GE(elapsed, 20ms);
    EXPECT_LT(elapsed, 1s);
}

TEST(TaskSchedulerWait, EarlierTimerFromOtherThreadShortensWait) {
    luau::TaskScheduler s;
    s.postDelayed(5s, [] {});
    auto start = Clock::now();
    std::thread poster([&] {
        std::this_thread::sleep_for(10ms);
        s.postDelayed(20ms, [] {});
    });

    EXPECT_TRUE(s.waitUntil(start + 10s));
    EXPECT_LT(Clock::now() - start, 1s);
    poster.join();
}

TEST(TaskSchedulerWait, WakerRunsOnPostOutsideLock) {
    luau::TaskScheduler s;
    int calls = 0;
    s.setWaker([&] {
        calls++;
        (void)s.hasPending();
    });

    s.post([] {});
    s.postDelayed(1s, [] {});
    EXPECT_EQ(calls, 2);

    s.setWaker({});
    s.post([] {});
    EXPECT_EQ(calls, 2);
}

TEST(ThreadBase, SchedulerOfFallsBackToMain) {
    luau::TaskScheduler own;
    luau::Host host;
    luau::State state;
    luau::TaskScheduler& main = luau::TaskScheduler::getInstance();

    EXPECT_EQ(luau::hostOf(state), nullptr);
    EXPECT_EQ(&luau::schedulerOf(state), &main);

    luau::setHost(state, &host);
    EXPECT_EQ(luau::hostOf(state), &host);
    EXPECT_EQ(&luau::schedulerOf(state), &main);

    host.scheduler = &own;
    EXPECT_EQ(&luau::schedulerOf(state), &own);
}

TEST(ThreadBase, TaskUsesOwnScheduler) {
    luau::TaskScheduler& main = luau::TaskScheduler::getInstance();
    main.drain();
    Runner r(true);

    r.run("task.delay(0, function() record('ran') end)");

    EXPECT_FALSE(main.hasPending());
    EXPECT_TRUE(r.own.hasPending());
    EXPECT_TRUE(r.pumpUntil([&] { return !r.log.empty(); }));
    EXPECT_EQ(r.log, (std::vector<std::string>{"ran"}));
}

TEST(ThreadBase, IsolatedStatesRunConcurrentlyWithMain) {
    Runner a(true);
    Runner b(true);
    Runner m(false);
    bool okA = false;
    bool okB = false;

    std::thread ta([&] { okA = runBusy(a); });
    std::thread tb([&] { okB = runBusy(b); });
    bool okM = runBusy(m);
    ta.join();
    tb.join();

    EXPECT_TRUE(okA);
    EXPECT_TRUE(okB);
    EXPECT_TRUE(okM);
    EXPECT_EQ(sorted(a.log), kBusyExpected);
    EXPECT_EQ(sorted(b.log), kBusyExpected);
    EXPECT_EQ(sorted(m.log), kBusyExpected);
}

TEST(ThreadBase, DeliveryBeforeConnectIsKept) {
    Runner w(true);

    // 다른 스레드에서 바로 fire: 핸들러가 없어 버려짐
    w.fired.firer<int>()(1);
    // 대상 스케줄러에 전달 작업을 post: 대상 스레드에서 fire
    w.own.post([f = w.fired.firer<int>()] { f(2); });

    std::atomic<bool> connected{false};
    bool ok = false;
    std::thread worker([&] {
        w.run("Thing.Fired:Connect(function(v) record('got ' .. v) end)");
        connected = true;
        ok = w.pumpUntil([&] { return w.log.size() >= 2; });
    });

    auto deadline = Clock::now() + 10s;
    while (!connected && Clock::now() < deadline)
        std::this_thread::sleep_for(1ms);
    std::this_thread::sleep_for(20ms);
    w.own.post([f = w.fired.firer<int>()] { f(3); });
    worker.join();

    EXPECT_TRUE(ok);
    EXPECT_EQ(w.log, (std::vector<std::string>{"got 2", "got 3"}));
}

TEST(ThreadBase, IsolatedShutdownLeavesMainAlone) {
    luau::TaskScheduler::getInstance().drain();
    Runner m(false);
    m.run(
        "Thing.Fired:Connect(function(v) record('main ' .. v) end) "
        "task.delay(0.02, function() record('main delay') end)"
    );

    std::size_t isoBefore = 0;
    std::size_t isoAfter = 0;
    bool isoPending = false;
    std::thread worker([&] {
        Runner iso(true);
        iso.run(
            "Thing.Fired:Connect(function() end) "
            "task.delay(5, function() end) "
            "task.spawn(function() task.wait(5) end)"
        );
        isoBefore = iso.fired.handlerCount();
        iso.close();
        isoAfter = iso.fired.handlerCount();
        isoPending = iso.own.hasPending();
    });
    worker.join();

    EXPECT_EQ(isoBefore, 1u);
    EXPECT_EQ(isoAfter, 0u);
    EXPECT_FALSE(isoPending);
    EXPECT_EQ(m.fired.handlerCount(), 1u);
    EXPECT_TRUE(luau::TaskScheduler::getInstance().hasPending());

    m.fired.fire(1);
    EXPECT_TRUE(m.pumpUntil([&] { return m.log.size() >= 2; }));
    EXPECT_EQ(
        sorted(m.log),
        (std::vector<std::string>{"main 1", "main delay"})
    );
}

TEST(ThreadBase, ErrorSinkReceivesThreadErrors) {
    Runner r(true);
    std::vector<std::string> errors;
    r.host.errorSink = [&](const std::string& msg, const std::string&) {
        errors.push_back(msg);
    };

    r.run("task.spawn(function() error('boom') end)");

    ASSERT_EQ(errors.size(), 1u);
    EXPECT_THAT(errors[0], testing::HasSubstr("boom"));
}

TEST(ThreadBase, ConnectToOtherSchedulersEventFails) {
    Runner r(true, &luau::TaskScheduler::getInstance());

    try {
        r.run("Thing.Fired:Connect(function() end)");
        FAIL() << "connect should fail";
    } catch (const std::exception& e) {
        EXPECT_THAT(e.what(), testing::HasSubstr("belongs to another thread"));
    }
    EXPECT_EQ(r.fired.handlerCount(), 0u);
}
