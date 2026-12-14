export module luau:object.instance.store;
import :object.instance.guiWindow;
import :object.instance.classes;
import :object.instance.instance;
import ui;

import std;

namespace luau::instance {
    // Instance 소유와 수거. 메인 스레드에서만 접근
    struct Store {
        GuiTree detached;
        std::unordered_map<std::uint64_t, std::unique_ptr<Inst>> insts;
        std::uint64_t nextId = 1;
        bool closed = false;
        bool sweepPosted = false;
        std::vector<GuiWindow*> windows;
        // 수거가 필요해질 때 한 번. 나중에 sweep을 불러야 함
        std::function<void()> scheduleSweep;
        // destroyInst 끝
        std::function<void(Inst&)> onDestroyed;
        // 수거로 지우기 직전
        std::function<void(Inst&)> onRemoved;

        Store() = default;
        Store(const Store&) = delete;
        Store& operator=(const Store&) = delete;
    };

    // 열린 창과 그 아래, 참조가 남은 덩어리는 살림
    void sweep(Store& c);
    // 창 훅을 떼고 노드를 지움. Instance는 Store가 사라질 때까지 남음
    void closeStore(Store& c);
    // 창이 닫히면 그 창의 Instance를 파괴
    void watchWindow(Store& c, GuiWindow* w);
    // w의 Window Instance. 없으면 만듦
    Inst& adoptWindow(Store& c, GuiWindow& w);
}

namespace luau::instance {
    namespace {
        void onWindowClosed(Store& c, GuiWindow* w) {
            std::erase(c.windows, w);
            std::vector<Inst*> roots;
            for (auto& [id, owned] : c.insts)
                if (owned->window == w && !owned->destroyed)
                    roots.push_back(owned.get());
            for (Inst* r : roots)
                destroyInst(*r);
        }
    }

    Inst& newInst(Store& c, Class cls) {
        const ClassInfo& info = classOf(cls);
        auto owned = std::make_unique<Inst>(c, cls);
        Inst& i = *owned;

        if (info.kind) {
            std::scoped_lock lock(c.detached.mutex);
            ui::NodeId n = ui::createNode(c.detached.tree, *info.kind);
            if (info.init)
                info.init(c.detached.tree.node(n));
            bindNode(i, &c.detached, n);
        }

        std::uint64_t id = c.nextId++;
        c.insts.emplace(id, std::move(owned));
        return i;
    }

    void requestSweep(Store& c) {
        if (c.closed || c.sweepPosted)
            return;
        c.sweepPosted = true;
        c.scheduleSweep();
    }

    GuiTree& detachedOf(Store& c) {
        return c.detached;
    }

    void notifyDestroyed(Store& c, Inst& i) {
        if (c.onDestroyed)
            c.onDestroyed(i);
    }

    void sweep(Store& c) {
        c.sweepPosted = false;
        if (c.closed)
            return;

        auto held = [](auto& self, Inst* i) -> bool {
            if (i->refs > 0)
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
            if (c.onRemoved)
                c.onRemoved(i);
        }
        for (std::uint64_t id : dead)
            c.insts.erase(id);
    }

    void closeStore(Store& c) {
        c.closed = true;
        for (GuiWindow* w : c.windows)
            w->removeGuiCloseHook(&c);
        c.windows.clear();

        for (auto& [id, owned] : c.insts) {
            Inst& i = *owned;
            if (i.tree && i.tree != &c.detached) {
                std::scoped_lock lock(i.tree->mutex);
                if (i.tree->tree.valid(i.node))
                    i.tree->tree.destroy(i.node);
            }
            forgetNode(i);
            i.tree = nullptr;
            i.window = nullptr;
        }
    }

    // 훅은 closeStore가 떼므로 Store보다 오래 불리지 않음
    void watchWindow(Store& c, GuiWindow* w) {
        if (std::ranges::contains(c.windows, w))
            return;
        c.windows.push_back(w);
        w->setGuiCloseHook(&c, [&c, w] { onWindowClosed(c, w); });
    }

    Inst& adoptWindow(Store& c, GuiWindow& w) {
        for (auto& [id, owned] : c.insts)
            if (owned->window == &w && (!owned->destroyed || w.guiClosed()))
                return *owned;
        Inst& i = newInst(c, Class::Window);
        i.window = &w;
        // 닫힌 창의 닫기 훅은 다시 불리지 않음
        if (w.guiClosed())
            destroyInst(i);
        else
            watchWindow(c, &w);
        return i;
    }
}
