export module luauGlobalShortcutImpl;
import luau;
import globalshortcut;

import std;

export class LuauGlobalShortcutImpl
    : public luau::object::GlobalShortcutBackend {
   private:
    globalshortcut::Backend& backend;
    globalshortcut::Registry registry;

   public:
    // backend는 이 객체보다 오래 살아야 함
    LuauGlobalShortcutImpl(globalshortcut::Backend& backend, bool primaryIsMeta)
        : backend(backend),
          registry(backend, primaryIsMeta) {}

    bool supported() const override { return backend.supported(); }

    bool add(std::string_view accelerator) override {
        return registry.add(accelerator);
    }
    bool remove(std::string_view accelerator) override {
        return registry.remove(accelerator);
    }
    bool contains(std::string_view accelerator) const override {
        return registry.contains(accelerator);
    }
    void clear() override { registry.clear(); }

    std::optional<std::string> acceleratorFor(int id) const {
        return registry.textFor(id);
    }
};
