#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import window;
import menu;

using menu::Bar;
using menu::DrawCommand;
using menu::Item;
using menu::Kind;
using menu::Menu;

namespace {
    // 글자당 7px
    const menu::Measure measure = [](std::string_view t, float) {
        return static_cast<float>(t.size()) * 7.0f;
    };

    constexpr float W = 800, H = 600;

    Item leaf(std::string id, std::string title) {
        Item i;
        i.id = std::move(id);
        i.title = std::move(title);
        return i;
    }

    Item sub(std::string title, std::vector<Item> children) {
        Item i;
        i.kind = Kind::Submenu;
        i.title = std::move(title);
        i.children = std::move(children);
        return i;
    }

    // 태그: copy=1 paste=2 deep=3. 패널 140 x 81
    Menu sample() {
        Item paste = leaf("paste", "Paste");
        paste.enabled = false;
        Item sep;
        sep.kind = Kind::Separator;
        return Menu{{sub("Context", {leaf("copy", "Copy"), paste, sep,
                                     sub("More", {leaf("deep", "Deep")})})}};
    }

    // (100, 100)에 띄운 패널의 행 중심
    constexpr float ROW_X = 130, COPY_Y = 112, PASTE_Y = 136, MORE_Y = 169;

    menu::Result click(Bar& b, float x, float y, int button = SDL_BUTTON_LEFT) {
        auto down = b.mouseButton(true, button, x, y, W, measure, H);
        b.mouseButton(false, button, x, y, W, measure, H);
        return down;
    }

    SDL_KeyboardEvent key(SDL_Keycode k) {
        SDL_KeyboardEvent e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key = k;
        e.down = true;
        return e;
    }

    // 패널 테두리 다음이 패널 배경
    menu::Rect panelRect(const Bar& b, std::size_t index = 0) {
        std::vector<DrawCommand> cmds;
        b.draw(cmds, W, measure, H);
        std::size_t seen = 0;
        for (std::size_t i = 0; i + 1 < cmds.size(); i++) {
            const auto& a = cmds[i].rect;
            const auto& p = cmds[i + 1].rect;
            if (cmds[i].kind == DrawCommand::Kind::Rect &&
                a.x == p.x - 1 && a.y == p.y - 1 && a.w == p.w + 2 &&
                seen++ == index)
                return p;
        }
        ADD_FAILURE() << "no panel " << index;
        return {};
    }
}

TEST(MenuFitInside, PushesOverflowBackInside) {
    EXPECT_EQ(menu::fitInside(10, 20, 100, 50, 800, 600), (std::pair{10.f, 20.f}));
    EXPECT_EQ(menu::fitInside(750, 580, 100, 50, 800, 600), (std::pair{700.f, 550.f}));
    EXPECT_EQ(menu::fitInside(-30, -5, 100, 50, 800, 600), (std::pair{0.f, 0.f}));
    EXPECT_EQ(menu::fitInside(50, 50, 900, 700, 800, 600), (std::pair{0.f, 0.f}));
}

TEST(MenuPopup, StartsOpenWithThePanelAtTheGivenPoint) {
    Bar b = Bar::popup(sample(), 100, 100);
    EXPECT_TRUE(b.isPopup());
    EXPECT_TRUE(b.isOpen());

    menu::Rect r = panelRect(b);
    EXPECT_EQ(r.x, 100.0f);
    EXPECT_EQ(r.y, 100.0f);
    EXPECT_EQ(r.w, 140.0f);
    EXPECT_EQ(r.h, 81.0f);
}

TEST(MenuPopup, DrawsNoBarStrip) {
    Bar b = Bar::popup(sample(), 100, 100);
    std::vector<DrawCommand> cmds;
    b.draw(cmds, W, measure, H);
    for (const auto& c : cmds)
        EXPECT_NE(c.rect.w, W);
}

TEST(MenuPopup, NearTheCornerIsPushedInside) {
    Bar b = Bar::popup(sample(), W - 10, H - 10);
    menu::Rect r = panelRect(b);
    EXPECT_EQ(r.x, W - 140);
    EXPECT_EQ(r.y, H - 81);
}

TEST(MenuPopup, ClickingARowRunsItAndCloses) {
    Bar b = Bar::popup(sample(), 100, 100);
    auto r = click(b, ROW_X, COPY_Y);
    EXPECT_TRUE(r.consumed);
    EXPECT_EQ(r.clickedTag, 1);
    EXPECT_FALSE(b.isOpen());
}

TEST(MenuPopup, DisabledRowStaysOpen) {
    Bar b = Bar::popup(sample(), 100, 100);
    auto r = click(b, ROW_X, PASTE_Y);
    EXPECT_EQ(r.clickedTag, 0);
    EXPECT_TRUE(b.isOpen());
}

TEST(MenuPopup, ClickOutsideClosesWithoutRunning) {
    Bar b = Bar::popup(sample(), 100, 100);
    auto r = click(b, 20, 10);
    EXPECT_TRUE(r.consumed);
    EXPECT_EQ(r.clickedTag, 0);
    EXPECT_FALSE(b.isOpen());
}

TEST(MenuPopup, OtherButtonsClose) {
    Bar b = Bar::popup(sample(), 100, 100);
    click(b, ROW_X, COPY_Y, SDL_BUTTON_RIGHT);
    EXPECT_FALSE(b.isOpen());
}

TEST(MenuPopup, ReleaseOfTheOpeningClickIsNotConsumed) {
    Bar b = Bar::popup(sample(), 100, 100);
    auto up = b.mouseButton(false, SDL_BUTTON_RIGHT, 100, 100, W, measure, H);
    EXPECT_FALSE(up.consumed);
    EXPECT_TRUE(b.isOpen());
}

TEST(MenuPopup, HoverOpensASubmenuBesideThePanel) {
    Bar b = Bar::popup(sample(), 100, 100);
    b.mouseMotion(ROW_X, MORE_Y, W, measure, H);

    menu::Rect child = panelRect(b, 1);
    EXPECT_EQ(child.x, 100.0f + 140 - 2);
    EXPECT_EQ(child.y, 157.0f);

    auto r = click(b, child.x + 20, child.y + 12);
    EXPECT_EQ(r.clickedTag, 3);
    EXPECT_FALSE(b.isOpen());
}

TEST(MenuPopup, SubmenuNearTheBottomIsPushedUp) {
    Bar b = Bar::popup(sample(), 100, H - 81);
    b.mouseMotion(ROW_X, H - 12, W, measure, H);

    menu::Rect child = panelRect(b, 1);
    EXPECT_EQ(child.y + child.h, H);
}

TEST(MenuPopup, KeyboardRunsTheHighlightedRow) {
    Bar b = Bar::popup(sample(), 100, 100);
    b.keyDown(key(SDLK_DOWN));
    auto r = b.keyDown(key(SDLK_RETURN));
    EXPECT_EQ(r.clickedTag, 1);
    EXPECT_FALSE(b.isOpen());
}

TEST(MenuPopup, EscapeLeavesASubmenuThenCloses) {
    Bar b = Bar::popup(sample(), 100, 100);
    b.keyDown(key(SDLK_DOWN));   // Copy
    b.keyDown(key(SDLK_DOWN));   // Paste는 비활성이라 More
    b.keyDown(key(SDLK_RIGHT));  // Deep
    EXPECT_EQ(b.keyDown(key(SDLK_RETURN)).clickedTag, 3);

    Bar c = Bar::popup(sample(), 100, 100);
    c.keyDown(key(SDLK_DOWN));
    c.keyDown(key(SDLK_DOWN));
    c.keyDown(key(SDLK_RIGHT));
    EXPECT_TRUE(c.keyDown(key(SDLK_ESCAPE)).consumed);
    EXPECT_TRUE(c.isOpen());
    c.keyDown(key(SDLK_ESCAPE));
    EXPECT_FALSE(c.isOpen());
}

TEST(MenuPopup, LeftAndRightDoNotSwitchToAnotherMenu) {
    Bar b = Bar::popup(sample(), 100, 100);
    b.keyDown(key(SDLK_RIGHT));
    b.keyDown(key(SDLK_LEFT));
    EXPECT_TRUE(b.isOpen());
    EXPECT_EQ(panelRect(b).x, 100.0f);
}

TEST(MenuPopup, ClosedPopupIgnoresInput) {
    Bar b = Bar::popup(sample(), 100, 100);
    b.close();
    EXPECT_FALSE(b.mouseMotion(ROW_X, COPY_Y, W, measure, H).consumed);
    EXPECT_FALSE(b.keyDown(key(SDLK_F10)).consumed);
    EXPECT_FALSE(b.isOpen());
}

namespace {
    // 메뉴바 태그: open=1
    Menu barMenu() {
        Item open = leaf("open", "Open");
        open.shortcut = "Ctrl+O";
        return Menu{{sub("File", {open})}};
    }

    class DrawnPopupTest : public ::testing::Test {
       protected:
        std::unique_ptr<Window> win;
        menu::DrawnBackend backend;

        void SetUp() override {
            try {
                win = std::make_unique<Window>(640, 480);
            } catch (const std::exception& e) {
                GTEST_SKIP() << "창을 만들 수 없음: " << e.what();
            }
            backend.setTextMeasure([](std::string_view t, float) {
                return static_cast<float>(t.size()) * 7.0f;
            });
            SDL_FlushEvents(menu::eventType(), menu::eventType());
        }

        SDL_WindowID id() const { return SDL_GetWindowID(*win); }

        bool button(bool down, float x, float y, Uint8 b = SDL_BUTTON_LEFT) {
            SDL_Event e{};
            e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            e.button.windowID = id();
            e.button.button = b;
            e.button.down = down;
            e.button.x = x;
            e.button.y = y;
            return backend.handleEvent(e);
        }

        bool key(SDL_Keycode k, SDL_Scancode sc, bool down, SDL_Keymod mod = 0) {
            SDL_Event e{};
            e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            e.key.windowID = id();
            e.key.key = k;
            e.key.scancode = sc;
            e.key.down = down;
            e.key.mod = mod;
            return backend.handleEvent(e);
        }

        // 큐에 들어온 메뉴 이벤트를 순서대로 "종류:태그"로
        std::vector<std::string> takeSignals() {
            SDL_PumpEvents();
            std::vector<std::string> out;
            SDL_Event e;
            while (SDL_PeepEvents(
                       &e, 1, SDL_GETEVENT, menu::eventType(), menu::eventType()
                   ) == 1) {
                EXPECT_EQ(e.user.windowID, id());
                switch (menu::signalOf(e)) {
                    case menu::Signal::Click:
                        out.push_back(std::format("click:{}", e.user.code));
                        break;
                    case menu::Signal::ContextClick:
                        out.push_back(std::format("context:{}", e.user.code));
                        break;
                    case menu::Signal::ContextClosed:
                        out.push_back("closed");
                        break;
                    case menu::Signal::AboutClick:
                        out.push_back("about");
                        break;
                }
            }
            return out;
        }
    };

    using Signals = std::vector<std::string>;
}

TEST_F(DrawnPopupTest, ChoosingPostsTheClickThenTheClose) {
    backend.showContextMenu(*win, sample(), 100, 100);
    EXPECT_TRUE(button(true, ROW_X, COPY_Y));
    EXPECT_EQ(takeSignals(), (Signals{"context:1", "closed"}));

    // 팝업은 사라졌지만 누른 버튼의 뗌은 여전히 삼킴
    EXPECT_TRUE(button(false, ROW_X, COPY_Y));
    EXPECT_FALSE(button(false, ROW_X, COPY_Y));
}

TEST_F(DrawnPopupTest, DismissingPostsOnlyTheClose) {
    backend.showContextMenu(*win, sample(), 100, 100);
    EXPECT_TRUE(key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, true));
    EXPECT_EQ(takeSignals(), (Signals{"closed"}));
    EXPECT_TRUE(key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, false));
    EXPECT_FALSE(key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, false));
}

TEST_F(DrawnPopupTest, FocusLossCloses) {
    backend.showContextMenu(*win, sample(), 100, 100);
    SDL_Event e{};
    e.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    e.window.windowID = id();
    EXPECT_FALSE(backend.handleEvent(e));
    EXPECT_EQ(takeSignals(), (Signals{"closed"}));

    std::vector<DrawCommand> cmds;
    backend.collectDraw(*win, {640, 480, 1}, cmds);
    EXPECT_TRUE(cmds.empty());
}

TEST_F(DrawnPopupTest, ShowingAgainClosesTheFirst) {
    backend.showContextMenu(*win, sample(), 100, 100);
    backend.showContextMenu(*win, sample(), 300, 200);
    EXPECT_EQ(takeSignals(), (Signals{"closed"}));

    std::vector<DrawCommand> cmds;
    backend.collectDraw(*win, {640, 480, 1}, cmds);
    ASSERT_GE(cmds.size(), 2u);
    EXPECT_EQ(cmds[1].rect.x, 300.0f);
}

TEST_F(DrawnPopupTest, WorksOnAWindowWithoutAMenuBar) {
    backend.showContextMenu(*win, sample(), 100, 100);
    EXPECT_EQ(backend.topInset(*win), 0.0f);

    std::vector<DrawCommand> cmds;
    backend.collectDraw(*win, {640, 480, 1}, cmds);
    EXPECT_FALSE(cmds.empty());

    SDL_Event wheel{};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.windowID = id();
    EXPECT_TRUE(backend.handleEvent(wheel));
}

TEST_F(DrawnPopupTest, OpenPopupBlocksBarShortcutsAndDrawsOverTheBar) {
    backend.setMenu(*win, barMenu());
    backend.showContextMenu(*win, sample(), 100, 100);

    EXPECT_TRUE(key(SDLK_O, SDL_SCANCODE_O, true, SDL_KMOD_LCTRL));
    EXPECT_TRUE(takeSignals().empty());

    std::vector<DrawCommand> cmds;
    backend.collectDraw(*win, {640, 480, 1}, cmds);
    ASSERT_FALSE(cmds.empty());
    EXPECT_EQ(cmds.front().rect.w, 640.0f);
    EXPECT_EQ(cmds.back().kind, DrawCommand::Kind::Text);

    key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, true);
    takeSignals();
    EXPECT_TRUE(key(SDLK_O, SDL_SCANCODE_O, true, SDL_KMOD_LCTRL));
    EXPECT_EQ(takeSignals(), (Signals{"click:1"}));
}

TEST_F(DrawnPopupTest, ContentBelowStillReachesScriptsAfterClosing) {
    backend.showContextMenu(*win, sample(), 100, 100);
    button(true, 500, 400);
    button(false, 500, 400);
    takeSignals();

    EXPECT_FALSE(button(true, 500, 400));
    EXPECT_FALSE(button(false, 500, 400));
}

TEST_F(DrawnPopupTest, WindowDestroyedDropsThePopup) {
    backend.showContextMenu(*win, sample(), 100, 100);
    backend.windowDestroyed(*win);

    std::vector<DrawCommand> cmds;
    backend.collectDraw(*win, {640, 480, 1}, cmds);
    EXPECT_TRUE(cmds.empty());
    EXPECT_FALSE(button(true, ROW_X, COPY_Y));
    EXPECT_TRUE(takeSignals().empty());
}

TEST_F(DrawnPopupTest, MenuWithoutARootIsRejected) {
    EXPECT_THROW(backend.showContextMenu(*win, Menu{}, 0, 0), std::invalid_argument);
}

TEST_F(DrawnPopupTest, PostClickIsAPlainClick) {
    menu::postClick(7, 3);
    menu::post(menu::Signal::AboutClick, 0);

    SDL_Event e;
    ASSERT_EQ(SDL_PeepEvents(&e, 1, SDL_GETEVENT, menu::eventType(), menu::eventType()), 1);
    EXPECT_EQ(menu::signalOf(e), menu::Signal::Click);
    EXPECT_EQ(e.user.code, 3);
    EXPECT_EQ(menu::generationOf(e), menu::generation());
    ASSERT_EQ(SDL_PeepEvents(&e, 1, SDL_GETEVENT, menu::eventType(), menu::eventType()), 1);
    EXPECT_EQ(menu::signalOf(e), menu::Signal::AboutClick);
}

TEST_F(DrawnPopupTest, PostCarriesTheGenerationAtPostTime) {
    auto before = menu::generation();
    menu::postClick(7, 1);
    auto after = menu::nextGeneration();
    EXPECT_EQ(after, before + 1);

    SDL_Event e;
    ASSERT_EQ(SDL_PeepEvents(&e, 1, SDL_GETEVENT, menu::eventType(), menu::eventType()), 1);
    EXPECT_EQ(menu::generationOf(e), before);
}

TEST(MenuSignal, BackendsWithoutPopupsRefuse) {
    menu::NullBackend none;
    EXPECT_THROW(none.showContextMenu(nullptr, Menu{}, 0, 0), std::runtime_error);
    EXPECT_FALSE(none.setAboutItem(std::string("About")));
}
