#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;
import ui;
import stubWindow;

using luau::object::WindowObject;
using testing::HasSubstr;
using testing::Not;

namespace {
    struct Fixture {
        testing_support::StubWindow stub;
        WindowObject window{stub};
        std::optional<luau::State> main;
        std::optional<luau::Environment> holder;

        Fixture() {
            main.emplace(luau::SecurityType::eDefault);
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::object::registerInstanceLibrary(**main);
            luau::object::pushWindowInstance(**main, window);
            lua_setglobal(**main, "Window");
            luau::sandbox(*main);
            holder.emplace(*main);
            luau::sandbox(*holder);
        }

        ~Fixture() {
            holder.reset();
            main.reset();
            luau::TaskScheduler::getInstance().drain();
        }

        // 오류 난 스레드는 다시 못 씀
        static std::string runIn(lua_State* env, const std::string& src) {
            lua_State* th = lua_newthread(env);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(th, src);
            } catch (...) {
                lua_pop(env, 1);
                testing::internal::GetCapturedStdout();
                throw;
            }
            lua_pop(env, 1);
            return testing::internal::GetCapturedStdout();
        }

        std::string run(const std::string& src) { return runIn(**holder, src); }

        std::string error(const std::string& src) {
            try {
                run(src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        static std::string pump() {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            while (s.hasPending())
                s.drain();
            return testing::internal::GetCapturedStdout();
        }

        void layout(float inset = 0.0f) {
            std::scoped_lock lock(window.gui().mutex);
            window.gui().tree.layout({800.0f, 600.0f}, nullptr, inset);
        }
    };

    constexpr const char* kModal = R"(
        base = Instance.new("ScreenGui")
        base.Parent = Window
        behind = Instance.new("TextButton", { Parent = base })
        behind.Position = UDim2.fromOffset(0, 0)
        behind.Size = UDim2.fromOffset(100, 100)

        modal = Instance.new("ScreenGui")
        modal.DisplayOrder = 10
        cover = Instance.new("Frame")
        cover.Size = UDim2.fromScale(1, 1)
        cover.BackgroundTransparency = 1
        cover.Active = true
        cover.Parent = modal
        ok = Instance.new("TextButton", { Parent = cover })
        ok.Position = UDim2.fromOffset(300, 300)
        ok.Size = UDim2.fromOffset(80, 30)

        for _, b in {behind, ok} do
            local tag = b == behind and "behind" or "ok"
            b.MouseEnter:Connect(function() print(tag, "enter") end)
            b.MouseButton1Click:Connect(function() print(tag, "click") end)
        end
    )";
}

TEST(GuiModal, Defaults) {
    Fixture f;
    std::string out = f.run(R"(
        local g = Instance.new("ScreenGui")
        print(g.DisplayOrder, g.IgnoreGuiInset)
        print(Instance.new("Frame").Active, Instance.new("TextLabel").Active,
              Instance.new("TextButton").Active)
    )");
    EXPECT_THAT(out, HasSubstr("0\ttrue"));
    EXPECT_THAT(out, HasSubstr("false\tfalse\tfalse"));
}

TEST(GuiModal, MembersBelongToTheirClasses) {
    Fixture f;
    EXPECT_THAT(f.error("print(Instance.new('Frame').DisplayOrder)"),
                HasSubstr("not a valid member of Frame"));
    EXPECT_THAT(f.error("Instance.new('Frame').IgnoreGuiInset = false"),
                HasSubstr("not a valid member of Frame"));
    EXPECT_THAT(f.error("print(Instance.new('ScreenGui').Active)"),
                HasSubstr("not a valid member of ScreenGui"));
    EXPECT_THAT(f.error("print(Instance.new('UICorner').Active)"),
                HasSubstr("not a valid member of UICorner"));
}

TEST(GuiModal, PropertiesReachTreeAndFireChanged) {
    Fixture f;
    f.run(R"(
        gui = Instance.new("ScreenGui")
        gui.Parent = Window
        frame = Instance.new("Frame", { Parent = gui })
        gui.Changed:Connect(function(p) print("gui", p) end)
        frame.Changed:Connect(function(p) print("frame", p) end)
        gui.DisplayOrder = 3
        gui.DisplayOrder = 3
        gui.IgnoreGuiInset = false
        frame.Active = true
        frame.Active = true
    )");
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("gui\tDisplayOrder"));
    EXPECT_THAT(out, HasSubstr("gui\tIgnoreGuiInset"));
    EXPECT_THAT(out, HasSubstr("frame\tActive"));
    EXPECT_EQ(out.find("DisplayOrder"), out.rfind("DisplayOrder"));
    EXPECT_EQ(out.find("frame\tActive"), out.rfind("frame\tActive"));

    ui::Tree& t = f.window.gui().tree;
    ASSERT_EQ(t.roots().size(), 1u);
    ui::NodeId root = t.roots()[0];
    EXPECT_EQ(t.node(root).displayOrder, 3);
    EXPECT_FALSE(t.node(root).ignoreGuiInset);
    EXPECT_TRUE(t.node(t.children(root)[0]).active);
    EXPECT_THAT(f.run("print(gui.DisplayOrder, gui.IgnoreGuiInset, frame.Active)"),
                HasSubstr("3\tfalse\ttrue"));
}

TEST(GuiModal, CheckedValues) {
    Fixture f;
    f.run("gui = Instance.new('ScreenGui') frame = Instance.new('Frame')");
    EXPECT_THAT(f.error("gui.DisplayOrder = 1.5"),
                HasSubstr("DisplayOrder must be an integer"));
    EXPECT_THAT(f.error("gui.DisplayOrder = 1e20"),
                HasSubstr("DisplayOrder must be an integer"));
    EXPECT_THAT(f.error("gui.IgnoreGuiInset = 1"), HasSubstr("boolean"));
    EXPECT_THAT(f.error("frame.Active = 'yes'"), HasSubstr("boolean"));
    EXPECT_EQ(f.error("gui.DisplayOrder = -5"), "");
}

TEST(GuiModal, LowLevelReadsButCannotWrite) {
    Fixture f;
    f.run("gui = Instance.new('ScreenGui') frame = Instance.new('Frame')");

    luau::Environment low(*f.main, luau::SecurityType::eNone);
    luau::sandbox(low);
    for (const char* name : {"gui", "frame"}) {
        lua_getglobal(**f.holder, name);
        lua_xmove(**f.holder, *low, 1);
        lua_setglobal(*low, name);
    }
    auto run = [&](const std::string& src) -> std::string {
        try {
            return Fixture::runIn(*low, src);
        } catch (const std::exception& e) {
            return e.what();
        }
    };
    EXPECT_THAT(run("frame.Active = true"),
                HasSubstr("Cannot write property 'Active'"));
    EXPECT_THAT(run("gui.DisplayOrder = 1"),
                HasSubstr("Cannot write property 'DisplayOrder'"));
    EXPECT_THAT(run("gui.IgnoreGuiInset = false"),
                HasSubstr("Cannot write property 'IgnoreGuiInset'"));
    EXPECT_THAT(run("print(frame.Active, gui.DisplayOrder, gui.IgnoreGuiInset)"),
                HasSubstr("false\t0\ttrue"));
}

TEST(GuiModal, CloneKeepsModalProperties) {
    Fixture f;
    std::string out = f.run(R"(
        local g = Instance.new("ScreenGui")
        g.DisplayOrder = 7
        g.IgnoreGuiInset = false
        local c = Instance.new("Frame", { Parent = g })
        c.Active = true
        local copy = g:Clone()
        print(copy.DisplayOrder, copy.IgnoreGuiInset, copy:GetChildren()[1].Active)
    )");
    EXPECT_THAT(out, HasSubstr("7\tfalse\ttrue"));
}

TEST(GuiModal, ActiveCoverBlocksUiBehind) {
    Fixture f;
    f.run(kModal);
    f.run("modal.Parent = Window");
    f.layout();

    luau::object::guiPointerMoved(f.window, 50, 50);
    luau::object::guiPointerButton(f.window, 50, 50, true);
    luau::object::guiPointerButton(f.window, 50, 50, false);
    luau::object::guiPointerButton(f.window, 310, 310, true);
    luau::object::guiPointerButton(f.window, 310, 310, false);
    std::string out = Fixture::pump();

    EXPECT_THAT(out, Not(HasSubstr("behind")));
    EXPECT_THAT(out, HasSubstr("ok\tenter"));
    EXPECT_THAT(out, HasSubstr("ok\tclick"));
}

TEST(GuiModal, ClosingModalRestoresInput) {
    Fixture f;
    f.run(kModal);
    f.run("modal.Parent = Window");
    f.run("modal.Enabled = false");
    f.layout();

    luau::object::guiPointerButton(f.window, 50, 50, true);
    luau::object::guiPointerButton(f.window, 50, 50, false);
    EXPECT_THAT(Fixture::pump(), HasSubstr("behind\tclick"));
}

TEST(GuiModal, LowerDisplayOrderPutsModalBehind) {
    Fixture f;
    f.run(kModal);
    f.run("modal.Parent = Window base.DisplayOrder = 20");
    f.layout();

    luau::object::guiPointerButton(f.window, 50, 50, true);
    luau::object::guiPointerButton(f.window, 50, 50, false);
    EXPECT_THAT(Fixture::pump(), HasSubstr("behind\tclick"));
}

TEST(GuiModal, EqualDisplayOrderFollowsParentOrder) {
    Fixture f;
    f.run(kModal);
    f.run(R"(
        modal.DisplayOrder = 0
        modal.Parent = Window
        base.Parent = nil
        base.Parent = Window
    )");
    f.layout();

    luau::object::guiPointerButton(f.window, 50, 50, true);
    luau::object::guiPointerButton(f.window, 50, 50, false);
    EXPECT_THAT(Fixture::pump(), HasSubstr("behind\tclick"));
}

TEST(GuiModal, InsetShiftsGuiThatDoesNotIgnoreIt) {
    Fixture f;
    f.run(R"(
        gui = Instance.new("ScreenGui")
        gui.IgnoreGuiInset = false
        gui.Parent = Window
        top = Instance.new("Frame", { Parent = gui })
        top.Size = UDim2.fromScale(1, 0)
    )");
    f.layout(26.0f);
    EXPECT_THAT(f.run("print(top.AbsolutePosition.Y, top.AbsoluteSize.X)"),
                HasSubstr("26\t800"));
}

TEST(GuiModal, DocExampleBlocksThenCloses) {
    Fixture f;
    f.run(R"(
        win = Window
local function openModal(message, onClose)
    local modal = Instance.new("ScreenGui")
    modal.DisplayOrder = 100            -- 다른 ScreenGui 위
    modal.IgnoreGuiInset = true         -- 덮개는 메뉴바 밑까지 덮음

    local cover = Instance.new("Frame")
    cover.Size = UDim2.fromScale(1, 1)
    cover.BackgroundColor3 = Color3.new(0, 0, 0)
    cover.BackgroundTransparency = 0.5
    cover.Active = true                 -- 뒤의 버튼으로 클릭, 호버가 안 감
    cover.Parent = modal

    local panel = Instance.new("Frame")
    panel.Size = UDim2.fromOffset(280, 140)
    panel.Position = UDim2.fromScale(0.5, 0.5)
    panel.AnchorPoint = Vector2.new(0.5, 0.5)
    panel.BackgroundColor3 = Color3.fromRGB(40, 44, 56)
    panel.Active = true
    panel.Parent = cover
    Instance.new("UICorner", { Parent = panel }).CornerRadius = UDim.new(0, 10)

    local label = Instance.new("TextLabel")
    label.Text = message
    label.Size = UDim2.new(1, -24, 0, 60)
    label.Position = UDim2.fromOffset(12, 12)
    label.BackgroundTransparency = 1
    label.TextColor3 = Color3.new(1, 1, 1)
    label.Parent = panel

    local ok = Instance.new("TextButton")
    ok.Text = "OK"
    ok.Size = UDim2.fromOffset(96, 32)
    ok.Position = UDim2.new(1, -12, 1, -12)
    ok.AnchorPoint = Vector2.new(1, 1)
    ok.Parent = panel
    Instance.new("UICorner", { Parent = ok })

    ok.Activated:Connect(function()
        modal:Destroy()                 -- 닫으면 뒤 UI가 다시 입력을 받음
        if onClose then onClose() end
    end)

    modal.Parent = win
    return modal
end

-- 메뉴바 아래에서 시작하는 일반 UI
local main = Instance.new("ScreenGui")
main.IgnoreGuiInset = false
main.Parent = win

local open = Instance.new("TextButton")
open.Text = "Open modal"
open.Position = UDim2.fromOffset(16, 16)
open.Parent = main
open.Activated:Connect(function()
    openModal("Saved.", function() print("closed") end)
end)
    )");
    f.layout(26.0f);
    // open 버튼 (16, 42, 200x50), OK 버튼 (432, 326, 96x32)
    luau::object::guiPointerButton(f.window, 20, 46, true);
    luau::object::guiPointerButton(f.window, 20, 46, false);
    Fixture::pump();
    f.layout(26.0f);

    luau::object::guiPointerButton(f.window, 20, 46, true);
    luau::object::guiPointerButton(f.window, 20, 46, false);
    luau::object::guiPointerButton(f.window, 500, 340, true);
    luau::object::guiPointerButton(f.window, 500, 340, false);
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("closed"));
    EXPECT_EQ(f.window.gui().tree.roots().size(), 1u);
}
