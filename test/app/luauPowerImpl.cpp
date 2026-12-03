#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import luauPowerImpl;
import luau;

using luau::object::PowerState;

TEST(LuauPowerImpl, StatesMapEverySdlState) {
    EXPECT_EQ(power::stateOf(SDL_POWERSTATE_ON_BATTERY), PowerState::OnBattery);
    EXPECT_EQ(power::stateOf(SDL_POWERSTATE_NO_BATTERY), PowerState::NoBattery);
    EXPECT_EQ(power::stateOf(SDL_POWERSTATE_CHARGING), PowerState::Charging);
    EXPECT_EQ(power::stateOf(SDL_POWERSTATE_CHARGED), PowerState::Charged);
    EXPECT_EQ(power::stateOf(SDL_POWERSTATE_UNKNOWN), PowerState::Unknown);
    EXPECT_EQ(power::stateOf(SDL_POWERSTATE_ERROR), PowerState::Unknown);
}

TEST(LuauPowerImpl, MakeInfoKeepsUnknownAsMinusOne) {
    auto i = power::makeInfo(SDL_POWERSTATE_CHARGING, -1, 42);
    EXPECT_EQ(i.state, PowerState::Charging);
    EXPECT_EQ(i.percent, 42);
    EXPECT_EQ(i.secondsLeft, -1);

    auto none = power::makeInfo(SDL_POWERSTATE_NO_BATTERY, -5, -7);
    EXPECT_EQ(none.percent, -1);
    EXPECT_EQ(none.secondsLeft, -1);

    EXPECT_EQ(power::makeInfo(SDL_POWERSTATE_CHARGED, 0, 130).percent, 100);
}

TEST(LuauPowerImpl, RealInfoIsConsistent) {
    LuauPowerImpl impl;
    auto i = impl.info();
    int state = static_cast<int>(i.state);
    EXPECT_GE(state, static_cast<int>(PowerState::OnBattery));
    EXPECT_LE(state, static_cast<int>(PowerState::Unknown));
    EXPECT_GE(i.percent, -1);
    EXPECT_LE(i.percent, 100);
    EXPECT_GE(i.secondsLeft, -1);
}

TEST(LuauPowerImpl, PostCarriesSignal) {
    if (!SDL_InitSubSystem(SDL_INIT_EVENTS))
        GTEST_SKIP() << SDL_GetError();

    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    power::post(power::kSuspend);
    power::post(power::kResume);

    std::vector<int> codes;
    SDL_Event e{};
    while (SDL_PollEvent(&e))
        if (e.type == power::eventType())
            codes.push_back(e.user.code);
    EXPECT_EQ(codes, (std::vector<int>{power::kSuspend, power::kResume}));
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
}
