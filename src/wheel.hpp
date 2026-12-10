#pragma once

#include "wheel_common.hpp"
#include <SDL_joystick.h>
#include <SDL_events.h>
#include <mutex>
#include <array>

namespace fz {
class Wheel {
public:
    Wheel();
    ~Wheel();
    Wheel(const Wheel&) = delete;
    Wheel& operator=(const Wheel&) = delete;
    Controls sample(bool focused);
    WheelCommands commands();

private:
    static int SDLCALL watchButton(void* context, SDL_Event* event);
    void disarm();
    void open();
    WheelMapping mapping;
    WheelCommandEdges navigation;
    SDL_Joystick* stick{};
    std::mutex buttonMutex;
    SDL_JoystickID watching{-1};
    unsigned presses{};
    bool initialized{}, armed{};
    std::array<int, 16> lastTrace{};
    std::array<bool, 32> lastButtons{};
};
}
