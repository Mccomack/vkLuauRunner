#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;
import vfs;

using namespace std::chrono_literals;
using luau::Capability;
using luau::SecurityType;
using testing::HasSubstr;

namespace fs = std::filesystem;

namespace {
    // Logger 접두어("<시각> [파일:줄]: ") 제거
    std::string strip(const std::string& s) {
        static const std::regex prefix(R"(\d{4}-\d\d-\d\dT[\d:.]+Z \[[^\]]*\]: )");
        return std::regex_replace(s, prefix, "");
    }

    struct FakeShortcuts : luau::object::GlobalShortcutBackend {
        std::set<std::string> registered;

        bool supported() const override { return true; }
        bool add(std::string_view a) override {
            return registered.emplace(a).second;
        }
        bool remove(std::string_view a) override {
            return registered.erase(std::string(a)) > 0;
        }
        bool contains(std::string_view a) const override {
            return registered.contains(std::string(a));
        }
        void clear() override { registered.clear(); }
    };

    std::uint32_t mask(std::initializer_list<Capability> caps) {
        std::uint32_t m = 0;
        for (Capability c : caps)
            m |= static_cast<std::uint32_t>(c);
        return m;
    }

    struct Fixture {
        FakeShortcuts fake;
        luau::object::GlobalShortcutObject shortcuts{fake};
        std::unique_ptr<luau::State> main;
        std::shared_ptr<VFS> vfs;

        explicit Fixture(
            std::uint32_t caps,
            SecurityType level = SecurityType::eDefault
        )
            : main(std::make_unique<luau::State>(level, caps)) {
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::object::addService(**main, shortcuts.info());
            luau::sandbox(*main);
        }

        // handOver: GetService 없이 핸들을 전역으로 넘김
        std::string run(const std::string& src, bool handOver = false) {
            luau::Environment env(*main);
            luau::sandbox(env);
            env.envData->vfs = vfs;
            if (handOver) {
                luau::pushObject(*env, shortcuts.info());
                lua_setglobal(*env, "GlobalShortcut");
            }
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(*env, src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return strip(testing::internal::GetCapturedStdout());
        }

        std::string error(const std::string& src, bool handOver = false) {
            try {
                run(src, handOver);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        static std::string pump(std::chrono::milliseconds limit = 10s) {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (std::chrono::steady_clock::now() < end) {
                s.drain();
                if (luau::library::processLiveChildren() == 0 &&
                    !s.hasPending())
                    break;
                std::this_thread::sleep_for(1ms);
            }
            return strip(testing::internal::GetCapturedStdout());
        }
    };

    constexpr const char* kShortcutCalls[] = {
        "GlobalShortcut:Register('Ctrl+Alt+K')",
        "GlobalShortcut:Unregister('Ctrl+Alt+K')",
        "GlobalShortcut:UnregisterAll()",
        "GlobalShortcut:IsRegistered('Ctrl+Alt+K')",
    };

    constexpr const char* kGetShortcut =
        "local GlobalShortcut = engine:GetService('GlobalShortcut') ";
}

TEST(Permissions, NamesMapToCapabilities) {
    EXPECT_EQ(luau::capabilityByName("process"), Capability::eProcess);
    EXPECT_EQ(luau::capabilityByName("env"), Capability::eEnv);
    EXPECT_EQ(luau::capabilityByName("shortcut"), Capability::eShortcut);
    EXPECT_EQ(luau::capabilityByName("Process"), std::nullopt);
    EXPECT_EQ(luau::capabilityByName("clipboard"), std::nullopt);
    EXPECT_EQ(luau::capabilityByName(""), std::nullopt);

    for (std::string_view n : {"process", "env", "shortcut"})
        EXPECT_EQ(luau::capabilityName(*luau::capabilityByName(n)), n);
    EXPECT_EQ(luau::capabilityName(Capability::eNone), "");
}

TEST(Permissions, UnknownNamesAreCollectedAndIgnored) {
    std::vector<std::string> names{"env", "camera", "shortcut", "env", "PROCESS"};
    std::vector<std::string> unknown;

    EXPECT_EQ(
        luau::capabilitiesFromNames(names, unknown),
        mask({Capability::eEnv, Capability::eShortcut})
    );
    EXPECT_EQ(unknown, (std::vector<std::string>{"camera", "PROCESS"}));

    unknown.clear();
    EXPECT_EQ(luau::capabilitiesFromNames({}, unknown), 0u);
    EXPECT_TRUE(unknown.empty());
}

TEST(Permissions, UndeclaredCapabilitiesStayBlocked) {
    Fixture f(0);
    EXPECT_THAT(
        f.error(R"(Process.GetEnv("PATH"))"),
        AllOf(HasSubstr("Cannot access"), HasSubstr("permission: \"env\""))
    );
    EXPECT_THAT(
        f.error(R"(Process.SetEnv("A", "b"))"), HasSubstr("permission: \"env\"")
    );
    EXPECT_THAT(
        f.error(R"(Process.Spawn({"/bin/echo", "x"}))"),
        HasSubstr("permission: \"process\"")
    );
    EXPECT_THAT(
        f.error(kGetShortcut),
        AllOf(
            HasSubstr("Cannot get service 'GlobalShortcut'"),
            HasSubstr("permission: \"shortcut\"")
        )
    );
    for (const char* call : kShortcutCalls)
        EXPECT_THAT(f.error(call, true), HasSubstr("permission: \"shortcut\"")) << call;
    EXPECT_THAT(
        f.error("GlobalShortcut.Triggered:Connect(function() end)", true),
        AllOf(HasSubstr("Cannot connect"), HasSubstr("permission: \"shortcut\""))
    );
    EXPECT_TRUE(f.fake.registered.empty());
    EXPECT_EQ(luau::library::processLiveChildren(), 0u);
}

TEST(Permissions, EnvAllowsOnlyEnvFunctions) {
    Fixture f(mask({Capability::eEnv}));
    EXPECT_EQ(
        f.run(R"(
            Process.SetEnv("VKLR_PERMISSION_TEST", "abc")
            print(Process.GetEnv("VKLR_PERMISSION_TEST"))
            Process.SetEnv("VKLR_PERMISSION_TEST", nil)
        )"),
        "abc\n"
    );
    EXPECT_THAT(
        f.error(R"(Process.Spawn({"/bin/echo", "x"}))"),
        HasSubstr("Cannot access")
    );
    EXPECT_THAT(f.error(kGetShortcut), HasSubstr("Cannot get service"));
    EXPECT_THAT(
        f.error("GlobalShortcut:Register('Ctrl+Alt+K')", true),
        HasSubstr("Cannot access")
    );
}

TEST(Permissions, ProcessAllowsSpawnAndChildMembers) {
    Fixture f(mask({Capability::eProcess}));
    f.run(R"(
        local c = Process.Spawn({"/bin/echo", "hi"}, {Stdin = true})
        c:CloseStdin()
        c.Output:Connect(function(data) print("out=" .. data) end)
        c.Exited:Connect(function(code) print("exit=" .. code) end)
    )");
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("out=hi"));
    EXPECT_THAT(out, HasSubstr("exit=0"));

    EXPECT_THAT(f.error(R"(Process.GetEnv("PATH"))"), HasSubstr("permission: \"env\""));
}

TEST(Permissions, ShortcutAllowsMethodsAndTriggered) {
    Fixture f(mask({Capability::eShortcut}));
    EXPECT_EQ(
        f.run(std::string(kGetShortcut) + R"(
            GlobalShortcut.Triggered:Connect(function() end)
            print(GlobalShortcut:Register('Ctrl+Alt+K'))
            print(GlobalShortcut:IsRegistered('Ctrl+Alt+K'))
            GlobalShortcut:Unregister('Ctrl+Alt+K')
            GlobalShortcut:UnregisterAll()
        )"),
        "true\ntrue\n"
    );
    EXPECT_THAT(f.error(R"(Process.GetEnv("PATH"))"), HasSubstr("Cannot access"));
}

TEST(Permissions, CapabilitiesDoNotLiftLevelsBelowDefault) {
    std::uint32_t all =
        mask({Capability::eProcess, Capability::eEnv, Capability::eShortcut});
    for (SecurityType level : {SecurityType::eNone, SecurityType::eUntrusted}) {
        Fixture f(all, level);
        EXPECT_THAT(f.error(R"(Process.GetEnv("PATH"))"), HasSubstr("Cannot access"));
        EXPECT_THAT(f.error(kGetShortcut), HasSubstr("Cannot get service"));
        EXPECT_THAT(
            f.error("GlobalShortcut:Register('Ctrl+Alt+K')", true),
            HasSubstr("Cannot access")
        );
    }
}

TEST(Permissions, LevelStillGrantsWithoutDeclaration) {
    Fixture f(0, SecurityType::ePlugin);
    EXPECT_EQ(f.run(R"(print(type(Process.GetEnv("PATH"))))"), "string\n");
    EXPECT_THAT(
        f.error(R"(Process.Spawn({"/bin/echo", "x"}))"),
        HasSubstr("Cannot access")
    );
}

TEST(Permissions, HasPermissionReportsDeclaredNames) {
    Fixture f(mask({Capability::eEnv}));
    EXPECT_EQ(
        f.run("print(hasPermission('env'), hasPermission('process'), "
              "hasPermission('shortcut'))"),
        "true\tfalse\tfalse\n"
    );
    EXPECT_THAT(f.error("hasPermission('camera')"), HasSubstr("unknown permission"));
    EXPECT_THAT(f.error("hasPermission()"), HasSubstr("string expected"));
}

TEST(Permissions, CoroutinesAndRequiredModulesInherit) {
    fs::path base = fs::temp_directory_path() /
                    std::format(
                        "permissions_test_{}",
                        std::chrono::steady_clock::now().time_since_epoch().count()
                    );
    fs::create_directories(base);
    std::ofstream(base / "mod.luau")
        << "return { env = type(Process.GetEnv('PATH')), "
           "has = hasPermission('env') }";

    {
        Fixture f(mask({Capability::eEnv}));
        f.vfs = std::make_shared<VFS>(base);
        EXPECT_EQ(
            f.run(R"(
                local m = require('./mod')
                print(m.env, m.has)
                local co = coroutine.create(function()
                    return type(Process.GetEnv('PATH'))
                end)
                print(coroutine.resume(co))
                task.spawn(function() print(hasPermission('env')) end)
            )"),
            "string\ttrue\ntrue\tstring\ntrue\n"
        );
    }

    std::error_code ec;
    fs::remove_all(base, ec);
}
