module;
#include "trackingTimer.h"

export module cocoaTrackingTimer;
import app;
import logger;

import std;

export class CocoaTrackingTimer : public app::TrackingTimer {
    std::function<void()> tick;
    VkTrackingTimer handle = nullptr;

    // 예외의 CF 프레임 통과 금지
    static void onTick(void* context) {
        try {
            static_cast<CocoaTrackingTimer*>(context)->tick();
        } catch (const std::exception& e) {
            Logger::Log(e.what(), "Error");
        } catch (...) {
            Logger::Log("unknown exception in tracking timer", "Error");
        }
    }

   public:
    CocoaTrackingTimer() = default;
    ~CocoaTrackingTimer() override { vkTrackingTimerStop(handle); }

    CocoaTrackingTimer(const CocoaTrackingTimer&) = delete;
    CocoaTrackingTimer& operator=(const CocoaTrackingTimer&) = delete;

    void start(
        std::chrono::nanoseconds interval,
        std::function<void()> fn
    ) override {
        vkTrackingTimerStop(handle);
        tick = std::move(fn);
        handle = vkTrackingTimerStart(
            std::chrono::duration<double>(interval).count(), &onTick, this
        );
        if (!handle)
            Logger::Log("cannot start tracking timer", "Warn");
    }
};
