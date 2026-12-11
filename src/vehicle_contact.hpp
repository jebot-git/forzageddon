#pragma once
#include "world.hpp"
#include <span>

namespace fz {
std::span<const RoadPoint> playerOutline(int modelIndex);
float playerRoofHeight(int modelIndex);
using TrafficContour=std::array<RoadPoint,96>;
std::span<const RoadPoint> trafficContactOutline(int variant,const Damage&,TrafficContour&);

struct MovingOutline {
    std::span<const RoadPoint> points; // Local X/Z convex polygon, counterclockwise.
    RoadPoint start,finish;
    float cosYaw,sinYaw;
};
struct VehicleContact {
    float fraction{2.f},nx{},nz{},penetration{};
    RoadPoint point{}; // World-space contact on the opposing support features.
};
VehicleContact sweepVehicles(const MovingOutline&,const MovingOutline&);
}
