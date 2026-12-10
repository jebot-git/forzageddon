#pragma once

namespace fz {

enum class Surface { Asphalt, Gravel, Grass };

struct Car {
    // Metres, metres per second and radians. Forward is +Z at zero yaw.
    float x{}, z{}, yaw{}, vx{}, vz{}, y{}, pitch{}, roll{};
    float wheelspin{}; // Normalised driven-wheel slip for smoke and burnout events.
    float yawRate{}, steeringAngle{}, verticalSpeed{};
    float previousHeight{}, lastTravel{}; // Terrain change across the previous step.
};

struct Controls {
    float throttle{}, brake{}, steer{}; // Pedals 0..1, steer -1..1, +1 turns right.
    bool handbrake{}, boost{};
};

// Advance one fixed simulation tick. The mesh origin lies at tire contact height.
void drive(Car& car, const Controls& controls, Surface surface, float groundHeight, float dt);

} // namespace fz
