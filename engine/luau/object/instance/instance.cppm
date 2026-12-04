export module luau:object.instance.instance;
import :object.base;
import :object.instance.guiWindow;
import :object.instance.classes;
import signal;
import ui;

import std;

namespace luau::instance {
    using luau::object::GuiTree;
    using luau::object::GuiWindow;

    struct Store;

    template <typename T>
    bool assign(T& field, T value) {
        if (field == value)
            return false;
        field = std::move(value);
        return true;
    }

    // TextButton, ImageButton. 좌표는 창 논리 좌표
    struct ButtonSignals {
        Signal<> click;
        Signal<float, float> down;
        Signal<float, float> up;
        Signal<float, float> enter;
        Signal<float, float> leave;
        Signal<> activated;
    };

    // 메인 스레드에서만 접근. 신호는 동기로 발생
    struct Inst : luau::object::Base {
        Store* store;
        Class cls;
        std::string name;
        Inst* parent = nullptr;
        // Window만. 닫힌 뒤에도 IsClosed를 읽게 남김
        GuiWindow* window = nullptr;
        std::vector<Inst*> children;
        // 노드 없는 클래스는 null
        GuiTree* tree = nullptr;
        ui::NodeId node;
        Modifiers mod;
        bool destroyed = false;
        // 트리 밖에서 잡은 참조 수(스크립트 핸들, 실행 전 이벤트 인자)
        int refs = 0;

        Signal<Inst&> childAdded;
        Signal<Inst&> childRemoved;
        Signal<> destroying;
        // 속성 이름
        Signal<std::string_view> changed;
        // 버튼 클래스만
        std::unique_ptr<ButtonSignals> buttons;

        Inst(Store& s, Class c)
            : Base(classOf(c).name, classOf(c).bases),
              store(&s),
              cls(c),
              name(classOf(c).name) {
            if (classOf(c).button)
                buttons = std::make_unique<ButtonSignals>();
        }
    };

    // store.cppm에 정의
    Inst& newInst(Store& c, Class cls);
    void requestSweep(Store& c);
    GuiTree& detachedOf(Store& c);
    void notifyDestroyed(Store& c, Inst& i);

    Inst* ownerOf(GuiTree& t, ui::NodeId n);
    void bindNode(Inst& i, GuiTree* t, ui::NodeId n);
    void forgetNode(Inst& i);

    template <typename F>
    decltype(auto) withNode(Inst& i, F&& f) {
        std::scoped_lock lock(i.tree->mutex);
        return f(i.tree->tree.node(i.node));
    }

    Inst* topOf(Inst* i);
    const Inst* firstChildOf(const Inst& p, Class cls);
    void applyModifiers(Inst& p);
    // 규칙에 어긋나면 std::invalid_argument
    void checkParent(const Inst& i, const Inst* np);
    // checkParent를 통과한 값. np가 Window면 그 창의 트리로 옮김
    void setParent(Inst& i, Inst* np);
    void destroyInst(Inst& i);
    // parent는 Window가 아니어야 함
    Inst& cloneInto(Inst& src, Inst* parent);
    Inst* findChild(Inst& i, std::string_view name, bool recursive);
    std::string fullName(const Inst& i);
    bool isDescendantOf(const Inst& i, const Inst& other);
    // 속성 값이 바뀐 뒤 부름. 수식자 반영, 포인터 판정, Changed
    void propertyChanged(Inst& i, std::string_view name);
    // pointer.cppm에 정의. 눌림은 Up 없이 취소, 호버 중이면 Leave 뒤 다시 판정
    void interactableChanged(Inst& i);
}

namespace luau::instance {
    namespace {
        using OwnerMap = std::unordered_map<std::uint64_t, Inst*>;

        std::unordered_map<const ui::Tree*, OwnerMap>& owners() {
            static auto* m = new std::unordered_map<const ui::Tree*, OwnerMap>;
            return *m;
        }

        std::uint64_t keyOf(ui::NodeId id) {
            return (static_cast<std::uint64_t>(id.index) << 32) | id.generation;
        }

        // 자손 노드를 target에 같은 순서로 다시 만들고 원래 노드는 지움
        void migrate(Inst& top, GuiTree* target) {
            GuiTree* from = top.tree;
            std::scoped_lock lock(from->mutex, target->mutex);

            ui::NodeId oldTop = top.node;
            auto copy = [&](auto& self, Inst& i, ui::NodeId parent) -> void {
                if (!i.tree)
                    return;
                ui::Node data = from->tree.node(i.node);
                ui::Kind kind = from->tree.kind(i.node);
                ui::NodeId n = target->tree.create(kind);
                target->tree.node(n) = std::move(data);
                if (!parent.isNull())
                    target->tree.setParent(n, parent);
                forgetNode(i);
                bindNode(i, target, n);
                for (Inst* k : i.children)
                    self(self, *k, n);
            };
            copy(copy, top, ui::NodeId{});
            from->tree.destroy(oldTop);
        }

        GuiTree* childTree(Inst& p) {
            return p.cls == Class::Window ? &p.window->gui() : p.tree;
        }

        // Inst 쪽 부모 관계만 끊음. 노드는 그 트리에 부모 없이 남음
        void unlink(Inst& i) {
            Inst* p = i.parent;
            if (!p)
                return;
            std::erase(p->children, &i);
            i.parent = nullptr;
            if (isModifier(i.cls)) {
                applyModifiers(*p);
            } else if (i.tree) {
                std::scoped_lock lock(i.tree->mutex);
                i.tree->tree.setParent(i.node, ui::NodeId{});
            }
            p->childRemoved.fire(i);
        }

        void checkWindowParent(const Inst& i, const Inst& w) {
            if (i.cls != Class::ScreenGui)
                throw std::invalid_argument(
                    "only a ScreenGui can be parented to a Window"
                );
            if (w.destroyed || !w.window || w.window->guiClosed())
                throw std::invalid_argument("the Window is closed");
            if (w.store != i.store)
                throw std::invalid_argument(
                    "cannot parent to an Instance of another State"
                );
        }
    }

    Inst* ownerOf(GuiTree& t, ui::NodeId n) {
        if (n.isNull())
            return nullptr;
        auto it = owners().find(&t.tree);
        if (it == owners().end())
            return nullptr;
        auto found = it->second.find(keyOf(n));
        if (found == it->second.end() || found->second->destroyed)
            return nullptr;
        return found->second;
    }

    void bindNode(Inst& i, GuiTree* t, ui::NodeId n) {
        i.tree = t;
        i.node = n;
        owners()[&t->tree][keyOf(n)] = &i;
    }

    void forgetNode(Inst& i) {
        if (!i.tree)
            return;
        auto it = owners().find(&i.tree->tree);
        if (it == owners().end())
            return;
        it->second.erase(keyOf(i.node));
        if (it->second.empty())
            owners().erase(it);
    }

    Inst* topOf(Inst* i) {
        while (i->parent)
            i = i->parent;
        return i;
    }

    const Inst* firstChildOf(const Inst& p, Class cls) {
        for (const Inst* k : p.children)
            if (k->cls == cls)
                return k;
        return nullptr;
    }

    // 종류마다 첫 번째 수식자 자식이 정함. 없으면 기본값
    void applyModifiers(Inst& p) {
        if (!p.tree)
            return;
        withNode(p, [&](ui::Node& n) {
            for (std::size_t k = 0; k < kClassCount; k++) {
                const ClassInfo& info = classOf(static_cast<Class>(k));
                if (!info.modify)
                    continue;
                const Inst* m = firstChildOf(p, static_cast<Class>(k));
                info.modify(m ? &m->mod : nullptr, n);
            }
        });
    }

    void checkParent(const Inst& i, const Inst* np) {
        if (!np)
            return;
        if (i.cls == Class::Window)
            throw std::invalid_argument("Window can only be parented to nil");
        if (np->cls == Class::Window) {
            checkWindowParent(i, *np);
            return;
        }
        if (np->destroyed)
            throw std::invalid_argument(
                "cannot parent to a destroyed Instance"
            );
        if (np->store != i.store)
            throw std::invalid_argument(
                "cannot parent to an Instance of another State"
            );
        for (const Inst* p = np; p; p = p->parent)
            if (p == &i)
                throw std::invalid_argument(
                    std::format(
                        "Attempt to set parent of {} to {} would result in "
                        "circular reference",
                        i.name,
                        np->name
                    )
                );
        if (i.cls == Class::ScreenGui)
            throw std::invalid_argument(
                std::format(
                    "{} can only be parented to a Window or nil", nameOf(i.cls)
                )
            );
        if (isModifier(np->cls))
            throw std::invalid_argument(
                std::format("{} cannot have children", nameOf(np->cls))
            );
    }

    void setParent(Inst& i, Inst* np) {
        if (i.parent == np)
            return;
        Store& c = *i.store;

        unlink(i);

        if (i.tree) {
            GuiTree* target = np ? childTree(*np) : &detachedOf(c);
            if (i.tree != target)
                migrate(i, target);
        }

        if (np) {
            np->children.push_back(&i);
            i.parent = np;
            if (isModifier(i.cls)) {
                applyModifiers(*np);
            } else if (np->tree) {
                std::scoped_lock lock(i.tree->mutex);
                i.tree->tree.setParent(i.node, np->node);
            }
            np->childAdded.fire(i);
        }

        i.changed.fire("Parent");
        requestSweep(c);
    }

    void destroyInst(Inst& i) {
        if (i.destroyed)
            return;

        i.destroying.fire();
        unlink(i);
        std::vector<Inst*> kids = i.children;
        for (Inst* k : kids)
            destroyInst(*k);

        i.destroyed = true;
        if (i.tree) {
            {
                std::scoped_lock lock(i.tree->mutex);
                if (i.tree->tree.valid(i.node))
                    i.tree->tree.destroy(i.node);
            }
            forgetNode(i);
            i.tree = nullptr;
            i.node = {};
        }
        notifyDestroyed(*i.store, i);
        requestSweep(*i.store);
    }

    Inst& cloneInto(Inst& src, Inst* parent) {
        Inst& n = newInst(*src.store, src.cls);
        n.name = src.name;
        n.mod = src.mod;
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

    Inst* findChild(Inst& i, std::string_view name, bool recursive) {
        for (Inst* k : i.children)
            if (k->name == name)
                return k;
        if (!recursive)
            return nullptr;
        for (Inst* k : i.children)
            if (Inst* found = findChild(*k, name, true))
                return found;
        return nullptr;
    }

    std::string fullName(const Inst& i) {
        std::string full = i.name;
        for (const Inst* p = i.parent; p; p = p->parent)
            full = p->name + "." + full;
        return full;
    }

    bool isDescendantOf(const Inst& i, const Inst& other) {
        for (const Inst* p = i.parent; p; p = p->parent)
            if (p == &other)
                return true;
        return false;
    }

    void propertyChanged(Inst& i, std::string_view name) {
        if (isModifier(i.cls) && i.parent)
            applyModifiers(*i.parent);
        if (name == "Interactable")
            interactableChanged(i);
        i.changed.fire(name);
    }
}
