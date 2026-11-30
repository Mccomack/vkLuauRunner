export module menumodel;

import std;

export namespace menu {
    enum class Kind { Item, Check, Separator, Submenu };

    struct Item {
        Kind kind = Kind::Item;
        // Item과 Check만 가짐. 메뉴 전체에서 유일
        std::string id;
        std::string title;
        // 예: "CmdOrCtrl+O", "Ctrl+Shift+S". 비면 없음
        std::string shortcut;
        bool enabled = true;
        bool checked = false;
        // Submenu만 가짐
        std::vector<Item> children;
    };

    // 최상위 항목은 모두 Submenu
    struct Menu {
        std::vector<Item> items;
    };

    struct Shortcut {
        bool ctrl = false;
        bool shift = false;
        bool alt = false;
        // macOS의 Command, Windows의 Win 키
        bool meta = false;
        // CmdOrCtrl: macOS는 Command, 그 밖에는 Ctrl
        bool primary = false;
        // 한 글자(소문자) 또는 Enter, Tab, Space, F1..F12, ArrowUp 등
        std::string key;
    };

    // 형식 오류, 키 없음, 중복 수정자는 nullopt
    std::optional<Shortcut> parseShortcut(std::string_view text);

    // 잘못된 구조는 std::invalid_argument
    void validate(const Menu& menu);

    // 클릭 가능한 항목(Item, Check)을 깊이 우선 순서로 나열. 태그 = 인덱스 + 1
    std::vector<const Item*> clickable(const Menu& menu);

    Item* find(Menu& menu, std::string_view id);
    const Item* find(const Menu& menu, std::string_view id);
    int tagOf(const Menu& menu, std::string_view id);
    const Item* itemForTag(const Menu& menu, int tag);
}

namespace {
    void collect(const menu::Item& item, std::vector<const menu::Item*>& out) {
        if (item.kind == menu::Kind::Item || item.kind == menu::Kind::Check)
            out.push_back(&item);
        for (const menu::Item& child : item.children)
            collect(child, out);
    }

    template <typename M, typename I>
    I* findIn(M& menu, std::string_view id) {
        std::vector<I*> stack;
        for (auto& item : menu.items)
            stack.push_back(&item);
        while (!stack.empty()) {
            I* item = stack.back();
            stack.pop_back();
            if (!item->id.empty() && item->id == id)
                return item;
            for (auto& child : item->children)
                stack.push_back(&child);
        }
        return nullptr;
    }

    void validateItem(
        const menu::Item& item,
        bool topLevel,
        std::set<std::string, std::less<>>& ids
    ) {
        using menu::Kind;

        if (topLevel && item.kind != Kind::Submenu)
            throw std::invalid_argument(
                "top-level menu entries must be submenus"
            );

        switch (item.kind) {
            case Kind::Separator:
                if (!item.children.empty())
                    throw std::invalid_argument("separators cannot have items");
                return;
            case Kind::Submenu:
                if (item.title.empty())
                    throw std::invalid_argument("a submenu needs a Title");
                for (const menu::Item& child : item.children)
                    validateItem(child, false, ids);
                return;
            case Kind::Item:
            case Kind::Check:
                if (!item.children.empty())
                    throw std::invalid_argument(
                        "only submenus can contain items"
                    );
                if (item.title.empty())
                    throw std::invalid_argument("a menu item needs a Title");
                if (item.id.empty())
                    throw std::invalid_argument(
                        std::format("menu item '{}' needs an Id", item.title)
                    );
                if (!ids.insert(item.id).second)
                    throw std::invalid_argument(
                        std::format("duplicate menu item Id '{}'", item.id)
                    );
                if (!item.shortcut.empty() &&
                    !menu::parseShortcut(item.shortcut))
                    throw std::invalid_argument(std::format(
                        "invalid shortcut '{}' on '{}'",
                        item.shortcut,
                        item.id
                    ));
                return;
        }
    }

    bool equalsNoCase(std::string_view a, std::string_view b) {
        return std::ranges::equal(a, b, [](char x, char y) {
            return std::tolower(static_cast<unsigned char>(x)) ==
                   std::tolower(static_cast<unsigned char>(y));
        });
    }
}

std::optional<menu::Shortcut> menu::parseShortcut(std::string_view text) {
    static constexpr std::array<std::string_view, 26> kNamedKeys = {
        "Enter", "Tab",       "Space",     "Escape",    "Backspace",
        "Delete", "Home",     "End",       "PageUp",    "PageDown",
        "ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight", "F1",
        "F2",    "F3",        "F4",        "F5",        "F6",
        "F7",    "F8",        "F9",        "F10",       "F11",
        "F12"
    };

    // 마지막 조각이 키, 나머지는 수정자. "Ctrl++"는 키가 '+'
    std::string_view modifiers = text;
    std::string_view keyPart;
    if (text.ends_with('+')) {
        if (text == "+") {
            keyPart = "+";
            modifiers = {};
        } else if (text.ends_with("++") && text.size() > 2) {
            keyPart = "+";
            modifiers = text.substr(0, text.size() - 2);
        } else {
            return std::nullopt;
        }
    } else {
        std::size_t pos = text.rfind('+');
        keyPart = pos == std::string_view::npos ? text : text.substr(pos + 1);
        modifiers = pos == std::string_view::npos ? std::string_view{}
                                                  : text.substr(0, pos);
    }

    Shortcut result;

    std::size_t start = 0;
    while (!modifiers.empty() && start <= modifiers.size()) {
        std::size_t plus = modifiers.find('+', start);
        std::string_view part = modifiers.substr(
            start, plus == std::string_view::npos ? plus : plus - start
        );

        bool* flag = nullptr;
        if (equalsNoCase(part, "ctrl") || equalsNoCase(part, "control"))
            flag = &result.ctrl;
        else if (equalsNoCase(part, "shift"))
            flag = &result.shift;
        else if (equalsNoCase(part, "alt") || equalsNoCase(part, "option"))
            flag = &result.alt;
        else if (
            equalsNoCase(part, "cmdorctrl") ||
            equalsNoCase(part, "commandorcontrol")
        )
            flag = &result.primary;
        else if (
            equalsNoCase(part, "cmd") || equalsNoCase(part, "command") ||
            equalsNoCase(part, "meta") || equalsNoCase(part, "super") ||
            equalsNoCase(part, "win")
        )
            flag = &result.meta;

        if (!flag || *flag)
            return std::nullopt;
        *flag = true;

        if (plus == std::string_view::npos)
            break;
        start = plus + 1;
    }

    if (keyPart.size() == 1) {
        result.key = std::string(
            1,
            static_cast<char>(
                std::tolower(static_cast<unsigned char>(keyPart[0]))
            )
        );
        return result;
    }

    for (std::string_view name : kNamedKeys) {
        if (equalsNoCase(keyPart, name)) {
            result.key = std::string(name);
            return result;
        }
    }
    return std::nullopt;
}

void menu::validate(const Menu& menu) {
    std::set<std::string, std::less<>> ids;
    for (const Item& item : menu.items)
        validateItem(item, true, ids);
}

std::vector<const menu::Item*> menu::clickable(const Menu& menu) {
    std::vector<const Item*> out;
    for (const Item& item : menu.items)
        collect(item, out);
    return out;
}

menu::Item* menu::find(Menu& menu, std::string_view id) {
    return findIn<Menu, Item>(menu, id);
}

const menu::Item* menu::find(const Menu& menu, std::string_view id) {
    return findIn<const Menu, const Item>(menu, id);
}

int menu::tagOf(const Menu& menu, std::string_view id) {
    auto items = clickable(menu);
    for (std::size_t i = 0; i < items.size(); i++)
        if (items[i]->id == id)
            return static_cast<int>(i) + 1;
    return 0;
}

const menu::Item* menu::itemForTag(const Menu& menu, int tag) {
    auto items = clickable(menu);
    if (tag < 1 || static_cast<std::size_t>(tag) > items.size())
        return nullptr;
    return items[tag - 1];
}
