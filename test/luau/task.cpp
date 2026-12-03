#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <luacode.h>
#include <lualib.h>
import std;
import luau;

using namespace std::chrono_literals;

namespace {
    struct Fixture {
        luau::Event fired;
        luau::objRegInfo info;
        luau::State main{luau::SecurityType::eDefault};
        luau::Environment* env = nullptr;
        std::optional<luau::Environment> holder;

        Fixture() {
            info = luau::objRegInfo{
                .name = "Thing",
                .events = {
                    luau::eventProp{"Fired", luau::SecurityType::eNone, &fired}
                }
            };

            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            luau::registerObject(*main, info);
            luau::sandbox(main);
            holder.emplace(main);
            luau::sandbox(*holder);
            env = &*holder;
        }

        void pump(std::chrono::milliseconds limit = 2000ms) {
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (s.hasPending() && std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(1ms);
            }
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

TEST(Task, SpawnRunsImmediately) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(**f.env, "task.spawn(function() print('in') end) print('after')");
    std::string out = testing::internal::GetCapturedStdout();

    auto in = out.find("in");
    auto after = out.find("after");
    ASSERT_NE(in, std::string::npos);
    ASSERT_NE(after, std::string::npos);
    EXPECT_LT(in, after);
}

TEST(Task, SpawnPassesArguments) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env, "task.spawn(function(a, b) print(a + b) end, 3, 4)"
    );
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("7"));
}

TEST(Task, SpawnReturnsThread) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env, "print(typeof(task.spawn(function() end)))"
    );
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("thread"));
}

TEST(Task, SpawnErrorDoesNotPropagate) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env,
        "task.spawn(function() error('boom') end) print('survived')"
    );
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("survived"));
}

TEST(Task, SpawnRejectsBadArgument) {
    Fixture f;

    EXPECT_THROW(luau::run::runLuau(**f.env, "task.spawn(1)"), std::runtime_error);
}

TEST(Task, WaitYieldsUntilDrained) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(**f.env, "print('stepone') task.wait(0.02) print('steptwo')");
    std::string before = testing::internal::GetCapturedStdout();

    EXPECT_THAT(before, testing::HasSubstr("stepone"));
    EXPECT_THAT(before, testing::Not(testing::HasSubstr("steptwo")));

    testing::internal::CaptureStdout();
    f.pump();
    std::string after = testing::internal::GetCapturedStdout();

    EXPECT_THAT(after, testing::HasSubstr("steptwo"));
}

TEST(Task, WaitReturnsElapsedSeconds) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local t = task.wait(0.05) print(t >= 0.15 and 'ok' or 'short')"
    );

    std::this_thread::sleep_for(150ms);
    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("ok"));
}

TEST(Task, WaitInsideSpawnedThread) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env,
        "task.spawn(function() task.wait(0.01) print('late') end) print('early')"
    );
    std::string before = testing::internal::GetCapturedStdout();
    EXPECT_THAT(before, testing::HasSubstr("early"));
    EXPECT_THAT(before, testing::Not(testing::HasSubstr("late")));

    testing::internal::CaptureStdout();
    f.pump();
    std::string after = testing::internal::GetCapturedStdout();
    EXPECT_THAT(after, testing::HasSubstr("late"));
}

TEST(Task, WaitResumesInDueOrder) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "task.spawn(function() task.wait(0.04) print('slow') end) "
        "task.spawn(function() task.wait(0.01) print('fast') end)"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    auto fast = out.find("fast");
    auto slow = out.find("slow");
    ASSERT_NE(fast, std::string::npos);
    ASSERT_NE(slow, std::string::npos);
    EXPECT_LT(fast, slow);
}

TEST(Task, WaitMultipleTimes) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "for i = 1, 3 do task.wait(0.005) print('tick' .. i) end"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("tick1"));
    EXPECT_THAT(out, testing::HasSubstr("tick2"));
    EXPECT_THAT(out, testing::HasSubstr("tick3"));
}

TEST(Task, ErrorAfterWaitIsLoggedNotThrown) {
    Fixture f;

    luau::run::runLuau(
        **f.env, "task.wait(0.005) error('late boom') print('unreachable')"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("late boom"));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("unreachable")));
    EXPECT_FALSE(luau::TaskScheduler::getInstance().hasPending());
}

TEST(Task, TopLevelErrorThrows) {
    Fixture f;

    EXPECT_THROW(luau::run::runLuau(**f.env, "error('x')"), std::runtime_error);
}

TEST(Task, InheritsSecurityLevelAfterWait) {
    Fixture f;

    luau::run::runLuau(
        **f.env, "task.wait(0.005) printSecurityLevel()"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(
        out,
        testing::HasSubstr(std::format(
            "Current level: {}", static_cast<int>(luau::SecurityType::eDefault)
        ))
    );
}

TEST(Task, DeferRunsAfterCurrentCode) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env,
        "task.defer(function() print('deferred') end) print('current')"
    );
    std::string before = testing::internal::GetCapturedStdout();
    EXPECT_THAT(before, testing::HasSubstr("current"));
    EXPECT_THAT(before, testing::Not(testing::HasSubstr("deferred")));

    testing::internal::CaptureStdout();
    f.pump();
    std::string after = testing::internal::GetCapturedStdout();
    EXPECT_THAT(after, testing::HasSubstr("deferred"));
}

TEST(Task, DeferPassesArguments) {
    Fixture f;

    luau::run::runLuau(
        **f.env, "task.defer(function(a, b) print(a .. b) end, 'xx', 'yy')"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("xxyy"));
}

TEST(Task, DelayRunsAfterTime) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "task.delay(0.03, function(v) print('delayed' .. v) end, 7)"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("delayed7"));

    luau::run::runLuau(
        **f.env, "task.delay(3600, function() print('notyet') end)"
    );

    testing::internal::CaptureStdout();
    luau::TaskScheduler::getInstance().drain();
    std::string early = testing::internal::GetCapturedStdout();
    EXPECT_THAT(early, testing::Not(testing::HasSubstr("notyet")));
    EXPECT_TRUE(luau::TaskScheduler::getInstance().hasPending());
}

TEST(Task, DelayRunsInDueOrder) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "task.delay(0.04, function() print('second') end) "
        "task.delay(0.01, function() print('first') end)"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    auto first = out.find("first");
    auto second = out.find("second");
    ASSERT_NE(first, std::string::npos);
    ASSERT_NE(second, std::string::npos);
    EXPECT_LT(first, second);
}

TEST(Task, CancelDeferredPreventsRun) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local t = task.defer(function() print('shouldnotrun') end) "
        "task.cancel(t)"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("shouldnotrun")));
}

TEST(Task, CancelDelayPreventsRun) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local t = task.delay(0.01, function() print('shouldnotrun') end) "
        "task.cancel(t)"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("shouldnotrun")));
}

TEST(Task, CancelWaitingThreadStopsIt) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local t = task.spawn(function() task.wait(0.01) print('shouldnotrun') end) "
        "task.cancel(t)"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("shouldnotrun")));
}

TEST(Task, CancelFinishedThreadIsNoop) {
    Fixture f;

    EXPECT_NO_THROW(luau::run::runLuau(
        **f.env, "local t = task.spawn(function() end) task.cancel(t)"
    ));
}

TEST(Task, CancelRunningThreadErrors) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env,
        "task.spawn(function() "
        "print(pcall(task.cancel, coroutine.running())) end)"
    );
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("false"));
    EXPECT_THAT(out, testing::HasSubstr("cannot cancel a running thread"));
}

TEST(Task, DeferRejectsBadArgument) {
    Fixture f;

    EXPECT_THROW(luau::run::runLuau(**f.env, "task.defer(1)"), std::runtime_error);
}

TEST(Task, DelayRejectsMissingTime) {
    Fixture f;

    EXPECT_THROW(
        luau::run::runLuau(**f.env, "task.delay(function() end)"),
        std::runtime_error
    );
}

TEST(Task, StaleWaitTimerDoesNotResumeOtherYield) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local t = task.spawn(function() "
        "task.wait(0.05) print('woke=' .. tostring(Thing.Fired:Wait()) .. ';') "
        "end) "
        "task.spawn(t)"
    );
    EXPECT_EQ(f.fired.handlerCount(), 1u);

    testing::internal::CaptureStdout();
    f.pump();
    std::string stale = testing::internal::GetCapturedStdout();
    EXPECT_THAT(stale, testing::Not(testing::HasSubstr("woke=")));

    f.fired.fire(std::string("fired"));
    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("woke=fired;"));
}

TEST(Task, CoroutineOutlivesEnvironmentKeepsItsSecurityLevel) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local co = coroutine.create(function() "
        "print('coalive;' .. getSecurityLevel()) end) "
        "task.delay(0.02, co)"
    );
    f.holder.reset();
    lua_gc(*f.main, LUA_GCCOLLECT, 0);

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("coalive;2"));
}

TEST(Task, ScheduledThreadSurvivesGC) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "task.delay(0.02, function() print('delayalive;') end) "
        "task.defer(function() print('deferalive;') end) "
        "task.spawn(function() task.wait(0.02) print('waitalive;') end)"
    );
    f.holder.reset();
    lua_gc(*f.main, LUA_GCCOLLECT, 0);

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("delayalive;"));
    EXPECT_THAT(out, testing::HasSubstr("deferalive;"));
    EXPECT_THAT(out, testing::HasSubstr("waitalive;"));
}

TEST(Task, ResumesSuspendedCoroutineWithArguments) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env,
        "co = coroutine.create(function(a) "
        "print('a=' .. a .. ';') "
        "print('b=' .. coroutine.yield() .. ';') "
        "print('c=' .. coroutine.yield() .. ';') end) "
        "task.spawn(co, 1)"
    );
    std::string spawned = testing::internal::GetCapturedStdout();
    EXPECT_THAT(spawned, testing::HasSubstr("a=1;"));

    luau::run::runLuau(**f.env, "task.defer(co, 2)");
    testing::internal::CaptureStdout();
    f.pump();
    std::string deferred = testing::internal::GetCapturedStdout();
    EXPECT_THAT(deferred, testing::HasSubstr("b=2;"));

    luau::run::runLuau(**f.env, "task.delay(0, co, 3)");
    testing::internal::CaptureStdout();
    f.pump();
    std::string delayed = testing::internal::GetCapturedStdout();
    EXPECT_THAT(delayed, testing::HasSubstr("c=3;"));
}

TEST(Task, RejectsThreadThatIsNotSuspended) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env,
        "local done = coroutine.create(function() end) "
        "coroutine.resume(done) "
        "for _, fn in {task.spawn, task.defer} do "
        "print('dead=' .. select(2, pcall(fn, done))) end "
        "print('dead=' .. select(2, pcall(task.delay, 0, done))) "
        "task.spawn(function() local self = coroutine.running() "
        "print('running=' .. select(2, pcall(task.spawn, self))) end)"
    );
    std::string out = testing::internal::GetCapturedStdout();

    const std::string msg = "cannot resume a thread that is not suspended";
    EXPECT_EQ(count(out, "dead=" + msg), 3u);
    EXPECT_EQ(count(out, "running=" + msg), 1u);
}

TEST(Task, DelayWithNonPositiveTimeRunsOnNextDrain) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "task.delay(-1, function() print('neg;') end) "
        "task.delay(0/0, function() print('nan;') end)"
    );

    testing::internal::CaptureStdout();
    luau::TaskScheduler::getInstance().drain();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("neg;"));
    EXPECT_THAT(out, testing::HasSubstr("nan;"));
}

TEST(Task, WaitWithoutTimeEndsOnNextDrain) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "task.spawn(function() task.wait() print('none;') end) "
        "task.spawn(function() task.wait(0/0) print('nan;') end)"
    );

    testing::internal::CaptureStdout();
    luau::TaskScheduler::getInstance().drain();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("none;"));
    EXPECT_THAT(out, testing::HasSubstr("nan;"));
}

TEST(Task, WaitWhereYieldIsNotAllowedErrors) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env,
        "print(pcall(table.sort, {2, 1}, "
        "function(a, b) task.wait() return a < b end))"
    );
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("false"));
    EXPECT_THAT(out, testing::HasSubstr("task.wait: cannot yield from here"));
}

TEST(Task, DeferredArgsAreNotMixedForSameThread) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env,
        "local function show(tag, ...) "
        "print(tag .. select('#', ...) .. ':' .. "
        "table.concat({...}, ',') .. ';') "
        "end "
        "local co = coroutine.create(function() "
        "show('d=', coroutine.yield()) show('e=', coroutine.yield()) end) "
        "task.spawn(co) "
        "task.defer(co, 'a', 'b') "
        "task.delay(0, co, 'c')"
    );
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("d=2:a,b;"));
    EXPECT_THAT(out, testing::HasSubstr("e=1:c;"));
}

TEST(Task, DeferredArgsDoNotPollutePendingThreadStack) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local t = task.spawn(function() "
        "local r = table.pack(Thing.Fired:Wait()) "
        "print('w=' .. r.n .. ':' .. tostring(r[1]) .. ';') "
        "local s = table.pack(coroutine.yield()) "
        "print('y=' .. s.n .. ':' .. tostring(s[1]) .. ';') end) "
        "task.defer(t, 'x')"
    );
    f.fired.fire(std::string("fired"));

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("w=1:fired;"));
    EXPECT_THAT(out, testing::HasSubstr("y=1:x;"));
}

TEST(Task, DeferredNilArgsArePreserved) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local function show(tag, ...) local p = table.pack(...) "
        "print(tag .. p.n .. ':' .. tostring(p[1]) .. ',' .. tostring(p[2]) "
        ".. ',' .. tostring(p[3]) .. ';') end "
        "local a = coroutine.create(function() "
        "show('a=', coroutine.yield()) end) "
        "local b = coroutine.create(function() "
        "show('b=', coroutine.yield()) end) "
        "task.spawn(a) task.spawn(b) "
        "task.defer(a, nil, 'v', nil) "
        "task.delay(0, b, nil, nil) "
        "task.defer(function(...) show('f=', ...) end, nil, nil, 'w')"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("a=3:nil,v,nil;"));
    EXPECT_THAT(out, testing::HasSubstr("b=2:nil,nil,nil;"));
    EXPECT_THAT(out, testing::HasSubstr("f=3:nil,nil,w;"));
}

TEST(Task, DeferredArgsSurviveGC) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local co = coroutine.create(function() "
        "print('g=' .. coroutine.yield().k .. ';') end) "
        "task.spawn(co) "
        "task.defer(co, {k = 'alive'}) "
        "task.delay(0.02, function(t) print('h=' .. t.k .. ';') end, "
        "{k = 'kept'})"
    );
    f.holder.reset();
    lua_gc(*f.main, LUA_GCCOLLECT, 0);

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("g=alive;"));
    EXPECT_THAT(out, testing::HasSubstr("h=kept;"));
}

TEST(Task, DeferredArgsAreReleasedAfterTimer) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "weak = setmetatable({}, {__mode = 'v'}) "
        "local co = coroutine.create(function() coroutine.yield() end) "
        "task.spawn(co) "
        "weak.ran = {} weak.skipped = {} weak.fn = {} "
        "task.defer(co, weak.ran) "
        "task.defer(co, weak.skipped) "
        "task.defer(function() end, weak.fn)"
    );
    f.pump();
    lua_gc(*f.main, LUA_GCCOLLECT, 0);

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env,
        "print('left=' .. tostring(weak.ran) .. ',' .. tostring(weak.skipped) "
        ".. ',' .. tostring(weak.fn) .. ';')"
    );
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("left=nil,nil,nil;"));
}

TEST(Coroutine, ResumeSkipsStaleWaitTimer) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local t = coroutine.create(function() "
        "task.wait(0.05) print('woke=' .. tostring(Thing.Fired:Wait()) .. ';') "
        "end) "
        "coroutine.resume(t) coroutine.resume(t)"
    );
    EXPECT_EQ(f.fired.handlerCount(), 1u);

    testing::internal::CaptureStdout();
    f.pump();
    std::this_thread::sleep_for(100ms);
    f.pump();
    std::string stale = testing::internal::GetCapturedStdout();
    EXPECT_THAT(stale, testing::Not(testing::HasSubstr("woke=")));

    f.fired.fire(std::string("fired"));
    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("woke=fired;"));
    EXPECT_EQ(count(out, "woke="), 1u);
}

TEST(Coroutine, WrapSkipsStaleWaitTimer) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local w = coroutine.wrap(function() "
        "task.wait(0.05) print('woke=' .. tostring(Thing.Fired:Wait()) .. ';') "
        "end) "
        "w() w()"
    );
    EXPECT_EQ(f.fired.handlerCount(), 1u);

    testing::internal::CaptureStdout();
    f.pump();
    std::this_thread::sleep_for(100ms);
    f.pump();
    std::string stale = testing::internal::GetCapturedStdout();
    EXPECT_THAT(stale, testing::Not(testing::HasSubstr("woke=")));

    f.fired.fire(std::string("fired"));
    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("woke=fired;"));
    EXPECT_EQ(count(out, "woke="), 1u);
}

TEST(Coroutine, StaleWaitTimerSkipsCoroutineYield) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local t = coroutine.create(function() "
        "task.wait(0.05) print('woke=' .. tostring(coroutine.yield()) .. ';') "
        "end) "
        "coroutine.resume(t) coroutine.resume(t) "
        "Thing.Fired:Connect(function(v) coroutine.resume(t, v) end)"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::this_thread::sleep_for(100ms);
    f.pump();
    std::string stale = testing::internal::GetCapturedStdout();
    EXPECT_THAT(stale, testing::Not(testing::HasSubstr("woke=")));

    f.fired.fire(std::string("fired"));
    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::HasSubstr("woke=fired;"));
    EXPECT_EQ(count(out, "woke="), 1u);
}

TEST(Coroutine, StaleWaitTimerSkipsSecondWait) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "local t = coroutine.create(function() "
        "task.wait(0.05) task.wait(60) print('woke;') "
        "end) "
        "coroutine.resume(t) coroutine.resume(t)"
    );

    testing::internal::CaptureStdout();
    std::this_thread::sleep_for(100ms);
    f.pump(300ms);
    std::string stale = testing::internal::GetCapturedStdout();
    EXPECT_THAT(stale, testing::Not(testing::HasSubstr("woke;")));
}

namespace {
    std::string runChunk(lua_State* L, const std::string& src) {
        std::size_t size = 0;
        char* bc = luau_compile(src.data(), src.size(), nullptr, &size);
        int loaded = luau_load(L, "=depth", bc, size, 0);
        std::free(bc);
        if (loaded != 0 || lua_pcall(L, 0, 1, 0) != 0) {
            const char* msg = lua_tostring(L, -1);
            std::string err = std::string("error: ") + (msg ? msg : "?");
            lua_pop(L, 1);
            return err;
        }
        const char* s = lua_tostring(L, -1);
        std::string out = s ? s : "(not a string)";
        lua_pop(L, 1);
        return out;
    }
}

TEST(Coroutine, NestedResumeDepthMatchesBuiltin) {
    const std::string src =
        "local rd, rerr = 0, nil\n"
        "local function r()\n"
        "rd += 1\n"
        "local ok, e = coroutine.resume(coroutine.create(r))\n"
        "if not ok and rerr == nil then rerr = e end end\n"
        "r()\n"
        "local wd = 0\n"
        "local function w() wd += 1 coroutine.wrap(w)() end\n"
        "local _, werr = pcall(w)\n"
        "return rd .. ',' .. wd .. ';' .. tostring(rerr) .. ';' ..\n"
        "tostring(werr)";

    lua_State* raw = luaL_newstate();
    luaL_openlibs(raw);
    std::string expected = runChunk(raw, src);
    lua_close(raw);

    luau::State engine;
    std::string actual = runChunk(*engine, src);

    EXPECT_EQ(count(expected, "C stack overflow"), 2u) << expected;
    EXPECT_EQ(actual, expected);
}
