export module loopPolicy;

import std;

export namespace app {
    constexpr int kDefaultFpsLimit = 60;
    constexpr std::chrono::nanoseconds kMaxIdle = std::chrono::milliseconds(10);
    constexpr std::chrono::nanoseconds kPausedMaxIdle = std::chrono::seconds(1);

    // 정상 루프가 이번에 깨어났을 시점인지
    bool trackingStepDue(
        std::chrono::nanoseconds untilNextDraw,
        std::chrono::nanoseconds sinceLastTick
    ) {
        return untilNextDraw <= std::chrono::nanoseconds::zero() ||
               sinceLastTick >= kMaxIdle;
    }
}
