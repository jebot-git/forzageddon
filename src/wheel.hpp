#pragma once

#include "wheel_common.hpp"
#include "wheel_feedback.hpp"
#include <SDL_gamecontroller.h>
#include <SDL_haptic.h>
#include <SDL_events.h>
#include <mutex>
#include <array>
#include <atomic>
#include <condition_variable>
#include <thread>
#include <optional>

namespace fz {
class Wheel {
public:
    Wheel();
    ~Wheel();
    Wheel(const Wheel&) = delete;
    Wheel& operator=(const Wheel&) = delete;
    Controls sample(bool focused,bool preferPhysicalSteering=false);
    WheelCommands commands();
    bool virtualWheelEnabled() const { return mapping.virtualWheel; }
    bool setVirtualWheel(bool enabled) { return mapping.setVirtualWheel(enabled,configPath); }
    bool hasPhysicalSteering() const;
    void feedback(const Car&,bool driving,bool impact);

private:
    static int SDLCALL watchButton(void* context, SDL_Event* event);
    void disarm();
    void open();
    void closeStick();
    struct Output {
        SDL_GameController* pad{};
        SDL_Joystick* stick{};
        SDL_Haptic* force{};
        SDL_Joystick* forceOwner{};
        int effect{-1};
        SDL_HapticEffect torque{};
        Uint16 low{},high{};
        bool stop{};
    };
    void queueOutput(const Output&);
    void runOutput();
    void drainOutput();
    void stopFeedback();
    void discover();
    std::mutex outputMutex;
    std::condition_variable outputChanged;
    std::optional<Output> pending;
    std::thread worker;
    bool writing{}, closing{}, padRumble{}, stickRumble{};
    std::atomic<bool> devicesChanged{true};
    Controls samplePad();
    WheelMapping mapping;
    std::filesystem::path configPath;
    WheelCommandEdges navigation, padNavigation;
    SDL_GameController* pad{};
    SDL_Haptic* force{};
    int forceEffect{-1};
    Uint8 forceDirection{SDL_HAPTIC_STEERING_AXIS};
    std::array<SDL_Joystick*,3> peripherals{};
    bool padArmed{}, feedbackActive{};
    Uint32 nextFeedback{};
    WheelFeedbackModel feedbackModel;
    SDL_Joystick* stick{};
    std::mutex buttonMutex;
    SDL_JoystickID watching{-1};
    unsigned presses{};
    bool initialized{}, hapticsReady{}, armed{};
    struct InputTrace {
        std::array<int,16> axes{};
        std::array<bool,32> buttons{};
        void reset();
        void sample(SDL_Joystick*);
    };
    std::array<InputTrace,4> traces{};
};
}
