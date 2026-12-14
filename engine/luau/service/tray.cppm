export module luau:service.tray;
import menumodel;
import pngImage;
import signal_safe;
import utf8;

import std;

export namespace luau::object {
    // 트레이 아이콘 하나의 OS 구현. 메인 스레드에서만 호출
    class TrayBackend {
       public:
        virtual ~TrayBackend() = default;

        virtual void setTooltip(const std::string& text) = 0;

        // items[0]이 트레이 메뉴 전체를 담은 Submenu. 태그는 menu::tagOf 규칙
        virtual void setMenu(const menu::Menu& menu) = 0;
        virtual void clearMenu() = 0;
        virtual void updateItem(int tag, const menu::Item& item) = 0;

        // 여러 번 불려도 됨
        virtual void destroy() = 0;
    };

    class Tray {
       public:
        struct Spec {
            std::optional<png::Image> icon;
            std::string tooltip;
        };

        static constexpr int kMaxMenuDepth = 4;
        static constexpr std::size_t kMaxMenuEntries = 256;
        static constexpr std::size_t kMaxText = 256;
        static constexpr std::size_t kMaxIconBytes = 4 << 20;

        // 길이, NUL, UTF-8 확인. 어기면 std::invalid_argument
        static void checkText(std::string_view what, std::string_view text);

       private:
        TrayBackend& tray;

        std::string tooltipText;
        std::optional<menu::Menu> menu_;
        bool destroyed = false;

        void live() const;

       public:
        SafeSignal<> clicked;
        // 항목 Id, 체크 항목이면 바뀐 체크 상태
        SafeSignal<std::string, bool> menuClicked;

        Tray(TrayBackend& backend, std::string initialTooltip = {});
        ~Tray() { destroy(); }

        Tray(const Tray&) = delete;
        Tray& operator=(const Tray&) = delete;

        bool isAlive() const { return !destroyed; }
        void destroy();

        const std::string& tooltip() const { return tooltipText; }
        // 파괴 뒤면 std::runtime_error, 규칙 위반은 std::invalid_argument
        void setTooltip(const std::string& text);

        // 아래 둘은 OS 콜백에서 메인 스레드로 호출
        void notifyClicked();
        void notifyMenuTag(int tag);

        void setMenu(std::vector<menu::Item> items);
        void clearMenu();
        void updateMenuItem(
            const std::string& id,
            const std::optional<std::string>& title,
            const std::optional<bool>& enabled,
            const std::optional<bool>& checked
        );
    };
}

using luau::object::Tray;

void Tray::checkText(std::string_view what, std::string_view text) {
    if (text.size() > kMaxText)
        throw std::invalid_argument(
            std::format("{} is longer than {} bytes", what, kMaxText)
        );
    if (text.find('\0') != std::string_view::npos || !utf8::valid(text))
        throw std::invalid_argument(
            std::format("{} must be UTF-8 without NUL characters", what)
        );
}

Tray::Tray(TrayBackend& backend, std::string initialTooltip)
    : tray(backend),
      tooltipText(std::move(initialTooltip)) {}

void Tray::live() const {
    if (destroyed)
        throw std::runtime_error("the tray has been destroyed");
}

void Tray::destroy() {
    if (destroyed)
        return;
    destroyed = true;
    menu_.reset();
    tray.destroy();
}

void Tray::setTooltip(const std::string& text) {
    live();
    checkText("Tooltip", text);
    tray.setTooltip(text);
    tooltipText = text;
}

void Tray::notifyClicked() {
    if (!destroyed)
        clicked.fire();
}

void Tray::notifyMenuTag(int tag) {
    if (destroyed || !menu_)
        return;

    const menu::Item* found = menu::itemForTag(*menu_, tag);
    if (!found)
        return;

    menu::Item* item = menu::find(*menu_, found->id);
    if (!item->enabled)
        return;

    // OS가 체크 표시를 이미 뒤집었을 수 있어서 모델 값으로 다시 맞춤
    if (item->kind == menu::Kind::Check) {
        item->checked = !item->checked;
        tray.updateItem(tag, *item);
    }
    menuClicked.fire(
        item->id, item->kind == menu::Kind::Check && item->checked
    );
}

void Tray::setMenu(std::vector<menu::Item> items) {
    live();

    menu::Item root;
    root.kind = menu::Kind::Submenu;
    root.title = "Tray";
    root.children = std::move(items);

    menu::Menu wrapped;
    wrapped.items.push_back(std::move(root));
    menu::validate(wrapped);

    // 실패 뒤 백엔드 메뉴는 비었거나 알 수 없음: 옛 모델로 클릭을 풀지 않음
    try {
        tray.setMenu(wrapped);
    } catch (...) {
        menu_.reset();
        throw;
    }
    menu_ = std::move(wrapped);
}

void Tray::clearMenu() {
    live();
    tray.clearMenu();
    menu_.reset();
}

void Tray::updateMenuItem(
    const std::string& id,
    const std::optional<std::string>& title,
    const std::optional<bool>& enabled,
    const std::optional<bool>& checked
) {
    live();
    if (!menu_)
        throw std::invalid_argument("the tray has no menu");

    menu::Item* item = menu::find(*menu_, id);
    if (!item || item->kind == menu::Kind::Submenu)
        throw std::invalid_argument(std::format("unknown menu item '{}'", id));
    if (checked && item->kind != menu::Kind::Check)
        throw std::invalid_argument(
            std::format("menu item '{}' is not a check item", id)
        );
    if (title) {
        if (title->empty())
            throw std::invalid_argument("a menu item needs a Title");
        checkText("Title", *title);
    }

    if (title)
        item->title = *title;
    if (enabled)
        item->enabled = *enabled;
    if (checked)
        item->checked = *checked;

    tray.updateItem(menu::tagOf(*menu_, id), *item);
}
