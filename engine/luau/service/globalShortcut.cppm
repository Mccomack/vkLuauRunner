export module luau:service.globalShortcut;
import signal_safe;

import std;

export namespace luau::object {
    class GlobalShortcutBackend {
       public:
        virtual ~GlobalShortcutBackend() = default;

        virtual bool supported() const = 0;

        // 형식 오류, 개수 초과는 예외. 이미 등록됐거나 OS가 거부하면 false
        virtual bool add(std::string_view accelerator) = 0;
        // 형식 오류는 예외
        virtual bool remove(std::string_view accelerator) = 0;
        virtual bool contains(std::string_view accelerator) const = 0;
        virtual void clear() = 0;
    };

    class GlobalShortcut {
       protected:
        GlobalShortcutBackend& shortcuts;

       public:
        SafeSignal<std::string_view> triggered;

        explicit GlobalShortcut(GlobalShortcutBackend& backend)
            : shortcuts(backend) {}

        GlobalShortcut(const GlobalShortcut&) = delete;
        GlobalShortcut& operator=(const GlobalShortcut&) = delete;

        void notifyTriggered(std::string_view accelerator) {
            triggered.fire(accelerator);
        }
    };
}
