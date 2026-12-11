#pragma once

#include "quest_g29.hpp"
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
    WheelCommands commands() { return raw.active() ? raw.commands() : navigation.take(); }
    Controls controls() const { return raw.active() ? raw.controls() : (armed ? held : Controls{}); }
    void feedback(const Car& car,bool driving,bool impact) { raw.feedback(car,driving,impact); }
    void clear();
    void pause();
    bool virtualWheelEnabled() const { return mapping.virtualWheel; }
    bool setVirtualWheel(bool enabled) { return mapping.setVirtualWheel(enabled,configPath); }
    bool hasPhysicalSteering() const { return raw.active() || (device>=0 && steer.id>=0); }

private:
    struct Axis { int id{-1}; float lo{}, hi{}; };
    bool inspect(int device, bool configure);
    ANativeActivity* activity;
    QuestG29 raw;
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
