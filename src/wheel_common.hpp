#pragma once

#include "driving.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>

namespace fz {
inline Controls mergeControls(Controls a, const Controls& b) {
    if (std::abs(b.steer) > std::abs(a.steer)) a.steer = b.steer;
    a.throttle = std::max(a.throttle, b.throttle);
    a.brake = std::max(a.brake, b.brake);
    a.handbrake |= b.handbrake;
    a.boost |= b.boost;
    a.shiftUp |= b.shiftUp; a.shiftDown |= b.shiftDown;
    return a;
}

struct WheelCommands {
    bool cycle{}, recover{}, recenter{}, restart{}, guide{}, shiftDown{}, shiftUp{};
};

// Same ordering for command bindings, history, and the platform-neutral result.
class WheelCommandEdges {
public:
    void sample(size_t slot, bool down, bool record) {
        if (record && down && !held[slot]) pending[slot] = true;
        held[slot] = down;
    }
    WheelCommands take(unsigned bufferedPresses = 0) {
        for (size_t i = 0; i < pending.size(); ++i) pending[i] |= (bufferedPresses & (1u << i)) != 0;
        WheelCommands result{pending[0], pending[1], pending[2], pending[3], pending[4], pending[5], pending[6]};
        pending.fill(false);
        return result;
    }
private:
    std::array<bool, 7> held{}, pending{};
};

struct WheelMapping {
    int steer{0}, throttle{1}, brake{2}, combined{-1}, handbrake{0}, boost{1};
    static constexpr std::array<const char*, 7> commandNames{"cycle", "recover", "recenter", "restart", "guide", "shift_down", "shift_up"};
    std::array<int, 7> commandButtons{2, 3, 4, 5, 6, 7, 8};
    bool steerInvert{}, throttleInvert{true}, brakeInvert{true}, combinedInvert{};
    bool throttleHalf{}, brakeHalf{}, trace{};
    float steerDeadzone{0.045f}, pedalDeadzone{0.035f};
    std::string device;

    void load(const std::string& path) {
        std::ifstream input(path);
        for (std::string line; std::getline(input, line);) {
            if (const auto comment = line.find('#'); comment != line.npos) line.resize(comment);
            auto split = line.find('=');
            if (split == line.npos) continue;
            const auto trim = [](const std::string& s) {
                auto start = s.find_first_not_of(" \t\r");
                return start == s.npos ? std::string{} : s.substr(start, s.find_last_not_of(" \t\r") - start + 1);
            };
            const auto key = trim(line.substr(0, split));
            const auto value = trim(line.substr(split + 1));
            if (key == "device") { device = value; continue; }
            char* end = nullptr;
            float number = std::strtof(value.c_str(), &end);
            if (end == value.c_str() || *end || !std::isfinite(number)) continue;
            const int index = static_cast<int>(std::clamp(number, -2.f, 65535.f));
            const bool flag = number != 0.f;
            if (key == "steer") steer = index;
            else if (key == "throttle") throttle = index;
            else if (key == "brake") brake = index;
            else if (key == "combined") combined = index;
            else if (key == "handbrake") handbrake = index;
            else if (key == "boost") boost = index;
            else if (key == "steer_invert") steerInvert = flag;
            else if (key == "throttle_invert") throttleInvert = flag;
            else if (key == "brake_invert") brakeInvert = flag;
            else if (key == "combined_invert") combinedInvert = flag;
            else if (key == "throttle_half") throttleHalf = flag;
            else if (key == "brake_half") brakeHalf = flag;
            else if (key == "steer_deadzone") steerDeadzone = std::clamp(number, 0.f, 0.95f);
            else if (key == "pedal_deadzone") pedalDeadzone = std::clamp(number, 0.f, 0.95f);
            else if (key == "trace") trace = flag;
            else {
                auto name = std::find(commandNames.begin(), commandNames.end(), key);
                if (name != commandNames.end()) commandButtons[name - commandNames.begin()] = index;
            }
        }
    }

    static float deadzone(float v, float width) {
        float scaled = std::clamp((std::abs(v) - width) / (1.f - width), 0.f, 1.f);
        return std::copysign(scaled, v);
    }

    float steering(float signedValue) const {
        return deadzone(steerInvert ? -signedValue : signedValue, steerDeadzone);
    }
    float pedal(float signedValue, bool invert, bool half) const {
        float value = invert ? -signedValue : signedValue;
        value = half ? std::max(value, 0.f) : (1.f + value) * 0.5f;
        return deadzone(value, pedalDeadzone);
    }
    void splitPedals(Controls& controls, float signedValue) const {
        const float value = deadzone(combinedInvert ? -signedValue : signedValue, pedalDeadzone);
        controls.throttle = std::max(0.f, value);
        controls.brake = std::max(0.f, -value);
    }
};

// Require released pedals and buttons once after connecting or returning to focus.
inline bool wheelReleased(const Controls& controls) {
    return controls.throttle <= 0.001f && controls.brake <= 0.001f && !controls.handbrake && !controls.boost;
}
} // namespace fz
