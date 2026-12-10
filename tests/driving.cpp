#include "driving.hpp"

#include <cmath>
#include <iostream>

namespace {
using namespace fz;
constexpr float tick = 1.f / 120.f;

void run(Car& car, Controls controls, int ticks, Surface surface = Surface::Asphalt, float grade = 0.f) {
    for (int i = 0; i < ticks; ++i) drive(car, controls, surface, car.z * grade, tick);
}

float sideSlip(const Car& car) {
    return std::abs(car.vx * std::cos(car.yaw) - car.vz * std::sin(car.yaw));
}
}

int main() {
    int failures = 0;
    const auto check = [&](bool passed, const char* message) {
        if (!passed) { std::cerr << message << '\n'; ++failures; }
    };
    const Controls gas{.throttle = 1.f};
    Car asphalt, gravel, grass, boosted;
    run(asphalt, gas, 360);
    run(gravel, gas, 360, Surface::Gravel);
    run(grass, gas, 360, Surface::Grass);
    run(boosted, {.throttle = 1.f, .boost = true}, 360);
    check(asphalt.z > 30 && asphalt.x == 0.f && asphalt.vz > 20.f, "positive Z launch");
    check(asphalt.vz > gravel.vz && gravel.vz > grass.vz, "surface grip and resistance affect launch");
    check(boosted.vz > asphalt.vz + 1.f, "boost accelerates a moving car");

    Car turning = asphalt, sliding = asphalt;
    run(turning, {.steer = 1.f}, 75);
    run(sliding, {.steer = 1.f, .handbrake = true}, 75);
    check(turning.x > 0.5f && turning.yaw > 0.1f, "turn right while moving forward");
    check(sideSlip(sliding) > sideSlip(turning) + 1.f, "handbrake breaks rear traction");
    run(asphalt, {.brake = 1.f}, 120);
    check(asphalt.vz > 0.f && asphalt.vz < 12.f, "service brake sheds forward speed");
    run(asphalt, {.brake = 1.f}, 240);
    check(asphalt.vz < -1.f, "held brake engages reverse after stopping");
    run(asphalt, {.brake = 1.f, .steer = 1.f}, 60);
    check(asphalt.yaw < -0.05f, "steering yaw reverses when backing up");

    Car burnout;
    run(burnout, {.throttle = 1.f, .handbrake = true}, 120);
    check(burnout.wheelspin > 0.95f && burnout.z == 0.f, "handbrake holds car during a standing burnout");
    run(burnout, gas, 120);
    check(burnout.z > 3.f && burnout.wheelspin < 0.01f, "releasing handbrake launches the car");

    Car uphill{.vz = 12.f}, downhill = uphill;
    run(uphill, {}, 120, Surface::Gravel, 0.12f);
    run(downhill, {}, 120, Surface::Gravel, -0.12f);
    check(downhill.vz > uphill.vz + 1.5f, "grade accelerates and slows coasting vehicles");
    check(uphill.y > 0.8f && downhill.y < -0.8f, "chassis follows rolling terrain");
    check(uphill.pitch > 0.02f && downhill.pitch < -0.02f, "chassis pitches with the grade");
    return failures ? 1 : 0;
}
