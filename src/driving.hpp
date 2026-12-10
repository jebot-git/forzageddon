#pragma once

#include "damage.hpp"
#include <array>

namespace fz {
enum class Surface { Asphalt, Gravel, Grass };
enum class RallySetup { Tarmac, Gravel, Raid };
float vehicleMass(RallySetup); // Kilograms.

struct WheelContact {
    float normalLoad{}, compression{}, slip{}; // Newtons, metres, and normalised combined slip.
    bool grounded{};
    float angle{}; // Rotation about this wheel’s axle, radians.
    float rimSpeed{}, previousHeight{}; // Circumferential wheel speed in m/s.
};

struct Car {
    // Metres, metres per second and radians. Forward is +Z at zero yaw.
    float x{}, z{}, yaw{}, vx{}, vz{}, y{}, pitch{}, roll{};
    float wheelspin{}, yawRate{}, steeringAngle{}, verticalSpeed{};
    RallySetup setup{RallySetup::Tarmac};
    Damage damage{};
    std::array<WheelContact, 4> wheels{}; // Front left, front right, rear left, rear right.
    std::array<float,4> wheelAngles() const {
        return {wheels[0].angle, wheels[1].angle, wheels[2].angle, wheels[3].angle};
    }
    bool airborne{}, initialized{};
    int gear{1}; // Forward ratios 1..6; the brake pedal engages reverse at walking speed.
    float rpm{1000.f}, landingSpeed{}, pitchRate{}, rollRate{}, shiftTime{};
    float previousHeight{}, lastTravel{}; // Used by the uniform-height compatibility overload.
};

struct Controls {
    float throttle{}, brake{}, steer{}; // Pedals 0..1, steer -1..1, +1 turns right.
    bool handbrake{}, boost{};
};

using HeightSampler = float (*)(float x, float z);
using SurfaceSampler = Surface (*)(float x, float z);
void drive(Car&, const Controls&, HeightSampler, SurfaceSampler, float dt);
void drive(Car&, const Controls&, Surface uniformSurface, float centreHeight, float dt);
} // namespace fz
