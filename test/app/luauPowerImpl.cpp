#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import luauPowerImpl;

TEST(LuauPowerImpl, StateNamesMapEverySdlState) {
    EXPECT_EQ(power::stateName(SDL_POWERSTATE_ON_BATTERY), "OnBattery");
    EXPECT_EQ(power::stateName(SDL_POWERSTATE_NO_BATTERY), "NoBattery");
    EXPECT_EQ(power::stateName(SDL_POWERSTATE_CHARGING), "Charging");
    EXPECT_EQ(power::stateName(SDL_POWERSTATE_CHARGED), "Charged");
    EXPECT_EQ(power::stateName(SDL_POWERSTATE_UNKNOWN), "Unknown");
    EXPECT_EQ(power::stateName(SDL_POWERSTATE_ERROR), "Unknown");
}

TEST(LuauPowerImpl, MakeInfoKeepsUnknownAsMinusOne) {
    auto i = power::makeInfo(SDL_POWERSTATE_CHARGING, -1, 42);
    EXPECT_EQ(i.state, "Charging");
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
    static const std::set<std::string> kStates{
        "OnBattery", "NoBattery", "Charging", "Charged", "Unknown"
    };
    EXPECT_TRUE(kStates.contains(i.state)) << i.state;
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
