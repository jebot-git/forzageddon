#pragma once

#include "mayhem.hpp"
#include "online_types.hpp"
#include "world.hpp"
#include "nitro.hpp"
#include <deque>
#include <optional>

namespace fz {
// The disk format uses fixed-width little-endian numeric fields on Linux and Quest.
// It contains visual state only; no physics objects, pointers or live input.
struct ReplayPose {
    float time{}, x{}, y{}, z{}, yaw{}, pitch{}, roll{}, vx{}, vz{}, steer{}, rpm{};
    float hour{}, flash{}, shotX{}, shotY{}, shotZ{}, shotYaw{}, shotLeft{};
    std::array<float,4> wheel{}, travel{}, sky{};
    std::int32_t model{}, paint{}, kit{}, setup{}, gear{}, damage{}, weather{}, boost{}, cut{};
    std::array<std::uint8_t,12> tune{};
    std::array<char,12> plate{};
};
struct ReplayActor {
    std::uint32_t id{};
    std::int32_t kind{}, variant{}, damage{}, detail{}, outfit{};
    float x{}, z{}, yaw{}, width{}, length{}, height{}, stride{}, bend{}, bendYaw{};
};
struct ReplayDriver {
    std::uint32_t id{};
    std::int32_t model{}, paint{}, kit{}, setup{};
    float x{}, y{}, z{}, yaw{}, pitch{}, roll{};
    std::array<char,12> plate{};
};
struct ReplayBlast { float x{}, y{}, z{}, age{}, radius{}; std::uint32_t player{}; };
struct ReplayFrame {
    ReplayPose pose;
    std::vector<ReplayActor> actors;
    std::vector<ReplayDriver> drivers;
    std::vector<ReplayBlast> explosions;
};
struct ReplayTape {
    std::string name;
    std::deque<ReplayFrame> frames;
};
struct ReplayLive {
    Car car;
    Mayhem mayhem;
    std::vector<OnlineDriver> drivers;
    Environment environment;
    Nitro nitro;
    ModelKind body;
    unsigned paint;
    int kit;
    float worldTime,flash;
};
struct ReplayState {
    ReplayTape capture, playback, completed;
    std::optional<ReplayLive> live;
    float cursor{}, clock{}, nextSample{}, shotLeft{};
    Gate anchor{};
    float anchorY{};
    bool paused{}, cut{true};
};
}
