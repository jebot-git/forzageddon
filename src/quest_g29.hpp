#pragma once

#include "g29_controls.hpp"
#include "wheel_feedback.hpp"
#include <android/native_activity.h>

namespace fz {
class QuestG29 {
public:
    explicit QuestG29(ANativeActivity* activity);
    ~QuestG29();
    QuestG29(const QuestG29&) = delete;
    QuestG29& operator=(const QuestG29&) = delete;
    void poll();
    void pause();
    void feedback(const Car& car, bool driving, bool impact);
    bool active() const { return claimed; }
    Controls controls() const { return input.controls(); }
    WheelCommands commands() { return input.commands(); }

private:
    ANativeActivity* activity;
    JNIEnv* env{};
    jmethodID read{}, write{}, resetSession{};
    jbyteArray packet{}, command{};
    bool enabled{}, claimed{}, sending{}, resuming{};
    G29Controls input;
    WheelFeedbackModel model;
    uint32_t lastSend{};
    bool failed();
    void disarm();
};
}
