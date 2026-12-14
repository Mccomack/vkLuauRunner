module;
#include <SDL3/SDL.h>

export module guiBridge;
import ui;
import resolver.ui;
import menubar;
import luau;

import std;

export namespace guiBridge {
    // FPS 글자 자리(논리 px)
    constexpr float kFpsMargin = 16.0f;
    constexpr float kFpsSize = 24.0f;

    // tree는 잠근 채로 호출. UI, FPS 글자, 메뉴 순서(뒤가 위).
    // topInset은 IgnoreGuiInset이 false인 ScreenGui에도 적용
    ui::DrawList compose(
        ui::Tree& tree,
        ui::Pointer pointer,
        ui::Vec2 viewport,
        const ui::TextMeasure& measure,
        std::string_view fpsText,
        float topInset,
        std::span<const menu::DrawCommand> menu,
        std::optional<std::uint64_t> measureKey = std::nullopt
    );

    // 논리 좌표 x density, sRGB 색을 선형으로(스왑체인이 sRGB)
    ui::DrawList toPixels(ui::DrawList list, float density);

    // 마우스 이동, 왼쪽 버튼, 창 밖으로 나감만 처리
    void routePointer(const SDL_Event& e, luau::object::WindowObject& window);
}

namespace {
    float srgbToLinear(float c) {
        return c <= 0.04045f ? c / 12.92f
                             : std::pow((c + 0.055f) / 1.055f, 2.4f);
    }
}

ui::DrawList guiBridge::compose(
    ui::Tree& tree,
    ui::Pointer pointer,
    ui::Vec2 viewport,
    const ui::TextMeasure& measure,
    std::string_view fpsText,
    float topInset,
    std::span<const menu::DrawCommand> menu,
    std::optional<std::uint64_t> measureKey
) {
    resolver::layout(tree, viewport, measure, topInset, measureKey);
    ui::DrawList out = resolver::build(tree, pointer);

    out.push_back(
        ui::DrawCmd{
            .kind = ui::DrawKind::Text,
            .rect = {kFpsMargin, kFpsMargin + topInset, 0.0f, 0.0f},
            .rgba = {1.0f, 1.0f, 1.0f, 1.0f},
            .text = std::string(fpsText),
            .textSize = kFpsSize,
        }
    );

    for (const menu::DrawCommand& c : menu) {
        bool isText = c.kind == menu::DrawCommand::Kind::Text;
        out.push_back(
            ui::DrawCmd{
                .kind = isText ? ui::DrawKind::Text : ui::DrawKind::Rect,
                .rect = {c.rect.x, c.rect.y, c.rect.w, c.rect.h},
                .rgba = {c.color.r, c.color.g, c.color.b, c.color.a},
                .radius = c.radius,
                .text = c.text,
                .textSize = c.textSize,
            }
        );
    }
    return out;
}

ui::DrawList guiBridge::toPixels(ui::DrawList list, float density) {
    for (ui::DrawCmd& c : list) {
        c.rect = {
            c.rect.x * density,
            c.rect.y * density,
            c.rect.w * density,
            c.rect.h * density,
        };
        c.radius *= density;
        c.textSize *= density;
        c.strokeWidth *= density;
        if (c.clip)
            c.clip = ui::Rect{
                c.clip->x * density,
                c.clip->y * density,
                c.clip->w * density,
                c.clip->h * density,
            };
        for (int i = 0; i < 3; i++) {
            c.rgba[i] = srgbToLinear(c.rgba[i]);
            c.strokeRgba[i] = srgbToLinear(c.strokeRgba[i]);
        }
    }
    return list;
}

void guiBridge::routePointer(
    const SDL_Event& e,
    luau::object::WindowObject& window
) {
    switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION:
            luau::object::guiPointerMoved(window, e.motion.x, e.motion.y);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.button == SDL_BUTTON_LEFT)
                luau::object::guiPointerButton(
                    window, e.button.x, e.button.y, e.button.down
                );
            break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            luau::object::guiPointerLeft(window);
            break;
        default:
            break;
    }
}
