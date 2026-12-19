module;
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <cstddef>
#include <cstdlib>
#if defined(__APPLE__)
#include "cocoaMetalLayer.h"
#endif

export module window;

import logger;
import std;
import vulkan;

export class Window {
   private:
    // 복사생성자 금지
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    Window(Window&&) = delete;
    Window& operator=(Window&&) = delete;

    // free windows 🤑🤑🤑
    SDL_Window* window;

    // 각각 hdr 적용 전 화면 사이즈, hdr 적용 후 화면 사이즈, 화면 사이즈 변경
    // 여부.
    std::atomic<uint64_t> pixelSize;
    std::atomic<uint64_t> finalSize;
    std::atomic<bool> sizeChanged;
    std::atomic<bool> minimized;
    // 다른 스레드의 그리기용 사본: SDL 조회는 메인 스레드 전용
    std::atomic<uint64_t> logicalSize;
    std::atomic<float> density{1.0f};

    // 비트연산자 🤓
    // width 먼저, height 나중
    uint64_t pack(uint32_t w, uint32_t h) {
        return (static_cast<uint64_t>(w) << 32) | h;
    }

    std::pair<uint32_t, uint32_t> unpack(uint64_t packed) const {
        return {
            static_cast<uint32_t>(packed >> 32),
            static_cast<uint32_t>(packed & 0xFFFFFFFF)
        };
    }

    void initSDL(uint32_t width, uint32_t height, bool visible);
    void cleanup();

   bool hasFlag(SDL_WindowFlags flag) const {
        return (SDL_GetWindowFlags(window) & flag) != 0;
    }

   public:
    enum class Mode { eWindowed, eFullscreen, eBorderless };

    Window(uint32_t width = 800, uint32_t height = 600, bool visible = true) {
        initSDL(width, height, visible);
    }

    ~Window() { cleanup(); }

    SDL_Window* operator*() const { return window; }
    operator SDL_Window*() const { return window; }

    vk::raii::SurfaceKHR createSurface(
        const vk::raii::Instance& instance
    ) const;
    // VideoSystem이 살아 있는 동안에만 호출. 창 없이도 쓸 수 있음
    static std::span<const char*> getRequiredInstanceExtensions();

    // 생 pixel 기준 화면 사이즈
    std::pair<uint32_t, uint32_t> getPixelSize() const {
        return unpack(pixelSize);
    }

    // hdr 처리 후 화면 사이즈
    std::pair<uint32_t, uint32_t> getFinalSize() const {
        return unpack(finalSize);
    }

    bool isSizeChangedFlagSet() const { return sizeChanged.load(); }
    bool isMinimizedFlagSet() const { return minimized.load(); }

    // 메인 스레드 전용. DPI 변경도 픽셀 크기로 들어옴
    void setPixelSize(uint32_t w, uint32_t h) {
        uint64_t packed = pack(w, h);
        if (pixelSize.exchange(packed, std::memory_order_relaxed) != packed)
            sizeChanged.store(true, std::memory_order_relaxed);
    }

    // 재생성 요청 없음: SDL이 픽셀 크기 변화를 PIXEL_SIZE_CHANGED로 따로 보냄
    void setFinalSize(uint32_t w, uint32_t h) {
        finalSize.store(pack(w, h), std::memory_order_relaxed);
    }

    void resetSizeChangedFlag() {
        sizeChanged.store(false, std::memory_order_relaxed);
    }

    void setMinimizedFlag(bool flag) {
        minimized.store(flag, std::memory_order_relaxed);
    }

    // 아무 스레드. 마지막 refreshMetrics 때의 논리 크기와 픽셀 밀도
    std::pair<int, int> cachedSize() const {
        auto [w, h] = unpack(logicalSize.load(std::memory_order_relaxed));
        return {static_cast<int>(w), static_cast<int>(h)};
    }
    float cachedDensity() const {
        return density.load(std::memory_order_relaxed);
    }

    // 아래는 SDL을 직접 조회하거나 바꿈: 메인 스레드 전용
    std::string title() const { return SDL_GetWindowTitle(window); }
    void setTitle(const std::string& title) {
        SDL_SetWindowTitle(window, title.c_str());
    }

    // 논리 크기 (HiDPI 전)
    std::pair<int, int> size() const {
        int w = 0, h = 0;
        SDL_GetWindowSize(window, &w, &h);
        return {w, h};
    }
    void setSize(int width, int height) {
        SDL_SetWindowSize(window, width, height);
    }

    void refreshMetrics() {
        auto [w, h] = size();
        logicalSize.store(
            pack(static_cast<uint32_t>(std::max(w, 0)),
                 static_cast<uint32_t>(std::max(h, 0))),
            std::memory_order_relaxed
        );
        float d = SDL_GetWindowPixelDensity(window);
        density.store(d > 0.0f ? d : 1.0f, std::memory_order_relaxed);
    }

    std::pair<int, int> queryPixelSize() const {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        return {w, h};
    }

    std::pair<int, int> position() const {
        int x = 0, y = 0;
        SDL_GetWindowPosition(window, &x, &y);
        return {x, y};
    }
    void setPosition(int x, int y) { SDL_SetWindowPosition(window, x, y); }

    bool resizable() const { return hasFlag(SDL_WINDOW_RESIZABLE); }
    void setResizable(bool value) { SDL_SetWindowResizable(window, value); }

    Mode mode() const {
        if (hasFlag(SDL_WINDOW_FULLSCREEN))
            return Mode::eFullscreen;
        if (hasFlag(SDL_WINDOW_BORDERLESS))
            return Mode::eBorderless;
        return Mode::eWindowed;
    }
    void setMode(Mode value) {
        SDL_SetWindowFullscreen(window, value == Mode::eFullscreen);
        if (value != Mode::eFullscreen)
            SDL_SetWindowBordered(window, value == Mode::eWindowed);
    }

    bool visible() const { return !hasFlag(SDL_WINDOW_HIDDEN); }
    void setVisible(bool value) {
        if (value)
            SDL_ShowWindow(window);
        else
            SDL_HideWindow(window);
        syncMinimizedFlag();
    }

    // 숨김, 가림도 최소화로 침: graphic이 그리기를 건너뛰는 조건
    void syncMinimizedFlag() {
        setMinimizedFlag(hasFlag(
            SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED
        ));
    }

    bool isMinimized() const { return hasFlag(SDL_WINDOW_MINIMIZED); }
    bool isFocused() const { return hasFlag(SDL_WINDOW_INPUT_FOCUS); }

    void maximize() { SDL_MaximizeWindow(window); }
    void restore() { SDL_RestoreWindow(window); }
    void minimize() { SDL_MinimizeWindow(window); }
    void focus() { SDL_RaiseWindow(window); }
};

// 창이 없는 동안에도 Vulkan 인스턴스를 만들 수 있게 함. 모든 창과 렌더러보다
// 먼저 만들고 나중에 해제. 초기화 실패 시 std::runtime_error
export class VideoSystem {
   private:
    static void initVideo();
    static void quitVideo();

   public:
    VideoSystem() { initVideo(); }
    ~VideoSystem() { quitVideo(); }

    VideoSystem(const VideoSystem&) = delete;
    VideoSystem& operator=(const VideoSystem&) = delete;
};

namespace {
    bool envOn(const char* name) {
        const char* value = std::getenv(name);
        return value && std::string_view(value) == "1";
    }
}

void Window::initSDL(uint32_t width, uint32_t height, bool visible) {
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");

    SDL_Init(SDL_INIT_VIDEO);

    SDL_WindowFlags flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE;
    if (!visible)
        flags |= SDL_WINDOW_HIDDEN;
    window = SDL_CreateWindow("Window", width, height, flags);

    if (!window)
        throw std::runtime_error(SDL_GetError());

    auto [pixelW, pixelH] = queryPixelSize();
    setPixelSize(pixelW, pixelH);
    setFinalSize(width, height);
    syncMinimizedFlag();
    refreshMetrics();
}

void Window::cleanup() {
    if (!window)
        return;

    SDL_DestroyWindow(window);
    // SDL_Quit 금지: 다른 창의 비디오 서브시스템까지 종료됨
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

vk::raii::SurfaceKHR Window::createSurface(
    const vk::raii::Instance& instance
) const {
    vk::SurfaceKHR::CType surface{};

    SDL_Vulkan_CreateSurface(window, *instance, nullptr, &surface);
#if defined(__APPLE__)
    if (envOn("VKLR_NO_GRAVITY"))
        Logger::Log("VKLR_NO_GRAVITY: contentsGravity left as default", "Info");
    else
        vkPinMetalLayerTopLeft(window);
    vkPresentMetalLayerWithTransaction(window);
#endif

    return vk::raii::SurfaceKHR(instance, surface);
}

void VideoSystem::initVideo() {
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    // SDL_Metal_CreateView 전에만 반영: 첫 창 생성 전
    if (envOn("VKLR_NO_AUTORESIZE")) {
        SDL_SetHint(SDL_HINT_VIDEO_METAL_AUTO_RESIZE_DRAWABLE, "0");
        Logger::Log("VKLR_NO_AUTORESIZE: drawable auto resize off", "Info");
    }

    if (!SDL_Init(SDL_INIT_VIDEO))
        throw std::runtime_error(SDL_GetError());

    if (!SDL_Vulkan_LoadLibrary(nullptr)) {
        std::string err = SDL_GetError();
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        throw std::runtime_error(err);
    }
}

void VideoSystem::quitVideo() {
    SDL_Vulkan_UnloadLibrary();
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

std::span<const char*> Window::getRequiredInstanceExtensions() {
    uint32_t count;
    const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&count);

    return std::span{const_cast<const char**>(extensions), count};
}
