#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;

using luau::Capability;
using luau::SecurityType;
using testing::AllOf;
using testing::HasSubstr;

namespace {
    struct FakePower : luau::object::LuauPower {
        luau::object::PowerInfo info() const override {
            return {luau::object::PowerState::Charging, 42, -1};
        }
    };

    struct FakeShortcuts : luau::object::LuauGlobalShortcut {
        bool supported() const override { return true; }
        bool add(std::string_view) override { return true; }
        bool remove(std::string_view) override { return false; }
        bool contains(std::string_view) const override { return false; }
        void clear() override {}
    };

    struct FakeClipboard : luau::object::LuauClipboard {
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
        ),
        AllOf(
            HasSubstr("Engine\tPower\t42\tEnum.PowerState.Charging"),
            HasSubstr("clip")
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
            "a == engine:GetService('Clipboard'))"
        ),
        HasSubstr("true\ttrue\tfalse")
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
        low.run("print(engine:GetService('Power').Percent)"),
        HasSubstr("42")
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

TEST(Engine, AddRejectsUnknownServices) {
    luau::State main(SecurityType::eDefault);
    luau::objRegInfo bogus{.name = "Camera"};
    EXPECT_THROW(luau::object::addService(*main, bogus), std::invalid_argument);
}
