export module luau:service.notification;
import notify;
import signal_safe;

import std;

export namespace luau::object {
    class Notification {
       protected:
        notify::Center& center;

       public:
        SafeSignal<int> clicked;
        SafeSignal<int> closed;

        explicit Notification(notify::Center& c)
            : center(c) {}

        Notification(const Notification&) = delete;
        Notification& operator=(const Notification&) = delete;

        // 열려 있던 알림이면 closed
        void close(int id) {
            if (center.close(id))
                closed.fire(id);
        }

        // 백엔드가 알린 사건. 열린 알림마다 한 번만 전달
        void notifyEvent(int id, notify::EventKind kind) {
            if (!center.resolve(id))
                return;

            if (kind == notify::EventKind::Clicked)
                clicked.fire(id);
            else
                closed.fire(id);
        }
    };
}
