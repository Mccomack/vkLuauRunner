module;
#include <SDL3/SDL.h>

export module menu;
export import menumodel;
export import menubar;

import std;

export namespace menu {
    // 항목 클릭을 SDL 이벤트 루프로 보내는 사용자 이벤트. user.windowID는
    // 창, user.code는 menu::tagOf의 태그
    Uint32 eventType();

    // 어느 스레드에서든 호출 가능
    void postClick(SDL_WindowID window, int tag);

    // 같은 사용자 이벤트의 종류. user.data1에 실림. postClick은 Click
    enum class Signal {
        Click,
        // 컨텍스트 메뉴의 tagOf 태그
        ContextClick,
        // 고르지 않고 닫아도 옴. ContextClick보다 나중
        ContextClosed,
        // macOS 앱 메뉴의 About. 창 id는 0
        AboutClick,
        // macOS 앱 메뉴의 Profiler. 창 id는 0
        ProfilerClick
    };

    // 어느 스레드에서든 호출 가능. user.data2는 그때의 generation()
    void post(Signal signal, SDL_WindowID window, int tag = 0);
    Signal signalOf(const SDL_Event& e);

    // 메뉴 교체 세대: 교체 전 클릭을 새 메뉴로 풀지 않기 위함
    std::uintptr_t generation();
    // 메인 스레드 전용
    std::uintptr_t nextGeneration();
    std::uintptr_t generationOf(const SDL_Event& e);

    enum class BackendKind {
        // 메뉴를 지원하지 않음
        None,
        // OS 메뉴바
        Native,
        // 창 안에 직접 그림
        Virtual
    };

    // 창 논리 크기와 픽셀 밀도. 그리는 스레드는 SDL을 조회할 수 없어서 넘겨받음
    struct Viewport {
        float width = 0.0f;
        float height = 0.0f;
        float density = 1.0f;
    };

    // 창별 메뉴 구현. 메인 스레드에서만 호출. OS별 구현은 platform/
    class Backend {
       public:
        virtual ~Backend() = default;

        virtual BackendKind kind() const = 0;

        // 이전 메뉴는 버림. 태그는 menu::tagOf 규칙을 따름
        virtual void setMenu(SDL_Window* window, const Menu& menu) = 0;
        virtual void clearMenu(SDL_Window* window) = 0;

        // 태그 항목의 제목, 활성, 체크 상태를 item 값으로 맞춤
        virtual void updateItem(SDL_Window* window, int tag, const Item& item) = 0;

        // 창이 포커스를 얻을 때: 앱 전체 메뉴바를 쓰는 OS(macOS)는 여기서 교체
        virtual void windowActivated(SDL_Window* window) { (void)window; }

        // 창을 파괴하기 직전
        virtual void windowDestroyed(SDL_Window* window) { (void)window; }

        // menu.items[0]의 자식을 창 논리 좌표 (x, y)에 팝업. 태그는 menu 기준
        // tagOf. 창마다 하나뿐이라 열린 팝업은 닫힘. 미지원이면
        // std::runtime_error
        virtual void showContextMenu(
            SDL_Window* window,
            const Menu& menu,
            float x,
            float y
        );

        // macOS 앱 메뉴의 About 제목. nullopt면 기본 About 패널, 값이 있으면
        // 누를 때 AboutClick. 앱 메뉴가 없는 OS는 false
        virtual bool setAboutItem(const std::optional<std::string>& title) {
            (void)title;
            return false;
        }

        // 앱 메뉴에 Profiler 항목을 붙임. 누르면 ProfilerClick. 앱 메뉴가
        // 없는 OS는 false
        virtual bool addProfilerItem() { return false; }

        // 아래 셋은 창 안에 직접 그리는 백엔드만 구현. 네이티브는 비워 둠

        // 글자 폭 측정기. 창이 생기기 전에도 불릴 수 있어서 호출 시점에 측정
        virtual void setTextMeasure(Measure measure) { (void)measure; }

        // 창 맨 위에 덮어 그릴 도형(창 논리 좌표). 어느 스레드에서든 호출됨.
        // window는 키로만 씀
        virtual void collectDraw(
            SDL_Window* window,
            const Viewport& view,
            std::vector<DrawCommand>& out
        ) {
            (void)window;
            (void)view;
            (void)out;
        }

        // true면 메뉴가 이벤트를 썼으므로 스크립트에 전달하지 않음
        virtual bool handleEvent(const SDL_Event& e) {
            (void)e;
            return false;
        }

        // 창 맨 위에서 메뉴가 덮는 높이(논리). 덮이면 안 되는 표시를 그만큼 내림
        virtual float topInset(SDL_Window* window) {
            (void)window;
            return 0;
        }
    };

    // 창 안에 메뉴바를 직접 그리는 백엔드. OS 메뉴가 없는 Linux용이고 다른 OS에서도
    // 쓸 수 있음. 상태는 내부 뮤텍스가 지킴
    class DrawnBackend : public Backend {
       public:
        // primaryIsMeta: CmdOrCtrl을 Command로 취급(macOS)
        explicit DrawnBackend(bool primaryIsMeta = false);

        BackendKind kind() const override { return BackendKind::Virtual; }

        void setMenu(SDL_Window* window, const Menu& menu) override;
        void clearMenu(SDL_Window* window) override;
        void updateItem(SDL_Window* window, int tag, const Item& item) override;
        void windowDestroyed(SDL_Window* window) override;
        void showContextMenu(
            SDL_Window* window,
            const Menu& menu,
            float x,
            float y
        ) override;

        void setTextMeasure(Measure measure) override;
        void collectDraw(
            SDL_Window* window,
            const Viewport& view,
            std::vector<DrawCommand>& out
        ) override;
        bool handleEvent(const SDL_Event& e) override;
        float topInset(SDL_Window* window) override;

       private:
        struct Entry {
            Entry(Menu menu, Theme theme)
                : bar(std::move(menu), std::move(theme)) {}

            Bar bar;
            SDL_WindowID id = 0;
            // 메뉴가 소비한 키 눌림: 뗌도 스크립트에 보내지 않음
            std::set<SDL_Scancode> swallowedKeys;
        };

        struct Popup {
            Popup(Menu menu, float x, float y, Theme theme)
                : bar(Bar::popup(std::move(menu), x, y, std::move(theme))) {}

            Bar bar;
            SDL_WindowID id = 0;
        };

        // 팝업이 쓴 눌림. 팝업이 닫힌 뒤에 오는 뗌도 스크립트에 보내지 않음
        struct Swallowed {
            std::set<SDL_Scancode> keys;
            std::set<Uint8> buttons;
        };

        Entry* entryFor(SDL_WindowID id, SDL_Window** window = nullptr);
        Measure measureFor(float density);
        void post(Entry& entry, const Result& result);
        bool handlePopup(SDL_Window* window, Popup& popup, const SDL_Event& e);

        std::mutex mutex;
        Theme theme;
        Measure rawMeasure;
        std::unordered_map<SDL_Window*, std::unique_ptr<Entry>> entries;
        std::unordered_map<SDL_Window*, std::unique_ptr<Popup>> popups;
        std::unordered_map<SDL_WindowID, Swallowed> popupSwallowed;
        std::unordered_map<std::string, float> widthCache;
    };

    // 메뉴를 지원하지 않는 플랫폼용: 설정하려 하면 std::runtime_error
    class NullBackend : public Backend {
       public:
        BackendKind kind() const override { return BackendKind::None; }

        void setMenu(SDL_Window*, const Menu&) override { unsupported(); }
        void clearMenu(SDL_Window*) override {}
        void updateItem(SDL_Window*, int, const Item&) override { unsupported(); }

       private:
        [[noreturn]] static void unsupported() {
            throw std::runtime_error(
                "native menus are not supported on this platform"
            );
        }
    };
}

Uint32 menu::eventType() {
    static const Uint32 type = SDL_RegisterEvents(1);
    return type;
}

void menu::postClick(SDL_WindowID window, int tag) {
    post(Signal::Click, window, tag);
}

namespace {
    std::atomic<std::uintptr_t> currentGeneration{0};
}

void menu::post(Signal signal, SDL_WindowID window, int tag) {
    SDL_Event e{};
    e.type = eventType();
    e.user.windowID = window;
    e.user.code = tag;
    e.user.data1 = reinterpret_cast<void*>(static_cast<std::intptr_t>(signal));
    e.user.data2 = reinterpret_cast<void*>(generation());
    SDL_PushEvent(&e);
}

menu::Signal menu::signalOf(const SDL_Event& e) {
    return static_cast<Signal>(reinterpret_cast<std::intptr_t>(e.user.data1));
}

std::uintptr_t menu::generation() {
    return currentGeneration.load();
}

std::uintptr_t menu::nextGeneration() {
    return ++currentGeneration;
}

std::uintptr_t menu::generationOf(const SDL_Event& e) {
    return reinterpret_cast<std::uintptr_t>(e.user.data2);
}

void menu::Backend::showContextMenu(SDL_Window*, const Menu&, float, float) {
    throw std::runtime_error(
        "context menus are not supported on this platform"
    );
}

menu::DrawnBackend::DrawnBackend(bool primaryIsMeta) {
    theme.primaryIsMeta = primaryIsMeta;
}

void menu::DrawnBackend::setMenu(SDL_Window* window, const Menu& menu) {
    std::scoped_lock lock(mutex);

    auto entry = std::make_unique<Entry>(menu, theme);
    entry->id = SDL_GetWindowID(window);
    entries[window] = std::move(entry);
}

void menu::DrawnBackend::clearMenu(SDL_Window* window) {
    std::scoped_lock lock(mutex);
    entries.erase(window);
}

void menu::DrawnBackend::updateItem(
    SDL_Window* window,
    int tag,
    const Item& item
) {
    std::scoped_lock lock(mutex);

    auto it = entries.find(window);
    if (it != entries.end())
        it->second->bar.updateItem(tag, item);
}

void menu::DrawnBackend::windowDestroyed(SDL_Window* window) {
    clearMenu(window);

    std::scoped_lock lock(mutex);
    popups.erase(window);
    popupSwallowed.erase(SDL_GetWindowID(window));
}

void menu::DrawnBackend::showContextMenu(
    SDL_Window* window,
    const Menu& menu,
    float x,
    float y
) {
    if (menu.items.empty() || menu.items[0].kind != Kind::Submenu)
        throw std::invalid_argument("a context menu needs a root submenu");

    std::scoped_lock lock(mutex);

    SDL_WindowID id = SDL_GetWindowID(window);
    if (popups.contains(window))
        menu::post(Signal::ContextClosed, id);

    auto popup = std::make_unique<Popup>(menu, x, y, theme);
    popup->id = id;
    popups[window] = std::move(popup);
}

void menu::DrawnBackend::setTextMeasure(Measure measure) {
    std::scoped_lock lock(mutex);
    rawMeasure = std::move(measure);
    widthCache.clear();
}

menu::DrawnBackend::Entry* menu::DrawnBackend::entryFor(
    SDL_WindowID id,
    SDL_Window** window
) {
    for (auto& [w, entry] : entries) {
        if (entry->id == id) {
            if (window)
                *window = w;
            return entry.get();
        }
    }
    return nullptr;
}

// 밀도(HiDPI)를 곱한 픽셀 크기로 측정해서 논리 폭으로 되돌림
menu::Measure menu::DrawnBackend::measureFor(float density) {
    density = std::max(density, 0.01f);

    return [this, density](std::string_view text, float size) {
        if (!rawMeasure)
            return static_cast<float>(text.size()) * size * 0.5f;

        std::string key = std::format("{}|{}|{}", size, density, text);
        auto it = widthCache.find(key);
        if (it != widthCache.end())
            return it->second;

        float width = rawMeasure(text, size * density) / density;
        widthCache.emplace(std::move(key), width);
        return width;
    };
}

void menu::DrawnBackend::collectDraw(
    SDL_Window* window,
    const Viewport& view,
    std::vector<DrawCommand>& out
) {
    std::scoped_lock lock(mutex);

    auto it = entries.find(window);
    auto popup = popups.find(window);
    if (it == entries.end() && popup == popups.end())
        return;

    if (it != entries.end())
        it->second->bar.draw(out, view.width, measureFor(view.density));
    if (popup != popups.end())
        popup->second->bar.draw(
            out, view.width, measureFor(view.density), view.height
        );
}

float menu::DrawnBackend::topInset(SDL_Window* window) {
    std::scoped_lock lock(mutex);

    auto it = entries.find(window);
    return it == entries.end() ? 0.0f : it->second->bar.height();
}

void menu::DrawnBackend::post(Entry& entry, const Result& result) {
    if (result.clickedTag != 0)
        postClick(entry.id, result.clickedTag);
}

bool menu::DrawnBackend::handleEvent(const SDL_Event& e) {
    std::scoped_lock lock(mutex);

    SDL_WindowID id = 0;
    switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION:
            id = e.motion.windowID;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            id = e.button.windowID;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            id = e.wheel.windowID;
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            id = e.key.windowID;
            break;
        case SDL_EVENT_TEXT_INPUT:
            id = e.text.windowID;
            break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            id = e.window.windowID;
            break;
        default:
            return false;
    }

    for (auto& [w, popup] : popups)
        if (popup->id == id)
            return handlePopup(w, *popup, e);

    if (auto left = popupSwallowed.find(id); left != popupSwallowed.end()) {
        if (e.type == SDL_EVENT_KEY_UP &&
            left->second.keys.erase(e.key.scancode) > 0)
            return true;
        if (e.type == SDL_EVENT_MOUSE_BUTTON_UP &&
            left->second.buttons.erase(e.button.button) > 0)
            return true;
    }

    SDL_Window* window = nullptr;
    Entry* entry = entryFor(id, &window);
    if (!entry)
        return false;

    int w = 0;
    int h = 0;
    SDL_GetWindowSize(window, &w, &h);
    float width = static_cast<float>(w);
    Measure measure = measureFor(SDL_GetWindowPixelDensity(window));
    Bar& bar = entry->bar;

    switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION: {
            Result r = bar.mouseMotion(e.motion.x, e.motion.y, width, measure);
            return r.consumed;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            Result r = bar.mouseButton(
                e.button.down, e.button.button, e.button.x, e.button.y, width, measure
            );
            post(*entry, r);
            return r.consumed;
        }
        case SDL_EVENT_MOUSE_WHEEL:
        case SDL_EVENT_TEXT_INPUT:
            return bar.isOpen();
        case SDL_EVENT_KEY_DOWN: {
            Result r = bar.keyDown(e.key);
            post(*entry, r);
            if (r.consumed)
                entry->swallowedKeys.insert(e.key.scancode);
            return r.consumed;
        }
        case SDL_EVENT_KEY_UP:
            return entry->swallowedKeys.erase(e.key.scancode) > 0;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            bar.mouseLeft();
            return false;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            bar.close();
            return false;
        default:
            return false;
    }
}

// 열린 동안 그 창의 입력을 모두 씀. 뗌은 팝업이 쓴 눌림의 짝만 씀
bool menu::DrawnBackend::handlePopup(
    SDL_Window* window,
    Popup& popup,
    const SDL_Event& e
) {
    int w = 0;
    int h = 0;
    SDL_GetWindowSize(window, &w, &h);
    float width = static_cast<float>(w);
    float height = static_cast<float>(h);
    Measure measure = measureFor(SDL_GetWindowPixelDensity(window));
    Bar& bar = popup.bar;
    Swallowed& swallowed = popupSwallowed[popup.id];

    Result r;
    switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION:
            r = bar.mouseMotion(e.motion.x, e.motion.y, width, measure, height);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            r = bar.mouseButton(
                true, e.button.button, e.button.x, e.button.y, width, measure,
                height
            );
            if (r.consumed)
                swallowed.buttons.insert(e.button.button);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            bar.mouseButton(
                false, e.button.button, e.button.x, e.button.y, width, measure,
                height
            );
            r.consumed = swallowed.buttons.erase(e.button.button) > 0;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
        case SDL_EVENT_TEXT_INPUT:
            r.consumed = true;
            break;
        case SDL_EVENT_KEY_DOWN:
            r = bar.keyDown(e.key);
            if (r.consumed)
                swallowed.keys.insert(e.key.scancode);
            break;
        case SDL_EVENT_KEY_UP:
            r.consumed = swallowed.keys.erase(e.key.scancode) > 0;
            break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            bar.mouseLeft();
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            bar.close();
            break;
        default:
            break;
    }

    SDL_WindowID id = popup.id;
    if (r.clickedTag != 0)
        menu::post(Signal::ContextClick, id, r.clickedTag);
    if (!bar.isOpen()) {
        menu::post(Signal::ContextClosed, id);
        popups.erase(window);
    }
    return r.consumed;
}
