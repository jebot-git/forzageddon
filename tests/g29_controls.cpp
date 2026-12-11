#include "g29_controls.hpp"
#include <iostream>

int main() {
    using namespace fz;
    G29Controls wheel;
    g29::Input report;
    report.throttle = 1;
    report.buttons = (1u << 9) | 1;
    wheel.sample(report);
    if (wheel.armed() || wheel.controls().throttle || wheel.commands().guide) return 1;
    report.throttle = 0;
    wheel.sample(report);
    if (wheel.armed()) return 2;
    report.buttons = 1u << 12; // An attached shifter can stay in gear in paddle mode.
    wheel.sample(report);
    if (!wheel.armed() || wheel.controls().selectedGear != Controls::Sequential) return 3;
    report.steer = 0.02f;
    report.throttle = 1;
    report.brake = 0.01f;
    report.hat = 1;
    report.buttons |= (1u << 4) | (1u << 9) | 1;
    wheel.sample(report);
    auto c = wheel.controls();
    auto e = wheel.commands();
    if (c.steer || c.throttle != 1 || c.brake || !c.handbrake || !e.shiftUp ||
        !e.guide || !e.menuUp || !e.menuAccept || e.menuDown) return 4;
    wheel.sample(report);
    e = wheel.commands();
    if (e.menuAccept || e.guide || e.shiftUp || e.menuUp) return 5;
    report.hat = 5;
    report.buttons = 1u << 2;
    wheel.sample(report);
    if (!wheel.commands().menuDown || !wheel.controls().boost || wheel.controls().handbrake) return 6;
    report.buttons = (1u << 5) | (1u << 6) | (1u << 1) | (1u << 3) | (1u << 7);
    wheel.sample(report);
    report.buttons = 0;
    wheel.sample(report);
    e = wheel.commands();
    if (!e.shiftDown || !e.restart || !e.cycle || !e.recover || !e.recenter) return 7;

    wheel.mapping.gears = {18,12,13,14,15,16,17};
    wheel.mapping.handbrakeAxis = 3;
    wheel.mapping.steerInvert = true;
    report = {};
    report.buttons = 1u << 18;
    report.steer = 1;
    report.clutch = .5f;
    wheel.sample(report);
    c = wheel.controls();
    if (c.steer != -1 || c.selectedGear != -1 ||
        c.handbrakePressure != wheel.mapping.pedal(0, false, false)) return 8;
    report.buttons |= 1u << 12;
    wheel.sample(report);
    if (wheel.controls().selectedGear != 0) return 9;
    report.buttons = 1u << 17;
    wheel.sample(report);
    if (wheel.controls().selectedGear != 6) return 10;

    wheel.mapping.combined = 0;
    wheel.mapping.combinedInvert = true;
    wheel.sample(report);
    if (wheel.controls().throttle || wheel.controls().brake != 1) return 11;
    report.steer = -1;
    wheel.sample(report);
    if (wheel.controls().throttle != 1 || wheel.controls().brake) return 12;
    wheel.reset();
    if (wheel.armed() || wheel.controls().throttle || wheel.commands().menuAccept) return 13;
    report = {};
    report.buttons = 1u << 18;
    wheel.sample(report);
    if (wheel.armed()) return 14;
    wheel.mapping.combined = -1;
    wheel.mapping.throttle = 42;
    wheel.mapping.brake = 3;
    wheel.mapping.brakeHalf = true;
    wheel.mapping.brakeInvert = true;
    report.buttons = 0;
    report.clutch = .5f;
    wheel.mapping.handbrakeAxis = -1;
    wheel.sample(report);
    if (!wheel.armed()) return 15;
    report.clutch = 0;
    wheel.sample(report);
    if (wheel.controls().brake != 1 || wheel.controls().throttle) return 16;
    std::cout << "G29 driving controls and menu edges passed\n";
}
