#include "driving.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string_view>

constexpr float tick = 1.f / 120.f;
constexpr float degrees = 180.f / 3.14159265359f;

// This probe also builds against the baseline that predates differential tuning.
template<class Item = fz::TuneItem>
void configure(fz::Car& car, int choice) {
    if constexpr (requires { Item::Differential; }) {
        fz::setTuneIndex(car.tune, Item::Differential, choice);
    } else if (choice != 0) {
        throw std::invalid_argument("the baseline has no selectable axle differential");
    }
}

void turn(float targetKmh, float steering, int differential) {
    fz::Car car;
    configure(car, differential);
    double distance = 0, heading = 0, speedSum = 0, steerSum = 0;
    for (int i = 0; i < 1800; ++i) {
        const float speed = std::hypot(car.vx, car.vz);
        const float error = targetKmh / 3.6f - speed;
        fz::Controls input;
        input.throttle = std::clamp(.055f + .5f * error, 0.f, 1.f);
        input.brake = std::clamp(-.25f * error, 0.f, 1.f);
        input.steer = i < 600 ? 0.f : steering;
        const float x = car.x, z = car.z;
        fz::drive(car, input, fz::Surface::Asphalt, 0.f, tick);
        if (i >= 1200) {
            distance += std::hypot(car.x - x, car.z - z);
            heading += car.yawRate * tick;
            speedSum += std::hypot(car.vx, car.vz);
            steerSum += car.steeringAngle;
        }
    }
    std::printf("target %.0f km/h, input %.2f: actual %.3f km/h, steer %.3f deg, radius %.3f m\n",
                targetKmh, steering, speedSum * 3.6 / 600., steerSum * 180. / (600. * 3.14159265359),
                distance / std::abs(heading));
}
float slipAngle(const fz::Car& car) {
    const float sn = std::sin(car.yaw), cs = std::cos(car.yaw);
    return std::atan2(car.vx*cs-car.vz*sn, car.vx*sn+car.vz*cs);
}

void recovery(fz::Surface surface, bool countersteer, int differential) {
    fz::Car car;
    configure(car, differential);
    const auto step = [&](fz::Controls controls) { fz::drive(car, controls, surface, 0, tick); };
    for (int i=0; i<7200 && std::hypot(car.vx, car.vz)<60.f/3.6f; ++i) step({.throttle = .95f});
    if (std::hypot(car.vx, car.vz)<60.f/3.6f) throw std::runtime_error("entry speed was never reached");
    for (int i=0; i<42; ++i) step({.throttle = .18f, .steer = .45f});
    for (int i=0; i<48; ++i) step({.throttle = .18f, .steer = .72f, .handbrake = true});
    const float releaseSlip = slipAngle(car)*degrees;
    const float releaseSpeed = std::hypot(car.vx,car.vz)*3.6f;
    float peakSlip = std::abs(releaseSlip);
    int stableTicks = 0, firstStable = -1;
    for (int i=0; i<600; ++i) {
        const float input = countersteer ? std::clamp(2.f*slipAngle(car)-.35f*car.yawRate, -.75f, .75f) : 0.f;
        step({.throttle = .25f, .steer = input});
        peakSlip = std::max(peakSlip, std::abs(slipAngle(car))*degrees);
        if (std::abs(slipAngle(car))*degrees <= 5.f && std::abs(car.yawRate) <= .20f) ++stableTicks;
        else stableTicks = 0;
        if (stableTicks == 30 && firstStable < 0) firstStable = i+1-30;
    }
    std::printf("%s %s: speed %.2f km/h, slip %.2f deg at release; peak %.2f deg; recovery %.3f s\n",
                surface==fz::Surface::Asphalt?"asphalt":"gravel",countersteer ? "countersteer" : "centered",
                releaseSpeed,releaseSlip,peakSlip,firstStable < 0 ? -1.f : firstStable*tick);
}

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? argv[1] : "stage";
    if (argc > 2 || (mode != "stage" && mode != "open" && mode != "tight")) {
        std::fprintf(stderr, "usage: turn_probe [stage|open|tight]\n");
        return 2;
    }
    const int differential = mode == "open" ? 1 : mode == "tight" ? 2 : 0;
    turn(30, .65f, differential);
    turn(60, .30f, differential);
    turn(80, .30f, differential);
    for (auto surface : {fz::Surface::Asphalt, fz::Surface::Gravel})
        for (auto countersteer : {false,true}) recovery(surface, countersteer, differential);
}
