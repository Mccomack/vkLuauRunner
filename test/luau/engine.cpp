#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;
import projinfo;

using luau::Capability;
using luau::SecurityType;
using testing::AllOf;
using testing::HasSubstr;

namespace {
    struct FakePower : luau::object::PowerBackend {
        luau::object::PowerInfo info() const override {
            return {luau::object::PowerState::Charging, 42, -1};
        }
    };

    struct FakeShortcuts : luau::object::GlobalShortcutBackend {
        bool supported() const override { return true; }
        bool add(std::string_view) override { return true; }
        bool remove(std::string_view) override { return false; }
        bool contains(std::string_view) const override { return false; }
        void clear() override {}
    };

    struct FakeClipboard : luau::object::ClipboardBackend {
        bool hasText() const override { return true; }
        std::string text() const override { return "clip"; }
        void setText(const std::string&) override {}
        void clear() override {}
        std::optional<luau::object::ClipboardImage> image() const override {
            return std::nullopt;
        }
        void setImage(luau::object::ClipboardImage) override {}
        std::vector<std::string> formats() const override { return {}; }
    };

    // Logger 줄 형식: "<시각>[ <수준>] [<파일>:<줄>]: <내용>"
    bool hasLevel(const std::string& out, std::string_view level) {
        return out.find(std::format(" {} [", level)) != std::string::npos;
    }

    struct Fixture {
        FakePower power;
        luau::object::PowerObject powerObject{power};
        FakeShortcuts shortcuts;
        luau::object::GlobalShortcutObject shortcutObject{shortcuts};
        FakeClipboard clipboard;
        luau::object::ClipboardObject clipboardObject{clipboard};
        std::unique_ptr<luau::State> main;

        explicit Fixture(
            SecurityType level = SecurityType::eDefault,
            std::uint32_t caps = 0
        )
            : main(std::make_unique<luau::State>(level, caps)) {
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::object::registerDefaultObjects(**main);
            luau::object::addService(**main, powerObject.info());
            luau::object::addService(**main, shortcutObject.info());
            luau::object::addService(**main, clipboardObject.info());
            luau::sandbox(*main);
        }

        std::string run(const std::string& src) {
            luau::Environment env(*main);
            luau::sandbox(env);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(*env, src);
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

TEST(Engine, GetServiceReturnsInstalledServices) {
    Fixture f;
    EXPECT_THAT(
        f.run(
            "local p = engine:GetService('Power') "
            "print(typeof(engine), p, p.Percent, p.State) "
            "print(engine:GetService('Clipboard'):GetText()) "
            "print(engine:GetService('Log'), typeof(engine:GetService('Log')))"
        ),
        AllOf(
            HasSubstr("Engine\tPower\t42\tEnum.PowerState.Charging"),
            HasSubstr("clip"),
            HasSubstr("Log\tLog")
        )
    );
}

TEST(Engine, UnknownNamesAreArgumentErrors) {
    Fixture f;
    EXPECT_THAT(
        f.error("engine:GetService('Camera')"),
        AllOf(
            HasSubstr("invalid argument #2"),
            HasSubstr("unknown service 'Camera'")
        )
    );
    EXPECT_THAT(f.error("engine:GetService('power')"), HasSubstr("unknown service"));
    EXPECT_THAT(f.error("engine:GetService()"), HasSubstr("string expected"));
    EXPECT_THAT(f.error("engine.GetService('Power')"), HasSubstr("invalid argument #1"));
}

TEST(Engine, KnownButUninstalledServiceIsAnError) {
    Fixture f;
    EXPECT_THAT(
        f.error("engine:GetService('Gamepad')"),
        HasSubstr("service 'Gamepad' is not available")
    );
    EXPECT_THAT(
        f.error("engine:GetService('Notification')"),
        HasSubstr("service 'Notification' is not available")
    );
    EXPECT_THAT(
        f.error("engine:GetService('Dialog')"),
        HasSubstr("service 'Dialog' is not available")
    );
}

TEST(Engine, SameServiceIsTheSameUserdata) {
    Fixture f;
    EXPECT_THAT(
        f.run(
            "local a, b = engine:GetService('Power'), engine:GetService('Power') "
            "print(rawequal(a, b), a == b, "
            "rawequal(engine:GetService('Log'), engine:GetService('Log')), "
            "a == engine:GetService('Clipboard'))"
        ),
        HasSubstr("true\ttrue\ttrue\tfalse")
    );

    luau::Environment a(*f.main);
    luau::Environment b(*f.main);
    luau::sandbox(a);
    luau::sandbox(b);
    luau::run::runLuau(*a, "return engine:GetService('Power')");
    luau::run::runLuau(*b, "return engine:GetService('Power')");
    ASSERT_EQ(lua_gettop(*a), 1);
    ASSERT_EQ(lua_gettop(*b), 1);
    lua_xmove(*b, *a, 1);
    EXPECT_TRUE(lua_rawequal(*a, -1, -2));
}

TEST(Engine, ServicesAreNotGlobals) {
    Fixture f;
    EXPECT_THAT(
        f.run(
            "print(Clipboard, Power, GlobalShortcut, Gamepad, Notification, Log, "
            "Engine, Dialog)"
        ),
        HasSubstr("nil\tnil\tnil\tnil\tnil\tnil\tnil\tnil")
    );
}

TEST(Engine, EngineCannotBeModified) {
    Fixture f;
    EXPECT_THAT(f.error("engine.GetService = nil"), HasSubstr("cannot assign"));
    EXPECT_THAT(f.error("engine.Power = 1"), HasSubstr("not a valid member"));
}

TEST(Engine, GetServiceChecksLevel) {
    Fixture low(SecurityType::eUntrusted);
    EXPECT_THAT(
        low.error("engine:GetService('Clipboard')"),
        AllOf(
            HasSubstr("Cannot get service 'Clipboard'"),
            HasSubstr("required level: 2, current level: 1")
        )
    );
    EXPECT_THAT(
        low.run("print(engine:GetService('Power').Percent, engine:GetService('Log'))"),
        HasSubstr("42\tLog")
    );

    Fixture none(SecurityType::eNone);
    EXPECT_THAT(none.run("print(engine:GetService('Power').Percent)"), HasSubstr("42"));
}

TEST(Engine, GlobalShortcutNeedsShortcutPermission) {
    Fixture plain;
    EXPECT_THAT(
        plain.error("engine:GetService('GlobalShortcut')"),
        AllOf(
            HasSubstr("Cannot get service 'GlobalShortcut'"),
            HasSubstr("required level: 3, current level: 2"),
            HasSubstr("permission: \"shortcut\"")
        )
    );

    Fixture granted(
        SecurityType::eDefault, static_cast<std::uint32_t>(Capability::eShortcut)
    );
    EXPECT_THAT(
        granted.run("print(engine:GetService('GlobalShortcut'):Register('A'))"),
        HasSubstr("true")
    );

    Fixture plugin(SecurityType::ePlugin);
    EXPECT_THAT(
        plugin.run("print(engine:GetService('GlobalShortcut').Supported)"),
        HasSubstr("true")
    );

    Fixture untrusted(
        SecurityType::eUntrusted, static_cast<std::uint32_t>(Capability::eShortcut)
    );
    EXPECT_THAT(
        untrusted.error("engine:GetService('GlobalShortcut')"),
        HasSubstr("Cannot get service")
    );
}

TEST(Engine, LogWritesEachLevelLikePrint) {
    Fixture f;
    std::string debug = f.run("engine:GetService('Log'):Debug('d', 1)");
    std::string info = f.run("engine:GetService('Log'):Info('i', nil, true)");
    std::string warn = f.run("engine:GetService('Log'):Warn('w')");
    std::string error = f.run("engine:GetService('Log'):Error('e') print('after')");

    if constexpr (project::isDebugBuild) {
        EXPECT_TRUE(hasLevel(debug, "DEBUG"));
        EXPECT_THAT(debug, HasSubstr("d\t1\n"));
    }

    EXPECT_FALSE(hasLevel(info, "Warn"));
    EXPECT_FALSE(hasLevel(info, "Error"));
    EXPECT_FALSE(hasLevel(info, "DEBUG"));
    EXPECT_THAT(info, HasSubstr("]: i\tnil\ttrue\n"));

    EXPECT_TRUE(hasLevel(warn, "Warn"));
    EXPECT_THAT(warn, HasSubstr("]: w\n"));

    EXPECT_TRUE(hasLevel(error, "Error"));
    EXPECT_THAT(error, HasSubstr("]: e\n"));
    EXPECT_THAT(error, HasSubstr("after"));

    EXPECT_THAT(f.run("engine:GetService('Log'):Warn()"), testing::EndsWith("]: \n"));
}

TEST(Engine, LogNeedsMethodCallAndWorksAtAnyLevel) {
    Fixture f;
    EXPECT_THAT(f.error("engine:GetService('Log').Info('x')"), HasSubstr("invalid argument #1"));
    EXPECT_THAT(
        f.error("engine:GetService('Log').Info(engine:GetService('Power'))"),
        HasSubstr("Log expected")
    );

    Fixture none(SecurityType::eNone);
    EXPECT_TRUE(hasLevel(none.run("engine:GetService('Log'):Warn('x')"), "Warn"));
}

TEST(Engine, DefaultObjectsProvideEngineWithLog) {
    luau::State main(SecurityType::eDefault);
    luau::global::registerDefaultFunctions(*main);
    luau::object::registerDefaultObjects(*main);
    luau::sandbox(main);
    luau::Environment env(main);
    luau::sandbox(env);

    testing::internal::CaptureStdout();
    luau::run::runLuau(*env, "engine:GetService('Log'):Info('hello')");
    EXPECT_THAT(testing::internal::GetCapturedStdout(), HasSubstr("hello"));

    luau::Environment env2(main);
    luau::sandbox(env2);
    EXPECT_THROW(
        luau::run::runLuau(*env2, "engine:GetService('Power')"), std::runtime_error
    );
}

TEST(Engine, AddRejectsUnknownServices) {
    luau::State main(SecurityType::eDefault);
    luau::objRegInfo bogus{.name = "Camera"};
    EXPECT_THROW(luau::object::addService(*main, bogus), std::invalid_argument);
}

namespace {
    // Clipboard(eDefault)를 지연 생성하는 State 하나
    struct LazyFixture {
        FakeClipboard clipboard;
        int made = 0;
        bool fail = false;
        luau::service::Lazy<luau::object::ClipboardObject> service{[this] {
            made++;
            if (fail)
                throw std::runtime_error("clipboard backend is down");
            return std::make_unique<luau::object::ClipboardObject>(clipboard);
        }};
        std::unique_ptr<luau::State> main;

        LazyFixture()
            : main(std::make_unique<luau::State>(SecurityType::eDefault)) {
            addTo(**main);
            luau::sandbox(*main);
        }

        void addTo(lua_State* L) {
            luau::global::registerDefaultFunctions(L);
            luau::object::addService(L, "Clipboard", service.factory());
        }

        std::string run(SecurityType level, const std::string& src) {
            luau::Environment env(*main, level);
            luau::sandbox(env);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(*env, src);
            } catch (const std::exception& e) {
                testing::internal::GetCapturedStdout();
                return std::string("error: ") + e.what();
            }
            return testing::internal::GetCapturedStdout();
        }
    };
}

TEST(Engine, LazyServiceIsCreatedOnceOnFirstGetService) {
    LazyFixture f;
    EXPECT_EQ(f.made, 0);
    EXPECT_EQ(f.service.find(), nullptr);

    EXPECT_THAT(
        f.run(
            SecurityType::eDefault,
            "local a = engine:GetService('Clipboard') "
            "print(rawequal(a, engine:GetService('Clipboard')), a:GetText())"
        ),
        HasSubstr("true\tclip")
    );
    f.run(SecurityType::eDefault, "engine:GetService('Clipboard')");
    EXPECT_EQ(f.made, 1);
    EXPECT_NE(f.service.find(), nullptr);

    luau::State other(SecurityType::eDefault);
    f.addTo(*other);
    luau::Environment env(other);
    luau::run::runLuau(*env, "assert(engine:GetService('Clipboard'))");
    EXPECT_EQ(f.made, 1);
}

TEST(Engine, RefusedGetServiceCreatesNothing) {
    LazyFixture f;
    EXPECT_THAT(
        f.run(SecurityType::eUntrusted, "engine:GetService('Clipboard')"),
        HasSubstr("Cannot get service 'Clipboard'")
    );
    EXPECT_EQ(f.made, 0);
    EXPECT_EQ(f.service.find(), nullptr);
}

TEST(Engine, CachedServiceIsStillRefusedToLowLevel) {
    LazyFixture f;
    f.run(SecurityType::eDefault, "engine:GetService('Clipboard')");
    ASSERT_EQ(f.made, 1);

    EXPECT_THAT(
        f.run(SecurityType::eUntrusted, "engine:GetService('Clipboard')"),
        HasSubstr("Cannot get service 'Clipboard'")
    );
}

TEST(Engine, FailedFactoryIsScriptErrorAndRetries) {
    LazyFixture f;
    f.fail = true;
    EXPECT_THAT(
        f.run(SecurityType::eDefault, "engine:GetService('Clipboard')"),
        HasSubstr("clipboard backend is down")
    );
    EXPECT_EQ(f.service.find(), nullptr);

    f.fail = false;
    EXPECT_THAT(
        f.run(
            SecurityType::eDefault,
            "print(engine:GetService('Clipboard'):HasText())"
        ),
        HasSubstr("true")
    );
    EXPECT_EQ(f.made, 2);
}
