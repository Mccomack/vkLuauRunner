export module luau:object.instance.pointer;
import :object.instance.guiWindow;
import :object.instance.classes;
import :object.instance.instance;
import signal;
import ui;

import std;

export namespace luau::object {
    // 메인 스레드. 창 논리 좌표, 마지막 layout 결과로 판정
    void guiPointerMoved(GuiWindow& window, float x, float y);
    // 왼쪽 버튼만
    void guiPointerButton(GuiWindow& window, float x, float y, bool down);
    void guiPointerLeft(GuiWindow& window);
}

using luau::object::GuiPointer;
using luau::object::GuiTree;
using luau::object::GuiWindow;

namespace {
    using luau::instance::ButtonSignals;
    using luau::instance::Inst;

    using PointSignal = Signal<float, float> ButtonSignals::*;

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

    void fire(Inst* i, PointSignal s, float x, float y) {
        if (i)
            (i->buttons.get()->*s).fire(x, y);
    }

    // 그리기 스레드가 호버, 눌림 효과에 쓰는 사본
    void syncPointer(GuiWindow& w) {
        const GuiPointer& p = w.guiPointer();
        std::scoped_lock lock(w.gui().mutex);
        w.gui().tree.setPointer(p.hovered, p.pressed);
    }
}

void luau::instance::interactableChanged(Inst& i) {
    GuiWindow* w = topOf(&i)->window;
    if (!w || i.tree != &w->gui())
        return;
    GuiPointer& p = w->guiPointer();
    bool on = interactable(*i.tree, i.node);
    bool button = classOf(i.cls).button;
    if (on) {
        if (p.hovered == i.node) {
            if (button)
                i.buttons->enter.fire(p.x, p.y);
        } else if (!p.hovered.isNull() || w->pointerInside()) {
            luau::object::guiPointerMoved(*w, p.x, p.y);
        }
    } else {
        if (p.pressed == i.node)
            p.pressed = {};
        if (p.hovered == i.node) {
            p.hovered = {};
            if (button)
                i.buttons->leave.fire(p.x, p.y);
            luau::object::guiPointerMoved(*w, p.x, p.y);
        }
    }
    syncPointer(*w);
}

void luau::object::guiPointerMoved(GuiWindow& window, float x, float y) {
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
    fire(old, &ButtonSignals::leave, x, y);
    fire(buttonAt(g, hit), &ButtonSignals::enter, x, y);
}

void luau::object::guiPointerButton(
    GuiWindow& window,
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
        fire(ev, &ButtonSignals::down, x, y);
        return;
    }

    bool click = !p.pressed.isNull() && p.pressed == p.hovered;
    p.pressed = {};
    syncPointer(window);
    if (!ev)
        return;
    fire(ev, &ButtonSignals::up, x, y);
    if (click) {
        ev->buttons->click.fire();
        ev->buttons->activated.fire();
    }
}

void luau::object::guiPointerLeft(GuiWindow& window) {
    GuiPointer& p = window.guiPointer();
    Inst* old = buttonAt(window.gui(), p.hovered);
    p.hovered = {};
    syncPointer(window);
    fire(old, &ButtonSignals::leave, p.x, p.y);
}
