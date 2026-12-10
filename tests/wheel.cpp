#include "wheel.hpp"
#include <SDL.h>
#include <chrono>
#include <filesystem>
#include <iostream>

int main() {
    if (SDL_InitSubSystem(SDL_INIT_JOYSTICK) != 0) { std::cerr << SDL_GetError(); return 1; }
    const auto configPath = std::filesystem::temp_directory_path() /
        ("fz-virtual-wheel-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".cfg");
    SDL_setenv("FZ_WHEEL_CONFIG", configPath.string().c_str(), 1);
    // Select the test device even when the host running CTest has a racing rig attached.
    std::ofstream(configPath) << "device=Virtual\n";
    int failures = 0;
    auto check = [&](bool ok, const char* message) { if (!ok) { ++failures; std::cerr << message << '\n'; } };
    auto attach = [] { return SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_WHEEL, 4, 9, 0); };
    int index = attach();
    SDL_Joystick* rig = index < 0 ? nullptr : SDL_JoystickOpen(index);
    if (!rig) { std::cerr << SDL_GetError(); return 1; }
    auto set = [&](int i, Sint16 value) { check(SDL_JoystickSetVirtualAxis(rig, i, value) == 0, "virtual axis"); };
    auto button = [&](int index, bool down) {
        check(SDL_JoystickSetVirtualButton(rig, index, down) == 0, "virtual button");
    };
    auto buttons = [&](bool down) {
        for (int i = 0; i < 2; ++i) SDL_JoystickSetVirtualButton(rig, i, down);
    };
    {
        fz::Wheel wheel;
        set(1, 32767); set(2, 32767); wheel.sample(true);
        for (int i = 2; i <= 8; ++i) button(i, true);
        wheel.sample(true);
        auto commands = wheel.commands();
        check(commands.cycle && commands.recover && commands.recenter && commands.restart && commands.guide && commands.shiftDown && commands.shiftUp,
              "navigation buttons and shift paddles map to distinct commands");
        wheel.sample(true);
        check(!wheel.commands().cycle, "held button emits one cycle");
        for (int i = 2; i <= 8; ++i) button(i, false);
        wheel.sample(true);
        button(2, true); SDL_JoystickUpdate(); button(2, false); SDL_JoystickUpdate();
        wheel.sample(true);
        check(wheel.commands().cycle && !wheel.commands().cycle, "short press between frames fires exactly once");
        set(0, -18000); set(1, -32768); set(2, 6000); buttons(true);
        auto simultaneous = wheel.sample(true);
        check(simultaneous.steer < -0.5f && simultaneous.throttle > 0.99f, "left steering and full throttle");
        check(simultaneous.brake > 0.35f && simultaneous.brake < 0.45f, "independent proportional braking");
        check(simultaneous.handbrake && simultaneous.boost, "held wheel buttons");
        button(2, true); wheel.sample(true);
        check(wheel.sample(false).throttle == 0.f && !wheel.sample(true).boost, "focus loss disarms wheel");
        set(1, 32767); set(2, 32767); buttons(false); wheel.sample(true);
        check(!wheel.commands().cycle, "pending and held cycle discarded across focus change");
        button(2, false); wheel.sample(true); button(2, true); wheel.sample(true);
        check(wheel.commands().cycle, "released navigation button fires again");
        set(1, -32768); check(wheel.sample(true).throttle > 0.99f, "pedal release rearms");
        SDL_JoystickDetachVirtual(index);
        check(wheel.sample(true).throttle == 0.f, "disconnect clears held pedal");
        SDL_JoystickClose(rig);
        index = attach(); rig = SDL_JoystickOpen(index);
        if (!rig) { std::cerr << SDL_GetError(); return 1; }
        button(2, true); set(1, 32767); set(2, 32767); wheel.sample(true);
        check(!wheel.commands().cycle, "held navigation button at hotplug does not select an event");
        set(0, 13000); check(wheel.sample(true).steer > 0.3f, "hotplugged wheel resumes");
    }
    std::ofstream(configPath) << "device=Virtual\nsteer=1\nsteer_invert=1\ncombined=3\ncombined_invert=1\nsteer_deadzone=.10\ncycle=8\nguide=-1\n";
    {
        fz::Wheel wheel;
        set(1, 2000); set(3, 0); wheel.sample(true);
        button(8, true); button(6, true); wheel.sample(true);
        auto remapped = wheel.commands();
        check(remapped.cycle && !remapped.guide, "command remap and disable");
        set(3, -32768); auto forwards = wheel.sample(true);
        check(forwards.throttle == 1.f && forwards.brake == 0.f && forwards.steer == 0.f, "combined pedal and steering deadzone");
        set(3, 32767); set(1, 18000); auto braking = wheel.sample(true);
        check(braking.throttle == 0.f && braking.brake == 1.f && braking.steer < -0.45f, "inverted steering and combined brake");
    }
    SDL_JoystickDetachVirtual(index);
    SDL_JoystickClose(rig);
    SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
    std::filesystem::remove(configPath);
    return failures ? 1 : 0;
}
