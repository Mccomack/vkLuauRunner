#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;
import input;
import property;

using testing::HasSubstr;

namespace {
    struct Fixture {
        luau::State main{luau::SecurityType::eDefault};
        std::optional<luau::Environment> env;

        // sandbox 전에 호출
        explicit Fixture(std::function<void(lua_State*)> before = {}) {
            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            if (before)
                before(*main);
            luau::sandbox(main);
        }

        std::string run(const std::string& src) {
            env.emplace(main);
            luau::sandbox(*env);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(**env, src);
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

    struct ModeHolder {
        Property<luau::EnumItem> mode{
            luau::toEnumItem(luau::object::WindowMode::Windowed)
        };
        luau::objRegInfo info{
            .name = "Holder",
            .properties = {luau::prop<luau::EnumItem>{
                "Mode",
                luau::SecurityType::eNone,
                luau::SecurityType::eNone,
                &mode
            }},
        };
    };
}

TEST(Enum, ItemsAreTheSameValueEveryTime) {
    Fixture f;
    EXPECT_THAT(
        f.run(R"(
            local a = Enum.WindowMode.Fullscreen
            local b = Enum.WindowMode.Fullscreen
            local t = { [a] = "hit" }
            print(a == b, rawequal(a, b), t[b], a == Enum.WindowMode.Windowed)
            print(Enum.WindowMode == Enum.WindowMode, a.EnumType == Enum.WindowMode)
        )"),
        testing::AllOf(
            HasSubstr("true\ttrue\thit\tfalse\n"), HasSubstr(": true\ttrue\n")
        )
    );
}

TEST(Enum, ItemsKeepIdentityAcrossScriptsOfOneState) {
    Fixture f;
    luau::Environment a(f.main);
    luau::Environment b(f.main);
    luau::sandbox(a);
    luau::sandbox(b);
    luau::run::runLuau(*a, "return Enum.Key.Escape");
    luau::run::runLuau(*b, "return Enum.Key:GetEnumItems()[Enum.Key.Escape.Value + 1]");
    ASSERT_EQ(lua_gettop(*a), 1);
    ASSERT_EQ(lua_gettop(*b), 1);
    lua_xmove(*b, *a, 1);
    EXPECT_TRUE(lua_rawequal(*a, -1, -2));
}

TEST(Enum, ItemFieldsAndToString) {
    Fixture f;
    EXPECT_THAT(
        f.run(R"(
            local item = Enum.WindowMode.Borderless
            print(item.Name, item.Value, tostring(item), typeof(item))
            print(tostring(Enum.WindowMode), typeof(Enum.WindowMode), tostring(Enum), typeof(Enum))
            print(tostring(item.EnumType), Enum.Key.Unknown.Value, Enum.Key.Space.Value)
        )"),
        testing::AllOf(
            HasSubstr("Borderless\t2\tEnum.WindowMode.Borderless\tEnumItem\n"),
            HasSubstr("WindowMode\tEnum\tEnum\tEnums\n"),
            HasSubstr("WindowMode\t0\t1\n")
        )
    );
}

TEST(Enum, GetEnumItemsListsEveryItemInValueOrder) {
    Fixture f;
    EXPECT_THAT(
        f.run(R"(
            local items = Enum.MessageKind:GetEnumItems()
            local names = {}
            for i, item in items do
                assert(item.Value == i - 1)
                names[i] = item.Name
            end
            print(#items, table.concat(names, ","))
            print(items[1] == Enum.MessageKind.Info)
            items[1] = nil
            print(#Enum.MessageKind:GetEnumItems())
        )"),
        testing::AllOf(
            HasSubstr("3\tInfo,Warning,Error\n"),
            HasSubstr(": true\n"),
            HasSubstr(": 3\n")
        )
    );
}

TEST(Enum, EveryTypeIsReachableAndItemNamesMatchTheirTable) {
    Fixture f;
    for (std::size_t t = 0; t < static_cast<std::size_t>(luau::EnumType::Count); ++t) {
        auto type = static_cast<luau::EnumType>(t);
        std::string name(luau::enumTypeName(type));
        auto items = luau::enumItemNames(type);
        std::string out = f.run(std::format(
            "local items = Enum.{0}:GetEnumItems() "
            "print('n=' .. #items, items[#items] == Enum.{0}.{1})",
            name,
            items.back()
        ));
        EXPECT_THAT(out, HasSubstr(std::format("n={}\ttrue", items.size())))
            << name;
    }
}

TEST(Enum, KnownTypesHaveTheExpectedItemCounts) {
    using luau::EnumType;
    EXPECT_EQ(luau::enumItemNames(EnumType::WindowMode).size(), 3u);
    EXPECT_EQ(luau::enumItemNames(EnumType::OS).size(), 4u);
    EXPECT_EQ(luau::enumItemNames(EnumType::PowerState).size(), 5u);
    EXPECT_EQ(
        luau::enumItemNames(EnumType::Key).size(),
        static_cast<std::size_t>(input::keyboard::Count)
    );
    EXPECT_EQ(luau::enumItemName(luau::toEnumItem(input::keyboard::Escape)), "Escape");
    EXPECT_EQ(
        luau::enumItemName(luau::toEnumItem(input::gamepadType::Unknown)),
        "Unknown"
    );
}

TEST(Enum, IsReadOnly) {
    Fixture f;
    EXPECT_THAT(f.error("Enum.WindowMode = 1"), HasSubstr("read-only"));
    EXPECT_THAT(f.error("Enum.WindowMode.Fullscreen = 1"), HasSubstr("read-only"));
    EXPECT_THAT(f.error("Enum.WindowMode.Fullscreen.Name = 'x'"), HasSubstr("read-only"));
    EXPECT_THAT(f.error("Enum.WindowMode.Fullscreen.Value = 9"), HasSubstr("read-only"));
    EXPECT_THAT(
        f.run(
            "print(getmetatable(Enum), getmetatable(Enum.Key), "
            "getmetatable(Enum.Key.A))"
        ),
        HasSubstr(
            "The metatable is locked\tThe metatable is locked\t"
            "The metatable is locked"
        )
    );
}

TEST(Enum, GlobalLivesInTheReadOnlySharedGlobals) {
    Fixture f;
    lua_State* L = *f.main;
    EXPECT_TRUE(lua_getreadonly(L, LUA_GLOBALSINDEX));
    lua_getglobal(L, "Enum");
    EXPECT_TRUE(lua_isuserdata(L, -1));
    lua_pop(L, 1);

    // 스크립트 대입은 그 스크립트 전역만 가림
    EXPECT_THAT(f.run("Enum = nil print(Enum)"), HasSubstr(": Enum\n"));
    EXPECT_THAT(f.run("Enum = {} print(typeof(Enum))"), HasSubstr(": table\n"));
    EXPECT_THAT(f.run("print(Enum.Theme.Dark)"), HasSubstr("Enum.Theme.Dark"));
}

TEST(Enum, UnknownMembersAreErrors) {
    Fixture f;
    EXPECT_THAT(f.error("print(Enum.Bogus)"), HasSubstr("'Bogus' is not a valid member of Enum"));
    EXPECT_THAT(
        f.error("print(Enum.WindowMode.Maximized)"),
        HasSubstr("'Maximized' is not a valid member of Enum.WindowMode")
    );
    EXPECT_THAT(
        f.error("print(Enum.WindowMode.Windowed.Bogus)"),
        HasSubstr("'Bogus' is not a valid member of EnumItem")
    );
}

TEST(Enum, ReadableAtTheLowestSecurityLevel) {
    luau::State main(luau::SecurityType::eNone);
    luau::global::registerDefaultFunctions(*main);
    luau::library::registerDefaultLibraries(*main);
    luau::sandbox(main);
    luau::Environment env(main);
    luau::sandbox(env);

    testing::internal::CaptureStdout();
    luau::run::runLuau(*env, "print(Enum.OS.Linux.Value, #Enum.OS:GetEnumItems())");
    EXPECT_THAT(testing::internal::GetCapturedStdout(), HasSubstr("2\t4"));
}

TEST(EnumProperty, ReadsAndWritesOnlyItsOwnType) {
    ModeHolder holder;
    Fixture f([&](lua_State* L) { luau::registerObject(L, holder.info); });

    EXPECT_THAT(
        f.run("print(Holder.Mode == Enum.WindowMode.Windowed, Holder.Mode)"),
        HasSubstr("true\tEnum.WindowMode.Windowed")
    );
    f.run("Holder.Mode = Enum.WindowMode.Fullscreen");
    EXPECT_EQ(
        static_cast<luau::EnumItem>(holder.mode),
        luau::toEnumItem(luau::object::WindowMode::Fullscreen)
    );

    EXPECT_THAT(
        f.error("Holder.Mode = 'Borderless'"),
        HasSubstr("Enum.WindowMode expected, got string")
    );
    EXPECT_THAT(
        f.error("Holder.Mode = Enum.Theme.Dark"),
        HasSubstr("Enum.WindowMode expected, got Enum.Theme.Dark")
    );
    EXPECT_THAT(
        f.error("Holder.Mode = 1"),
        HasSubstr("Enum.WindowMode expected, got number")
    );
    EXPECT_EQ(
        static_cast<luau::EnumItem>(holder.mode),
        luau::toEnumItem(luau::object::WindowMode::Fullscreen)
    );
}

TEST(EnumProperty, ItemsPushedFromCppMatchTheGlobal) {
    Fixture f([](lua_State* L) {
        luau::pushEnum(L, input::mouseButton::Right);
        lua_setglobal(L, "pushed");
    });
    EXPECT_THAT(
        f.run("print(pushed == Enum.MouseButton.Right, rawequal(pushed, Enum.MouseButton.Right))"),
        HasSubstr("true\ttrue")
    );
}
