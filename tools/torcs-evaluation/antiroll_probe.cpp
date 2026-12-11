#include "driving.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace {
constexpr float tick = 1.f / 120.f;
constexpr float degrees = 180.f / 3.14159265359f;
using namespace fz;

template<class Item = TuneItem>
void fitBar(Car& car, int choice) {
    if constexpr (requires { Item::AntiRoll; }) setTuneIndex(car.tune, Item::AntiRoll, choice);
}

float leftBump(float x, float z) { return x < 0 && z > 0 ? .04f : 0.f; }
float level(float, float) { return 0.f; }
Surface asphalt(float, float) { return Surface::Asphalt; }
Surface split(float x, float) { return x < 0 ? Surface::Asphalt : Surface::Gravel; }

void measure(RallySetup setup, int tune) {
    Car car;
    car.setup = setup;
    fitBar(car, tune);
    Car bump = car;
    drive(bump, {}, leftBump, asphalt, tick);
    const auto surface = setup == RallySetup::Tarmac ? Surface::Asphalt : Surface::Gravel;
    double averageRoll = 0, averageYaw = 0, frontLoad = 0, rearLoad = 0;
    float peakRoll = 0, earlyYaw = 0, oneSecondYaw = 0;
    for (int i = 0; i < 960; ++i) {
        const float speed = std::hypot(car.vx, car.vz);
        const float error = 60.f / 3.6f - speed;
        Controls controls;
        controls.throttle = std::clamp(.055f + .5f * error, 0.f, 1.f);
        controls.brake = std::clamp(-.25f * error, 0.f, 1.f);
        controls.steer = i < 600 ? 0.f : .30f;
        drive(car, controls, surface, 0.f, tick);
        if (i == 629) earlyYaw = car.yawRate * degrees;
        if (i == 719) oneSecondYaw = car.yawRate * degrees;
        if (i >= 600) peakRoll = std::max(peakRoll, std::abs(car.roll)*degrees);
        if (i >= 840) {
            averageRoll += car.roll * degrees;
            averageYaw += car.yawRate * degrees;
            frontLoad += car.wheels[0].normalLoad - car.wheels[1].normalLoad;
            rearLoad += car.wheels[2].normalLoad - car.wheels[3].normalLoad;
        }
    }
    Car stop{.vz = 100.f/3.6f}, mixed{.vz = 20.f};
    stop.setup = mixed.setup = setup;
    fitBar(stop, tune);
    fitBar(mixed, tune);
    for (int i = 0; i < 2000 && stop.vz > .5f; ++i)
        drive(stop, {.brake = 1.f}, surface, 0.f, tick);
    for (int i = 0; i < 60; ++i) drive(mixed, {.brake = 1.f}, level, split, tick);
    constexpr std::array setups{"Tarmac", "Gravel", "Raid"};
    constexpr std::array tunes{"stage", "front stiff", "rear stiff"};
    std::printf("%s / %s: bump FL/FR %.1f/%.1f N, yaw 0.25/1/final %.3f/%.3f/%.3f deg/s, "
                "roll peak/final %.3f/%.3f deg, outer-minus-inner front/rear %.1f/%.1f N, "
                "stop %.3f m, split yaw %.3f deg\n", setups[static_cast<size_t>(setup)], tunes[tune],
                bump.wheels[0].normalLoad, bump.wheels[1].normalLoad, earlyYaw, oneSecondYaw,
                averageYaw/120., peakRoll, averageRoll/120., frontLoad/120., rearLoad/120.,
                stop.z, mixed.yaw*degrees);
}
}

int main() {
    for (auto setup : {fz::RallySetup::Tarmac, fz::RallySetup::Gravel, fz::RallySetup::Raid})
        for (int tune : {0, 1, 2}) measure(setup, tune);
}
