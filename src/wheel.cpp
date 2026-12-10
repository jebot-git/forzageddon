#include "wheel.hpp"
#include <SDL.h>

namespace fz {
Wheel::Wheel() {
    const char* path = std::getenv("FZ_WHEEL_CONFIG");
    mapping.load(path ? path : "wheel.cfg");
    initialized = SDL_InitSubSystem(SDL_INIT_JOYSTICK) == 0;
    if (initialized) SDL_AddEventWatch(watchButton, this);
}
Wheel::~Wheel() {
    if (initialized) SDL_DelEventWatch(watchButton, this);
    if (stick) SDL_JoystickClose(stick);
    if (initialized) SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
}

int SDLCALL Wheel::watchButton(void* context, SDL_Event* event) {
    if (event->type != SDL_JOYBUTTONDOWN) return 1;
    auto& wheel = *static_cast<Wheel*>(context);
    std::lock_guard lock(wheel.buttonMutex);
    if (event->jbutton.which != wheel.watching) return 1;
    // Capture taps between display frames, including when XR64 consumes the SDL queue.
    for (size_t i = 0; i < wheel.mapping.commandButtons.size(); ++i)
        if (event->jbutton.button == wheel.mapping.commandButtons[i]) wheel.presses |= 1u << i;
    return 1;
}

WheelCommands Wheel::commands() {
    std::lock_guard lock(buttonMutex);
    auto commands = navigation.take(presses);
    presses = 0;
    return commands;
}

void Wheel::disarm() {
    std::lock_guard lock(buttonMutex);
    watching = -1;
    presses = 0;
    navigation = {};
    armed = false;
}

void Wheel::open() {
    int fallback = -1;
    int chosen = -1;
    const int count = SDL_NumJoysticks();
    for (int i = 0; i < count; ++i) {
        const char* name = SDL_JoystickNameForIndex(i);
        if (!mapping.device.empty()) {
            if (name && std::string(name).find(mapping.device) != std::string::npos) { chosen = i; break; }
            continue;
        }
        auto type = SDL_JoystickGetDeviceType(i);
        if (type == SDL_JOYSTICK_TYPE_WHEEL) { chosen = i; break; }
        if (type == SDL_JOYSTICK_TYPE_UNKNOWN && fallback < 0) fallback = i;
    }
    if (chosen < 0) chosen = fallback;
    if (chosen < 0) return;
    stick = SDL_JoystickOpen(chosen);
    if (stick && mapping.trace) {
        SDL_Log("Wheel %s: %d axes, %d buttons", SDL_JoystickName(stick), SDL_JoystickNumAxes(stick), SDL_JoystickNumButtons(stick));
        lastTrace.fill(-100000);
        lastButtons.fill(false);
    }
    armed = false;
}

Controls Wheel::sample(bool focused) {
    if (!initialized) return {};
    SDL_PumpEvents();
    SDL_JoystickUpdate();
    if (stick && !SDL_JoystickGetAttached(stick)) {
        SDL_JoystickClose(stick);
        stick = nullptr;
        disarm();
    }
    if (!focused) { disarm(); return {}; }
    if (!stick) open();
    if (!stick) return {};
    const int axes = SDL_JoystickNumAxes(stick);
    const int buttons = SDL_JoystickNumButtons(stick);
    const auto hasAxis = [&](int i) { return i >= 0 && i < axes; };
    const auto axis = [&](int i) {
        int raw = SDL_JoystickGetAxis(stick, i);
        return raw / (raw < 0 ? 32768.f : 32767.f);
    };
    const auto button = [&](int i) { return i >= 0 && i < buttons && SDL_JoystickGetButton(stick, i); };
    if (mapping.trace) {
        for (int i = 0; i < std::min<int>(axes, lastTrace.size()); ++i) {
            int raw = SDL_JoystickGetAxis(stick, i);
            if (std::abs(raw - lastTrace[i]) > 1200) {
                SDL_Log("Wheel axis %d = %d", i, raw);
                lastTrace[i] = raw;
            }
        }
        for (int i = 0; i < std::min<int>(buttons, lastButtons.size()); ++i) {
            const bool down = button(i);
            if (down != lastButtons[i]) {
                SDL_Log("Wheel button %d %s", i, down ? "down" : "up");
                lastButtons[i] = down;
            }
        }
    }
    Controls controls;
    if (hasAxis(mapping.steer)) controls.steer = mapping.steering(axis(mapping.steer));
    if (mapping.combined >= 0) {
        if (hasAxis(mapping.combined)) mapping.splitPedals(controls, axis(mapping.combined));
    } else {
        if (hasAxis(mapping.throttle)) controls.throttle = mapping.pedal(axis(mapping.throttle), mapping.throttleInvert, mapping.throttleHalf);
        if (hasAxis(mapping.brake)) controls.brake = mapping.pedal(axis(mapping.brake), mapping.brakeInvert, mapping.brakeHalf);
    }
    controls.handbrake = button(mapping.handbrake);
    controls.boost = button(mapping.boost);
    for (size_t i = 0; i < mapping.commandButtons.size(); ++i)
        navigation.sample(i, button(mapping.commandButtons[i]), armed);
    if (!armed && wheelReleased(controls)) {
        armed = true;
        const auto id = SDL_JoystickInstanceID(stick);
        std::lock_guard lock(buttonMutex);
        watching = id;
    }
    return armed ? controls : Controls{};
}
}
