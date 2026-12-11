#pragma once
#include <cstdint>

namespace fz {
struct OnlinePose {
    float x{},y{},z{},yaw{},pitch{},roll{};
    int body{},paint{},setup{},kit{};
};
struct OnlineDriver {
    std::uint32_t id{};
    OnlinePose pose;
};
}
