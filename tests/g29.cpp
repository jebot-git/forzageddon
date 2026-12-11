#include "g29_protocol.hpp"
#include <iostream>
#include <limits>

int main() {
    using namespace fz::g29;
    std::array<std::uint8_t, 16> report{8, 0, 0, 0, 0, 128, 255, 255, 255};
    auto input = decode(report);
    if (!input || input->hat != 8 || input->buttons || input->steer ||
        input->throttle || input->brake || input->clutch) return 1;

    // Cross + right paddle + Options + first shifter position + PS, NE hat.
    // Upper bits in byte 3 and bytes following the pedals are vendor fields.
    report = {0x11, 0x21, 0x01, 0xf0, 0xff, 0xff, 0x00, 0x33, 0xcc, 0xff};
    input = decode(report);
    if (!input || input->hat != 1 || input->buttons != 0x01001211 ||
        input->steer != 1 || input->throttle != 1 || input->brake != 0.8f ||
        input->clutch != 0.2f) return 2;
    report[4] = report[5] = 0;
    if (decode(report)->steer != -1) return 3;
    report[4] = 1;
    report[5] = 128;
    if (decode(report)->steer != 1.0f / 32767) return 4;
    for (std::size_t n = 0; n < 9; ++n)
        if (decode(std::span(report).first(n))) return 5;
    report[0] = 15;
    if (decode(report)) return 6;

    constexpr Output stop{0x13, 0, 0, 0, 0, 0, 0};
    for (float force : {0.0f, -0.001f, std::numeric_limits<float>::quiet_NaN(),
                        std::numeric_limits<float>::infinity()})
        if (constantForce(force) != stop) return 7;
    if (constantForce(-2) != Output{0x11, 8, 0, 128, 0, 0, 0} ||
        constantForce(2) != Output{0x11, 8, 255, 128, 0, 0, 0} ||
        constantForce(0.5f)[2] != 192 || constantForce(-0.5f)[2] != 64) return 8;
    std::cout << "G29 input and force protocol passed\n";
}
