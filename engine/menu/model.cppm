export module menumodel;
import utf8;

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
        // Check만 가짐. 같은 group 안에서 하나만 체크
        bool radio = false;
        std::string group;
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

    bool validTitle(std::string_view title);
    // 아니면 std::invalid_argument
    void requireValidTitle(std::string_view title);

    // 잘못된 구조는 std::invalid_argument
    void validate(const Menu& menu);

    // 클릭 가능한 항목(Item, Check)을 깊이 우선 순서로 나열. 태그 = 인덱스 + 1
    std::vector<const Item*> clickable(const Menu& menu);

    // id 라디오 항목을 체크하고 같은 그룹의 나머지를 해제. 상태가 바뀐 항목만
    // 돌려줌. 라디오가 아니거나 모르는 id면 빈 목록
    std::vector<Item*> selectRadio(Menu& menu, std::string_view id);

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

    struct RadioGroup {
        const menu::Item* parent = nullptr;
        int checked = 0;
    };

    struct Seen {
        std::set<std::string, std::less<>> ids;
        std::map<std::string, RadioGroup, std::less<>> groups;
    };

    void validateRadio(
        const menu::Item& item,
        const menu::Item* parent,
        Seen& seen
    ) {
        if (!item.radio) {
            if (!item.group.empty())
                throw std::invalid_argument(std::format(
                    "menu item '{}' has a Group but is not Radio", item.id
                ));
            return;
        }
        if (item.kind != menu::Kind::Check)
            throw std::invalid_argument(
                std::format("menu item '{}' cannot be Radio", item.id)
            );
        if (item.group.empty())
            throw std::invalid_argument(
                std::format("radio item '{}' needs a Group", item.id)
            );

        auto [it, added] = seen.groups.try_emplace(item.group);
        RadioGroup& group = it->second;
        if (added)
            group.parent = parent;
        else if (group.parent != parent)
            throw std::invalid_argument(std::format(
                "radio group '{}' spans more than one submenu", item.group
            ));
        if (item.checked && ++group.checked > 1)
            throw std::invalid_argument(std::format(
                "radio group '{}' has more than one checked item", item.group
            ));
    }

    void validateItem(
        const menu::Item& item,
        bool topLevel,
        const menu::Item* parent,
        Seen& seen
    ) {
        using menu::Kind;

        if (topLevel && item.kind != Kind::Submenu)
            throw std::invalid_argument(
                "top-level menu entries must be submenus"
            );
        if (item.kind != Kind::Separator)
            menu::requireValidTitle(item.title);

        switch (item.kind) {
            case Kind::Separator:
                if (!item.children.empty())
                    throw std::invalid_argument("separators cannot have items");
                return;
            case Kind::Submenu:
                if (item.title.empty())
                    throw std::invalid_argument("a submenu needs a Title");
                if (item.radio || !item.group.empty())
                    throw std::invalid_argument(std::format(
                        "submenu '{}' cannot be Radio", item.title
                    ));
                for (const menu::Item& child : item.children)
                    validateItem(child, false, &item, seen);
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
                if (!seen.ids.insert(item.id).second)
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
                validateRadio(item, parent, seen);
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

bool menu::validTitle(std::string_view title) {
    return title.find('\0') == std::string_view::npos && utf8::valid(title);
}

void menu::requireValidTitle(std::string_view title) {
    if (!validTitle(title))
        throw std::invalid_argument(
            "menu titles must be UTF-8 without NUL characters"
        );
}

void menu::validate(const Menu& menu) {
    Seen seen;
    for (const Item& item : menu.items)
        validateItem(item, true, nullptr, seen);
}

std::vector<menu::Item*> menu::selectRadio(Menu& menu, std::string_view id) {
    std::vector<Item*> changed;
    Item* chosen = find(menu, id);
    if (!chosen || !chosen->radio)
        return changed;

    std::vector<Item*> stack;
    for (Item& item : menu.items)
        stack.push_back(&item);
    while (!stack.empty()) {
        Item* item = stack.back();
        stack.pop_back();
        for (Item& child : item->children)
            stack.push_back(&child);

        if (!item->radio || item->group != chosen->group)
            continue;
        bool want = item == chosen;
        if (item->checked != want) {
            item->checked = want;
            changed.push_back(item);
        }
    }
    return changed;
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
