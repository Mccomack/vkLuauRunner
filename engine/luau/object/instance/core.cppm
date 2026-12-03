module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.core;
import :common;
import :taskScheduler;
import :object.event;
import :object.window;
import ui;

import std;

namespace luau::instance {
    using luau::object::GuiTree;
    using luau::object::WindowObject;

    enum class Class {
        ScreenGui,
        Frame,
        TextLabel,
        TextButton,
        ImageLabel,
        ImageButton,
        UICorner,
        UIListLayout,
        UIPadding,
        UIStroke,
        Window
    };

    constexpr std::size_t kClassCount = 11;

    struct Inst;

    struct NodeProp {
        const char* name;
        void (*get)(lua_State*, const ui::Node&);
        // null이면 읽기 전용. 값이 바뀌면 true
        bool (*set)(lua_State*, ui::Node&, int idx);
    };

    // 값은 Inst에 두는 속성(수식자)
    struct ModProp {
        const char* name;
        void (*get)(lua_State*, Inst&);
        // null이면 읽기 전용. 값이 바뀌면 true
        bool (*set)(lua_State*, Inst&, int idx);
    };

    struct ClassInfo {
        const char* name;
        // 노드 없는 클래스(수식자, Window)는 nullopt
        std::optional<ui::Kind> kind = std::nullopt;
        std::span<const std::span<const NodeProp>> nodeProps = {};
        std::span<const ModProp> modProps = {};
        // Inst::events 순서
        std::span<const char* const> events = {};
        // 자기 이름, Instance 밖의 IsA 대상
        std::span<const char* const> bases = {};
        void (*init)(ui::Node&) = nullptr;
        // 수식자만. 부모 노드에 반영, mod가 null이면 기본값
        void (*modify)(const Inst* mod, ui::Node&) = nullptr;
        bool button = false;
    };

    const ClassInfo& classOf(Class c);
    std::optional<Class> findClass(std::string_view name);

    inline const char* nameOf(Class c) {
        return classOf(c).name;
    }

    inline bool hasNode(Class c) {
        return classOf(c).kind.has_value();
    }

    inline bool isModifier(Class c) {
        return classOf(c).modify != nullptr;
    }

    template <typename T>
    bool assign(T& field, T value) {
        if (field == value)
            return false;
        field = std::move(value);
        return true;
    }

    bool checkBool(lua_State* L, int idx);
    float checkNumber(lua_State* L, int idx);
    int checkInt(lua_State* L, int idx, const char* name);
    void pushString(lua_State* L, std::string_view s);

    struct Context;

    struct Inst {
        Context* ctx = nullptr;
        Class cls = Class::Frame;
        std::string name;
        Inst* parent = nullptr;
        // Window만. 닫힌 뒤에도 IsClosed를 읽게 남김
        WindowObject* window = nullptr;
        std::vector<Inst*> children;
        // 노드 없는 클래스는 null
        GuiTree* tree = nullptr;
        ui::NodeId node;
        ui::UDim corner{0.0f, 8.0f};
        ui::ListLayout list;
        ui::Padding padding;
        ui::Stroke stroke;
        bool strokeEnabled = true;
        bool destroyed = false;
        // 살아 있는 userdata 수. GC 소멸자가 줄임
        int proxies = 0;
        // 아직 실행 안 된 이벤트 인자
        int pins = 0;

        luau::Event childAdded;
        luau::Event childRemoved;
        luau::Event destroying;
        luau::Event changed;
        std::vector<std::unique_ptr<luau::Event>> events;

        template <typename F>
        void forEachEvent(F&& f) {
            f(childAdded);
            f(childRemoved);
            f(destroying);
            f(changed);
            for (auto& e : events)
                f(*e);
        }
    };

    // State마다 하나. 마지막 userdata가 사라질 때까지 남음(lua_close 중 소멸자)
    struct Context : std::enable_shared_from_this<Context> {
        lua_State* main = nullptr;
        GuiTree detached;
        std::unordered_map<std::uint64_t, std::unique_ptr<Inst>> insts;
        std::uint64_t nextId = 1;
        bool closed = false;
        bool sweepPosted = false;
        std::vector<WindowObject*> windows;
    };

    // 정적 소멸 순서 문제 회피로 해제 안 함
    std::unordered_map<lua_State*, std::shared_ptr<Context>>& contexts();

    Inst* ownerOf(GuiTree& t, ui::NodeId n);

    template <typename F>
    decltype(auto) withNode(Inst& i, F&& f) {
        std::scoped_lock lock(i.tree->mutex);
        return f(i.tree->tree.node(i.node));
    }

    void requestSweep(Context& c);

    // 지연 이벤트 인자: 실행 전 수거 방지
    struct Pin {
        std::shared_ptr<Context> ctx;
        Inst* inst;

        Pin(Inst& i)
            : ctx(i.ctx->shared_from_this()),
              inst(&i) {
            inst->pins++;
        }
        ~Pin() {
            inst->pins--;
            requestSweep(*ctx);
        }
        Pin(const Pin&) = delete;
        Pin& operator=(const Pin&) = delete;
    };

    struct InstRef {
        std::shared_ptr<Pin> pin;
    };

    inline InstRef refOf(Inst& i) {
        return InstRef{std::make_shared<Pin>(i)};
    }

    void pushInst(lua_State* L, Inst& i);

    // Event::fire가 ADL로 찾음
    inline void pushArg(lua_State* L, const InstRef& r) {
        pushInst(L, *r.pin->inst);
    }

    Inst& newInst(Context& c, Class cls);
    Inst* topOf(Inst* i);
    const Inst* firstChildOf(const Inst& p, Class cls);
    void applyModifiers(Inst& p);
    // np가 Window면 그 창의 트리로 옮김
    void setParent(Inst& i, Inst* np);
    void destroyInst(Inst& i);
    void watchWindow(Context& c, WindowObject* w);
    Context& contextFor(lua_State* L);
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

        void sweep(Context& c);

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
            p->childRemoved.fire(refOf(i));
        }

        void onWindowClosed(Context& c, WindowObject* w) {
            std::erase(c.windows, w);
            std::vector<Inst*> roots;
            for (auto& [id, owned] : c.insts)
                if (owned->window == w && !owned->destroyed)
                    roots.push_back(owned.get());
            for (Inst* r : roots)
                destroyInst(*r);
        }

        // 열린 창과 그 아래, userdata나 지연 인자가 남은 덩어리는 살림
        void sweep(Context& c) {
            c.sweepPosted = false;
            if (c.closed)
                return;

            auto held = [](auto& self, Inst* i) -> bool {
                if (i->proxies > 0 || i->pins > 0)
                    return true;
                return std::ranges::any_of(i->children, [&](Inst* k) {
                    return self(self, k);
                });
            };

            std::unordered_map<Inst*, bool> alive;
            for (auto& [id, owned] : c.insts) {
                Inst* t = topOf(owned.get());
                if (!alive.contains(t))
                    alive[t] = (t->window && !t->destroyed) || held(held, t);
            }

            std::vector<std::uint64_t> dead;
            for (auto& [id, owned] : c.insts)
                if (!alive[topOf(owned.get())])
                    dead.push_back(id);
            if (dead.empty())
                return;

            for (auto& [t, live] : alive) {
                if (live || !t->tree)
                    continue;
                std::scoped_lock lock(t->tree->mutex);
                if (t->tree->tree.valid(t->node))
                    t->tree->tree.destroy(t->node);
            }
            for (std::uint64_t id : dead) {
                Inst& i = *c.insts[id];
                forgetNode(i);
                i.forEachEvent([](luau::Event& e) { e.disconnectAll(); });
            }
            for (std::uint64_t id : dead)
                c.insts.erase(id);
        }

        void closeContext(lua_State* main) {
            auto it = contexts().find(main);
            if (it == contexts().end())
                return;
            std::shared_ptr<Context> c = std::move(it->second);
            contexts().erase(it);

            c->closed = true;
            luau::removeStateCloseHook(c.get());
            for (WindowObject* w : c->windows)
                w->removeGuiCloseHook(c.get());
            c->windows.clear();

            for (auto& [id, owned] : c->insts) {
                Inst& i = *owned;
                if (i.tree && i.tree != &c->detached) {
                    std::scoped_lock lock(i.tree->mutex);
                    if (i.tree->tree.valid(i.node))
                        i.tree->tree.destroy(i.node);
                }
                forgetNode(i);
                i.tree = nullptr;
                i.window = nullptr;
            }
        }
    }

    bool checkBool(lua_State* L, int idx) {
        luaL_checktype(L, idx, LUA_TBOOLEAN);
        return lua_toboolean(L, idx) != 0;
    }

    float checkNumber(lua_State* L, int idx) {
        return static_cast<float>(luaL_checknumber(L, idx));
    }

    int checkInt(lua_State* L, int idx, const char* name) {
        double d = luaL_checknumber(L, idx);
        if (d != std::trunc(d) || !(d >= -2147483648.0 && d < 2147483648.0))
            luaL_error(L, "%s must be an integer", name);
        return static_cast<int>(d);
    }

    void pushString(lua_State* L, std::string_view s) {
        lua_pushlstring(L, s.data(), s.size());
    }

    std::unordered_map<lua_State*, std::shared_ptr<Context>>& contexts() {
        static auto* m =
            new std::unordered_map<lua_State*, std::shared_ptr<Context>>;
        return *m;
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

    void requestSweep(Context& c) {
        if (c.closed || c.sweepPosted)
            return;
        c.sweepPosted = true;
        luau::TaskScheduler::getInstance().post(
            [weak = c.weak_from_this()] {
                if (auto self = weak.lock())
                    sweep(*self);
            },
            c.main
        );
    }

    Inst& newInst(Context& c, Class cls) {
        const ClassInfo& info = classOf(cls);
        auto owned = std::make_unique<Inst>();
        Inst& i = *owned;
        i.ctx = &c;
        i.cls = cls;
        i.name = info.name;
        for (std::size_t k = 0; k < info.events.size(); k++)
            i.events.push_back(std::make_unique<luau::Event>());

        if (info.kind) {
            std::scoped_lock lock(c.detached.mutex);
            ui::NodeId n = c.detached.tree.create(*info.kind);
            if (info.init)
                info.init(c.detached.tree.node(n));
            bindNode(i, &c.detached, n);
        }

        std::uint64_t id = c.nextId++;
        c.insts.emplace(id, std::move(owned));
        return i;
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
                if (info.modify)
                    info.modify(firstChildOf(p, static_cast<Class>(k)), n);
            }
        });
    }

    void watchWindow(Context& c, WindowObject* w) {
        if (std::ranges::contains(c.windows, w))
            return;
        c.windows.push_back(w);
        w->setGuiCloseHook(&c, [weak = c.weak_from_this(), w] {
            if (auto self = weak.lock())
                onWindowClosed(*self, w);
        });
    }

    void setParent(Inst& i, Inst* np) {
        if (i.parent == np)
            return;
        Context& c = *i.ctx;

        unlink(i);

        if (i.tree) {
            GuiTree* target = np ? childTree(*np) : &c.detached;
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
            np->childAdded.fire(refOf(i));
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
        i.forEachEvent([](luau::Event& e) { e.disconnectAllLater(); });
        requestSweep(*i.ctx);
    }

    Context& contextFor(lua_State* L) {
        lua_State* main = lua_mainthread(L);
        auto& map = contexts();
        if (auto it = map.find(main); it != map.end())
            return *it->second;

        auto c = std::make_shared<Context>();
        c->main = main;
        map.emplace(main, c);
        luau::addStateCloseHook(c.get(), [main](lua_State* closing) {
            if (closing == main)
                closeContext(main);
        });
        return *c;
    }
}
