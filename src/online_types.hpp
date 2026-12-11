#pragma once
#include <cstdint>
#include <vector>
#include "driver_identity.hpp"

namespace fz {
inline constexpr std::array<int,4> cardiffRaceGates{10,9,8,7};
enum class OnlineRacePhase { None,Lobby,Countdown,Running,Results };
struct OnlineRaceDriver {
    std::uint32_t id{};
    DriverIdentity identity;
    int checkpoint{},score{},finishMs{};
    bool finished{},dnf{};
    unsigned claimedMask{};
    int playerTakedowns{};
};
struct OnlineRaceState {
    std::uint32_t serial{},self{},host{};
    int course{-1},countdownMs{},elapsedMs{};
    unsigned wreckMask{};
    OnlineRacePhase phase{OnlineRacePhase::None};
    std::vector<OnlineRaceDriver> drivers;
    std::string notice;
};
struct OnlinePose {
    float x{},y{},z{},yaw{},pitch{},roll{};
    int body{},paint{},setup{},kit{};
};
struct OnlineDriver {
    std::uint32_t id{};
    OnlinePose pose;
    DriverIdentity identity;
    float vx{},vz{},ageSeconds{};
    bool motionKnown{};
};
}
