module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance;
import :common;
import :taskScheduler;
import :object.event;
import :object.registry;
import :object.window;
import :object.dialog;
import :object.instance.values;
import ui;

import std;

export namespace luau::object {
    // Instance와 값 타입 전역. dialogs는 State보다 오래 살아야 함
    void registerInstanceLibrary(
        lua_State* L,
        DialogBackend* dialogs = nullptr
    );

    // 메인 스레드. 창 논리 좌표, 마지막 layout 결과로 판정
    void guiPointerMoved(WindowObject& window, float x, float y);
    // 왼쪽 버튼만
    void guiPointerButton(WindowObject& window, float x, float y, bool down);
    void guiPointerLeft(WindowObject& window);

    // 수거 전 Instance 수(파괴된 것 포함). 없으면 0
    std::size_t instanceCountForTest(lua_State* L);
}

using luau::object::DialogFilter;
using luau::object::FileDialogMode;
using luau::object::GuiTree;
using luau::object::MessageDialogKind;
using luau::object::WindowObject;

namespace {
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
        FileDialog,
        MessageDialog
    };

    constexpr std::array<const char*, 12> kClassNames{
        "ScreenGui",
        "Frame",
        "TextLabel",
        "TextButton",
        "ImageLabel",
        "ImageButton",
        "UICorner",
        "UIListLayout",
        "UIPadding",
        "UIStroke",
        "FileDialog",
        "MessageDialog"
    };

    const char* nameOf(Class c) {
        return kClassNames[static_cast<std::size_t>(c)];
    }

    bool isGuiObject(Class c) {
        return c == Class::Frame || c == Class::TextLabel ||
               c == Class::TextButton || c == Class::ImageLabel ||
               c == Class::ImageButton;
    }

    bool hasText(Class c) {
        return c == Class::TextLabel || c == Class::TextButton;
    }

    bool hasImage(Class c) {
        return c == Class::ImageLabel || c == Class::ImageButton;
    }

    bool isButton(Class c) {
        return c == Class::TextButton || c == Class::ImageButton;
    }

    // 노드 없이 부모 노드 필드를 바꾸는 UI 수식자
    bool isModifier(Class c) {
        return c == Class::UICorner || c == Class::UIListLayout ||
               c == Class::UIPadding || c == Class::UIStroke;
    }

    bool isDialog(Class c) {
        return c == Class::FileDialog || c == Class::MessageDialog;
    }

    bool hasNode(Class c) {
        return !isModifier(c) && !isDialog(c);
    }

    struct Context;

    struct ButtonEvents {
        luau::Event click;
        luau::Event down;
        luau::Event up;
        luau::Event enter;
        luau::Event leave;
        luau::Event activated;
    };

    struct DialogProps {
        std::string title;
        FileDialogMode mode = FileDialogMode::Open;
        bool allowMultiple = false;
        std::string defaultPath;
        std::vector<DialogFilter> filters;
        std::string message;
        MessageDialogKind kind = MessageDialogKind::Info;
        std::vector<std::string> buttons{"OK"};
        // 1부터
        int defaultButton = 1;
    };

    struct Dialog {
        DialogProps props;
        bool showing = false;
        luau::Event selected;
        luau::Event canceled;
        luau::Event result;
    };

    struct Inst {
        Context* ctx = nullptr;
        Class cls = Class::Frame;
        std::string name;
        Inst* parent = nullptr;
        // ScreenGui가 창에 붙었을 때만
        WindowObject* window = nullptr;
        std::vector<Inst*> children;
        // 수식자와 대화상자는 null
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
        std::unique_ptr<ButtonEvents> button;
        std::unique_ptr<Dialog> dialog;

        template <typename F>
        void forEachEvent(F&& f) {
            f(childAdded);
            f(childRemoved);
            f(destroying);
            f(changed);
            if (button) {
                f(button->click);
                f(button->down);
                f(button->up);
                f(button->enter);
                f(button->leave);
                f(button->activated);
            }
            if (dialog) {
                f(dialog->selected);
                f(dialog->canceled);
                f(dialog->result);
            }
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
        luau::object::DialogBackend* dialogs = nullptr;
    };

    // 정적 소멸 순서 문제 회피로 해제 안 함
    std::unordered_map<lua_State*, std::shared_ptr<Context>>& contexts() {
        static auto* m =
            new std::unordered_map<lua_State*, std::shared_ptr<Context>>;
        return *m;
    }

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

    template <typename F>
    decltype(auto) withNode(Inst& i, F&& f) {
        std::scoped_lock lock(i.tree->mutex);
        return f(i.tree->tree.node(i.node));
    }

    void sweep(Context& c);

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

    InstRef refOf(Inst& i) {
        return InstRef{std::make_shared<Pin>(i)};
    }

    void pushInst(lua_State* L, Inst& i);

    // Event::fire가 ADL로 찾음
    void pushArg(lua_State* L, const InstRef& r) {
        pushInst(L, *r.pin->inst);
    }

    ui::Kind kindOf(Class c) {
        switch (c) {
            case Class::ScreenGui:
                return ui::Kind::Root;
            case Class::TextLabel:
                return ui::Kind::Text;
            case Class::TextButton:
                return ui::Kind::Button;
            case Class::ImageLabel:
                return ui::Kind::Image;
            case Class::ImageButton:
                return ui::Kind::ImageButton;
            default:
                return ui::Kind::Frame;
        }
    }

    Inst& newInst(Context& c, Class cls) {
        auto owned = std::make_unique<Inst>();
        Inst& i = *owned;
        i.ctx = &c;
        i.cls = cls;
        i.name = nameOf(cls);
        if (isButton(cls))
            i.button = std::make_unique<ButtonEvents>();
        if (isDialog(cls))
            i.dialog = std::make_unique<Dialog>();

        if (hasNode(cls)) {
            std::scoped_lock lock(c.detached.mutex);
            ui::NodeId n = c.detached.tree.create(kindOf(cls));
            ui::Node& node = c.detached.tree.node(n);
            if (cls == Class::Frame || hasImage(cls))
                node.size = {{0.0f, 100.0f}, {0.0f, 100.0f}};
            if (hasText(cls)) {
                node.size = {{0.0f, 200.0f}, {0.0f, 50.0f}};
                node.text = cls == Class::TextButton ? "Button" : "Label";
            }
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
        const Inst* corner = firstChildOf(p, Class::UICorner);
        const Inst* list = firstChildOf(p, Class::UIListLayout);
        const Inst* padding = firstChildOf(p, Class::UIPadding);
        const Inst* stroke = firstChildOf(p, Class::UIStroke);
        withNode(p, [&](ui::Node& n) {
            n.cornerRadius = corner ? corner->corner : ui::UDim{};
            n.listLayout = list ? std::optional(list->list) : std::nullopt;
            n.padding = padding ? padding->padding : ui::Padding{};
            n.stroke = stroke && stroke->strokeEnabled
                           ? std::optional(stroke->stroke)
                           : std::nullopt;
        });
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

    void dropWindowHook(Context& c, WindowObject* w) {
        bool used = std::ranges::any_of(c.insts, [&](const auto& e) {
            return e.second->window == w;
        });
        if (used)
            return;
        w->removeGuiCloseHook(&c);
        std::erase(c.windows, w);
    }

    // Inst 쪽 부모 관계만 끊음. 노드는 그 트리에 부모 없이 남음
    void unlink(Inst& i) {
        if (Inst* p = i.parent) {
            std::erase(p->children, &i);
            i.parent = nullptr;
            if (isModifier(i.cls)) {
                applyModifiers(*p);
            } else if (i.tree) {
                std::scoped_lock lock(i.tree->mutex);
                i.tree->tree.setParent(i.node, ui::NodeId{});
            }
            p->childRemoved.fire(refOf(i));
        } else if (WindowObject* w = i.window) {
            i.window = nullptr;
            dropWindowHook(*i.ctx, w);
        }
    }

    void destroyInst(Inst& i);

    void onWindowClosed(Context& c, WindowObject* w) {
        std::erase(c.windows, w);
        std::vector<Inst*> roots;
        for (auto& [id, owned] : c.insts)
            if (owned->window == w)
                roots.push_back(owned.get());
        for (Inst* r : roots)
            destroyInst(*r);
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

    void setParent(Inst& i, Inst* np, WindowObject* nw) {
        if (i.parent == np && i.window == nw)
            return;
        Context& c = *i.ctx;

        unlink(i);

        if (i.tree) {
            GuiTree* target = np ? np->tree : nw ? &nw->gui() : &c.detached;
            if (i.tree != target)
                migrate(i, target);
        }

        if (np) {
            np->children.push_back(&i);
            i.parent = np;
            if (isModifier(i.cls)) {
                applyModifiers(*np);
            } else {
                std::scoped_lock lock(i.tree->mutex);
                i.tree->tree.setParent(i.node, np->node);
            }
            np->childAdded.fire(refOf(i));
        } else if (nw) {
            i.window = nw;
            watchWindow(c, nw);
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

    // 창에 붙은 것, userdata나 지연 인자가 남은 것이 있는 덩어리는 살림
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
                alive[t] = t->window != nullptr || held(held, t);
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

    constexpr int kInstanceTag = 99;
    constexpr const char* kProxiesKey = "__vkluau_instances";

    struct Proxy {
        std::shared_ptr<Context> ctx;
        Inst* inst;
    };

    // GC 중: Lua API 금지
    void destroyProxy(lua_State*, void* p) {
        auto* px = static_cast<Proxy*>(p);
        px->inst->proxies--;
        requestSweep(*px->ctx);
        std::destroy_at(px);
    }

    Inst* toInst(lua_State* L, int idx) {
        auto* px =
            static_cast<Proxy*>(lua_touserdatatagged(L, idx, kInstanceTag));
        return px ? px->inst : nullptr;
    }

    Inst& checkInst(lua_State* L, int idx) {
        Inst* i = toInst(L, idx);
        if (!i)
            luaL_typeerror(L, idx, "Instance");
        return *i;
    }

    Inst& checkLive(lua_State* L, int idx) {
        Inst& i = checkInst(L, idx);
        if (i.destroyed)
            luaL_error(
                L, "%s '%s' has been destroyed", nameOf(i.cls), i.name.c_str()
            );
        return i;
    }

    int currentLevel(lua_State* L) {
        auto* env =
            static_cast<luau::environmentContext*>(lua_getthreaddata(L));
        return env ? static_cast<int>(env->secType) : 0;
    }

    void pushClassMeta(lua_State* L, Class cls);

    void pushInst(lua_State* L, Inst& i) {
        luaL_checkstack(L, 4, "Instance");
        lua_getfield(L, LUA_REGISTRYINDEX, kProxiesKey);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            lua_newtable(L);
            lua_createtable(L, 0, 1);
            lua_pushstring(L, "v");
            lua_setfield(L, -2, "__mode");
            lua_setmetatable(L, -2);
            lua_pushvalue(L, -1);
            lua_setfield(L, LUA_REGISTRYINDEX, kProxiesKey);
        }

        lua_pushlightuserdata(L, &i);
        lua_rawget(L, -2);
        if (!lua_isnil(L, -1)) {
            lua_remove(L, -2);
            return;
        }
        lua_pop(L, 1);

        lua_setuserdatadtor(L, kInstanceTag, destroyProxy);
        std::construct_at(
            static_cast<Proxy*>(
                lua_newuserdatatagged(L, sizeof(Proxy), kInstanceTag)
            ),
            Proxy{i.ctx->shared_from_this(), &i}
        );
        i.proxies++;
        pushClassMeta(L, i.cls);
        lua_setmetatable(L, -2);

        lua_pushlightuserdata(L, &i);
        lua_pushvalue(L, -2);
        lua_rawset(L, -4);
        lua_remove(L, -2);
    }

    void pushString(lua_State* L, std::string_view s) {
        lua_pushlstring(L, s.data(), s.size());
    }

    void pushParent(lua_State* L, Inst& i) {
        if (i.parent)
            pushInst(L, *i.parent);
        else if (i.window)
            luau::pushObject(L, i.window->info());
        else
            lua_pushnil(L);
    }

    void checkParent(lua_State* L, Inst& i, Inst* np, WindowObject* nw) {
        if (np) {
            if (np->destroyed)
                luaL_error(L, "cannot parent to a destroyed Instance");
            if (np->ctx != i.ctx)
                luaL_error(L, "cannot parent to an Instance of another State");
            for (Inst* p = np; p; p = p->parent)
                if (p == &i)
                    luaL_error(
                        L,
                        "Attempt to set parent of %s to %s would result in "
                        "circular reference",
                        i.name.c_str(),
                        np->name.c_str()
                    );
            if (i.cls == Class::ScreenGui || isDialog(i.cls))
                luaL_error(
                    L,
                    "%s can only be parented to a Window or nil",
                    nameOf(i.cls)
                );
            if (isModifier(np->cls) || isDialog(np->cls))
                luaL_error(L, "%s cannot have children", nameOf(np->cls));
        }
        if (nw) {
            if (i.cls != Class::ScreenGui && !isDialog(i.cls))
                luaL_error(
                    L,
                    "only a ScreenGui or a dialog can be parented to a Window"
                );
            if (nw->guiClosed())
                luaL_error(L, "the Window is closed");
        }
    }

    void setParentFromLua(lua_State* L, Inst& i, int idx) {
        Inst* np = nullptr;
        WindowObject* nw = nullptr;
        if (!lua_isnil(L, idx)) {
            np = toInst(L, idx);
            if (!np)
                nw = static_cast<WindowObject*>(
                    luau::toObjectInstance(L, idx, "Window")
                );
            if (!np && !nw)
                luaL_error(L, "Parent must be an Instance, a Window or nil");
        }
        checkParent(L, i, np, nw);
        setParent(i, np, nw);
    }

    ui::AlignX checkAlignX(lua_State* L, int idx) {
        std::string_view s = luaL_checkstring(L, idx);
        if (s == "Left")
            return ui::AlignX::Left;
        if (s == "Center")
            return ui::AlignX::Center;
        if (s == "Right")
            return ui::AlignX::Right;
        luaL_error(
            L, "TextXAlignment must be \"Left\", \"Center\" or \"Right\""
        );
        std::unreachable();
    }

    ui::AlignY checkAlignY(lua_State* L, int idx) {
        std::string_view s = luaL_checkstring(L, idx);
        if (s == "Top")
            return ui::AlignY::Top;
        if (s == "Center")
            return ui::AlignY::Center;
        if (s == "Bottom")
            return ui::AlignY::Bottom;
        luaL_error(
            L, "TextYAlignment must be \"Top\", \"Center\" or \"Bottom\""
        );
        std::unreachable();
    }

    const char* alignName(ui::AlignX a) {
        constexpr std::array<const char*, 3> names{"Left", "Center", "Right"};
        return names[static_cast<std::size_t>(a)];
    }

    const char* alignName(ui::AlignY a) {
        constexpr std::array<const char*, 3> names{"Top", "Center", "Bottom"};
        return names[static_cast<std::size_t>(a)];
    }

    bool checkBool(lua_State* L, int idx) {
        luaL_checktype(L, idx, LUA_TBOOLEAN);
        return lua_toboolean(L, idx) != 0;
    }

    float checkNumber(lua_State* L, int idx) {
        return static_cast<float>(luaL_checknumber(L, idx));
    }

    enum class Group { GuiObject, Text, Image, ScreenGui };

    struct NodeProp {
        const char* name;
        Group group;
        void (*get)(lua_State*, const ui::Node&);
        // null이면 읽기 전용. 값이 바뀌면 true
        bool (*set)(lua_State*, ui::Node&, int idx);
    };

    template <typename T>
    bool assign(T& field, T value) {
        if (field == value)
            return false;
        field = std::move(value);
        return true;
    }

    int checkInt(lua_State* L, int idx, const char* name) {
        double d = luaL_checknumber(L, idx);
        if (d != std::trunc(d) || !(d >= -2147483648.0 && d < 2147483648.0))
            luaL_error(L, "%s must be an integer", name);
        return static_cast<int>(d);
    }

    constexpr NodeProp kNodeProps[] = {
        {"Position",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushUDim2(L, n.position);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.position, luau::object::checkUDim2(L, i));
         }},
        {"Size",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushUDim2(L, n.size);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.size, luau::object::checkUDim2(L, i));
         }},
        {"AnchorPoint",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushVector2(L, n.anchorPoint);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.anchorPoint, luau::object::checkVector2(L, i));
         }},
        {"BackgroundColor3",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushColor3(L, n.backgroundColor);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.backgroundColor, luau::object::checkColor3(L, i));
         }},
        {"BackgroundTransparency",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) {
             lua_pushnumber(L, n.backgroundTransparency);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.backgroundTransparency, checkNumber(L, i));
         }},
        {"Visible",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) { lua_pushboolean(L, n.visible); },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.visible, checkBool(L, i));
         }},
        {"Active",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) { lua_pushboolean(L, n.active); },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.active, checkBool(L, i));
         }},
        {"ZIndex",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) { lua_pushinteger(L, n.zIndex); },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.zIndex, checkInt(L, i, "ZIndex"));
         }},
        {"LayoutOrder",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) {
             lua_pushinteger(L, n.layoutOrder);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.layoutOrder, checkInt(L, i, "LayoutOrder"));
         }},
        {"ClipsDescendants",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) {
             lua_pushboolean(L, n.clipsDescendants);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.clipsDescendants, checkBool(L, i));
         }},
        {"AbsolutePosition",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushVector2(L, ui::Vec2{n.abs.x, n.abs.y});
         },
         nullptr},
        {"AbsoluteSize",
         Group::GuiObject,
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushVector2(L, ui::Vec2{n.abs.w, n.abs.h});
         },
         nullptr},
        {"Text",
         Group::Text,
         [](lua_State* L, const ui::Node& n) { pushString(L, n.text); },
         [](lua_State* L, ui::Node& n, int i) {
             std::size_t len;
             const char* s = luaL_checklstring(L, i, &len);
             return assign(n.text, std::string(s, len));
         }},
        {"TextColor3",
         Group::Text,
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushColor3(L, n.textColor);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.textColor, luau::object::checkColor3(L, i));
         }},
        {"TextTransparency",
         Group::Text,
         [](lua_State* L, const ui::Node& n) {
             lua_pushnumber(L, n.textTransparency);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.textTransparency, checkNumber(L, i));
         }},
        {"TextSize",
         Group::Text,
         [](lua_State* L, const ui::Node& n) { lua_pushnumber(L, n.textSize); },
         [](lua_State* L, ui::Node& n, int i) {
             float v = checkNumber(L, i);
             if (!(v >= 0.0f && v <= 1000.0f))
                 luaL_error(L, "TextSize must be between 0 and 1000");
             return assign(n.textSize, v);
         }},
        {"TextXAlignment",
         Group::Text,
         [](lua_State* L, const ui::Node& n) {
             lua_pushstring(L, alignName(n.textAlignX));
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.textAlignX, checkAlignX(L, i));
         }},
        {"TextYAlignment",
         Group::Text,
         [](lua_State* L, const ui::Node& n) {
             lua_pushstring(L, alignName(n.textAlignY));
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.textAlignY, checkAlignY(L, i));
         }},
        {"TextWrapped",
         Group::Text,
         [](lua_State* L, const ui::Node& n) {
             lua_pushboolean(L, n.textWrapped);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.textWrapped, checkBool(L, i));
         }},
        {"Image",
         Group::Image,
         [](lua_State* L, const ui::Node& n) { pushString(L, n.image); },
         [](lua_State* L, ui::Node& n, int i) {
             std::size_t len;
             const char* s = luaL_checklstring(L, i, &len);
             return assign(n.image, std::string(s, len));
         }},
        {"ImageColor3",
         Group::Image,
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushColor3(L, n.imageColor);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.imageColor, luau::object::checkColor3(L, i));
         }},
        {"ImageTransparency",
         Group::Image,
         [](lua_State* L, const ui::Node& n) {
             lua_pushnumber(L, n.imageTransparency);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.imageTransparency, checkNumber(L, i));
         }},
        {"Enabled",
         Group::ScreenGui,
         [](lua_State* L, const ui::Node& n) { lua_pushboolean(L, n.visible); },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.visible, checkBool(L, i));
         }},
        {"DisplayOrder",
         Group::ScreenGui,
         [](lua_State* L, const ui::Node& n) {
             lua_pushinteger(L, n.displayOrder);
         },
         [](lua_State* L, ui::Node& n, int i) {
             double d = luaL_checknumber(L, i);
             if (d != std::trunc(d) ||
                 !(d >= -2147483648.0 && d < 2147483648.0))
                 luaL_error(L, "DisplayOrder must be an integer");
             return assign(n.displayOrder, static_cast<int>(d));
         }},
        {"IgnoreGuiInset",
         Group::ScreenGui,
         [](lua_State* L, const ui::Node& n) {
             lua_pushboolean(L, n.ignoreGuiInset);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.ignoreGuiInset, checkBool(L, i));
         }},
    };

    const NodeProp* findNodeProp(Class cls, std::string_view key) {
        for (const NodeProp& p : kNodeProps) {
            if (key != p.name)
                continue;
            bool applies = p.group == Group::GuiObject ? isGuiObject(cls)
                           : p.group == Group::Text  ? hasText(cls)
                           : p.group == Group::Image ? hasImage(cls)
                                                     : cls == Class::ScreenGui;
            if (applies)
                return &p;
        }
        return nullptr;
    }

    luau::Event* findDialogEvent(Inst& i, std::string_view key);

    luau::Event* findEvent(Inst& i, std::string_view key) {
        if (key == "ChildAdded")
            return &i.childAdded;
        if (key == "ChildRemoved")
            return &i.childRemoved;
        if (key == "Destroying")
            return &i.destroying;
        if (key == "Changed")
            return &i.changed;
        if (!i.button)
            return findDialogEvent(i, key);
        if (key == "MouseButton1Click")
            return &i.button->click;
        if (key == "MouseButton1Down")
            return &i.button->down;
        if (key == "MouseButton1Up")
            return &i.button->up;
        if (key == "MouseEnter")
            return &i.button->enter;
        if (key == "MouseLeave")
            return &i.button->leave;
        if (key == "Activated")
            return &i.button->activated;
        return nullptr;
    }

    luau::Event* findDialogEvent(Inst& i, std::string_view key) {
        if (!i.dialog)
            return nullptr;
        if (i.cls == Class::FileDialog) {
            if (key == "Selected")
                return &i.dialog->selected;
            if (key == "Canceled")
                return &i.dialog->canceled;
        } else if (key == "Result") {
            return &i.dialog->result;
        }
        return nullptr;
    }

    std::string_view checkKey(lua_State* L) {
        std::size_t len;
        const char* k = lua_tolstring(L, 2, &len);
        if (!k)
            luaL_error(L, "Instance: member name must be a string");
        return {k, len};
    }

    [[noreturn]] void badMember(lua_State* L, Inst& i, std::string_view key) {
        std::string k(key);
        luaL_error(
            L, "'%s' is not a valid member of %s", k.c_str(), nameOf(i.cls)
        );
        std::unreachable();
    }

    constexpr std::array<const char*, 3> kModeNames{"Open", "Save", "Folder"};
    constexpr std::array<const char*, 3> kKindNames{"Info", "Warning", "Error"};
    constexpr int kMaxFilters = 32;
    constexpr int kMaxButtons = 16;

    template <typename E, std::size_t N>
    E checkName(
        lua_State* L,
        int idx,
        const std::array<const char*, N>& names,
        const char* message
    ) {
        std::string_view s = luaL_checkstring(L, idx);
        for (std::size_t k = 0; k < N; ++k)
            if (s == names[k])
                return static_cast<E>(k);
        luaL_error(L, "%s", message);
        std::unreachable();
    }

    std::string checkString(lua_State* L, int idx) {
        std::size_t len;
        const char* s = luaL_checklstring(L, idx, &len);
        return {s, len};
    }

    constexpr std::array<const char*, 2> kFillNames{"Horizontal", "Vertical"};
    constexpr std::array<const char*, 3> kAlignXNames{"Left", "Center", "Right"};
    constexpr std::array<const char*, 3> kAlignYNames{"Top", "Center", "Bottom"};
    constexpr std::array<const char*, 2> kSortNames{"LayoutOrder", "Custom"};

    // 수식자(UICorner 등) 속성. 값은 Inst에 두고 부모 노드로 복사
    struct ModProp {
        const char* name;
        Class cls;
        void (*get)(lua_State*, Inst&);
        // null이면 읽기 전용. 값이 바뀌면 true
        bool (*set)(lua_State*, Inst&, int idx);
    };

    constexpr ModProp kModProps[] = {
        {"CornerRadius",
         Class::UICorner,
         [](lua_State* L, Inst& i) { luau::object::pushUDim(L, i.corner); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.corner, luau::object::checkUDim(L, idx));
         }},
        {"FillDirection",
         Class::UIListLayout,
         [](lua_State* L, Inst& i) {
             lua_pushstring(
                 L, kFillNames[static_cast<std::size_t>(i.list.direction)]
             );
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(
                 i.list.direction,
                 checkName<ui::FillDirection>(
                     L,
                     idx,
                     kFillNames,
                     "FillDirection must be \"Horizontal\" or \"Vertical\""
                 )
             );
         }},
        {"Padding",
         Class::UIListLayout,
         [](lua_State* L, Inst& i) { luau::object::pushUDim(L, i.list.padding); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.list.padding, luau::object::checkUDim(L, idx));
         }},
        {"HorizontalAlignment",
         Class::UIListLayout,
         [](lua_State* L, Inst& i) { lua_pushstring(L, alignName(i.list.alignX)); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(
                 i.list.alignX,
                 checkName<ui::AlignX>(
                     L,
                     idx,
                     kAlignXNames,
                     "HorizontalAlignment must be \"Left\", \"Center\" or "
                     "\"Right\""
                 )
             );
         }},
        {"VerticalAlignment",
         Class::UIListLayout,
         [](lua_State* L, Inst& i) { lua_pushstring(L, alignName(i.list.alignY)); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(
                 i.list.alignY,
                 checkName<ui::AlignY>(
                     L,
                     idx,
                     kAlignYNames,
                     "VerticalAlignment must be \"Top\", \"Center\" or "
                     "\"Bottom\""
                 )
             );
         }},
        {"SortOrder",
         Class::UIListLayout,
         [](lua_State* L, Inst& i) {
             lua_pushstring(
                 L, kSortNames[static_cast<std::size_t>(i.list.sortOrder)]
             );
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(
                 i.list.sortOrder,
                 checkName<ui::SortOrder>(
                     L,
                     idx,
                     kSortNames,
                     "SortOrder must be \"LayoutOrder\" or \"Custom\""
                 )
             );
         }},
        {"AbsoluteContentSize",
         Class::UIListLayout,
         [](lua_State* L, Inst& i) {
             ui::Vec2 size{};
             if (i.parent && i.parent->tree &&
                 firstChildOf(*i.parent, Class::UIListLayout) == &i)
                 size = withNode(*i.parent, [](const ui::Node& n) {
                     return n.contentSize;
                 });
             luau::object::pushVector2(L, size);
         },
         nullptr},
        {"PaddingTop",
         Class::UIPadding,
         [](lua_State* L, Inst& i) { luau::object::pushUDim(L, i.padding.top); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.padding.top, luau::object::checkUDim(L, idx));
         }},
        {"PaddingBottom",
         Class::UIPadding,
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.padding.bottom);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.padding.bottom, luau::object::checkUDim(L, idx));
         }},
        {"PaddingLeft",
         Class::UIPadding,
         [](lua_State* L, Inst& i) { luau::object::pushUDim(L, i.padding.left); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.padding.left, luau::object::checkUDim(L, idx));
         }},
        {"PaddingRight",
         Class::UIPadding,
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.padding.right);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.padding.right, luau::object::checkUDim(L, idx));
         }},
        {"Color",
         Class::UIStroke,
         [](lua_State* L, Inst& i) {
             luau::object::pushColor3(L, i.stroke.color);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.stroke.color, luau::object::checkColor3(L, idx));
         }},
        {"Thickness",
         Class::UIStroke,
         [](lua_State* L, Inst& i) { lua_pushnumber(L, i.stroke.thickness); },
         [](lua_State* L, Inst& i, int idx) {
             float v = checkNumber(L, idx);
             if (!(v >= 0.0f && v <= 1000.0f))
                 luaL_error(L, "Thickness must be between 0 and 1000");
             return assign(i.stroke.thickness, v);
         }},
        {"Transparency",
         Class::UIStroke,
         [](lua_State* L, Inst& i) { lua_pushnumber(L, i.stroke.transparency); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.stroke.transparency, checkNumber(L, idx));
         }},
        {"Enabled",
         Class::UIStroke,
         [](lua_State* L, Inst& i) { lua_pushboolean(L, i.strokeEnabled); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.strokeEnabled, checkBool(L, idx));
         }},
    };

    const ModProp* findModProp(Class cls, std::string_view key) {
        for (const ModProp& p : kModProps)
            if (p.cls == cls && key == p.name)
                return &p;
        return nullptr;
    }

    // 확장자를 ;로 이은 것 또는 "*"
    bool validPattern(std::string_view p) {
        if (p == "*")
            return true;
        if (p.empty())
            return false;
        for (auto part : std::views::split(p, ';')) {
            if (std::ranges::empty(part))
                return false;
            for (char ch : part)
                if (!std::isalnum(static_cast<unsigned char>(ch)) &&
                    ch != '-' && ch != '_' && ch != '.')
                    return false;
        }
        return true;
    }

    std::string fieldString(lua_State* L, int t, const char* field, int n) {
        lua_getfield(L, t, field);
        if (lua_type(L, -1) != LUA_TSTRING)
            luaL_error(L, "Filters[%d].%s must be a string", n, field);
        std::size_t len;
        const char* s = lua_tolstring(L, -1, &len);
        std::string out(s, len);
        lua_pop(L, 1);
        return out;
    }

    std::vector<DialogFilter> checkFilters(lua_State* L, int idx) {
        luaL_checktype(L, idx, LUA_TTABLE);
        int n = lua_objlen(L, idx);
        if (n > kMaxFilters)
            luaL_error(L, "Filters can have at most %d entries", kMaxFilters);
        std::vector<DialogFilter> out;
        for (int k = 1; k <= n; ++k) {
            lua_rawgeti(L, idx, k);
            if (!lua_istable(L, -1))
                luaL_error(L, "Filters[%d] must be a table", k);
            int t = lua_gettop(L);
            DialogFilter f{
                fieldString(L, t, "Name", k),
                fieldString(L, t, "Pattern", k)
            };
            if (!validPattern(f.pattern))
                luaL_error(
                    L,
                    "Filters[%d].Pattern must be extensions joined by ';' "
                    "or \"*\"",
                    k
                );
            out.push_back(std::move(f));
            lua_pop(L, 1);
        }
        return out;
    }

    std::vector<std::string> checkButtons(lua_State* L, int idx) {
        luaL_checktype(L, idx, LUA_TTABLE);
        int n = lua_objlen(L, idx);
        if (n < 1 || n > kMaxButtons)
            luaL_error(L, "Buttons must have 1 to %d entries", kMaxButtons);
        std::vector<std::string> out;
        for (int k = 1; k <= n; ++k) {
            lua_rawgeti(L, idx, k);
            if (lua_type(L, -1) != LUA_TSTRING)
                luaL_error(L, "Buttons[%d] must be a string", k);
            out.push_back(checkString(L, -1));
            lua_pop(L, 1);
        }
        return out;
    }

    void pushStrings(lua_State* L, const std::vector<std::string>& v) {
        lua_createtable(L, static_cast<int>(v.size()), 0);
        for (std::size_t k = 0; k < v.size(); ++k) {
            pushString(L, v[k]);
            lua_rawseti(L, -2, static_cast<int>(k + 1));
        }
    }

    // Event::fire가 ADL로 찾음
    struct PathList {
        std::vector<std::string> paths;
    };

    void pushArg(lua_State* L, const PathList& p) {
        pushStrings(L, p.paths);
    }

    bool isFileProp(std::string_view key) {
        return key == "Mode" || key == "AllowMultiple" ||
               key == "DefaultPath" || key == "Filters";
    }

    bool isMessageProp(std::string_view key) {
        return key == "Message" || key == "Kind" || key == "Buttons" ||
               key == "DefaultButton";
    }

    bool hasDialogProp(Inst& i, std::string_view key) {
        if (!i.dialog)
            return false;
        if (key == "Title")
            return true;
        return i.cls == Class::FileDialog ? isFileProp(key)
                                          : isMessageProp(key);
    }

    void getDialogProp(
        lua_State* L,
        const DialogProps& d,
        std::string_view key
    ) {
        if (key == "Title")
            pushString(L, d.title);
        else if (key == "Mode")
            lua_pushstring(L, kModeNames[static_cast<std::size_t>(d.mode)]);
        else if (key == "AllowMultiple")
            lua_pushboolean(L, d.allowMultiple);
        else if (key == "DefaultPath")
            pushString(L, d.defaultPath);
        else if (key == "Filters") {
            lua_createtable(L, static_cast<int>(d.filters.size()), 0);
            for (std::size_t k = 0; k < d.filters.size(); ++k) {
                lua_createtable(L, 0, 2);
                pushString(L, d.filters[k].name);
                lua_setfield(L, -2, "Name");
                pushString(L, d.filters[k].pattern);
                lua_setfield(L, -2, "Pattern");
                lua_rawseti(L, -2, static_cast<int>(k + 1));
            }
        } else if (key == "Message")
            pushString(L, d.message);
        else if (key == "Kind")
            lua_pushstring(L, kKindNames[static_cast<std::size_t>(d.kind)]);
        else if (key == "Buttons")
            pushStrings(L, d.buttons);
        else
            lua_pushinteger(L, d.defaultButton);
    }

    // 값이 바뀌면 true
    bool setDialogProp(lua_State* L, DialogProps& d, std::string_view key) {
        if (key == "Title")
            return assign(d.title, checkString(L, 3));
        if (key == "Mode")
            return assign(
                d.mode, checkName<FileDialogMode>(
                    L,
                    3,
                    kModeNames,
                    "Mode must be \"Open\", \"Save\" or \"Folder\""
                )
            );
        if (key == "AllowMultiple")
            return assign(d.allowMultiple, checkBool(L, 3));
        if (key == "DefaultPath")
            return assign(d.defaultPath, checkString(L, 3));
        if (key == "Filters")
            return assign(d.filters, checkFilters(L, 3));
        if (key == "Message")
            return assign(d.message, checkString(L, 3));
        if (key == "Kind")
            return assign(
                d.kind, checkName<MessageDialogKind>(
                    L,
                    3,
                    kKindNames,
                    "Kind must be \"Info\", \"Warning\" or \"Error\""
                )
            );
        if (key == "Buttons")
            return assign(d.buttons, checkButtons(L, 3));
        double v = luaL_checknumber(L, 3);
        if (v != std::trunc(v) || !(v >= 1 && v <= kMaxButtons))
            luaL_error(
                L, "DefaultButton must be an integer from 1 to %d", kMaxButtons
            );
        return assign(d.defaultButton, static_cast<int>(v));
    }

    // upvalue 1: 메서드 테이블. Name과 ClassName은 파괴 뒤에도 읽힘
    int instIndex(lua_State* L) {
        Inst& i = checkInst(L, 1);
        std::string_view key = checkKey(L);

        if (key == "Name") {
            pushString(L, i.name);
            return 1;
        }
        if (key == "ClassName") {
            lua_pushstring(L, nameOf(i.cls));
            return 1;
        }
        checkLive(L, 1);

        if (key == "Parent") {
            pushParent(L, i);
            return 1;
        }
        if (luau::Event* e = findEvent(i, key)) {
            e->pushLuau(L, key, luau::SecurityType::eNone);
            return 1;
        }
        if (const NodeProp* p = findNodeProp(i.cls, key)) {
            withNode(i, [&](const ui::Node& n) { p->get(L, n); });
            return 1;
        }
        if (const ModProp* p = findModProp(i.cls, key)) {
            p->get(L, i);
            return 1;
        }
        if (hasDialogProp(i, key)) {
            getDialogProp(L, i.dialog->props, key);
            return 1;
        }

        lua_pushlstring(L, key.data(), key.size());
        lua_rawget(L, lua_upvalueindex(1));
        if (lua_isnil(L, -1))
            badMember(L, i, key);
        return 1;
    }

    int instNewIndex(lua_State* L) {
        Inst& i = checkInst(L, 1);
        std::string_view key = checkKey(L);

        int cur = currentLevel(L);
        constexpr int required = static_cast<int>(luau::SecurityType::eDefault);
        if (cur < required) {
            std::string k(key);
            luaL_error(
                L,
                "Cannot write property '%s'. required level: %d, current "
                "level: %d. ",
                k.c_str(),
                required,
                cur
            );
        }
        checkLive(L, 1);

        if (key == "Name") {
            std::size_t len;
            const char* s = luaL_checklstring(L, 3, &len);
            if (assign(i.name, std::string(s, len)))
                i.changed.fire("Name");
            return 0;
        }
        if (key == "Parent") {
            setParentFromLua(L, i, 3);
            return 0;
        }
        if (const NodeProp* p = findNodeProp(i.cls, key)) {
            if (!p->set)
                luaL_error(L, "property '%s' is read-only", p->name);
            bool changed =
                withNode(i, [&](ui::Node& n) { return p->set(L, n, 3); });
            if (changed)
                i.changed.fire(p->name);
            return 0;
        }
        if (const ModProp* p = findModProp(i.cls, key)) {
            if (!p->set)
                luaL_error(L, "property '%s' is read-only", p->name);
            if (p->set(L, i, 3)) {
                if (i.parent)
                    applyModifiers(*i.parent);
                i.changed.fire(p->name);
            }
            return 0;
        }
        if (hasDialogProp(i, key)) {
            if (setDialogProp(L, i.dialog->props, key))
                i.changed.fire(std::string(key));
            return 0;
        }
        if (key == "ClassName")
            luaL_error(L, "property 'ClassName' is read-only");
        if (findEvent(i, key))
            luaL_error(
                L, "cannot assign to event '%s'", std::string(key).c_str()
            );

        lua_pushlstring(L, key.data(), key.size());
        lua_rawget(L, lua_upvalueindex(1));
        if (!lua_isnil(L, -1))
            luaL_error(
                L, "cannot assign to method '%s'", std::string(key).c_str()
            );
        badMember(L, i, key);
    }

    int instToString(lua_State* L) {
        pushString(L, checkInst(L, 1).name);
        return 1;
    }

    int lDestroy(lua_State* L) {
        destroyInst(checkLive(L, 1));
        return 0;
    }

    Inst& cloneInto(Inst& src, Inst* parent) {
        Context& c = *src.ctx;
        Inst& n = newInst(c, src.cls);
        n.name = src.name;
        n.corner = src.corner;
        n.list = src.list;
        n.padding = src.padding;
        n.stroke = src.stroke;
        n.strokeEnabled = src.strokeEnabled;
        if (src.dialog)
            n.dialog->props = src.dialog->props;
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

    int lClone(lua_State* L) {
        Inst& copy = cloneInto(checkLive(L, 1), nullptr);
        pushInst(L, copy);
        return 1;
    }

    int lGetChildren(lua_State* L) {
        Inst& i = checkLive(L, 1);
        std::vector<Inst*> kids = i.children;
        lua_createtable(L, static_cast<int>(kids.size()), 0);
        int n = 1;
        for (Inst* k : kids) {
            pushInst(L, *k);
            lua_rawseti(L, -2, n++);
        }
        return 1;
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

    int lFindFirstChild(lua_State* L) {
        Inst& i = checkLive(L, 1);
        std::size_t len;
        const char* s = luaL_checklstring(L, 2, &len);
        bool recursive = lua_toboolean(L, 3) != 0;
        if (Inst* found = findChild(i, {s, len}, recursive))
            pushInst(L, *found);
        else
            lua_pushnil(L);
        return 1;
    }

    bool isA(Class cls, std::string_view name) {
        if (name == nameOf(cls) || name == "Instance")
            return true;
        if (name == "GuiBase2d")
            return hasNode(cls);
        if (name == "LayerCollector")
            return cls == Class::ScreenGui;
        if (name == "GuiObject")
            return isGuiObject(cls);
        if (name == "GuiButton")
            return isButton(cls);
        if (name == "GuiLabel")
            return cls == Class::TextLabel || cls == Class::ImageLabel;
        if (name == "UIComponent")
            return isModifier(cls);
        if (name == "UILayout" || name == "UIGridStyleLayout")
            return cls == Class::UIListLayout;
        return false;
    }

    int lIsA(lua_State* L) {
        Inst& i = checkLive(L, 1);
        lua_pushboolean(L, isA(i.cls, luaL_checkstring(L, 2)));
        return 1;
    }

    int lGetFullName(lua_State* L) {
        Inst& i = checkLive(L, 1);
        std::string full = i.name;
        for (Inst* p = i.parent; p; p = p->parent)
            full = p->name + "." + full;
        pushString(L, full);
        return 1;
    }

    int lIsDescendantOf(lua_State* L) {
        Inst& i = checkLive(L, 1);
        if (Inst* other = toInst(L, 2)) {
            bool found = false;
            for (Inst* p = i.parent; p && !found; p = p->parent)
                found = p == other;
            lua_pushboolean(L, found);
            return 1;
        }
        auto* w =
            static_cast<WindowObject*>(luau::toObjectInstance(L, 2, "Window"));
        if (!w)
            luaL_typeerror(L, 2, "Instance or Window");
        lua_pushboolean(L, topOf(&i)->window == w);
        return 1;
    }

    // done이 다른 스레드에서 와도 결과는 메인 스레드의 drain에서 처리
    template <typename F>
    auto deliverer(Inst& i) {
        return [weak = i.ctx->weak_from_this(),
                inst = &i,
                main = i.ctx->main,
                once = std::make_shared<std::atomic_flag>()](F fire) {
            if (once->test_and_set())
                return;
            luau::TaskScheduler::getInstance().post(
                [weak, inst, fire = std::move(fire)] {
                    auto ctx = weak.lock();
                    if (!ctx || ctx->closed)
                        return;
                    inst->dialog->showing = false;
                    inst->pins--;
                    if (!inst->destroyed)
                        fire(*inst->dialog);
                    requestSweep(*ctx);
                },
                main
            );
        };
    }

    void showFile(Inst& i, luau::object::DialogBackend& backend) {
        const DialogProps& d = i.dialog->props;
        luau::object::FileDialogRequest r{
            d.mode, d.title, d.defaultPath, d.allowMultiple, d.filters, i.window
        };
        using Paths = std::optional<std::vector<std::string>>;
        auto deliver = deliverer<std::function<void(Dialog&)>>(i);
        backend.showFile(r, [deliver](Paths paths) {
            deliver([paths = std::move(paths)](Dialog& dl) {
                if (paths)
                    dl.selected.fire(PathList{*paths});
                else
                    dl.canceled.fire();
            });
        });
    }

    void showMessage(Inst& i, luau::object::DialogBackend& backend) {
        const DialogProps& d = i.dialog->props;
        luau::object::MessageDialogRequest r{
            d.title, d.message, d.kind, d.buttons, d.defaultButton - 1, i.window
        };
        auto deliver = deliverer<std::function<void(Dialog&)>>(i);
        backend.showMessage(r, [deliver, labels = d.buttons](int index) {
            deliver([index, labels](Dialog& dl) {
                if (index >= 0 && index < static_cast<int>(labels.size()))
                    dl.result.fire(index + 1, labels[index]);
                else
                    dl.result.fire(0, std::string());
            });
        });
    }

    // 보이는 동안 pin으로 수거 막음. backend는 던지지 않아야 함
    int lShow(lua_State* L) {
        Inst& i = checkLive(L, 1);
        luau::object::DialogBackend* backend = i.ctx->dialogs;
        if (!backend)
            luaL_error(L, "dialogs are not supported in this build");
        if (i.dialog->showing)
            luaL_error(
                L, "%s '%s' is already showing", nameOf(i.cls), i.name.c_str()
            );
        const DialogProps& d = i.dialog->props;
        int buttons = static_cast<int>(d.buttons.size());
        if (i.cls == Class::MessageDialog && d.defaultButton > buttons)
            luaL_error(
                L,
                "DefaultButton %d is out of range (%d buttons)",
                d.defaultButton,
                buttons
            );

        i.dialog->showing = true;
        i.pins++;
        if (i.cls == Class::FileDialog)
            showFile(i, *backend);
        else
            showMessage(i, *backend);
        return 0;
    }

    constexpr luau::funcRegInfo kDialogMethods[] = {
        {"Show", luau::SecurityType::eDefault, lShow},
    };

    constexpr luau::funcRegInfo kMethods[] = {
        {"Destroy", luau::SecurityType::eDefault, lDestroy},
        {"Clone", luau::SecurityType::eDefault, lClone},
        {"GetChildren", luau::SecurityType::eNone, lGetChildren},
        {"FindFirstChild", luau::SecurityType::eNone, lFindFirstChild},
        {"IsA", luau::SecurityType::eNone, lIsA},
        {"GetFullName", luau::SecurityType::eNone, lGetFullName},
        {"IsDescendantOf", luau::SecurityType::eNone, lIsDescendantOf},
    };

    void pushClassMeta(lua_State* L, Class cls) {
        const std::string mtName = std::string("luau.Instance.") + nameOf(cls);
        if (!luaL_newmetatable(L, mtName.c_str()))
            return;

        lua_newtable(L);
        auto add = [L](const luau::funcRegInfo& f) {
            lua_pushinteger(L, static_cast<int>(f.reqLevel));
            lua_pushcfunction(L, f.func, f.name.data());
            lua_pushcclosure(L, &luau::securityWrapper, f.name.data(), 2);
            lua_setfield(L, -2, f.name.data());
        };
        std::ranges::for_each(kMethods, add);
        if (isDialog(cls))
            std::ranges::for_each(kDialogMethods, add);
        lua_setreadonly(L, -1, true);
        lua_pushvalue(L, -1);
        lua_pushcclosure(L, instIndex, "__index", 1);
        lua_setfield(L, -3, "__index");
        lua_pushcclosure(L, instNewIndex, "__newindex", 1);
        lua_setfield(L, -2, "__newindex");

        lua_pushcfunction(L, instToString, "__tostring");
        lua_setfield(L, -2, "__tostring");
        lua_pushstring(L, "Instance");
        lua_setfield(L, -2, "__type");
        lua_pushstring(L, "The metatable is locked");
        lua_setfield(L, -2, "__metatable");
        lua_setreadonly(L, -1, true);
    }

    int lNew(lua_State* L) {
        std::string_view name = luaL_checkstring(L, 1);
        auto found = std::ranges::find_if(kClassNames, [&](const char* n) {
            return name == n;
        });
        if (found == kClassNames.end())
            luaL_error(
                L,
                "Unable to create an Instance of type \"%s\"",
                std::string(name).c_str()
            );

        Class cls = static_cast<Class>(found - kClassNames.begin());
        lua_settop(L, 2);
        Inst& i = newInst(contextFor(L), cls);
        pushInst(L, i);
        if (!lua_isnoneornil(L, 2))
            setParentFromLua(L, i, 2);
        return 1;
    }
}

void luau::object::registerInstanceLibrary(
    lua_State* L,
    DialogBackend* dialogs
) {
    registerValueTypes(L);
    if (dialogs)
        contextFor(L).dialogs = dialogs;

    static constexpr funcRegInfo kLib[] = {
        {"new", SecurityType::eDefault, lNew},
    };
    luau::registerLibrary(L, libRegInfo{"Instance", kLib});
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

    Inst* old = ownerOf(g, p.hovered);
    p.hovered = hit;
    if (old && old->button)
        old->button->leave.fire(x, y);
    if (Inst* now = ownerOf(g, hit); now && now->button)
        now->button->enter.fire(x, y);
}

void luau::object::guiPointerButton(
    WindowObject& window,
    float x,
    float y,
    bool down
) {
    guiPointerMoved(window, x, y);

    GuiPointer& p = window.guiPointer();
    Inst* target = ownerOf(window.gui(), p.hovered);
    ButtonEvents* ev = target ? target->button.get() : nullptr;

    if (down) {
        p.pressed = p.hovered;
        if (ev)
            ev->down.fire(x, y);
        return;
    }

    bool click = !p.pressed.isNull() && p.pressed == p.hovered;
    p.pressed = {};
    if (!ev)
        return;
    ev->up.fire(x, y);
    if (click) {
        ev->click.fire();
        ev->activated.fire();
    }
}

void luau::object::guiPointerLeft(WindowObject& window) {
    GuiPointer& p = window.guiPointer();
    Inst* old = ownerOf(window.gui(), p.hovered);
    p.hovered = {};
    if (old && old->button)
        old->button->leave.fire(p.x, p.y);
}

std::size_t luau::object::instanceCountForTest(lua_State* L) {
    auto it = contexts().find(lua_mainthread(L));
    return it == contexts().end() ? 0 : it->second->insts.size();
}
