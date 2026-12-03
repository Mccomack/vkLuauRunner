module;
#include <lua.h>

export module luau:object.instance.pointer;
import :object.event;
import :object.window;
import :object.instance.core;
import :object.instance.button;
import ui;

import std;

export namespace luau::object {
    // 메인 스레드. 창 논리 좌표, 마지막 layout 결과로 판정
    void guiPointerMoved(WindowObject& window, float x, float y);
    // 왼쪽 버튼만
    void guiPointerButton(WindowObject& window, float x, float y, bool down);
    void guiPointerLeft(WindowObject& window);
}

namespace luau::instance {
    // 눌림은 Up 없이 취소. 호버 중이면 Leave 뒤 같은 위치로 다시 판정
    void interactableChanged(Inst& i);
}

using luau::object::GuiPointer;
using luau::object::GuiTree;
using luau::object::WindowObject;

namespace {
    using luau::instance::ButtonEvent;
    using luau::instance::Inst;

    bool interactable(GuiTree& g, ui::NodeId n) {
        std::scoped_lock lock(g.mutex);
        return g.tree.valid(n) && g.tree.node(n).interactable;
    }

    // Interactable이 false인 버튼은 null
    Inst* buttonAt(GuiTree& g, ui::NodeId n) {
        Inst* i = luau::instance::ownerOf(g, n);
        if (!i || !luau::instance::classOf(i->cls).button ||
            !interactable(g, n))
            return nullptr;
        return i;
    }

    void fire(Inst* i, ButtonEvent e, float x, float y) {
        if (i)
            luau::instance::buttonEvent(*i, e).fire(x, y);
    }

    // 그리기 스레드가 호버, 눌림 효과에 쓰는 사본
    void syncPointer(WindowObject& w) {
        const GuiPointer& p = w.guiPointer();
        std::scoped_lock lock(w.gui().mutex);
        w.gui().tree.setPointer(p.hovered, p.pressed);
    }
}

void luau::instance::interactableChanged(Inst& i) {
    WindowObject* w = topOf(&i)->window;
    if (!w || i.tree != &w->gui())
        return;
    GuiPointer& p = w->guiPointer();
    bool on = interactable(*i.tree, i.node);
    bool button = classOf(i.cls).button;
    if (on) {
        if (p.hovered == i.node) {
            if (button)
                buttonEvent(i, ButtonEvent::Enter).fire(p.x, p.y);
        } else if (!p.hovered.isNull() || w->pointerInside()) {
            luau::object::guiPointerMoved(*w, p.x, p.y);
        }
    } else {
        if (p.pressed == i.node)
            p.pressed = {};
        if (p.hovered == i.node) {
            p.hovered = {};
            if (button)
                buttonEvent(i, ButtonEvent::Leave).fire(p.x, p.y);
            luau::object::guiPointerMoved(*w, p.x, p.y);
        }
    }
    syncPointer(*w);
}

void luau::object::guiPointerMoved(WindowObject& window, float x, float y) {
    GuiTree& g = window.gui();
    GuiPointer& p = window.guiPointer();
    p.x = x;
    p.y = y;

    ui::NodeId hit;
    {
        std::scoped_lock lock(g.mutex);
        hit = g.tree.hitTest({x, y});
    }
    if (hit == p.hovered)
        return;

    Inst* old = buttonAt(g, p.hovered);
    p.hovered = hit;
    syncPointer(window);
    fire(old, ButtonEvent::Leave, x, y);
    fire(buttonAt(g, hit), ButtonEvent::Enter, x, y);
}

void luau::object::guiPointerButton(
    WindowObject& window,
    float x,
    float y,
    bool down
) {
    guiPointerMoved(window, x, y);

    GuiPointer& p = window.guiPointer();
    Inst* ev = buttonAt(window.gui(), p.hovered);

    if (down) {
        p.pressed = p.hovered;
        syncPointer(window);
        fire(ev, ButtonEvent::Down, x, y);
        return;
    }

    bool click = !p.pressed.isNull() && p.pressed == p.hovered;
    p.pressed = {};
    syncPointer(window);
    if (!ev)
        return;
    fire(ev, ButtonEvent::Up, x, y);
    if (click) {
        luau::instance::buttonEvent(*ev, ButtonEvent::Click).fire();
        luau::instance::buttonEvent(*ev, ButtonEvent::Activated).fire();
    }
}

void luau::object::guiPointerLeft(WindowObject& window) {
    GuiPointer& p = window.guiPointer();
    Inst* old = buttonAt(window.gui(), p.hovered);
    p.hovered = {};
    syncPointer(window);
    fire(old, ButtonEvent::Leave, p.x, p.y);
}
