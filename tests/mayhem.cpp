#include "driving.hpp"
#include "mayhem.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace {
void require(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}
constexpr float tick = 1.f / 120.f;
}

int main() {
    using namespace fz;
    Car car{};
    Mayhem city;
    city.add(ActorKind::Pedestrian, 0,3, 0,3, 0);
    car.vz = 1;
    car.z = 2;
    city.step(car, 0, 1, tick);
    require(city.actors[0].active && !city.score.kills, "Creeping past a pedestrian");
    car.z = 12; car.vz = 28;
    city.step(car, 0, -6, tick);
    require(!city.actors[0].active && city.score.kills == 1, "Swept pedestrian hit");
    require(city.score.killPoints == 100 && city.score.gorePoints > 0, "Kill and gore points");
    require(std::any_of(city.effects.begin(), city.effects.end(), [](const Effect& p) {
        return p.kind == EffectKind::Gore;
    }), "Gore particles");
    const int first = city.score.total();
    city.step(car, 0,-6, tick);
    require(city.score.total() == first, "A removed pedestrian scores once");
    for (int i = 0; i < 1450; ++i) city.step(car, car.x,car.z,tick);
    require(city.effects.empty(), "Effects expire");

    Mayhem yard;
    car = Car{};
    yard.add(ActorKind::Traffic, 0,6, 0,6,0);
    yard.add(ActorKind::Breakable, 0,12, 0,12,0);
    car.vz = 35; car.z = 2.4f;
    yard.step(car, 0,1.9f,tick);
    require(yard.actors[0].wrecked && yard.score.crashes == 1, "Traffic takedown");
    require(car.vz < 35.f && yard.actors[0].vz > 10.f, "Momentum transfers into traffic");
    car.x = 50;
    for (int i=0; i < 75; ++i) yard.step(car, car.x,car.z,tick);
    require(!yard.actors[1].active && yard.score.chain == 2 && yard.score.crashes == 2,
            "A sliding wreck destroys a second object after the player leaves");
    require(yard.score.total() == yard.score.crashPoints, "Traffic chain credited to crash score");
    for (int i=0; i < 450; ++i) yard.step(car, car.x,car.z,tick);
    require(yard.score.chain == 0 && yard.score.crashes == 2, "Chain expires");

    Mayhem parked;
    car = {};
    Controls controls{};
    controls.handbrake = true; controls.throttle = 1;
    for (int i=0; i < 180; ++i) {
        float oldX = car.x, oldZ = car.z;
        drive(car, controls, Surface::Asphalt, 0, tick);
        parked.step(car, oldX,oldZ,tick);
    }
    require(parked.score.burnouts == 1 && parked.score.burnoutPoints >= 50, "Sustained tire burnout");
    require(!parked.effects.empty(), "Wheel smoke");
    controls = {};
    for (int i=0; i < 150; ++i) {
        drive(car, controls, Surface::Asphalt, 0, tick);
        parked.step(car, car.x,car.z,tick);
    }
    require(parked.effects.empty(), "Clearing wheel smoke");

    Mayhem wall;
    car = {}; car.vz = 30; car.z = 16;
    require(wall.wall(car, 0,0, -3,8,3,9), "High speed building contact");
    require(car.z < 8 && car.vz < 0 && wall.score.crashes == 1, "Building rebound and scoring");
    car.x = 11; car.z = 16;
    require(!wall.wall(car, 11,0, -3,8,3,9), "Parallel pass");
    return 0;
}
