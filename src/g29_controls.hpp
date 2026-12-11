#pragma once

#include "g29_protocol.hpp"
#include "wheel_common.hpp"

namespace fz {

class G29Controls {
public:
    WheelMapping mapping;

    G29Controls() {
        mapping.throttleInvert = mapping.brakeInvert = mapping.handbrakeInvert = false;
        mapping.handbrake = 0; // Cross
        mapping.boost = 2; // Circle
        mapping.commandButtons = {1, 3, 7, 6, 9, 5, 4};
    }

    Controls controls() const { return active ? held : Controls{}; }
    WheelCommands commands() { return navigation.take(); }
    bool armed() const { return active; }
    void reset() {
        held = {};
        navigation = {};
        active = false;
    }

    void sample(const g29::Input& input) {
        const auto pressed = [&](int bit) {
            return bit >= 0 && bit < 25 && (input.buttons & (1u << bit)) != 0;
        };
        // WheelMapping uses signed axis values. Physical pedals increase on application.
        const std::array<float, 4> axes{input.steer, 2 * input.throttle - 1,
                                       2 * input.brake - 1, 2 * input.clutch - 1};
        const auto valid = [&](int id) { return id >= 0 && id < int(axes.size()); };
        const auto pedal = [&](int id, bool invert, bool half) {
            return valid(id) ? mapping.pedal(axes[id], invert, half) : 0.0f;
        };
        held = {};
        if (valid(mapping.steer)) held.steer = mapping.steering(axes[mapping.steer]);
        if (mapping.combined >= 0) {
            if (valid(mapping.combined)) mapping.splitPedals(held, axes[mapping.combined]);
        } else {
            held.throttle = pedal(mapping.throttle, mapping.throttleInvert, mapping.throttleHalf);
            held.brake = pedal(mapping.brake, mapping.brakeInvert, mapping.brakeHalf);
        }
        held.handbrakePressure = pedal(mapping.handbrakeAxis, mapping.handbrakeInvert, mapping.handbrakeHalf);
        held.handbrake = pressed(mapping.handbrake);
        held.boost = pressed(mapping.boost);

        held.selectedGear = mapping.selectedGear(pressed);

        for (size_t i = 0; i < mapping.commandButtons.size(); ++i)
            navigation.sample(i, pressed(mapping.commandButtons[i]), active);
        navigation.sample(7, input.hat == 7 || input.hat <= 1, active);
        navigation.sample(8, input.hat >= 3 && input.hat <= 5, active);
        navigation.sample(9, pressed(0), active); // Cross confirms in menus.

        if (!active && wheelReleased(held) && input.hat == 8 && !pressed(0) &&
            std::none_of(mapping.commandButtons.begin(), mapping.commandButtons.end(), pressed) &&
            std::none_of(mapping.gears.begin(), mapping.gears.end(), pressed)) active = true;
    }

private:
    Controls held{};
    WheelCommandEdges navigation;
    bool active{};
};

} // namespace fz
