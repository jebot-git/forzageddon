#include "driving.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace fz {
namespace {
struct Tires {
    float grip;       // Combined tire acceleration budget, m/s².
    float response;   // Lateral slip correction rate, s⁻¹.
    float resistance; // Rolling resistance, m/s².
};

Tires tiresFor(Surface surface) {
    switch (surface) {
    case Surface::Gravel: return {8.4f, 4.2f, 0.73f};
    case Surface::Grass: return {6.1f, 2.8f, 1.65f};
    default: return {12.8f, 7.1f, 0.27f};
    }
}

float approach(float value, float target, float maxChange) {
    return value + std::clamp(target - value, -maxChange, maxChange);
}

float smooth(float value, float target, float response, float dt) {
    return target + (value - target) * std::exp(-response * dt);
}
}

void drive(Car& car, const Controls& controls, Surface surface, float groundHeight, float dt) {
    if (dt <= 0.f) return;
    const Tires tires = tiresFor(surface);
    const float throttle = std::clamp(controls.throttle, 0.f, 1.f);
    const float brake = std::clamp(controls.brake, 0.f, 1.f);
    const float steer = std::clamp(controls.steer, -1.f, 1.f);
    const float fx = std::sin(car.yaw), fz = std::cos(car.yaw);
    const float longitudinal = car.vx * fx + car.vz * fz;
    const float lateral = car.vx * fz - car.vz * fx;
    const float speed = std::hypot(longitudinal, lateral);
    const float angleLimit = 0.58f / (1.f + 0.045f * speed);
    car.steeringAngle = approach(car.steeringAngle, angleLimit * steer, 2.5f * dt);

    const bool hold = controls.handbrake && speed < 2.5f;
    const float boost = controls.boost ? 1.52f : 1.f;
    float demand = throttle * 11.f * boost / (1.f + 0.025f * std::max(longitudinal, 0.f));
    if (brake > 0.f) {
        // S acts as a service brake down to walking speed, then engages reverse.
        const float brakeForce = longitudinal > 0.25f ? 16.f : 5.2f / (1.f + 0.14f * std::abs(longitudinal));
        demand -= brake * brakeForce;
    }
    float driveAccel = hold ? 0.f : std::clamp(demand, -tires.grip, tires.grip);
    if (longitudinal < -9.f && driveAccel < 0.f) driveAccel = 0.f;

    // Reserve lateral force as the driven tires approach their traction limit.
    const float usage = driveAccel / tires.grip;
    const float axleGrip = 0.5f * tires.grip * std::sqrt(1.f - 0.76f * usage * usage);
    constexpr float frontArm = 1.22f, rearArm = 1.40f;
    const float frontSlip = lateral + car.yawRate * frontArm - longitudinal * std::tan(car.steeringAngle);
    const float rearSlip = lateral - car.yawRate * rearArm;
    const float frontForce = std::clamp(-tires.response * frontSlip, -axleGrip, axleGrip);
    const float rearGrip = axleGrip * (controls.handbrake ? 0.23f : 1.f);
    const float rearForce = std::clamp(-tires.response * rearSlip, -rearGrip, rearGrip);
    const float sideAccel = frontForce + rearForce;
    const float yawAccel = (frontArm * frontForce - rearArm * rearForce) / 2.05f;
    car.yawRate = (car.yawRate + yawAccel * dt) / (1.f + dt * 0.85f);
    car.yaw = std::remainder(car.yaw + car.yawRate * dt, 2.f * std::numbers::pi_v<float>);

    const float resistance = tires.resistance + 0.0040f * speed * speed + (controls.handbrake ? 6.5f : 0.f);
    // Estimate the grade along the path from two consecutive terrain samples.
    float gravityAlongPath = 0.f;
    if (car.lastTravel > 0.005f && speed > 0.5f) {
        const float rise = groundHeight - car.previousHeight;
        gravityAlongPath = -9.81f * rise / std::hypot(rise, car.lastTravel);
    }
    const float gradeDelta = gravityAlongPath * dt / std::max(speed, 0.5f);
    const float nextLong = approach(longitudinal * (1.f + gradeDelta) + driveAccel * dt, 0.f, resistance * dt);
    const float nextSide = lateral * (1.f + gradeDelta) + sideAccel * dt;
    // Resolve against the basis at the start of the tick to preserve drift momentum.
    car.vx = fx * nextLong + fz * nextSide;
    car.vz = fz * nextLong - fx * nextSide;
    car.x += car.vx * dt;
    car.z += car.vz * dt;
    car.previousHeight = groundHeight;
    car.lastTravel = std::hypot(nextLong, nextSide) * dt;

    const float spin = hold ? throttle : std::clamp((demand - driveAccel) / 6.f, 0.f, 1.f);
    car.wheelspin = smooth(car.wheelspin, spin, 8.f, dt);
    // A damped chassis settles into dips, with a small bump-stop travel on climbs.
    car.verticalSpeed += (85.f * (groundHeight - car.y) - 13.f * car.verticalSpeed) * dt;
    car.y += car.verticalSpeed * dt;
    if (car.y < groundHeight - 0.12f) {
        car.y = groundHeight - 0.12f;
        car.verticalSpeed = std::max(0.f, car.verticalSpeed);
    }
    const float slope = std::atan2(car.verticalSpeed, std::max(3.f, std::abs(longitudinal)));
    const float gradePitch = longitudinal < 0.f ? -slope : slope;
    car.pitch = smooth(car.pitch, std::clamp(gradePitch + 0.005f * driveAccel, -0.35f, 0.35f), 5.f, dt);
    car.roll = smooth(car.roll, -0.011f * sideAccel, 7.f, dt);
}
} // namespace fz
