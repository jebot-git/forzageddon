#include "sim.h"
#include <cmath>
#include <cstdio>
#include <initializer_list>

tdble SimDeltaTime = .002f;
constexpr float degrees = 180.f / 3.14159265359f;

int main() {
    tCar car{};
    tCarCtrl controls{};
    car.ctrl = &controls;
    car.wheelbase = 2.64f;
    car.wheeltrack = 1.56f;
    car.steer.maxSpeed = 100.f;
    for (float lock : {5.f, 15.f, 30.f}) {
        controls.steer = 1.f;
        car.steer.steerLock = lock / degrees;
        for (int i = 0; i < 10; ++i) SimSteerUpdate(&car);
        const float left = car.wheel[FRNT_LFT].steer;
        const float right = car.wheel[FRNT_RGT].steer;
        const float midpoint = car.wheelbase / std::tan(left) - car.wheeltrack / 2;
        const float centerRadius = car.wheelbase / std::tan(lock / degrees);
        std::printf("outer %.1f deg: TORCS %.3f / %.3f deg, rear midpoint radius %.3f m; "
                    "center-mapped %.3f / %.3f deg, radius %.3f m\n", lock,
                    left * degrees, right * degrees, midpoint,
                    degrees * std::atan2(car.wheelbase, centerRadius + car.wheeltrack / 2),
                    degrees * std::atan2(car.wheelbase, centerRadius - car.wheeltrack / 2), centerRadius);
    }
    // One 0.5 m² wing with 10-degree incidence, using the release's area coefficients.
    auto& wing = car.wing[0];
    wing.angle = 10.f / degrees;
    wing.Kx = -1.23f * .5f;
    wing.Kz = 4.f * wing.Kx;
    for (float speed : {20.f, 40.f, 80.f}) {
        car.DynGC.vel.x = speed;
        car.airSpeed2 = speed * speed;
        SimWingUpdate(&car, 0, nullptr);
        std::printf("TORCS wing at %.0f m/s: %.2f N down\n", speed, -wing.forces.z);
    }
    car.axle[0].arbSuspSpringK = 4200.f;
    car.wheel[FRNT_LFT].susp.x = .28f;
    for (float right : {.28f, .32f}) {
        car.wheel[FRNT_RGT].susp.x = right;
        SimAxleUpdate(&car, 0);
        std::printf("lengths left/right .28/%.2f m: TORCS front bar %.2f / %.2f N\n",
                    right, car.wheel[FRNT_LFT].axleFz, car.wheel[FRNT_RGT].axleFz);
    }
}
