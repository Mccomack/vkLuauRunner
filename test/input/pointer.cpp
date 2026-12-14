#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import input;
import pointerRouter;

namespace {
    SDL_Event finger(
        SDL_EventType t,
        SDL_FingerID id,
        float x,
        float y,
        float pressure = 1.0f,
        SDL_WindowID w = 1,
        SDL_TouchID device = 77
    ) {
        SDL_Event e{};
        e.type = t;
        e.tfinger.touchID = device;
        e.tfinger.fingerID = id;
        e.tfinger.x = x;
        e.tfinger.y = y;
        e.tfinger.pressure = pressure;
        e.tfinger.windowID = w;
        return e;
    }

    SDL_Event penTouch(bool down, float x, float y, bool eraser = false, SDL_WindowID w = 1) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_PEN_DOWN : SDL_EVENT_PEN_UP;
        e.ptouch.windowID = w;
        e.ptouch.which = 5;
        e.ptouch.x = x;
        e.ptouch.y = y;
        e.ptouch.down = down;
        e.ptouch.eraser = eraser;
        return e;
    }

    SDL_Event penMotion(float x, float y, SDL_WindowID w = 1) {
        SDL_Event e{};
        e.type = SDL_EVENT_PEN_MOTION;
        e.pmotion.windowID = w;
        e.pmotion.which = 5;
        e.pmotion.x = x;
        e.pmotion.y = y;
        return e;
    }

    SDL_Event penAxis(SDL_PenAxis axis, float v, SDL_WindowID w = 1) {
        SDL_Event e{};
        e.type = SDL_EVENT_PEN_AXIS;
        e.paxis.windowID = w;
        e.paxis.which = 5;
        e.paxis.axis = axis;
        e.paxis.value = v;
        return e;
    }

    struct Sink {
        std::vector<std::string> log;
        void notifyTouchDown(double id, float x, float y, float p) {
            log.push_back(std::format("down {} {} {} {}", id, x, y, p));
        }
        void notifyTouchMoved(double id, float x, float y, float dx, float dy, float p) {
            log.push_back(std::format("move {} {} {} {} {} {}", id, x, y, dx, dy, p));
        }
        void notifyTouchUp(double id, float x, float y) {
            log.push_back(std::format("up {} {} {}", id, x, y));
        }
        void notifyPenDown(float x, float y, float p, bool eraser) {
            log.push_back(std::format("pdown {} {} {} {}", x, y, p, eraser));
        }
        void notifyPenMoved(float x, float y, float p, float tx, float ty) {
            log.push_back(std::format("pmove {} {} {} {} {}", x, y, p, tx, ty));
        }
        void notifyPenUp(float x, float y) {
            log.push_back(std::format("pup {} {}", x, y));
        }
    };
}

TEST(TouchState, FingersAreTrackedPerWindowInPressOrder) {
    input::handler h;
    h.process(finger(SDL_EVENT_FINGER_DOWN, 2, 0.5f, 0.25f, 0.8f, 1));
    h.process(finger(SDL_EVENT_FINGER_DOWN, 1, 0.1f, 0.2f, 0.4f, 1));
    h.process(finger(SDL_EVENT_FINGER_DOWN, 3, 0.9f, 0.9f, 1.0f, 2));

    auto t = h.touches(1);
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].finger, 2u);
    EXPECT_FLOAT_EQ(t[0].x, 0.5f);
    EXPECT_FLOAT_EQ(t[0].y, 0.25f);
    EXPECT_FLOAT_EQ(t[0].pressure, 0.8f);
    EXPECT_EQ(t[1].finger, 1u);
    EXPECT_EQ(h.touches(2).size(), 1u);
    EXPECT_TRUE(h.touches(3).empty());
}

TEST(TouchState, MotionUpdatesAndUpRemoves) {
    input::handler h;
    h.process(finger(SDL_EVENT_FINGER_DOWN, 1, 0.1f, 0.1f));
    h.process(finger(SDL_EVENT_FINGER_MOTION, 1, 0.3f, 0.4f, 0.5f));

    auto t = h.touches(1);
    ASSERT_EQ(t.size(), 1u);
    EXPECT_FLOAT_EQ(t[0].x, 0.3f);
    EXPECT_FLOAT_EQ(t[0].pressure, 0.5f);

    h.process(finger(SDL_EVENT_FINGER_UP, 1, 0.3f, 0.4f, 0));
    EXPECT_TRUE(h.touches(1).empty());
}

TEST(TouchState, CancelRemovesTheFinger) {
    input::handler h;
    h.process(finger(SDL_EVENT_FINGER_DOWN, 1, 0.1f, 0.1f));
    h.process(finger(SDL_EVENT_FINGER_CANCELED, 1, 0, 0, 0));
    EXPECT_TRUE(h.touches(1).empty());
}

TEST(TouchState, SameFingerIdOnDifferentDevicesIsDistinct) {
    input::handler h;
    h.process(finger(SDL_EVENT_FINGER_DOWN, 1, 0.1f, 0.1f, 1, 1, 10));
    h.process(finger(SDL_EVENT_FINGER_DOWN, 1, 0.2f, 0.2f, 1, 1, 11));
    EXPECT_EQ(h.touches(1).size(), 2u);

    h.process(finger(SDL_EVENT_FINGER_UP, 1, 0, 0, 0, 1, 10));
    auto t = h.touches(1);
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].device, 11u);
}

TEST(TouchState, WindowlessAndSynthesizedTouchesAreIgnored) {
    input::handler h;
    h.process(finger(SDL_EVENT_FINGER_DOWN, 1, 0.1f, 0.1f, 1, 0));
    h.process(finger(SDL_EVENT_FINGER_DOWN, 2, 0.1f, 0.1f, 1, 1, SDL_PEN_TOUCHID));
    h.process(finger(SDL_EVENT_FINGER_DOWN, 3, 0.1f, 0.1f, 1, 1, SDL_MOUSE_TOUCHID));
    EXPECT_TRUE(h.touches(0).empty());
    EXPECT_TRUE(h.touches(1).empty());
}

TEST(TouchState, ForgetWindowDropsItsFingersOnly) {
    input::handler h;
    h.process(finger(SDL_EVENT_FINGER_DOWN, 1, 0.1f, 0.1f, 1, 1));
    h.process(finger(SDL_EVENT_FINGER_DOWN, 2, 0.1f, 0.1f, 1, 2));
    h.forgetWindow(1);
    EXPECT_TRUE(h.touches(1).empty());
    EXPECT_EQ(h.touches(2).size(), 1u);
}

TEST(TouchState, FingerFollowsWindowChangeWithoutDuplicating) {
    input::handler h;
    h.process(finger(SDL_EVENT_FINGER_DOWN, 1, 0.1f, 0.1f, 1, 1));
    h.process(finger(SDL_EVENT_FINGER_DOWN, 2, 0.2f, 0.2f, 1, 1));
    h.process(finger(SDL_EVENT_FINGER_MOTION, 1, 0.3f, 0.3f, 1, 2));

    EXPECT_EQ(h.touches(1).size(), 1u);
    ASSERT_EQ(h.touches(2).size(), 1u);
    EXPECT_FLOAT_EQ(h.touches(2)[0].x, 0.3f);

    h.process(finger(SDL_EVENT_FINGER_UP, 2, 0, 0, 0, 2));
    h.process(finger(SDL_EVENT_FINGER_UP, 1, 0, 0, 0, 3));
    EXPECT_TRUE(h.touches(1).empty());
    EXPECT_TRUE(h.touches(2).empty());
    EXPECT_TRUE(h.touches(3).empty());
}

TEST(TouchState, UpForUnknownFingerIsHarmless) {
    input::handler h;
    h.process(finger(SDL_EVENT_FINGER_UP, 9, 0, 0, 0));
    EXPECT_TRUE(h.touches(1).empty());
}

TEST(PenState, AxesAndContactAreTracked) {
    input::handler h;
    EXPECT_FALSE(h.pen(5).down);

    h.process(penAxis(SDL_PEN_AXIS_PRESSURE, 0.6f));
    h.process(penAxis(SDL_PEN_AXIS_XTILT, 30));
    h.process(penAxis(SDL_PEN_AXIS_YTILT, -15));
    h.process(penAxis(SDL_PEN_AXIS_ROTATION, 90));
    h.process(penTouch(true, 10, 20));

    input::penState p = h.pen(5);
    EXPECT_TRUE(p.down);
    EXPECT_FLOAT_EQ(p.pressure, 0.6f);
    EXPECT_FLOAT_EQ(p.tiltX, 30);
    EXPECT_FLOAT_EQ(p.tiltY, -15);
    EXPECT_FLOAT_EQ(p.x, 10);
    EXPECT_EQ(p.window, 1u);

    h.process(penTouch(false, 11, 21));
    EXPECT_FALSE(h.pen(5).down);
}

TEST(PenState, ProximityOutAndForgetWindowClearThePen) {
    input::handler h;
    h.process(penAxis(SDL_PEN_AXIS_PRESSURE, 0.6f));
    SDL_Event out{};
    out.type = SDL_EVENT_PEN_PROXIMITY_OUT;
    out.pproximity.which = 5;
    h.process(out);
    EXPECT_FLOAT_EQ(h.pen(5).pressure, 0);

    h.process(penTouch(true, 1, 1, false, 3));
    h.forgetWindow(3);
    EXPECT_FALSE(h.pen(5).down);
}

TEST(PointerRoute, TouchCoordinatesScaleToLogicalSize) {
    input::handler h;
    Sink s;
    SDL_Event d = finger(SDL_EVENT_FINGER_DOWN, 4, 0.5f, 0.25f, 0.75f);
    h.process(d);
    pointer::route(d, {800, 600}, h, s);

    SDL_Event m = finger(SDL_EVENT_FINGER_MOTION, 4, 0.25f, 0.5f, 0.5f);
    m.tfinger.dx = -0.25f;
    m.tfinger.dy = 0.25f;
    h.process(m);
    pointer::route(m, {800, 600}, h, s);

    SDL_Event u = finger(SDL_EVENT_FINGER_UP, 4, 0.25f, 0.5f, 0);
    h.process(u);
    pointer::route(u, {800, 600}, h, s);

    SDL_Event c = finger(SDL_EVENT_FINGER_CANCELED, 6, 1, 1, 0);
    pointer::route(c, {800, 600}, h, s);

    ASSERT_EQ(s.log.size(), 4u);
    EXPECT_EQ(s.log[0], "down 4 400 150 0.75");
    EXPECT_EQ(s.log[1], "move 4 200 300 -200 150 0.5");
    EXPECT_EQ(s.log[2], "up 4 200 300");
    EXPECT_EQ(s.log[3], "up 6 800 600");
}

TEST(PointerRoute, SynthesizedTouchesAreNotRouted) {
    input::handler h;
    Sink s;
    pointer::route(finger(SDL_EVENT_FINGER_DOWN, 1, 0, 0, 1, 1, SDL_PEN_TOUCHID), {10, 10}, h, s);
    pointer::route(finger(SDL_EVENT_FINGER_DOWN, 1, 0, 0, 1, 0), {10, 10}, h, s);
    EXPECT_TRUE(s.log.empty());
}

TEST(PointerRoute, PenEventsCarryTrackedPressureAndTilt) {
    input::handler h;
    Sink s;
    auto feed = [&](const SDL_Event& e) {
        h.process(e);
        pointer::route(e, {800, 600}, h, s);
    };

    feed(penAxis(SDL_PEN_AXIS_PRESSURE, 0.5f));
    feed(penTouch(true, 10, 20, true));
    feed(penAxis(SDL_PEN_AXIS_XTILT, 45));
    feed(penMotion(12, 22));
    feed(penTouch(false, 13, 23));

    ASSERT_EQ(s.log.size(), 3u);
    EXPECT_EQ(s.log[0], "pdown 10 20 0.5 true");
    EXPECT_EQ(s.log[1], "pmove 12 22 0.5 45 0");
    EXPECT_EQ(s.log[2], "pup 13 23");
}

TEST(PointerRoute, WindowOfReadsTheRightUnionMember) {
    EXPECT_EQ(pointer::windowOf(finger(SDL_EVENT_FINGER_MOTION, 1, 0, 0, 1, 7)), 7u);
    EXPECT_EQ(pointer::windowOf(penTouch(true, 0, 0, false, 8)), 8u);
    EXPECT_EQ(pointer::windowOf(penMotion(0, 0, 9)), 9u);
    EXPECT_EQ(pointer::windowOf(penAxis(SDL_PEN_AXIS_PRESSURE, 1, 9)), 0u);
}
