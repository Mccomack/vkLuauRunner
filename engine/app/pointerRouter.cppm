module;
#include <SDL3/SDL.h>

export module pointerRouter;
import input;

import std;

export namespace pointer {
    // 터치, 펜 이벤트가 아니면 0
    SDL_WindowID windowOf(const SDL_Event& e) {
        switch (e.type) {
            case SDL_EVENT_FINGER_DOWN:
            case SDL_EVENT_FINGER_MOTION:
            case SDL_EVENT_FINGER_UP:
            case SDL_EVENT_FINGER_CANCELED:
                return e.tfinger.windowID;
            case SDL_EVENT_PEN_DOWN:
            case SDL_EVENT_PEN_UP:
                return e.ptouch.windowID;
            case SDL_EVENT_PEN_MOTION:
                return e.pmotion.windowID;
            default:
                return 0;
        }
    }

    // handler.process(e) 뒤에만: 펜 압력, 기울기를 handler 상태에서 읽음
    template <typename Sink>
    void route(
        const SDL_Event& e,
        std::pair<int, int> size,
        const input::handler& handler,
        Sink& sink
    ) {
        const float w = static_cast<float>(size.first);
        const float h = static_cast<float>(size.second);

        switch (e.type) {
            case SDL_EVENT_FINGER_DOWN:
            case SDL_EVENT_FINGER_MOTION:
            case SDL_EVENT_FINGER_UP:
            case SDL_EVENT_FINGER_CANCELED: {
                const SDL_TouchFingerEvent& f = e.tfinger;
                if (!input::isWindowTouch(f))
                    return;
                double id = static_cast<double>(f.fingerID);
                if (e.type == SDL_EVENT_FINGER_DOWN)
                    sink.notifyTouchDown(id, f.x * w, f.y * h, f.pressure);
                else if (e.type == SDL_EVENT_FINGER_MOTION)
                    sink.notifyTouchMoved(
                        id, f.x * w, f.y * h, f.dx * w, f.dy * h, f.pressure
                    );
                else
                    sink.notifyTouchUp(id, f.x * w, f.y * h);
                return;
            }
            case SDL_EVENT_PEN_DOWN:
            case SDL_EVENT_PEN_UP: {
                const SDL_PenTouchEvent& p = e.ptouch;
                if (p.down)
                    sink.notifyPenDown(
                        p.x, p.y, handler.pen(p.which).pressure, p.eraser
                    );
                else
                    sink.notifyPenUp(p.x, p.y);
                return;
            }
            case SDL_EVENT_PEN_MOTION: {
                const SDL_PenMotionEvent& m = e.pmotion;
                input::penState s = handler.pen(m.which);
                sink.notifyPenMoved(m.x, m.y, s.pressure, s.tiltX, s.tiltY);
                return;
            }
            default:
                return;
        }
    }
}
