#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;
import property;

namespace {
    struct Thing {
        Property<int> count{5};
        Property<std::string> label{"abc"};
        Property<bool> flag{true};
        Property<double> ratio{1.5};
        Property<short> small{1};
        Property<long long> big{2};
        Property<float> single{0.5f};
        Property<int> secretRead{7};
        Property<int> guardedWrite{9};
        int calls = 0;
    };

    int thing_greet(lua_State* L) {
        auto* self =
            static_cast<Thing*>(luau::checkObjectInstance(L, 1, "Thing"));
        const char* who = luaL_checkstring(L, 2);

        std::string s = std::format("hello {} #{}", who, ++self->calls);
        lua_pushlstring(L, s.data(), s.size());
        return 1;
    }

    int thing_hi(lua_State* L) {
        auto* self =
            static_cast<Thing*>(luau::checkObjectInstance(L, 1, "Thing"));
        lua_pushfstring(L, "hi %d", ++self->calls);
        return 1;
    }

    int thing_privileged(lua_State* L) {
        lua_pushstring(L, "ok");
        return 1;
    }

    struct Fixture {
        Thing thing;
        luau::objRegInfo info;
        luau::State main;
        std::optional<luau::Environment> holder;

        explicit Fixture(
            luau::SecurityType level = luau::SecurityType::eDefault
        )
            : main(level) {
            info = luau::objRegInfo{
                .name = "Thing",
                .instance = &thing,
                .methods =
                    {luau::funcRegInfo{
                         .name = "greet",
                         .reqLevel = luau::SecurityType::eNone,
                         .func = thing_greet
                     },
                     luau::funcRegInfo{
                         .name = "privileged",
                         .reqLevel = luau::SecurityType::ePlugin,
                         .func = thing_privileged
                     }},
                .properties = {
                    luau::prop<int>{"count", luau::SecurityType::eNone,
                                    luau::SecurityType::eNone, &thing.count},
                    luau::prop<std::string>{"label", luau::SecurityType::eNone,
                                            luau::SecurityType::eNone,
                                            &thing.label},
                    luau::prop<bool>{"flag", luau::SecurityType::eNone,
                                     luau::SecurityType::eNone, &thing.flag},
                    luau::prop<double>{"ratio", luau::SecurityType::eNone,
                                       luau::SecurityType::eNone, &thing.ratio},
                    luau::prop<short>{"small", luau::SecurityType::eNone,
                                      luau::SecurityType::eNone, &thing.small},
                    luau::prop<long long>{"big", luau::SecurityType::eNone,
                                          luau::SecurityType::eNone,
                                          &thing.big},
                    luau::prop<float>{"single", luau::SecurityType::eNone,
                                      luau::SecurityType::eNone,
                                      &thing.single},
                    luau::prop<int>{"secretRead", luau::SecurityType::ePlugin,
                                    luau::SecurityType::eNone,
                                    &thing.secretRead},
                    luau::prop<int>{"guardedWrite", luau::SecurityType::eNone,
                                    luau::SecurityType::ePlugin,
                                    &thing.guardedWrite},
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
    };
}

TEST(Object, ReadsProperties) {
    Fixture f;

    std::string out = f.run(
        "print('v=' .. Thing.count .. ',' .. Thing.label .. ',' .. "
        "tostring(Thing.flag) .. ',' .. Thing.ratio)"
    );

    EXPECT_THAT(out, testing::HasSubstr("v=5,abc,true,1.5"));
}

TEST(Object, WritesProperties) {
    Fixture f;

    f.run("Thing.count = 42 Thing.label = 'xyz' Thing.flag = false Thing.ratio = 2.25");

    EXPECT_EQ(static_cast<int>(f.thing.count), 42);
    EXPECT_EQ(static_cast<std::string>(f.thing.label), "xyz");
    EXPECT_EQ(static_cast<bool>(f.thing.flag), false);
    EXPECT_EQ(static_cast<double>(f.thing.ratio), 2.25);
}

TEST(Object, SetterAndGetterHooksAreUsed) {
    Fixture f;

    int setterCalls = 0;
    f.thing.count.bindSet([&](const int&, const int& req) {
        setterCalls++;
        return req * 2;
    });
    f.thing.label.bindGet([](const std::string& v) { return v + "!"; });

    std::string out = f.run("Thing.count = 10 print('v=' .. Thing.count .. Thing.label)");

    EXPECT_EQ(setterCalls, 1);
    EXPECT_THAT(out, testing::HasSubstr("v=20abc!"));
}

TEST(Object, ReadsSeeLaterChangesNotACachedValue) {
    Fixture f;

    std::string out = f.run(
        "local a = Thing.count Thing.count = 11 local b = Thing.count "
        "for i = 1, 3 do Thing.count = Thing.count + 1 end "
        "print('r=' .. a .. ',' .. b .. ',' .. Thing.count)"
    );

    EXPECT_THAT(out, testing::HasSubstr("r=5,11,14"));
}

TEST(Object, ReadsSeeChangesMadeByNativeCode) {
    Fixture f;

    f.run("print('first=' .. Thing.count)");
    f.thing.count = 99;

    EXPECT_THAT(f.run("print('second=' .. Thing.count)"), testing::HasSubstr("second=99"));
}

TEST(Object, RejectsWrongTypes) {
    Fixture f;

    EXPECT_THAT(f.error("Thing.count = 'x'"), testing::HasSubstr("number expected"));
    EXPECT_THAT(f.error("Thing.label = {}"), testing::HasSubstr("string expected"));
    EXPECT_THAT(f.error("Thing.flag = 1"), testing::HasSubstr("boolean expected"));
}

TEST(Object, IntegerPropertyRejectsFractionAndRange) {
    Fixture f;

    EXPECT_THAT(f.error("Thing.count = 1.5"), testing::HasSubstr("integer"));
    EXPECT_THAT(f.error("Thing.count = 3000000000"), testing::HasSubstr("out of range"));
    EXPECT_THAT(f.error("Thing.count = 0/0"), testing::HasSubstr("integer"));
    EXPECT_EQ(static_cast<int>(f.thing.count), 5);
}

TEST(Object, IntPropertyBounds) {
    Fixture f;

    f.run("Thing.count = -2^31");
    EXPECT_EQ(static_cast<int>(f.thing.count), std::numeric_limits<int>::min());
    f.run("Thing.count = 2^31 - 1");
    EXPECT_EQ(static_cast<int>(f.thing.count), std::numeric_limits<int>::max());

    EXPECT_THAT(
        f.error("Thing.count = 2^31"),
        testing::HasSubstr("integer out of range")
    );
    EXPECT_THAT(
        f.error("Thing.count = -2^31 - 1"),
        testing::HasSubstr("integer out of range")
    );
    EXPECT_THAT(
        f.error("Thing.count = math.huge"),
        testing::HasSubstr("integer out of range")
    );
    EXPECT_THAT(
        f.error("Thing.count = -math.huge"),
        testing::HasSubstr("integer out of range")
    );
    EXPECT_THAT(
        f.error("Thing.count = 0/0"), testing::HasSubstr("expected an integer")
    );
    EXPECT_EQ(static_cast<int>(f.thing.count), std::numeric_limits<int>::max());
}

TEST(Object, ShortPropertyBounds) {
    Fixture f;

    f.run("Thing.small = -32768");
    EXPECT_EQ(static_cast<short>(f.thing.small), -32768);
    f.run("Thing.small = 32767");
    EXPECT_EQ(static_cast<short>(f.thing.small), 32767);

    EXPECT_THAT(
        f.error("Thing.small = 32768"),
        testing::HasSubstr("integer out of range")
    );
    EXPECT_THAT(
        f.error("Thing.small = 40000"),
        testing::HasSubstr("integer out of range")
    );
    EXPECT_THAT(
        f.error("Thing.small = -32769"),
        testing::HasSubstr("integer out of range")
    );
    EXPECT_THAT(
        f.error("Thing.small = 1.5"), testing::HasSubstr("expected an integer")
    );
    EXPECT_EQ(static_cast<short>(f.thing.small), 32767);
    EXPECT_THAT(
        f.run("print('s=' .. Thing.small)"), testing::HasSubstr("s=32767")
    );
}

TEST(Object, LongLongPropertyLosesPrecisionPast2To53) {
    Fixture f;

    f.run("Thing.big = 2^53 + 1");
    EXPECT_EQ(static_cast<long long>(f.thing.big), 1LL << 53);

    f.thing.big = (1LL << 53) + 1;
    EXPECT_THAT(f.run("print('eq=' .. tostring(Thing.big == 2^53))"),
                testing::HasSubstr("eq=true"));

    f.run("Thing.big = -2^63");
    EXPECT_EQ(static_cast<long long>(f.thing.big),
              std::numeric_limits<long long>::min());
    EXPECT_THAT(
        f.error("Thing.big = 2^63"), testing::HasSubstr("integer out of range")
    );
    EXPECT_THAT(
        f.error("Thing.big = math.huge"),
        testing::HasSubstr("integer out of range")
    );
    EXPECT_THAT(
        f.error("Thing.big = 0/0"), testing::HasSubstr("expected an integer")
    );
    EXPECT_EQ(static_cast<long long>(f.thing.big),
              std::numeric_limits<long long>::min());
}

TEST(Object, FloatPropertyStoresSinglePrecision) {
    Fixture f;

    f.run("Thing.single = 0.1");
    EXPECT_EQ(static_cast<float>(f.thing.single), 0.1f);
    EXPECT_THAT(
        f.run("print('eq=' .. tostring(Thing.single == 0.1) .. ',' .. "
              "tostring(math.abs(Thing.single - 0.1) < 1e-7))"),
        testing::HasSubstr("eq=false,true")
    );

    f.run("Thing.single = 2.5");
    EXPECT_EQ(static_cast<float>(f.thing.single), 2.5f);
    EXPECT_THAT(
        f.error("Thing.single = 'x'"), testing::HasSubstr("number expected")
    );
    EXPECT_EQ(static_cast<float>(f.thing.single), 2.5f);
}

TEST(Object, FloatPropertySaturatesOutOfRange) {
    Fixture f;
    constexpr float kMax = std::numeric_limits<float>::max();
    constexpr float kInf = std::numeric_limits<float>::infinity();
    auto stored = [&](const std::string& expr) {
        f.run("Thing.single = " + expr);
        return static_cast<float>(f.thing.single);
    };
    const std::string edge = "((2 - 2^-24) * 2^127)";

    EXPECT_EQ(stored("1e39"), kInf);
    EXPECT_EQ(stored("-1e39"), -kInf);
    EXPECT_EQ(stored("3.4028235e38"), kMax);
    EXPECT_EQ(stored("-3.4028235e38"), -kMax);
    EXPECT_EQ(stored(edge + " - 2^75"), kMax);
    EXPECT_EQ(stored("-(" + edge + " - 2^75)"), -kMax);
    EXPECT_EQ(stored(edge), kInf);
    EXPECT_EQ(stored("-" + edge), -kInf);
    EXPECT_EQ(stored(edge + " + 2^75"), kInf);
    EXPECT_EQ(stored("math.huge"), kInf);
    EXPECT_EQ(stored("-math.huge"), -kInf);
    EXPECT_TRUE(std::isnan(stored("0/0")));
    EXPECT_THAT(
        f.run("print('nan=' .. tostring(Thing.single ~= Thing.single))"),
        testing::HasSubstr("nan=true")
    );
}

TEST(Object, ReadLevelIsEnforced) {
    Fixture f(luau::SecurityType::eDefault);

    EXPECT_THAT(f.error("print(Thing.secretRead)"), testing::HasSubstr("Cannot read"));
}

TEST(Object, WriteLevelIsEnforced) {
    Fixture f(luau::SecurityType::eDefault);

    EXPECT_THAT(f.error("Thing.guardedWrite = 1"), testing::HasSubstr("Cannot write"));
    EXPECT_EQ(static_cast<int>(f.thing.guardedWrite), 9);
}

TEST(Object, HigherLevelCanAccess) {
    Fixture f(luau::SecurityType::ePlugin);

    EXPECT_THAT(f.run("print('v=' .. Thing.secretRead)"), testing::HasSubstr("v=7"));
    f.run("Thing.guardedWrite = 1");
    EXPECT_EQ(static_cast<int>(f.thing.guardedWrite), 1);
}

TEST(Object, UnknownMemberIsAnError) {
    Fixture f;

    EXPECT_THAT(f.error("print(Thing.nope)"), testing::HasSubstr("not a valid member of Thing"));
    EXPECT_THAT(f.error("Thing.nope = 1"), testing::HasSubstr("not a valid member of Thing"));
    EXPECT_THAT(f.error("print(Thing[true])"), testing::HasSubstr("must be a string"));
}

TEST(Object, CannotOverwriteMethod) {
    Fixture f;

    EXPECT_THAT(f.error("Thing.greet = 1"), testing::HasSubstr("cannot assign to method"));
}

TEST(Object, MethodCallGetsInstance) {
    Fixture f;

    std::string out = f.run("print(Thing:greet('bob')) print(Thing:greet('amy'))");

    EXPECT_THAT(out, testing::HasSubstr("hello bob #1"));
    EXPECT_THAT(out, testing::HasSubstr("hello amy #2"));
    EXPECT_EQ(f.thing.calls, 2);
}

TEST(Object, MethodWithoutSelfIsRejected) {
    Fixture f;

    EXPECT_THAT(f.error("Thing.greet('bob')"), testing::HasSubstr("object expected"));
    EXPECT_THAT(f.error("Thing.greet({}, 'bob')"), testing::HasSubstr("object expected"));
}

TEST(Object, MethodSecurityLevelIsEnforced) {
    Fixture low(luau::SecurityType::eDefault);
    EXPECT_THAT(low.error("Thing:privileged()"), testing::HasSubstr("Cannot access"));

    Fixture high(luau::SecurityType::ePlugin);
    EXPECT_THAT(high.run("print(Thing:privileged())"), testing::HasSubstr("ok"));
}

TEST(Object, TypeofAndTostring) {
    Fixture f;

    std::string out = f.run("print('t=' .. typeof(Thing) .. ',' .. tostring(Thing))");

    EXPECT_THAT(out, testing::HasSubstr("t=Thing,Thing"));
}

TEST(Object, MetatableIsLocked) {
    Fixture f;

    std::string out = f.run("print(getmetatable(Thing))");
    EXPECT_THAT(out, testing::HasSubstr("The metatable is locked"));
}

TEST(Object, RegisteringOnAThreadIsVisibleOnlyThere) {
    Fixture f;
    luau::State main(luau::SecurityType::eDefault);
    luau::global::registerDefaultFunctions(*main);
    luau::library::registerDefaultLibraries(*main);
    luau::sandbox(main);

    luau::Environment env(main);
    luau::sandbox(env);
    luau::registerObject(*env, f.info);
    luau::Environment other(main);
    luau::sandbox(other);

    testing::internal::CaptureStdout();
    luau::run::runLuau(*env, "print('v=' .. Thing.count)");
    luau::run::runLuau(*other, "print('other=' .. typeof(Thing))");
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("v=5"));
    EXPECT_THAT(out, testing::HasSubstr("other=nil"));
}

TEST(Object, ReregisteringSameNameWithNewInfoDoesNotMixInfos) {
    Fixture f;
    Thing next;
    next.count = 50;
    luau::Event moved;
    luau::objRegInfo info{
        .name = "Thing",
        .instance = &next,
        .methods = {luau::funcRegInfo{
            .name = "greet",
            .reqLevel = luau::SecurityType::eNone,
            .func = thing_hi
        }},
        .properties = {luau::prop<int>{
            "count",
            luau::SecurityType::eNone,
            luau::SecurityType::eNone,
            &next.count
        }},
        .events = {luau::eventProp{"Moved", luau::SecurityType::eNone, &moved}}
    };

    luau::Environment env(f.main);
    luau::sandbox(env);
    luau::run::runLuau(*env, "old = Thing");
    luau::registerObject(*env, info);

    std::string err;
    testing::internal::CaptureStdout();
    try {
        luau::run::runLuau(
            *env,
            "print('new=' .. Thing:greet() .. ',' .. Thing.count) "
            "print('old=' .. old:greet('bob') .. ',' .. old.count) "
            "Thing.count = 51 old.count = 6 "
            "Thing.Moved:Connect(function() end) "
            "print('newlabel=' .. "
            "tostring(pcall(function() return Thing.label end))) "
            "print('oldmoved=' .. "
            "tostring(pcall(function() return old.Moved end)))"
        );
    } catch (const std::exception& e) {
        err = e.what();
    }
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_EQ(err, "");
    EXPECT_THAT(out, testing::HasSubstr("new=hi 1,50"));
    EXPECT_THAT(out, testing::HasSubstr("old=hello bob #1,5"));
    EXPECT_THAT(out, testing::HasSubstr("newlabel=false"));
    EXPECT_THAT(out, testing::HasSubstr("oldmoved=false"));
    EXPECT_EQ(next.calls, 1);
    EXPECT_EQ(f.thing.calls, 1);
    EXPECT_EQ(static_cast<int>(next.count), 51);
    EXPECT_EQ(static_cast<int>(f.thing.count), 6);
    EXPECT_EQ(moved.handlerCount(), 1u);
}

TEST(Object, WorksInsideCoroutinesAndKeepsLevel) {
    Fixture f(luau::SecurityType::eDefault);

    std::string out = f.run(
        "task.spawn(function() Thing.count = 8 print('v=' .. Thing.count) end)"
    );
    EXPECT_THAT(out, testing::HasSubstr("v=8"));

    EXPECT_THAT(
        f.run("task.spawn(function() print(pcall(function() return Thing.secretRead end)) end)"),
        testing::HasSubstr("false")
    );
}

TEST(Object, DefaultObjectsRegisterWithoutError) {
    luau::State main(luau::SecurityType::eDefault);
    EXPECT_NO_THROW(luau::object::registerDefaultObjects(*main));
}
