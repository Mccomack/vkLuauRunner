module;
#include <SDL3/SDL.h>

export module menubar;
export import menumodel;

import std;

export namespace menu {
    struct Rect {
        float x = 0;
        float y = 0;
        float w = 0;
        float h = 0;

        bool contains(float px, float py) const {
            return px >= x && px < x + w && py >= y && py < y + h;
        }
    };

    struct Color {
        float r = 0;
        float g = 0;
        float b = 0;
        float a = 1;
    };

    // 창 안 논리 좌표. 글자는 rect의 좌상단이 시작점
    struct DrawCommand {
        enum class Kind { Rect, Text };

        Kind kind = Kind::Rect;
        Rect rect;
        float textSize = 0;
        Color color;
        std::string text;
        // 사각형 모서리(논리 px)
        float radius = 0;
    };

    struct Theme {
        float barHeight = 26;
        float fontSize = 14;
        float titlePadX = 12;
        float rowHeight = 24;
        float separatorHeight = 9;
        float panelPadX = 14;
        // 항목 이름과 단축키 문구 사이 최소 간격
        float shortcutGap = 28;
        float minPanelWidth = 140;
        // 오른쪽 하위 메뉴 화살표 자리
        float arrowWidth = 16;
        // 체크 표시 자리
        float checkWidth = 18;

        // CmdOrCtrl이 Ctrl이 아니라 Command(GUI)인 플랫폼
        bool primaryIsMeta = false;

        Color barBackground{0.14f, 0.14f, 0.16f, 1};
        Color barBorder{0.30f, 0.30f, 0.34f, 1};
        Color titleHover{0.26f, 0.26f, 0.30f, 1};
        Color panelBackground{0.17f, 0.17f, 0.19f, 1};
        Color panelBorder{0.34f, 0.34f, 0.38f, 1};
        Color rowHighlight{0.20f, 0.40f, 0.78f, 1};
        Color text{0.93f, 0.93f, 0.95f, 1};
        Color textDisabled{0.50f, 0.50f, 0.54f, 1};
        Color separator{0.34f, 0.34f, 0.38f, 1};
    };

    // (x, y)에 둘 w x h 패널을 bounds 안으로 밀어 넣은 좌상단. 넘치면 0
    std::pair<float, float> fitInside(
        float x,
        float y,
        float w,
        float h,
        float boundsW,
        float boundsH
    );

    // 글자 폭(논리 단위). size는 글자 높이
    using Measure = std::function<float(std::string_view text, float size)>;

    struct Result {
        // true면 이 이벤트는 메뉴가 썼으므로 스크립트에 전달하지 않음
        bool consumed = false;
        // 0이 아니면 이 태그의 항목이 실행됨
        int clickedTag = 0;
    };

    // 한 창의 메뉴바. SDL 창을 모르고 메인 스레드 전용
    class Bar {
       public:
        explicit Bar(Menu menu, Theme theme = {});

        // 창 안 (x, y)의 팝업. menu.items[0]의 자식이 첫 패널이고 열린 채로
        // 시작. 메뉴바 줄이 없고 닫히면 다시 열리지 않음
        static Bar popup(Menu menu, float x, float y, Theme theme = {});

        const Menu& menu() const { return model; }
        bool isPopup() const { return popupMode; }

        // 태그 항목의 제목, 활성, 체크를 item 값으로 맞춤
        void updateItem(int tag, const Item& item);

        bool isOpen() const { return active; }
        // 창 맨 위를 덮는 높이
        float height() const { return theme.barHeight; }

        // windowWidth: 창 폭(논리). 패널이 오른쪽 끝을 넘지 않게 하는 데 씀.
        // windowHeight: 팝업만 씀. 0 이하면 아래로 제한 없음
        Result mouseMotion(
            float x,
            float y,
            float windowWidth,
            const Measure& measure,
            float windowHeight = 0
        );
        // button: SDL_BUTTON_LEFT 등
        Result mouseButton(
            bool down,
            int button,
            float x,
            float y,
            float windowWidth,
            const Measure& measure,
            float windowHeight = 0
        );
        Result keyDown(const SDL_KeyboardEvent& e);

        void mouseLeft();
        // 포커스를 잃으면 열린 메뉴를 닫음
        void close();

        void draw(
            std::vector<DrawCommand>& out,
            float windowWidth,
            const Measure& measure,
            float windowHeight = 0
        ) const;

        // 테스트와 단축키 문구용
        std::string shortcutLabel(const Shortcut& s) const;
        static bool matches(
            const Shortcut& s,
            const SDL_KeyboardEvent& e,
            bool primaryIsMeta
        );

       private:
        struct Panel {
            Rect rect;
            const Item* parent = nullptr;
            // children[i]의 행 사각형
            std::vector<Rect> rows;
        };

        struct Layout {
            std::vector<Rect> titles;
            std::vector<Panel> panels;
        };

        Menu model;
        Theme theme;

        bool active = false;
        bool popupMode = false;
        float originX = 0;
        float originY = 0;
        // path[0]: 최상위 항목, 이후는 각 패널에서 고른 행
        std::vector<int> path;
        int hoverTop = -1;
        bool swallowUp = false;

        float textY(float top, float height) const;
        const Item* nodeAt(std::size_t depth) const;
        const std::vector<Item>& childrenOf(std::size_t panelIndex) const;
        Layout layout(
            float windowWidth,
            const Measure& measure,
            float windowHeight
        ) const;

        static bool selectable(const Item& item);
        void clampPath();
        Result activate(const Item& item);
        void moveHighlight(int step);
        void openFirstChild();
    };
}

namespace {
    using menu::Item;
    using menu::Kind;

    bool isClickable(const Item& item) {
        return item.kind == Kind::Item || item.kind == Kind::Check;
    }

    SDL_Keycode keycodeOf(const std::string& key) {
        if (key.size() == 1)
            return static_cast<SDL_Keycode>(key[0]);

        static const std::pair<std::string_view, SDL_Keycode> kNamed[] = {
            {"Enter", SDLK_RETURN},    {"Tab", SDLK_TAB},
            {"Space", SDLK_SPACE},     {"Escape", SDLK_ESCAPE},
            {"Backspace", SDLK_BACKSPACE}, {"Delete", SDLK_DELETE},
            {"Home", SDLK_HOME},       {"End", SDLK_END},
            {"PageUp", SDLK_PAGEUP},   {"PageDown", SDLK_PAGEDOWN},
            {"ArrowUp", SDLK_UP},      {"ArrowDown", SDLK_DOWN},
            {"ArrowLeft", SDLK_LEFT},  {"ArrowRight", SDLK_RIGHT},
        };
        for (const auto& [name, code] : kNamed)
            if (key == name)
                return code;

        if (key.size() >= 2 && key[0] == 'F') {
            int n = std::atoi(key.c_str() + 1);
            if (n >= 1 && n <= 12)
                return static_cast<SDL_Keycode>(SDLK_F1 + n - 1);
        }
        return SDLK_UNKNOWN;
    }
}

std::pair<float, float> menu::fitInside(
    float x,
    float y,
    float w,
    float h,
    float boundsW,
    float boundsH
) {
    return {
        std::max(0.0f, std::min(x, boundsW - w)),
        std::max(0.0f, std::min(y, boundsH - h))
    };
}

menu::Bar::Bar(Menu m, Theme t)
    : model(std::move(m)),
      theme(std::move(t)) {}

menu::Bar menu::Bar::popup(Menu m, float x, float y, Theme t) {
    Bar bar(std::move(m), std::move(t));
    bar.popupMode = true;
    bar.originX = x;
    bar.originY = y;
    if (!bar.model.items.empty()) {
        bar.active = true;
        bar.path = {0};
    }
    return bar;
}

void menu::Bar::updateItem(int tag, const Item& item) {
    const Item* found = itemForTag(model, tag);
    if (!found)
        return;

    Item* mutableItem = find(model, found->id);
    mutableItem->title = item.title;
    mutableItem->enabled = item.enabled;
    mutableItem->checked = item.checked;
}

std::string menu::Bar::shortcutLabel(const Shortcut& s) const {
    std::string out;
    if (s.ctrl || (s.primary && !theme.primaryIsMeta))
        out += "Ctrl+";
    if (s.alt)
        out += "Alt+";
    if (s.shift)
        out += "Shift+";
    if (s.meta || (s.primary && theme.primaryIsMeta))
        out += theme.primaryIsMeta ? "Cmd+" : "Super+";

    std::string key = s.key;
    if (key.size() == 1)
        key[0] = static_cast<char>(
            std::toupper(static_cast<unsigned char>(key[0]))
        );
    return out + key;
}

bool menu::Bar::matches(
    const Shortcut& s,
    const SDL_KeyboardEvent& e,
    bool primaryIsMeta
) {
    SDL_Keycode code = keycodeOf(s.key);
    if (code == SDLK_UNKNOWN)
        return false;

    bool haveCtrl = (e.mod & SDL_KMOD_CTRL) != 0;
    bool haveAlt = (e.mod & SDL_KMOD_ALT) != 0;
    bool haveShift = (e.mod & SDL_KMOD_SHIFT) != 0;
    bool haveMeta = (e.mod & SDL_KMOD_GUI) != 0;

    // 키 이벤트의 keycode는 Shift 미반영: "+", "?"는 Shift로 만든 글자
    bool shiftMade =
        haveShift && e.key != code &&
        SDL_GetKeyFromScancode(e.scancode, SDL_KMOD_SHIFT, false) == code;
    if (e.key != code && !shiftMade)
        return false;

    bool ctrl = s.ctrl || (s.primary && !primaryIsMeta);
    bool meta = s.meta || (s.primary && primaryIsMeta);
    bool shift = s.shift || shiftMade;

    return ctrl == haveCtrl && s.alt == haveAlt && shift == haveShift &&
           meta == haveMeta;
}

float menu::Bar::textY(float top, float height) const {
    return top + (height - theme.fontSize * 1.2f) / 2.0f;
}

bool menu::Bar::selectable(const Item& item) {
    return item.kind == Kind::Submenu ||
           (isClickable(item) && item.enabled);
}

const menu::Item* menu::Bar::nodeAt(std::size_t depth) const {
    // path[0..depth]가 가리키는 항목
    const std::vector<Item>* level = &model.items;
    const Item* node = nullptr;
    for (std::size_t i = 0; i <= depth; i++) {
        if (i >= path.size() || path[i] < 0 ||
            static_cast<std::size_t>(path[i]) >= level->size())
            return nullptr;
        node = &(*level)[path[i]];
        level = &node->children;
    }
    return node;
}

menu::Bar::Layout menu::Bar::layout(
    float windowWidth,
    const Measure& measure,
    float windowHeight
) const {
    Layout out;
    float boundsH = windowHeight > 0 ? windowHeight
                                     : std::numeric_limits<float>::max();

    float x = 4;
    for (const Item& top : model.items) {
        if (popupMode)
            break;
        float w = measure(top.title, theme.fontSize) + theme.titlePadX * 2;
        out.titles.push_back({x, 0, w, theme.barHeight});
        x += w;
    }

    if (!active)
        return out;

    // 패널 k는 path[0..k]가 가리키는 하위 메뉴의 자식들
    for (std::size_t k = 0; k < path.size(); k++) {
        const Item* parent = nodeAt(k);
        if (!parent || parent->kind != Kind::Submenu)
            break;

        Panel panel;
        panel.parent = parent;

        float width = theme.minPanelWidth;
        float height = 0;
        for (const Item& child : parent->children) {
            float w = measure(child.title, theme.fontSize) +
                      theme.panelPadX * 2 + theme.checkWidth;
            if (child.kind == Kind::Submenu)
                w += theme.arrowWidth;
            if (isClickable(child) && !child.shortcut.empty())
                if (auto sc = parseShortcut(child.shortcut))
                    w += theme.shortcutGap +
                         measure(shortcutLabel(*sc), theme.fontSize);
            width = std::max(width, w);
            height += child.kind == Kind::Separator ? theme.separatorHeight
                                                    : theme.rowHeight;
        }

        float px;
        float py;
        if (k == 0 && popupMode) {
            std::tie(px, py) = fitInside(
                originX, originY, width, height, windowWidth, boundsH
            );
        } else if (k == 0) {
            const Rect& title = out.titles[path[0]];
            px = title.x;
            py = theme.barHeight;
        } else {
            const Panel& up = out.panels[k - 1];
            const Rect& row = up.rows[path[k]];
            px = up.rect.x + up.rect.w - 2;
            py = row.y;
            // 오른쪽에 자리가 없으면 왼쪽으로
            if (px + width > windowWidth)
                px = up.rect.x - width + 2;
            if (popupMode) {
                px = std::max(0.0f, px);
                py = fitInside(px, py, width, height, windowWidth, boundsH)
                         .second;
            }
        }
        if (k == 0 && !popupMode && px + width > windowWidth)
            px = std::max(0.0f, windowWidth - width);

        panel.rect = {px, py, width, height};

        float y = py;
        for (const Item& child : parent->children) {
            float h = child.kind == Kind::Separator ? theme.separatorHeight
                                                    : theme.rowHeight;
            panel.rows.push_back({px, y, width, h});
            y += h;
        }
        out.panels.push_back(std::move(panel));
    }

    return out;
}

void menu::Bar::close() {
    active = false;
    path.clear();
    hoverTop = -1;
}

void menu::Bar::mouseLeft() {
    hoverTop = -1;
}

menu::Result menu::Bar::activate(const Item& item) {
    if (!isClickable(item) || !item.enabled)
        return {true, 0};

    int tag = tagOf(model, item.id);
    close();
    return {true, tag};
}

menu::Result menu::Bar::mouseMotion(
    float x,
    float y,
    float windowWidth,
    const Measure& measure,
    float windowHeight
) {
    Layout l = layout(windowWidth, measure, windowHeight);

    if (!active && popupMode)
        return {};
    if (!active) {
        hoverTop = -1;
        for (std::size_t i = 0; i < l.titles.size(); i++)
            if (l.titles[i].contains(x, y))
                hoverTop = static_cast<int>(i);
        return {y < theme.barHeight, 0};
    }

    // 가장 깊은 패널부터 찾음
    for (std::size_t k = l.panels.size(); k-- > 0;) {
        const Panel& panel = l.panels[k];
        for (std::size_t r = 0; r < panel.rows.size(); r++) {
            if (!panel.rows[r].contains(x, y))
                continue;

            const Item& child = panel.parent->children[r];

            // 비활성 행과 구분선은 하이라이트하지 않고 이전 선택도 지움
            path.resize(k + 1);
            if (selectable(child))
                path.push_back(static_cast<int>(r));
            return {true, 0};
        }
    }

    for (std::size_t i = 0; i < l.titles.size(); i++)
        if (l.titles[i].contains(x, y)) {
            path = {static_cast<int>(i)};
            return {true, 0};
        }

    return {true, 0};
}

menu::Result menu::Bar::mouseButton(
    bool down,
    int button,
    float x,
    float y,
    float windowWidth,
    const Measure& measure,
    float windowHeight
) {
    if (!down) {
        bool swallow = swallowUp;
        swallowUp = false;
        return {swallow, 0};
    }

    Layout l = layout(windowWidth, measure, windowHeight);

    auto consume = [&](Result r) {
        swallowUp = true;
        return r;
    };

    if (button != SDL_BUTTON_LEFT) {
        if (active || (!popupMode && y < theme.barHeight)) {
            if (active)
                close();
            return consume({true, 0});
        }
        return {};
    }

    if (!popupMode && y < theme.barHeight) {
        for (std::size_t i = 0; i < l.titles.size(); i++) {
            if (!l.titles[i].contains(x, y))
                continue;

            if (active && !path.empty() && path[0] == static_cast<int>(i)) {
                close();
            } else {
                active = true;
                path = {static_cast<int>(i)};
            }
            return consume({true, 0});
        }
        close();
        return consume({true, 0});
    }

    if (!active)
        return {};

    for (std::size_t k = l.panels.size(); k-- > 0;) {
        const Panel& panel = l.panels[k];
        for (std::size_t r = 0; r < panel.rows.size(); r++) {
            if (!panel.rows[r].contains(x, y))
                continue;

            const Item& child = panel.parent->children[r];
            if (child.kind == Kind::Submenu) {
                path.resize(k + 1);
                path.push_back(static_cast<int>(r));
                return consume({true, 0});
            }
            return consume(activate(child));
        }
        if (panel.rect.contains(x, y))
            return consume({true, 0});
    }

    close();
    return consume({true, 0});
}

// path가 둘 이상일 때: 마지막 행을 같은 패널의 선택 가능한 다음 행으로
void menu::Bar::moveHighlight(int step) {
    if (path.size() < 2)
        return;

    const Item* parent = nodeAt(path.size() - 2);
    if (!parent || parent->kind != Kind::Submenu)
        return;

    const auto& items = parent->children;
    int n = static_cast<int>(items.size());
    int current = path.back();

    for (int i = 0; i < n; i++) {
        current = (current + step + n) % n;
        if (selectable(items[current])) {
            path.back() = current;
            return;
        }
    }
}

void menu::Bar::openFirstChild() {
    const Item* node = nodeAt(path.size() - 1);
    if (!node || node->kind != Kind::Submenu)
        return;

    for (std::size_t i = 0; i < node->children.size(); i++)
        if (selectable(node->children[i])) {
            path.push_back(static_cast<int>(i));
            return;
        }
}

menu::Result menu::Bar::keyDown(const SDL_KeyboardEvent& e) {
    // 팝업은 path[0]이 루트라 한 단계 더 남겨 둠
    std::size_t rootDepth = popupMode ? 2 : 1;

    if (!active && popupMode)
        return {};
    if (!active) {
        if (e.key == SDLK_F10 && !e.repeat && !model.items.empty()) {
            active = true;
            path = {0};
            return {true, 0};
        }

        if (e.repeat)
            return {};

        for (const Item* item : clickable(model)) {
            if (!item->enabled || item->shortcut.empty())
                continue;

            auto sc = parseShortcut(item->shortcut);
            if (sc && matches(*sc, e, theme.primaryIsMeta))
                return {true, tagOf(model, item->id)};
        }
        return {};
    }

    switch (e.key) {
        case SDLK_ESCAPE:
            if (path.size() > rootDepth)
                path.pop_back();
            else
                close();
            return {true, 0};
        case SDLK_F10:
            close();
            return {true, 0};
        case SDLK_DOWN:
            if (path.size() == 1)
                openFirstChild();
            else
                moveHighlight(1);
            return {true, 0};
        case SDLK_UP:
            if (path.size() == 1)
                openFirstChild();
            else
                moveHighlight(-1);
            return {true, 0};
        case SDLK_LEFT:
            if (path.size() > rootDepth) {
                path.pop_back();
            } else if (!popupMode && !model.items.empty()) {
                int n = static_cast<int>(model.items.size());
                path = {(path[0] + n - 1) % n};
            }
            return {true, 0};
        case SDLK_RIGHT: {
            const Item* node = nodeAt(path.size() - 1);
            if (node && node->kind == Kind::Submenu && path.size() > 1) {
                openFirstChild();
            } else if (!popupMode && !model.items.empty()) {
                int n = static_cast<int>(model.items.size());
                path = {(path[0] + 1) % n};
            }
            return {true, 0};
        }
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE: {
            const Item* node = nodeAt(path.size() - 1);
            if (!node)
                return {true, 0};
            if (node->kind == Kind::Submenu) {
                openFirstChild();
                return {true, 0};
            }
            return activate(*node);
        }
        default:
            return {true, 0};
    }
}

void menu::Bar::draw(
    std::vector<DrawCommand>& out,
    float windowWidth,
    const Measure& measure,
    float windowHeight
) const {
    Layout l = layout(windowWidth, measure, windowHeight);

    auto rect = [&](Rect r, Color c) {
        out.push_back({DrawCommand::Kind::Rect, r, 0, c, {}});
    };
    auto text = [&](std::string s, float x, float y, Color c) {
        out.push_back(
            {DrawCommand::Kind::Text, {x, y, 0, 0}, theme.fontSize, c,
             std::move(s)}
        );
    };

    if (!popupMode) {
        rect({0, 0, windowWidth, theme.barHeight}, theme.barBackground);
        rect({0, theme.barHeight - 1, windowWidth, 1}, theme.barBorder);
    }

    for (std::size_t i = 0; !popupMode && i < model.items.size(); i++) {
        const Rect& r = l.titles[i];
        bool open = active && !path.empty() && path[0] == static_cast<int>(i);
        if (open || hoverTop == static_cast<int>(i))
            rect(r, theme.titleHover);
        text(
            model.items[i].title,
            r.x + theme.titlePadX,
            textY(0, theme.barHeight),
            theme.text
        );
    }

    for (std::size_t k = 0; k < l.panels.size(); k++) {
        const Panel& panel = l.panels[k];
        const Rect& r = panel.rect;

        rect({r.x - 1, r.y - 1, r.w + 2, r.h + 2}, theme.panelBorder);
        rect(r, theme.panelBackground);

        int highlighted = path.size() > k + 1 ? path[k + 1] : -1;

        for (std::size_t i = 0; i < panel.rows.size(); i++) {
            const Item& item = panel.parent->children[i];
            const Rect& row = panel.rows[i];

            if (item.kind == Kind::Separator) {
                rect(
                    {row.x + 6, row.y + row.h / 2, row.w - 12, 1},
                    theme.separator
                );
                continue;
            }

            bool enabled = item.kind == Kind::Submenu || item.enabled;
            if (static_cast<int>(i) == highlighted && enabled)
                rect(row, theme.rowHighlight);

            Color color = enabled ? theme.text : theme.textDisabled;

            if (item.kind == Kind::Check && item.checked && item.radio)
                rect({row.x + 8, row.y + row.h / 2 - 2, 4, 4}, color);
            else if (item.kind == Kind::Check && item.checked)
                rect({row.x + 7, row.y + row.h / 2 - 3, 6, 6}, color);

            text(
                item.title,
                row.x + theme.panelPadX / 2 + theme.checkWidth,
                textY(row.y, row.h),
                color
            );

            if (item.kind == Kind::Submenu) {
                text(
                    ">",
                    row.x + row.w - theme.arrowWidth,
                    textY(row.y, row.h),
                    color
                );
            } else if (!item.shortcut.empty()) {
                if (auto sc = parseShortcut(item.shortcut)) {
                    std::string label = shortcutLabel(*sc);
                    float w = measure(label, theme.fontSize);
                    text(
                        label,
                        row.x + row.w - theme.panelPadX - w,
                        textY(row.y, row.h),
                        theme.textDisabled
                    );
                }
            }
        }
    }
}
