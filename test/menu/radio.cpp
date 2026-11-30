#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import menumodel;

using menu::Item;
using menu::Kind;
using menu::Menu;

namespace {
    Item radio(std::string id, std::string group, bool checked = false) {
        Item i;
        i.kind = Kind::Check;
        i.id = id;
        i.title = id;
        i.radio = true;
        i.group = std::move(group);
        i.checked = checked;
        return i;
    }

    Item sub(std::string title, std::vector<Item> children) {
        Item i;
        i.kind = Kind::Submenu;
        i.title = std::move(title);
        i.children = std::move(children);
        return i;
    }

    // small, medium, large는 size 그룹, light, dark는 theme 그룹
    Menu sample() {
        return Menu{{
            sub("View",
                {radio("small", "size"), radio("medium", "size", true),
                 radio("large", "size"), radio("light", "theme", true),
                 radio("dark", "theme")}),
        }};
    }

    std::string validationError(const Menu& m) {
        try {
            menu::validate(m);
        } catch (const std::invalid_argument& e) {
            return e.what();
        }
        return "";
    }

    std::vector<std::string> ids(const std::vector<Item*>& items) {
        std::vector<std::string> out;
        for (const Item* i : items)
            out.push_back(i->id);
        std::ranges::sort(out);
        return out;
    }
}

TEST(MenuRadio, ValidMenuPasses) {
    EXPECT_NO_THROW(menu::validate(sample()));
}

TEST(MenuRadio, RadioWithoutGroupIsRejected) {
    Menu m{{sub("View", {radio("a", "")})}};
    EXPECT_THAT(validationError(m), testing::HasSubstr("needs a Group"));
}

TEST(MenuRadio, GroupWithoutRadioIsRejected) {
    Item plain;
    plain.id = "a";
    plain.title = "A";
    plain.group = "g";
    Menu m{{sub("View", {plain})}};
    EXPECT_THAT(validationError(m), testing::HasSubstr("not Radio"));
}

TEST(MenuRadio, GroupAcrossSubmenusIsRejected) {
    Menu m{{
        sub("View", {radio("a", "g")}),
        sub("Edit", {radio("b", "g")}),
    }};
    EXPECT_THAT(validationError(m), testing::HasSubstr("spans more than one"));

    Menu nested{{sub("View", {radio("a", "g"), sub("More", {radio("b", "g")})})}};
    EXPECT_THAT(validationError(nested), testing::HasSubstr("spans more than one"));
}

TEST(MenuRadio, TwoInitiallyCheckedIsRejected) {
    Menu m{{sub("View", {radio("a", "g", true), radio("b", "g", true)})}};
    EXPECT_THAT(validationError(m), testing::HasSubstr("more than one checked"));
}

TEST(MenuRadio, SameGroupNameInTwoMenusIsFineWhenNoneChecked) {
    Menu m{{sub("View", {radio("a", "g"), radio("b", "g")})}};
    EXPECT_NO_THROW(menu::validate(m));
}

TEST(MenuRadio, RadioOnPlainItemOrSubmenuIsRejected) {
    Item plain;
    plain.id = "a";
    plain.title = "A";
    plain.radio = true;
    plain.group = "g";
    EXPECT_THAT(
        validationError(Menu{{sub("View", {plain})}}),
        testing::HasSubstr("cannot be Radio")
    );

    Item s = sub("Inner", {});
    s.radio = true;
    EXPECT_THAT(
        validationError(Menu{{sub("View", {s})}}),
        testing::HasSubstr("cannot be Radio")
    );
}

TEST(MenuRadio, SelectChecksOneAndClearsTheRestOfTheGroup) {
    Menu m = sample();
    auto changed = menu::selectRadio(m, "large");

    EXPECT_EQ(ids(changed), (std::vector<std::string>{"large", "medium"}));
    EXPECT_TRUE(menu::find(m, "large")->checked);
    EXPECT_FALSE(menu::find(m, "medium")->checked);
    EXPECT_FALSE(menu::find(m, "small")->checked);
}

TEST(MenuRadio, SelectLeavesOtherGroupsAlone) {
    Menu m = sample();
    menu::selectRadio(m, "small");
    EXPECT_TRUE(menu::find(m, "light")->checked);
    EXPECT_FALSE(menu::find(m, "dark")->checked);
}

TEST(MenuRadio, SelectingTheCheckedItemChangesNothing) {
    Menu m = sample();
    EXPECT_TRUE(menu::selectRadio(m, "medium").empty());
    EXPECT_TRUE(menu::find(m, "medium")->checked);
}

TEST(MenuRadio, SelectInAGroupWithNoneCheckedReportsOnlyTheChosen) {
    Menu m{{sub("View", {radio("a", "g"), radio("b", "g")})}};
    EXPECT_EQ(ids(menu::selectRadio(m, "b")), (std::vector<std::string>{"b"}));
}

TEST(MenuRadio, SelectOnUnknownOrNonRadioIdDoesNothing) {
    Menu m = sample();
    m.items[0].children.push_back(Item{.kind = Kind::Check, .id = "c", .title = "C"});

    EXPECT_TRUE(menu::selectRadio(m, "nope").empty());
    EXPECT_TRUE(menu::selectRadio(m, "c").empty());
    EXPECT_FALSE(menu::find(m, "c")->checked);
    EXPECT_TRUE(menu::find(m, "medium")->checked);
}
