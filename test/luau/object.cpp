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
        Property<int> secretRead{7};
        Property<int> guardedWrite{9};
        int calls = 0;
    };

    int thing_greet(lua_State* L) {
        auto* self = static_cast<Thing*>(luau::checkObjectInstance(L, 1));
        const char* who = luaL_checkstring(L, 2);

        std::string s = std::format("hello {} #{}", who, ++self->calls);
        lua_pushlstring(L, s.data(), s.size());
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

    f.run("task.delay(0, function() end)");  // 스크립트가 먼저 한 번 읽는다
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

    EXPECT_THAT(f.error("setmetatable(Thing, {})"), testing::Not(testing::IsEmpty()));
}

TEST(Object, RegisteringAgainOnAThreadWorks) {
    Fixture f;

    luau::Environment env(f.main);
    luau::sandbox(env);
    luau::registerObject(*env, f.info);

    testing::internal::CaptureStdout();
    luau::run::runLuau(*env, "print('v=' .. Thing.count)");
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("v=5"));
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
