#include <gtest/gtest.h>
import std;
import menumodel;

using menu::Item;
using menu::Kind;
using menu::Menu;

namespace {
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

    Menu sample() {
        return Menu{{
            sub("File",
                {leaf("new", "New"), separator(), leaf("open", "Open"),
                 sub("Recent", {leaf("r1", "One")})}),
            sub("View", {leaf("grid", "Grid", Kind::Check)}),
        }};
    }
}

TEST(MenuShortcut, ParsesModifiersAndKeys) {
    auto s = menu::parseShortcut("Cmd+Shift+O");
    ASSERT_TRUE(s);
    EXPECT_TRUE(s->meta);
    EXPECT_TRUE(s->shift);
    EXPECT_FALSE(s->ctrl);
    EXPECT_FALSE(s->alt);
    EXPECT_EQ(s->key, "o");

    s = menu::parseShortcut("ctrl+alt+f5");
    ASSERT_TRUE(s);
    EXPECT_TRUE(s->ctrl);
    EXPECT_TRUE(s->alt);
    EXPECT_EQ(s->key, "F5");

    s = menu::parseShortcut("Enter");
    ASSERT_TRUE(s);
    EXPECT_EQ(s->key, "Enter");
}

TEST(MenuShortcut, CmdOrCtrlIsItsOwnModifier) {
    auto s = menu::parseShortcut("CmdOrCtrl+Shift+S");
    ASSERT_TRUE(s);
    EXPECT_TRUE(s->primary);
    EXPECT_TRUE(s->shift);
    EXPECT_FALSE(s->ctrl);
    EXPECT_FALSE(s->meta);
    EXPECT_EQ(s->key, "s");

    EXPECT_TRUE(menu::parseShortcut("commandorcontrol+q")->primary);
    EXPECT_FALSE(menu::parseShortcut("CmdOrCtrl+CmdOrCtrl+Q").has_value());
}

TEST(MenuShortcut, PlusAsKey) {
    auto s = menu::parseShortcut("Ctrl++");
    ASSERT_TRUE(s);
    EXPECT_TRUE(s->ctrl);
    EXPECT_EQ(s->key, "+");

    s = menu::parseShortcut("+");
    ASSERT_TRUE(s);
    EXPECT_EQ(s->key, "+");
}

TEST(MenuShortcut, RejectsMalformed) {
    for (std::string_view bad :
         {"", "Ctrl+", "Ctrl+Ctrl+A", "Foo+A", "Ctrl+Bogus", "Ctrl+Shift",
          "++", "A+B", "Ctrl+ +A"})
        EXPECT_FALSE(menu::parseShortcut(bad).has_value()) << bad;
}

TEST(MenuModel, ValidSampleValidates) {
    EXPECT_NO_THROW(menu::validate(sample()));
}

TEST(MenuModel, TopLevelMustBeSubmenus) {
    Menu m{{leaf("a", "A")}};
    EXPECT_THROW(menu::validate(m), std::invalid_argument);
}

TEST(MenuModel, ItemsNeedIdAndTitle) {
    EXPECT_THROW(menu::validate(Menu{{sub("F", {leaf("", "NoId")})}}), std::invalid_argument);
    EXPECT_THROW(menu::validate(Menu{{sub("F", {leaf("x", "")})}}), std::invalid_argument);
    EXPECT_THROW(menu::validate(Menu{{sub("", {})}}), std::invalid_argument);
}

TEST(MenuModel, TitlesMustBeUtf8WithoutNul) {
    const std::string badUtf8 = "\xff\xfe";
    const std::string withNul("A\0B", 3);

    EXPECT_THROW(
        menu::validate(Menu{{sub("F", {leaf("x", badUtf8)})}}),
        std::invalid_argument
    );
    EXPECT_THROW(
        menu::validate(Menu{{sub("F", {leaf("x", withNul)})}}),
        std::invalid_argument
    );
    EXPECT_THROW(menu::validate(Menu{{sub(badUtf8, {})}}), std::invalid_argument);
    EXPECT_THROW(
        menu::validate(Menu{{sub("F", {sub(withNul, {})})}}),
        std::invalid_argument
    );
    EXPECT_NO_THROW(menu::validate(Menu{{sub("파일", {leaf("x", "열기 ✓")})}}));

    EXPECT_TRUE(menu::validTitle("Open"));
    EXPECT_FALSE(menu::validTitle(badUtf8));
    EXPECT_FALSE(menu::validTitle(withNul));
}

TEST(MenuModel, DuplicateIdsAcrossSubmenusAreRejected) {
    Menu m{{sub("A", {leaf("x", "X")}), sub("B", {leaf("x", "X2")})}};
    EXPECT_THROW(menu::validate(m), std::invalid_argument);
}

TEST(MenuModel, BadShortcutIsRejectedWithItemId) {
    Item bad = leaf("x", "X");
    bad.shortcut = "Nope+";
    try {
        menu::validate(Menu{{sub("A", {bad})}});
        FAIL() << "expected exception";
    } catch (const std::invalid_argument& e) {
        EXPECT_NE(std::string(e.what()).find("'x'"), std::string::npos);
    }
}

TEST(MenuModel, SeparatorsAndLeavesCannotHaveChildren) {
    Item sep = separator();
    sep.children.push_back(leaf("a", "A"));
    EXPECT_THROW(menu::validate(Menu{{sub("F", {sep})}}), std::invalid_argument);

    Item item = leaf("a", "A");
    item.children.push_back(leaf("b", "B"));
    EXPECT_THROW(menu::validate(Menu{{sub("F", {item})}}), std::invalid_argument);
}

TEST(MenuModel, TagsFollowDepthFirstOrderAndSkipNonClickables) {
    Menu m = sample();
    auto items = menu::clickable(m);
    ASSERT_EQ(items.size(), 4u);
    EXPECT_EQ(items[0]->id, "new");
    EXPECT_EQ(items[1]->id, "open");
    EXPECT_EQ(items[2]->id, "r1");
    EXPECT_EQ(items[3]->id, "grid");

    for (std::size_t i = 0; i < items.size(); i++) {
        int tag = menu::tagOf(m, items[i]->id);
        EXPECT_EQ(tag, static_cast<int>(i) + 1);
        EXPECT_EQ(menu::itemForTag(m, tag), items[i]);
    }
    EXPECT_EQ(menu::tagOf(m, "missing"), 0);
    EXPECT_EQ(menu::itemForTag(m, 0), nullptr);
    EXPECT_EQ(menu::itemForTag(m, 99), nullptr);
    EXPECT_EQ(menu::itemForTag(m, -1), nullptr);
}

TEST(MenuModel, FindReturnsMutableAndConstItems) {
    Menu m = sample();
    Item* open = menu::find(m, "open");
    ASSERT_NE(open, nullptr);
    open->enabled = false;
    EXPECT_FALSE(menu::find(std::as_const(m), "open")->enabled);
    EXPECT_EQ(menu::find(m, "nope"), nullptr);
    EXPECT_EQ(menu::find(m, ""), nullptr);
}

TEST(MenuShortcut, ModifierAliasesMapToTheSameFlags) {
    auto s = menu::parseShortcut("Control+Option+Super+K");
    ASSERT_TRUE(s);
    EXPECT_TRUE(s->ctrl);
    EXPECT_TRUE(s->alt);
    EXPECT_TRUE(s->meta);
    EXPECT_FALSE(s->primary);

    for (std::string_view meta : {"Command+K", "Meta+K", "Win+K", "cmd+K"})
        EXPECT_TRUE(menu::parseShortcut(meta)->meta) << meta;
}

TEST(MenuShortcut, AliasesOfOneModifierCountAsDuplicates) {
    EXPECT_FALSE(menu::parseShortcut("Ctrl+Control+A").has_value());
    EXPECT_FALSE(menu::parseShortcut("Cmd+Super+A").has_value());
    EXPECT_FALSE(menu::parseShortcut("Alt+Option+A").has_value());
}

TEST(MenuShortcut, NamedKeysAreNormalizedToCanonicalCase) {
    EXPECT_EQ(menu::parseShortcut("ctrl+arrowup")->key, "ArrowUp");
    EXPECT_EQ(menu::parseShortcut("ESCAPE")->key, "Escape");
    EXPECT_EQ(menu::parseShortcut("shift+pagedown")->key, "PageDown");
    EXPECT_EQ(menu::parseShortcut("f12")->key, "F12");
}

TEST(MenuShortcut, SingleCharacterKeysAreLowercasedAndDigitsKept) {
    EXPECT_EQ(menu::parseShortcut("Ctrl+Q")->key, "q");
    EXPECT_EQ(menu::parseShortcut("Ctrl+7")->key, "7");
    EXPECT_EQ(menu::parseShortcut("Ctrl+,")->key, ",");
}

TEST(MenuShortcut, FunctionKeysOutsideF1ToF12AreRejected) {
    for (std::string_view bad : {"F0", "F13", "F24", "Ctrl+F99"})
        EXPECT_FALSE(menu::parseShortcut(bad).has_value()) << bad;
}

TEST(MenuModel, SubmenusAndSeparatorsHaveNoTag) {
    Menu m = sample();
    Item* recent = nullptr;
    for (Item& child : m.items[0].children)
        if (child.title == "Recent")
            recent = &child;
    ASSERT_NE(recent, nullptr);
    recent->id = "recent";

    EXPECT_EQ(menu::tagOf(m, "recent"), 0);
    EXPECT_EQ(menu::tagOf(m, ""), 0);
}
