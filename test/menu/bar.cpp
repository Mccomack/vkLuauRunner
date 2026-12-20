#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import menubar;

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

    constexpr float W = 800;

    Item leaf(std::string id, std::string title, Kind kind = Kind::Item) {
        Item i;
        i.kind = kind;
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

    Item separator() {
        Item i;
        i.kind = Kind::Separator;
        return i;
    }

    // 태그: new=1 open=2 off=3 deep=4 grid=5 zoom=6
    Menu sample() {
        Item open = leaf("open", "Open");
        open.shortcut = "CmdOrCtrl+O";
        Item off = leaf("off", "Off");
        off.enabled = false;
        return Menu{{
            sub("File",
                {leaf("new", "New"), separator(), open, off,
                 sub("Recent", {leaf("deep", "Deep")})}),
            sub("View", {leaf("grid", "Grid", Kind::Check), leaf("zoom", "Zoom")}),
        }};
    }

    // File 제목: x 4..56, View 제목: 56..108. 첫 패널 행: y 26부터
    constexpr float FILE_X = 20, VIEW_X = 70, TITLE_Y = 10;
    // File 패널 행 중심: New, (구분선), Open, Off, Recent
    constexpr float NEW_Y = 38, OPEN_Y = 26 + 24 + 9 + 12, OFF_Y = OPEN_Y + 24,
                    RECENT_Y = OFF_Y + 24;

    menu::Result move(Bar& b, float x, float y) {
        return b.mouseMotion(x, y, W, measure);
    }
    menu::Result click(Bar& b, float x, float y, int button = SDL_BUTTON_LEFT) {
        auto down = b.mouseButton(true, button, x, y, W, measure);
        b.mouseButton(false, button, x, y, W, measure);
        return down;
    }

    SDL_KeyboardEvent key(SDL_Keycode k, SDL_Keymod mod = 0, bool repeat = false) {
        SDL_KeyboardEvent e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key = k;
        e.mod = mod;
        e.down = true;
        e.repeat = repeat;
        return e;
    }

    std::vector<DrawCommand> draw(const Bar& b) {
        std::vector<DrawCommand> out;
        b.draw(out, W, measure);
        return out;
    }

    bool hasText(const std::vector<DrawCommand>& v, std::string_view t) {
        return std::ranges::any_of(v, [&](const DrawCommand& c) {
            return c.kind == DrawCommand::Kind::Text && c.text == t;
        });
    }

    bool hasColor(const std::vector<DrawCommand>& v, menu::Color c) {
        return std::ranges::any_of(v, [&](const DrawCommand& d) {
            return d.kind == DrawCommand::Kind::Rect && d.color.r == c.r &&
                   d.color.g == c.g && d.color.b == c.b;
        });
    }
}

TEST(MenuBar, ClosedBarDrawsTitlesOnly) {
    Bar bar(sample());
    auto cmds = draw(bar);

    EXPECT_TRUE(hasText(cmds, "File"));
    EXPECT_TRUE(hasText(cmds, "View"));
    EXPECT_FALSE(hasText(cmds, "New"));
    EXPECT_FALSE(bar.isOpen());
}

TEST(MenuBar, DrawnRectsHaveSquareCorners) {
    Bar bar(sample());
    move(bar, FILE_X, TITLE_Y);
    bar.mouseButton(true, SDL_BUTTON_LEFT, FILE_X, TITLE_Y, W, measure);
    ASSERT_TRUE(bar.isOpen());

    auto cmds = draw(bar);
    ASSERT_FALSE(cmds.empty());
    EXPECT_EQ(DrawCommand{}.radius, 0.0f);
    for (const DrawCommand& c : cmds)
        EXPECT_EQ(c.radius, 0.0f);
}

TEST(MenuBar, OnlyTheBarAreaIsConsumedWhenClosed) {
    Bar bar(sample());
    EXPECT_TRUE(move(bar, 300, 10).consumed);
    EXPECT_FALSE(move(bar, 300, 200).consumed);

    auto below = bar.mouseButton(true, SDL_BUTTON_LEFT, 300, 200, W, measure);
    EXPECT_FALSE(below.consumed);
    EXPECT_FALSE(bar.mouseButton(false, SDL_BUTTON_LEFT, 300, 200, W, measure).consumed);
}

TEST(MenuBar, HoverHighlightsTitleWithoutOpening) {
    Bar bar(sample());
    move(bar, FILE_X, TITLE_Y);

    EXPECT_FALSE(bar.isOpen());
    EXPECT_TRUE(hasColor(draw(bar), menu::Theme{}.titleHover));

    move(bar, 400, 200);
    EXPECT_FALSE(hasColor(draw(bar), menu::Theme{}.titleHover));
}

TEST(MenuBar, ClickTitleOpensAndSecondClickCloses) {
    Bar bar(sample());
    EXPECT_TRUE(click(bar, FILE_X, TITLE_Y).consumed);
    EXPECT_TRUE(bar.isOpen());
    EXPECT_TRUE(hasText(draw(bar), "New"));

    click(bar, FILE_X, TITLE_Y);
    EXPECT_FALSE(bar.isOpen());
    EXPECT_FALSE(hasText(draw(bar), "New"));
}

TEST(MenuBar, HoveringAnotherTitleSwitchesWhileOpen) {
    Bar bar(sample());
    click(bar, FILE_X, TITLE_Y);
    move(bar, VIEW_X, TITLE_Y);

    auto cmds = draw(bar);
    EXPECT_TRUE(hasText(cmds, "Grid"));
    EXPECT_FALSE(hasText(cmds, "New"));
}

TEST(MenuBar, ClickingAnItemReturnsItsTagAndCloses) {
    Bar bar(sample());
    click(bar, FILE_X, TITLE_Y);

    auto r = click(bar, FILE_X + 10, NEW_Y);
    EXPECT_TRUE(r.consumed);
    EXPECT_EQ(r.clickedTag, 1);
    EXPECT_FALSE(bar.isOpen());

    click(bar, FILE_X, TITLE_Y);
    EXPECT_EQ(click(bar, FILE_X + 10, OPEN_Y).clickedTag, 2);
}

TEST(MenuBar, DisabledItemsAndSeparatorsDoNothingAndStayOpen) {
    Bar bar(sample());
    click(bar, FILE_X, TITLE_Y);

    auto disabled = click(bar, FILE_X + 10, OFF_Y);
    EXPECT_TRUE(disabled.consumed);
    EXPECT_EQ(disabled.clickedTag, 0);
    EXPECT_TRUE(bar.isOpen());

    auto sep = click(bar, FILE_X + 10, 26 + 24 + 4);
    EXPECT_TRUE(sep.consumed);
    EXPECT_EQ(sep.clickedTag, 0);
    EXPECT_TRUE(bar.isOpen());
}

TEST(MenuBar, ClickingOutsideClosesAndIsConsumed) {
    Bar bar(sample());
    click(bar, FILE_X, TITLE_Y);

    auto r = click(bar, 600, 400);
    EXPECT_TRUE(r.consumed);
    EXPECT_EQ(r.clickedTag, 0);
    EXPECT_FALSE(bar.isOpen());
}

TEST(MenuBar, ButtonUpAfterAConsumedDownIsConsumedOnce) {
    Bar bar(sample());
    bar.mouseButton(true, SDL_BUTTON_LEFT, FILE_X, TITLE_Y, W, measure);
    EXPECT_TRUE(bar.mouseButton(false, SDL_BUTTON_LEFT, FILE_X, TITLE_Y, W, measure).consumed);
    EXPECT_FALSE(bar.mouseButton(false, SDL_BUTTON_LEFT, 500, 500, W, measure).consumed);
}

TEST(MenuBar, RightClickInBarIsConsumedAndClosesOpenMenu) {
    Bar bar(sample());
    click(bar, FILE_X, TITLE_Y);
    EXPECT_TRUE(click(bar, FILE_X, TITLE_Y, SDL_BUTTON_RIGHT).consumed);
    EXPECT_FALSE(bar.isOpen());
}

TEST(MenuBar, SubmenuOpensOnHoverAndItsItemIsClickable) {
    Bar bar(sample());
    click(bar, FILE_X, TITLE_Y);
    move(bar, FILE_X + 10, RECENT_Y);

    auto cmds = draw(bar);
    EXPECT_TRUE(hasText(cmds, "Deep"));
    EXPECT_TRUE(hasText(cmds, ">"));

    // 하위 패널은 부모 패널 오른쪽: 부모 폭만큼 오른쪽, Recent 행과 같은 높이
    float subX = 0;
    for (const auto& c : cmds)
        if (c.kind == DrawCommand::Kind::Text && c.text == "Deep")
            subX = c.rect.x;
    ASSERT_GT(subX, FILE_X + 100);

    auto r = click(bar, subX + 4, RECENT_Y);
    EXPECT_EQ(r.clickedTag, 4);
    EXPECT_FALSE(bar.isOpen());
}

TEST(MenuBar, HighlightedRowIsDrawnInTheHighlightColor) {
    Bar bar(sample());
    click(bar, FILE_X, TITLE_Y);
    EXPECT_FALSE(hasColor(draw(bar), menu::Theme{}.rowHighlight));

    move(bar, FILE_X + 10, NEW_Y);
    EXPECT_TRUE(hasColor(draw(bar), menu::Theme{}.rowHighlight));

    move(bar, FILE_X + 10, OFF_Y);
    EXPECT_FALSE(hasColor(draw(bar), menu::Theme{}.rowHighlight));

    move(bar, FILE_X + 10, NEW_Y);
    move(bar, FILE_X + 10, 26 + 24 + 4);  // 구분선
    EXPECT_FALSE(hasColor(draw(bar), menu::Theme{}.rowHighlight));
}

TEST(MenuBar, CheckedItemDrawsAMarkAndShortcutShowsLabel) {
    Menu m = sample();
    menu::find(m, "grid")->checked = true;
    Bar bar(m);

    click(bar, VIEW_X, TITLE_Y);
    auto cmds = draw(bar);
    // 배경과 테두리 말고 항목 글자 색으로 칠한 작은 사각형
    bool mark = std::ranges::any_of(cmds, [](const DrawCommand& c) {
        return c.kind == DrawCommand::Kind::Rect && c.rect.w == 6 && c.rect.h == 6;
    });
    EXPECT_TRUE(mark);

    Bar file(sample());
    click(file, FILE_X, TITLE_Y);
    EXPECT_TRUE(hasText(draw(file), "Ctrl+O"));
}

TEST(MenuBar, UpdateItemAffectsEnabledStateAndChecks) {
    Bar bar(sample());
    Item grid = *menu::find(bar.menu(), "grid");
    grid.checked = true;
    bar.updateItem(5, grid);
    EXPECT_TRUE(menu::find(bar.menu(), "grid")->checked);

    Item neu = *menu::find(bar.menu(), "new");
    neu.enabled = false;
    bar.updateItem(1, neu);

    click(bar, FILE_X, TITLE_Y);
    EXPECT_EQ(click(bar, FILE_X + 10, NEW_Y).clickedTag, 0);
    EXPECT_TRUE(bar.isOpen());
}

TEST(MenuBar, F10OpensAndArrowsNavigate) {
    Bar bar(sample());
    EXPECT_TRUE(bar.keyDown(key(SDLK_F10)).consumed);
    EXPECT_TRUE(bar.isOpen());

    bar.keyDown(key(SDLK_DOWN));  // 첫 항목 New
    EXPECT_EQ(bar.keyDown(key(SDLK_RETURN)).clickedTag, 1);
    EXPECT_FALSE(bar.isOpen());
}

TEST(MenuBar, ArrowDownSkipsSeparatorsAndDisabledRowsAndWraps) {
    Bar bar(sample());
    bar.keyDown(key(SDLK_F10));
    bar.keyDown(key(SDLK_DOWN));  // New
    bar.keyDown(key(SDLK_DOWN));  // 구분선 건너뛰고 Open
    EXPECT_EQ(bar.keyDown(key(SDLK_RETURN)).clickedTag, 2);

    bar.keyDown(key(SDLK_F10));
    bar.keyDown(key(SDLK_DOWN));  // New
    bar.keyDown(key(SDLK_UP));    // 위로 감싸서 Recent(하위 메뉴)
    bar.keyDown(key(SDLK_UP));    // Off는 비활성이라 건너뛰고 Open
    EXPECT_EQ(bar.keyDown(key(SDLK_RETURN)).clickedTag, 2);
}

TEST(MenuBar, LeftAndRightSwitchTopLevelMenus) {
    Bar bar(sample());
    bar.keyDown(key(SDLK_F10));
    bar.keyDown(key(SDLK_RIGHT));
    EXPECT_TRUE(hasText(draw(bar), "Grid"));

    bar.keyDown(key(SDLK_RIGHT));  // 감싸서 File
    EXPECT_TRUE(hasText(draw(bar), "New"));

    bar.keyDown(key(SDLK_LEFT));
    EXPECT_TRUE(hasText(draw(bar), "Grid"));
}

TEST(MenuBar, RightEntersSubmenuAndEscapeStepsBack) {
    Bar bar(sample());
    bar.keyDown(key(SDLK_F10));
    for (int i = 0; i < 3; i++)
        bar.keyDown(key(SDLK_DOWN));  // New, Open, (Off 건너뜀) Recent
    bar.keyDown(key(SDLK_RIGHT));

    EXPECT_TRUE(hasText(draw(bar), "Deep"));
    EXPECT_EQ(bar.keyDown(key(SDLK_RETURN)).clickedTag, 4);
}

TEST(MenuBar, EscapeClosesAndKeysAreConsumedWhileOpen) {
    Bar bar(sample());
    bar.keyDown(key(SDLK_F10));

    EXPECT_TRUE(bar.keyDown(key(SDLK_A)).consumed);
    EXPECT_TRUE(bar.isOpen());

    EXPECT_TRUE(bar.keyDown(key(SDLK_ESCAPE)).consumed);
    EXPECT_FALSE(bar.isOpen());
}

TEST(MenuBar, ShortcutsFireWhenClosedWithExactModifiers) {
    Bar bar(sample());

    auto r = bar.keyDown(key(SDLK_O, SDL_KMOD_LCTRL));
    EXPECT_TRUE(r.consumed);
    EXPECT_EQ(r.clickedTag, 2);

    EXPECT_FALSE(bar.keyDown(key(SDLK_O)).consumed);
    EXPECT_FALSE(bar.keyDown(key(SDLK_O, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT)).consumed);
    EXPECT_FALSE(bar.keyDown(key(SDLK_P, SDL_KMOD_LCTRL)).consumed);
    EXPECT_FALSE(bar.keyDown(key(SDLK_O, SDL_KMOD_LCTRL, true)).consumed);
}

TEST(MenuBar, DisabledItemsShortcutsDoNotFire) {
    Menu m = sample();
    menu::find(m, "open")->enabled = false;
    Bar bar(m);
    EXPECT_FALSE(bar.keyDown(key(SDLK_O, SDL_KMOD_LCTRL)).consumed);
}

TEST(MenuBar, CmdOrCtrlFollowsThePlatformSetting) {
    menu::Theme mac;
    mac.primaryIsMeta = true;
    Bar bar(sample(), mac);

    EXPECT_EQ(bar.keyDown(key(SDLK_O, SDL_KMOD_LGUI)).clickedTag, 2);
    EXPECT_FALSE(bar.keyDown(key(SDLK_O, SDL_KMOD_LCTRL)).consumed);

    click(bar, FILE_X, TITLE_Y);
    EXPECT_TRUE(hasText(draw(bar), "Cmd+O"));
}

TEST(MenuBar, NamedAndFunctionKeyShortcuts) {
    Menu m{{sub("A", {leaf("f5", "Refresh"), leaf("up", "Up"), leaf("plus", "Plus")})}};
    menu::find(m, "f5")->shortcut = "F5";
    menu::find(m, "up")->shortcut = "Shift+ArrowUp";
    menu::find(m, "plus")->shortcut = "Ctrl++";
    Bar bar(m);

    EXPECT_EQ(bar.keyDown(key(SDLK_F5)).clickedTag, 1);
    EXPECT_EQ(bar.keyDown(key(SDLK_UP, SDL_KMOD_LSHIFT)).clickedTag, 2);
    EXPECT_EQ(bar.keyDown(key(SDLK_PLUS, SDL_KMOD_LCTRL)).clickedTag, 3);
}

TEST(MenuBar, ShortcutKeyTypedWithShiftMatches) {
    Menu m{{sub("A", {leaf("plus", "Plus"), leaf("ask", "Ask")})}};
    menu::find(m, "plus")->shortcut = "Ctrl++";
    menu::find(m, "ask")->shortcut = "Ctrl+Shift+?";
    Bar bar(m);
    auto typed = [](SDL_Scancode sc, SDL_Keycode k, SDL_Keymod mod) {
        SDL_KeyboardEvent e = key(k, mod);
        e.scancode = sc;
        return e;
    };

    EXPECT_EQ(
        bar.keyDown(typed(
            SDL_SCANCODE_EQUALS, SDLK_EQUALS, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT
        )).clickedTag,
        1
    );
    EXPECT_EQ(
        bar.keyDown(typed(
            SDL_SCANCODE_SLASH, SDLK_SLASH, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT
        )).clickedTag,
        2
    );
    EXPECT_FALSE(
        bar.keyDown(typed(SDL_SCANCODE_EQUALS, SDLK_EQUALS, SDL_KMOD_LCTRL))
            .consumed
    );
}

TEST(MenuBar, CloseAndMouseLeftReset) {
    Bar bar(sample());
    click(bar, FILE_X, TITLE_Y);
    bar.close();
    EXPECT_FALSE(bar.isOpen());

    move(bar, FILE_X, TITLE_Y);
    bar.mouseLeft();
    EXPECT_FALSE(hasColor(draw(bar), menu::Theme{}.titleHover));
}

TEST(MenuBar, PanelIsShiftedLeftToStayInsideTheWindow) {
    constexpr float narrow = 180;
    Bar bar(sample());
    bar.mouseButton(true, SDL_BUTTON_LEFT, VIEW_X, TITLE_Y, narrow, measure);

    std::vector<DrawCommand> out;
    bar.draw(out, narrow, measure);

    bool sawPanel = false;
    for (const auto& c : out) {
        // 창 폭 전체를 덮는 메뉴바 자체는 제외
        if (c.kind != DrawCommand::Kind::Rect || c.rect.w >= narrow)
            continue;
        sawPanel = true;
        EXPECT_GE(c.rect.x, 0.0f);
        EXPECT_LE(c.rect.x + c.rect.w, narrow + 1);
    }
    EXPECT_TRUE(sawPanel);
}

TEST(MenuBar, EscapeStepsBackOneLevelAtATime) {
    Bar bar(sample());
    bar.keyDown(key(SDLK_F10));
    for (int i = 0; i < 3; i++)
        bar.keyDown(key(SDLK_DOWN));  // Recent
    bar.keyDown(key(SDLK_RIGHT));     // Deep
    ASSERT_TRUE(hasText(draw(bar), "Deep"));

    // Recent 행만 남아 하위 패널은 아직 보임
    EXPECT_TRUE(bar.keyDown(key(SDLK_ESCAPE)).consumed);
    EXPECT_TRUE(bar.isOpen());
    EXPECT_TRUE(hasText(draw(bar), "Deep"));

    bar.keyDown(key(SDLK_ESCAPE));
    EXPECT_TRUE(bar.isOpen());
    EXPECT_FALSE(hasText(draw(bar), "Deep"));
    EXPECT_TRUE(hasText(draw(bar), "New"));

    bar.keyDown(key(SDLK_ESCAPE));
    EXPECT_FALSE(bar.isOpen());
}

TEST(MenuBar, LeftInsideASubmenuStepsBackInsteadOfSwitchingMenus) {
    Bar bar(sample());
    bar.keyDown(key(SDLK_F10));
    for (int i = 0; i < 3; i++)
        bar.keyDown(key(SDLK_DOWN));
    bar.keyDown(key(SDLK_RIGHT));

    bar.keyDown(key(SDLK_LEFT));
    bar.keyDown(key(SDLK_LEFT));
    auto cmds = draw(bar);
    EXPECT_TRUE(hasText(cmds, "New"));
    EXPECT_FALSE(hasText(cmds, "Grid"));
}

TEST(MenuBar, F10WhileOpenClosesAndRepeatDoesNotOpen) {
    Bar bar(sample());
    EXPECT_FALSE(bar.keyDown(key(SDLK_F10, 0, true)).consumed);
    EXPECT_FALSE(bar.isOpen());

    bar.keyDown(key(SDLK_F10));
    EXPECT_TRUE(bar.keyDown(key(SDLK_F10)).consumed);
    EXPECT_FALSE(bar.isOpen());
}

TEST(MenuBar, EnterOnATopLevelTitleOpensItsFirstItemWithoutClicking) {
    Bar bar(sample());
    bar.keyDown(key(SDLK_F10));

    auto r = bar.keyDown(key(SDLK_RETURN));
    EXPECT_TRUE(r.consumed);
    EXPECT_EQ(r.clickedTag, 0);
    EXPECT_TRUE(bar.isOpen());
    EXPECT_TRUE(hasColor(draw(bar), menu::Theme{}.rowHighlight));

    EXPECT_EQ(bar.keyDown(key(SDLK_SPACE)).clickedTag, 1);
}

TEST(MenuBar, ClickingACheckItemReportsItsTagAndLeavesTheStateToTheOwner) {
    Bar bar(sample());
    click(bar, VIEW_X, TITLE_Y);

    auto r = click(bar, VIEW_X + 10, 26 + 12);
    EXPECT_EQ(r.clickedTag, 5);
    EXPECT_FALSE(menu::find(bar.menu(), "grid")->checked);
}

TEST(MenuBar, CheckMarkFollowsUpdateItem) {
    auto hasMark = [](const std::vector<DrawCommand>& cmds) {
        return std::ranges::any_of(cmds, [](const DrawCommand& c) {
            return c.kind == DrawCommand::Kind::Rect && c.rect.w == 6 &&
                   c.rect.h == 6;
        });
    };

    Bar bar(sample());
    click(bar, VIEW_X, TITLE_Y);
    EXPECT_FALSE(hasMark(draw(bar)));

    Item grid = *menu::find(bar.menu(), "grid");
    grid.checked = true;
    bar.updateItem(5, grid);
    EXPECT_TRUE(hasMark(draw(bar)));

    grid.checked = false;
    bar.updateItem(5, grid);
    EXPECT_FALSE(hasMark(draw(bar)));
}

TEST(MenuBar, UpdateItemWithUnknownTagChangesNothing) {
    Bar bar(sample());
    Item fake = leaf("x", "Changed");
    bar.updateItem(0, fake);
    bar.updateItem(99, fake);

    for (const Item* item : menu::clickable(bar.menu()))
        EXPECT_NE(item->title, "Changed");
}

TEST(MenuBar, HoveringAnotherRowClosesTheOpenSubmenu) {
    Bar bar(sample());
    click(bar, FILE_X, TITLE_Y);
    move(bar, FILE_X + 10, RECENT_Y);
    ASSERT_TRUE(hasText(draw(bar), "Deep"));

    move(bar, FILE_X + 10, NEW_Y);
    EXPECT_FALSE(hasText(draw(bar), "Deep"));
    EXPECT_TRUE(bar.isOpen());
}

TEST(MenuBar, EmptyMenuIgnoresF10) {
    Bar bar(Menu{});
    EXPECT_FALSE(bar.keyDown(key(SDLK_F10)).consumed);
    EXPECT_FALSE(bar.isOpen());
}

TEST(MenuBar, DisabledItemCannotBeActivatedByKeyboard) {
    Menu m{{sub("A", {leaf("off", "Off"), leaf("on", "On")})}};
    menu::find(m, "off")->enabled = false;
    Bar bar(m);

    bar.keyDown(key(SDLK_F10));
    bar.keyDown(key(SDLK_DOWN));
    EXPECT_EQ(bar.keyDown(key(SDLK_RETURN)).clickedTag, 2);
}
