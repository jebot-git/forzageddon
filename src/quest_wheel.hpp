#pragma once

#include "wheel_common.hpp"
#include <android/input.h>
#include <android/native_activity.h>
#include <array>
#include <chrono>

namespace fz {
class QuestWheel {
public:
    explicit QuestWheel(ANativeActivity* activity);
    bool event(const AInputEvent* event);
    void poll();
    WheelCommands commands() { return navigation.take(); }
    Controls controls() const { return armed ? held : Controls{}; }
    void clear();
    void pause();
    bool virtualWheelEnabled() const { return mapping.virtualWheel; }
    bool setVirtualWheel(bool enabled) { return mapping.setVirtualWheel(enabled,configPath); }
    bool hasPhysicalSteering() const { return device>=0 && steer.id>=0; }

private:
    struct Axis { int id{-1}; float lo{}, hi{}; };
    bool inspect(int device, bool configure);
    ANativeActivity* activity;
    WheelMapping mapping;
    std::filesystem::path configPath;
    WheelCommandEdges navigation;
    Axis steer, throttle, brake, combined;
    Controls held;
    bool armed{}, haveMotion{};
    int device{-1};
    std::chrono::steady_clock::time_point nextPoll{};
};
}
