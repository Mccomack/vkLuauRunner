module;
#include <lua.h>

export module luau:object.instance.clone;
import :object.instance.core;
import ui;

import std;

namespace luau::instance {
    // parent는 Window가 아니어야 함
    Inst& cloneInto(Inst& src, Inst* parent);
}

namespace luau::instance {
    Inst& cloneInto(Inst& src, Inst* parent) {
        Context& c = *src.ctx;
        Inst& n = newInst(c, src.cls);
        n.name = src.name;
        n.corner = src.corner;
        n.list = src.list;
        n.padding = src.padding;
        n.stroke = src.stroke;
        n.strokeEnabled = src.strokeEnabled;
        if (src.tree) {
            ui::Node data = withNode(src, [](const ui::Node& d) { return d; });
            withNode(n, [&](ui::Node& d) { d = std::move(data); });
        }
        if (parent) {
            parent->children.push_back(&n);
            n.parent = parent;
            if (n.tree) {
                std::scoped_lock lock(n.tree->mutex);
                n.tree->tree.setParent(n.node, parent->node);
            }
        }
        for (Inst* k : src.children)
            cloneInto(*k, &n);
        return n;
    }
}
