#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

namespace fz::g29 {

// Native 046d:c24f, interface 0. Byte layout and button captures:
// https://github.com/vapor-autos/g29py/blob/main/docs/button-map.md
struct Input {
    float steer{}, throttle{}, brake{}, clutch{};
    std::uint32_t buttons{};
    std::uint8_t hat{8};
};

inline std::optional<Input> decode(std::span<const std::uint8_t> report) {
    if (report.size() < 9) return std::nullopt;
    const auto hat = static_cast<std::uint8_t>(report[0] & 0x0f);
    if (hat > 8) return std::nullopt;

    const std::uint32_t buttons = (report[0] >> 4) |
        (std::uint32_t(report[1]) << 4) | (std::uint32_t(report[2]) << 12) |
        (std::uint32_t(report[3] & 0x1f) << 20);
    const int steer = (report[4] | (int(report[5]) << 8)) - 32768;
    const auto pedal = [](std::uint8_t raw) { return (255 - raw) / 255.0f; };
    return Input{steer / (steer < 0 ? 32768.0f : 32767.0f),
                 pedal(report[6]), pedal(report[7]), pedal(report[8]), buttons, hat};
}

// Commands carry seven meaningful bytes. The USB transport supplies the HID
// output report's padding. See drivers/hid/hid-lg4ff.c, lg4ff_play().
using Output = std::array<std::uint8_t, 7>;

constexpr Output stopForce() { return {0x13, 0, 0, 0, 0, 0, 0}; }

inline Output constantForce(float normalized) {
    if (!std::isfinite(normalized)) return stopForce();
    const float force = std::clamp(normalized, -1.0f, 1.0f);
    const auto level = static_cast<std::uint8_t>(128 + std::lround(force * (force < 0 ? 128 : 127)));
    if (level == 128) return stopForce();
    return {0x11, 0x08, level, 0x80, 0, 0, 0};
}

} // namespace fz::g29
