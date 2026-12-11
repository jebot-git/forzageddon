#include "driving.hpp"
#include <cmath>
#include <cstdio>

namespace {
constexpr float tick = 1.f / 120.f;
constexpr float startSpeed = 100.f / 3.6f;

void straightLine(int model, fz::Surface surface) {
    fz::Car launch;
    fz::Car stop{.vz = startSpeed};
    launch.modelIndex = stop.modelIndex = model;

    int accelerationTicks = 0;
    while (accelerationTicks < 7200 && launch.vz < startSpeed) {
        fz::drive(launch, {.throttle = 1.f}, surface, 0.f, tick);
        ++accelerationTicks;
    }
    int brakingTicks = 0;
    while (brakingTicks < 7200 && stop.vz > .5f) {
        fz::drive(stop, {.brake = 1.f}, surface, 0.f, tick);
        ++brakingTicks;
    }
    const double meanG = (startSpeed * startSpeed - .25) / (2 * stop.z * 9.81);
    std::printf("%s %s: 0-100 %.3f s; stop %.3f m; mean %.3f g\n", fz::carSpec(model).name,
                surface == fz::Surface::Asphalt ? "asphalt" : "gravel",
                accelerationTicks * tick, stop.z, meanG);
}

void lateralForce(float angle) {
    fz::Car car;
    for (int step = 0; step < 120; ++step) fz::drive(car, {}, fz::Surface::Asphalt, 0.f, tick);
    car.vz = 20.f;
    car.vx = car.vz * std::tan(angle * 0.01745329252f);
    for (auto& wheel : car.wheels) wheel.rimSpeed = car.vz;
    fz::Controls neutral;
    neutral.selectedGear = 0;
    fz::drive(car, neutral, fz::Surface::Asphalt, 0.f, tick);
    const auto& wheel = car.wheels[0];
    std::printf("%.0f deg: Fz %.1f N; Fy %.1f N; abs(Fy)/Fz %.3f\n", angle, wheel.normalLoad,
                wheel.lateralForce, std::abs(wheel.lateralForce) / wheel.normalLoad);
}
}

int main() {
    for (int model : {0, 4, 11})
        for (auto surface : {fz::Surface::Asphalt, fz::Surface::Gravel}) straightLine(model, surface);
    for (float angle : {1.f, 3.f, 5.f, 8.f, 10.f, 15.f, 25.f}) lateralForce(angle);
}
