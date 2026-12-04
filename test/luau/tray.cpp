#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;
import menumodel;
import vfs;
import pngFixture;

using namespace std::chrono_literals;
using luau::object::TrayBackend;
using luau::object::TrayObject;
using luau::object::TrayService;

namespace {
    struct FakeTray : TrayBackend {
        std::string tooltip;
        std::optional<menu::Menu> menuSet;
        int clears = 0;
        int destroys = 0;
        std::vector<std::string> updates;

        void setTooltip(const std::string& t) override { tooltip = t; }
        void setMenu(const menu::Menu& m) override { menuSet = m; }
        void clearMenu() override {
            menuSet.reset();
            clears++;
        }
        void updateItem(int tag, const menu::Item& item) override {
            updates.push_back(std::format(
                "{}:{}:{}:{}", tag, item.title, item.enabled, item.checked
            ));
        }
        void destroy() override { destroys++; }
    };

    struct Created {
        FakeTray fake;
        TrayObject object;
        TrayObject::Spec spec;

        explicit Created(const TrayObject::Spec& s)
            : object(fake, s.tooltip),
              spec(s) {}
    };

    const std::string kPrelude = "local Tray = engine:GetService('Tray') ";

    struct Fixture {
        std::filesystem::path root;
        std::list<Created> trays;
        TrayService service;
        std::optional<luau::State> main;
        std::optional<luau::Environment> holder;

        explicit Fixture(luau::SecurityType level = luau::SecurityType::eDefault) {
            root = std::filesystem::temp_directory_path() /
                   std::format(
                       "vklr-tray-{}-{}",
                       std::chrono::steady_clock::now().time_since_epoch().count(),
                       reinterpret_cast<std::uintptr_t>(this)
                   );
            std::filesystem::create_directories(root / "content" / "icons");
            write(root / "content" / "icons" / "tray.png", pngFixture::kTwoPixels);
            write(root / "content" / "broken.png", "not a png");
            write(root / "outside.png", pngFixture::kTwoPixels);

            service.setFactory([this](const TrayObject::Spec& s) -> TrayObject& {
                return trays.emplace_back(s).object;
            });

            main.emplace(level);
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::object::addService(**main, service.info());
            luau::sandbox(*main);
            holder.emplace(*main);
            luau::sandbox(*holder);
            holder->envData->vfs = std::make_shared<VFS>(root / "content");
        }

        ~Fixture() {
            holder.reset();
            main.reset();
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }

        static void write(const std::filesystem::path& p, const std::string& data) {
            std::ofstream(p, std::ios::binary) << data;
        }

        std::string run(const std::string& src) {
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(**holder, kPrelude + src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return testing::internal::GetCapturedStdout();
        }

        // 오류 난 스레드는 다시 못 씀: 전역을 공유하는 자식 스레드에서 실행
        std::string error(const std::string& src) {
            lua_State* th = lua_newthread(**holder);
            std::string message;
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(th, kPrelude + src);
            } catch (const std::exception& e) {
                message = e.what();
            }
            testing::internal::GetCapturedStdout();
            lua_pop(**holder, 1);
            return message;
        }

        static std::string pump() {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + 2000ms;
            while (s.hasPending() && std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(1ms);
            }
            return testing::internal::GetCapturedStdout();
        }

        Created& only() {
            EXPECT_EQ(trays.size(), 1u);
            return trays.front();
        }
    };

    constexpr const char* kMenu =
        "tray = Tray:Create() tray:SetMenu({ "
        "{ Title = 'Open', Id = 'open' }, "
        "{ Separator = true }, "
        "{ Title = 'Mute', Id = 'mute', Check = true, Checked = true }, "
        "{ Title = 'More', Items = { { Title = 'About', Id = 'about', Enabled = false } } }, "
        "{ Title = 'Quit', Id = 'quit' } })";
}

TEST(Tray, NewWithoutArgumentsHasNoIcon) {
    Fixture f;
    f.run("local t = Tray:Create() print('tip=[' .. t.Tooltip .. ']')");

    EXPECT_FALSE(f.only().spec.icon);
    EXPECT_EQ(f.only().spec.tooltip, "");
}

TEST(Tray, IconIsDecodedFromContentFolder) {
    Fixture f;
    std::string out = f.run(
        "local t = Tray:Create('icons/tray.png', 'My app') print('tip=' .. t.Tooltip)"
    );

    EXPECT_THAT(out, testing::HasSubstr("tip=My app"));
    ASSERT_TRUE(f.only().spec.icon);
    EXPECT_EQ(f.only().spec.icon->width, 2);
    EXPECT_EQ(f.only().spec.icon->height, 1);
    EXPECT_EQ(f.only().spec.tooltip, "My app");
}

TEST(Tray, IconPathCannotLeaveContentFolder) {
    Fixture f;

    EXPECT_THAT(f.error("Tray:Create('../outside.png')"), testing::HasSubstr("not a file"));
    EXPECT_THAT(
        f.error("Tray:Create('icons/../../outside.png')"), testing::HasSubstr("not a file")
    );
    EXPECT_THAT(f.error("Tray:Create('missing.png')"), testing::HasSubstr("not a file"));
    EXPECT_TRUE(f.trays.empty());
}

TEST(Tray, IconPathRejectsSymlinkOutOfContent) {
    Fixture f;
    std::error_code ec;
    std::filesystem::create_symlink(
        f.root / "outside.png", f.root / "content" / "link.png", ec
    );
    ASSERT_FALSE(ec);

    EXPECT_THAT(f.error("Tray:Create('link.png')"), testing::HasSubstr("not a file"));
    EXPECT_TRUE(f.trays.empty());
}

TEST(Tray, BrokenIconIsScriptError) {
    Fixture f;
    EXPECT_THAT(f.error("Tray:Create('broken.png')"), testing::HasSubstr("not a PNG"));
    EXPECT_THAT(f.error("Tray:Create(5)"), testing::HasSubstr("must be a string"));
    EXPECT_TRUE(f.trays.empty());
}

TEST(Tray, TooltipIsValidated) {
    Fixture f;
    EXPECT_THAT(f.error("Tray:Create(nil, 'a\\0b')"), testing::HasSubstr("NUL"));
    EXPECT_THAT(
        f.error("Tray:Create(nil, string.rep('x', 300))"), testing::HasSubstr("longer than")
    );

    f.run("tray = Tray:Create(nil, 'one') tray.Tooltip = 'two'");
    EXPECT_EQ(f.only().fake.tooltip, "two");
    EXPECT_THAT(f.error("tray.Tooltip = '\\255'"), testing::HasSubstr("UTF-8"));
    EXPECT_EQ(f.only().fake.tooltip, "two");
}

TEST(Tray, SetMenuPassesWrappedMenu) {
    Fixture f;
    f.run(kMenu);

    const auto& m = f.only().fake.menuSet;
    ASSERT_TRUE(m);
    ASSERT_EQ(m->items.size(), 1u);
    const menu::Item& root = m->items[0];
    EXPECT_EQ(root.kind, menu::Kind::Submenu);
    ASSERT_EQ(root.children.size(), 5u);
    EXPECT_EQ(root.children[0].id, "open");
    EXPECT_EQ(root.children[1].kind, menu::Kind::Separator);
    EXPECT_EQ(root.children[2].kind, menu::Kind::Check);
    EXPECT_TRUE(root.children[2].checked);
    EXPECT_EQ(root.children[3].kind, menu::Kind::Submenu);
    EXPECT_FALSE(root.children[3].children[0].enabled);
    EXPECT_EQ(menu::tagOf(*m, "quit"), 4);
}

TEST(Tray, InvalidMenusAreScriptErrors) {
    Fixture f;
    f.run("tray = Tray:Create()");

    EXPECT_THAT(f.error("tray:SetMenu({ { Title = 'x' } })"), testing::HasSubstr("needs an Id"));
    EXPECT_THAT(
        f.error("tray:SetMenu({ { Title = 'a', Id = 'x' }, { Title = 'b', Id = 'x' } })"),
        testing::HasSubstr("duplicate")
    );
    EXPECT_THAT(f.error("tray:SetMenu({ 5 })"), testing::HasSubstr("must be a table"));
    EXPECT_THAT(f.error("tray:SetMenu(5)"), testing::HasSubstr("table or nil"));
    EXPECT_THAT(
        f.error("tray:SetMenu({ { Title = 'a', Id = 'a', Items = {} } })"),
        testing::HasSubstr("cannot have an Id")
    );
    EXPECT_THAT(
        f.error("tray:SetMenu({ { Title = 'a\\0', Id = 'a' } })"), testing::HasSubstr("NUL")
    );
    EXPECT_FALSE(f.only().fake.menuSet);
}

TEST(Tray, MenuDepthAndSizeAreLimited) {
    Fixture f;
    f.run("tray = Tray:Create()");

    EXPECT_NO_THROW(f.run(
        "tray:SetMenu({ { Title = 'a', Items = { { Title = 'b', Items = { "
        "{ Title = 'c', Items = { { Title = 'd', Id = 'd' } } } } } } } })"
    ));
    EXPECT_THAT(
        f.error(
            "tray:SetMenu({ { Title = 'a', Items = { { Title = 'b', Items = { "
            "{ Title = 'c', Items = { { Title = 'd', Items = { { Title = 'e', Id = 'e' } } } } } } } } } })"
        ),
        testing::HasSubstr("nest too deeply")
    );
    EXPECT_THAT(
        f.error(
            "local t = {} for i = 1, 300 do t[i] = { Title = 'x', Id = 'i' .. i } end "
            "tray:SetMenu(t)"
        ),
        testing::HasSubstr("too many entries")
    );
}

TEST(Tray, SetMenuNilClearsMenu) {
    Fixture f;
    f.run(kMenu);
    f.run("tray:SetMenu(nil)");

    EXPECT_FALSE(f.only().fake.menuSet);
    EXPECT_EQ(f.only().fake.clears, 1);
    EXPECT_THAT(f.error("tray:SetMenuItem('open', {})"), testing::HasSubstr("no menu"));
}

TEST(Tray, SetMenuItemUpdatesBackend) {
    Fixture f;
    f.run(kMenu);
    f.run(
        "tray:SetMenuItem('open', { Title = 'Show', Enabled = false }) "
        "tray:SetMenuItem('mute', { Checked = false })"
    );

    EXPECT_EQ(
        f.only().fake.updates,
        (std::vector<std::string>{"1:Show:false:false", "2:Mute:true:false"})
    );
    EXPECT_THAT(f.error("tray:SetMenuItem('nope', {})"), testing::HasSubstr("unknown menu item"));
    EXPECT_THAT(
        f.error("tray:SetMenuItem('open', { Checked = true })"),
        testing::HasSubstr("not a check item")
    );
    EXPECT_THAT(
        f.error("tray:SetMenuItem('open', { Title = '' })"), testing::HasSubstr("needs a Title")
    );
}

TEST(Tray, MenuClickTogglesCheckAndFiresEvent) {
    Fixture f;
    f.run(kMenu);
    f.run(
        "tray.MenuClicked:Connect(function(id, checked) "
        "print('menu=' .. id .. ',' .. tostring(checked)) end)"
    );
    Fixture::pump();

    TrayObject& obj = f.only().object;
    obj.notifyMenuTag(2);
    obj.notifyMenuTag(1);
    obj.notifyMenuTag(3);
    obj.notifyMenuTag(99);
    std::string out = Fixture::pump();

    EXPECT_THAT(out, testing::HasSubstr("menu=mute,false"));
    EXPECT_THAT(out, testing::HasSubstr("menu=open,false"));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("about")));
    EXPECT_EQ(f.only().fake.updates, (std::vector<std::string>{"2:Mute:true:false"}));

    obj.notifyMenuTag(2);
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("menu=mute,true"));
}

TEST(Tray, ClickedEventReachesScript) {
    Fixture f;
    f.run("tray = Tray:Create() tray.Clicked:Connect(function() print('clicked!') end)");
    Fixture::pump();

    f.only().object.notifyClicked();
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("clicked!"));
}

TEST(Tray, DestroyStopsEverything) {
    Fixture f;
    f.run(kMenu);
    f.run(
        "tray.MenuClicked:Connect(function(id) print('menu=' .. id) end) "
        "tray:Destroy() tray:Destroy() print('d=' .. tostring(tray.IsDestroyed))"
    );
    EXPECT_EQ(f.only().fake.destroys, 1);

    f.only().object.notifyMenuTag(1);
    f.only().object.notifyClicked();
    EXPECT_THAT(Fixture::pump(), testing::Not(testing::HasSubstr("menu=")));

    EXPECT_THAT(f.error("tray:SetMenu({})"), testing::HasSubstr("destroyed"));
    EXPECT_THAT(f.error("tray.Tooltip = 'x'"), testing::HasSubstr("destroyed"));
    EXPECT_THAT(
        f.run("print('d=' .. tostring(tray.IsDestroyed))"), testing::HasSubstr("d=true")
    );
}

TEST(Tray, ClosingStateDestroysTrays) {
    Fixture f;
    f.run("Tray:Create() Tray:Create()");
    ASSERT_EQ(f.trays.size(), 2u);

    f.holder.reset();
    f.main.reset();

    for (Created& c : f.trays) {
        EXPECT_EQ(c.fake.destroys, 1);
        EXPECT_FALSE(c.object.isAlive());
    }
}

TEST(Tray, NewNeedsDefaultLevel) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(low.error("Tray:Create()"), testing::HasSubstr("required level"));
    EXPECT_TRUE(low.trays.empty());
}

TEST(Tray, NewFailsWithoutFactory) {
    Fixture f;
    f.service.setFactory({});
    EXPECT_THAT(f.error("Tray:Create()"), testing::HasSubstr("not available"));
}

TEST(Tray, ServiceAndTrayHandlesAreNotInterchangeable) {
    Fixture f;
    f.run("tray = Tray:Create()");

    EXPECT_THAT(f.error("Tray.Create(tray)"), testing::HasSubstr("Tray service"));
    EXPECT_THAT(f.error("tray.SetMenu(Tray, {})"), testing::HasSubstr("Tray expected"));
}
