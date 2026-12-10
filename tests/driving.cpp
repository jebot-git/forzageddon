#include "driving.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace {
using namespace fz;
constexpr float tick = 1.f / 120.f;

void run(Car& car, Controls controls, int ticks, Surface surface = Surface::Asphalt, float grade = 0.f) {
    for (int i = 0; i < ticks; ++i) drive(car, controls, surface, car.z * grade, tick);
}

float level(float,float) { return 0.f; }
float jump(float,float z) { return z >= 0.f && z < 12.f ? z*.28f : 0.f; }
float bank(float x,float) { return .16f*x; }
float ditch(float x,float z) { return x < 0.f && z > 0.f ? -2.f : 0.f; }
Surface tarmac(float,float) { return Surface::Asphalt; }
Surface loose(float,float) { return Surface::Gravel; }
Surface splitGrip(float x,float) { return x < 0.f ? Surface::Asphalt : Surface::Grass; }
void onTrack(Car& car, Controls controls, int ticks, HeightSampler height=level, SurfaceSampler surface=tarmac) {
    for (int i=0;i<ticks;++i) drive(car,controls,height,surface,tick);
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
    check(burnout.wheels[0].rimSpeed > 8.f && std::abs(burnout.wheels[2].rimSpeed) < .1f,
          "the standing burnout spins the driven front tires while the rear brakes hold");
    const auto before=burnout.wheelAngles();
    run(burnout, {.throttle=1.f,.handbrake=true}, 1);
    const auto after=burnout.wheelAngles();
    check(std::abs(after[0]-before[0])>.1f && std::abs(after[1]-before[1])>.1f
          && after[2]==before[2] && after[3]==before[3], "front wheel angles advance while rear wheels stay locked");
    run(burnout, gas, 120);
    check(burnout.z > 3.f, "releasing handbrake launches the car");
    run(burnout, {}, 120);
    check(burnout.wheelspin < .01f, "driven wheel speed returns to road speed off throttle");

    Car uphill{.vz = 12.f}, downhill = uphill;
    run(uphill, {}, 120, Surface::Gravel, 0.12f);
    run(downhill, {}, 120, Surface::Gravel, -0.12f);
    check(downhill.vz > uphill.vz + 1.5f, "grade accelerates and slows coasting vehicles");
    check(uphill.y > 0.8f && downhill.y < -0.8f, "chassis follows rolling terrain");
    check(uphill.pitch > 0.02f && downhill.pitch < -0.02f, "chassis pitches with the grade");
    Car parked;
    onTrack(parked, {}, 120);
    float load = 0.f;
    for (const auto& wheel : parked.wheels) {
        load += wheel.normalLoad;
        check(wheel.grounded && wheel.compression > .08f, "each spring supports the parked chassis");
    }
    check(std::abs(load - 1200.f*9.81f) < 10.f && std::abs(parked.y)<.001f, "static wheel loads balance vehicle weight");
    onTrack(parked, {}, 1, ditch);
    check(!parked.wheels[0].grounded && parked.wheels[1].grounded && !parked.airborne, "a ditch unloads a single tire");
    Car banked;
    onTrack(banked, {}, 240, bank);
    check(banked.roll > .1f && banked.roll < .22f, "crossfall banks chassis through left and right suspension");

    Car transfer;
    onTrack(transfer,gas,240);
    check(transfer.wheels[2].normalLoad > transfer.wheels[0].normalLoad + 300.f, "acceleration loads rear axle");
    onTrack(transfer,{.brake=1.f},40);
    check(transfer.wheels[0].normalLoad > transfer.wheels[2].normalLoad + 800.f, "braking loads front axle");
    onTrack(transfer,{.steer=1.f},45);
    check(transfer.wheels[0].normalLoad > transfer.wheels[1].normalLoad + 500.f, "outside tires load in a right turn");
    Car damaged, intact; damaged.damage.front=damaged.damage.left=damaged.damage.right=3;
    onTrack(damaged,gas,360); onTrack(intact,gas,360);
    check(damaged.vz > 12.f && damaged.vz + .7f < intact.vz,
          "severe damage preserves mobility");

    Car straight;
    int sprint = 0;
    while (straight.vz < 100.f/3.6f && sprint < 1800) { onTrack(straight,gas,1); ++sprint; }
    check(sprint*tick > 3.f && sprint*tick < 7.f && straight.gear >= 2 && straight.rpm > 3000.f,
          "0-100 km/h sprint uses multiple gear ratios");
    onTrack(straight,gas,120*80);
    check(straight.vz > 50.f && straight.vz < 68.f && straight.gear == 6 && straight.rpm <= 7050.f,
          "top gear and rev limiter bound speed");
    Car braking{.vz=100.f/3.6f};
    for(int i=0; i<1200 && braking.vz>.5f; ++i) onTrack(braking,{.brake=1.f},1);
    check(braking.z > 27.f && braking.z < 45.f && braking.vz <= .5f, "100 km/h braking distance");
    Car mixed{.vz=20.f};
    onTrack(mixed,{.brake=1.f},120,level,splitGrip);
    check(mixed.yaw < -.1f, "split grip brakes yaw toward the higher traction side");
    Car dirtCar, hardCar;
    dirtCar.setup = RallySetup::Gravel;
    onTrack(dirtCar,gas,360,level,loose); onTrack(hardCar,gas,360,level,loose);
    check(dirtCar.vz > hardCar.vz + 1.f, "gravel setup improves loose-surface traction");
    Car raidCar; raidCar.setup = RallySetup::Raid; onTrack(raidCar,{},1);
    check(raidCar.wheels[0].compression > .18f && raidCar.wheels[0].normalLoad > 3200.f,
          "raid chassis has greater mass and droop travel");

    Car jumper{.z=-15.f,.vz=24.f};
    float airtime=0.f, apex=0.f, landing=0.f;
    bool ballistic = true;
    for (int i=0; i<600; ++i) {
        const float initialVy = jumper.verticalSpeed;
        onTrack(jumper,{},1,jump);
        if (jumper.airborne) {
            airtime += tick;
            apex = std::max(apex,jumper.y);
            ballistic &= std::abs((jumper.verticalSpeed-initialVy)/tick + 9.81f) < .02f;
            for (const auto& wheel : jumper.wheels) ballistic &= !wheel.grounded && wheel.normalLoad==0.f;
        }
        landing = std::max(landing,jumper.landingSpeed);
    }
    check(ballistic && airtime > 1.f && apex > 4.f, "ramp launches car with ballistic no-contact flight");
    check(landing > 5.f && !jumper.airborne && std::abs(jumper.y) < .03f && std::abs(jumper.verticalSpeed) < .05f,
          "landing absorbs impact and suspension settles");
    Car falling{.vz=14.f,.y=30.f}; Car freefall=falling;
    onTrack(falling,{.throttle=1.f,.steer=1.f,.boost=true},60); onTrack(freefall,{},60);
    check(falling.airborne && std::abs(falling.vz-freefall.vz)<.001f && std::abs(falling.yaw)<.001f,
          "airborne throttle and steering cannot accelerate the chassis");
    return failures ? 1 : 0;
}
