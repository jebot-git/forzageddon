#include "sim.h"
#include <cmath>
#include <cstdio>
#include <array>

tdble SimDeltaTime = .002f;

int main() {
    constexpr float load = 2943.f;
    tTrackSurface surface{};
    surface.kFriction = 1.f;
    tTrackSeg segment{};
    segment.surface = &surface;
    tCarElt driver{};
    driver._skillLevel = 3;
    for (float angle : std::array{1.f, 3.f, 5.f, 8.f, 10.f, 15.f, 25.f}) {
        tCar car{};
        car.carElt = &driver;
        tWheel& w = car.wheel[0];
        w.trkPos.seg = &segment;
        w.trkPos.toLeft = w.trkPos.toRight = 5.f;
        w.susp.spring.bellcrank = 1.f;
        w.susp.spring.F0 = load;
        w.radius = .335f;
        w.mass = 20.f;
        w.mu = 1.24f;
        w.opLoad = load;
        w.lfMin = w.lfMax = w.currentGripFactor = 1.f;
        w.mfB = 17.0253152251f;
        w.mfC = 1.4096655294f;
        w.mfE = .7f;
        w.bodyVel.x = 20.f;
        w.bodyVel.y = 20.f * std::tan(angle * 0.01745329252f);
        w.spinVel = w.bodyVel.x / w.radius;
        for (int step=0; step<500; ++step) {
            w.rel_vel = 0.f;
            SimWheelUpdateForce(&car,0);
        }
        std::printf("angle %.0f Fz %.1f Fy %.1f Fy/Fz %.3f skill %.3f\n",angle,w.forces.z,
                    w.forces.y,std::abs(w.forces.y)/w.forces.z,simSkidFactor[driver._skillLevel]);
    }

    for (int type : std::array{DIFF_FREE, DIFF_LIMITED_SLIP, DIFF_SPOOL}) {
        tCar car{};
        tDifferential differential{};
        tDynAxis input[2]{}, output[2]{};
        input[0].spinVel = 60.f;
        input[1].spinVel = 50.f;
        for (int i=0; i<2; ++i) {
            output[i].I = 1.5f;
            differential.inAxis[i] = &input[i];
            differential.outAxis[i] = &output[i];
        }
        differential.type = type;
        differential.in.Tq = 400.f;
        differential.dSlipMax = .1f;
        differential.lockInputTq = differential.lockBrakeInputTq = 800.f;
        SimDifferentialUpdate(&car, &differential, 0);
        std::printf("diff %d outputs %.4f %.4f rad/s\n", type, output[0].spinVel, output[1].spinVel);
    }
}
