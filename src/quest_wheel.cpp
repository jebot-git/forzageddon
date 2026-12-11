#include "quest_wheel.hpp"

#include <android/keycodes.h>
#include <android/log.h>
#include <initializer_list>

namespace fz {
namespace {
// NativeActivity's input thread can differ from the thread that created the Activity.
class LocalJava {
public:
    explicit LocalJava(JavaVM* vm) : vm(vm) {
        const auto status = vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
        if (status == JNI_EDETACHED) attached = vm->AttachCurrentThread(&env, nullptr) == JNI_OK;
        if (env) frame = env->PushLocalFrame(24) == JNI_OK;
    }
    ~LocalJava() {
        if (env && env->ExceptionCheck()) env->ExceptionClear();
        if (frame) env->PopLocalFrame(nullptr);
        if (attached) vm->DetachCurrentThread();
    }
    JNIEnv* get() const { return frame ? env : nullptr; }
private:
    JavaVM* vm;
    JNIEnv* env{};
    bool attached{}, frame{};
};
}

QuestWheel::QuestWheel(ANativeActivity* activity) : activity(activity), raw(activity) {
    mapping.steer = mapping.throttle = mapping.brake = -2; // Discover semantic axes from InputDevice.
    mapping.handbrake = AKEYCODE_BUTTON_A;
    mapping.boost = AKEYCODE_BUTTON_B;
    mapping.commandButtons = {AKEYCODE_BUTTON_X, AKEYCODE_BUTTON_Y, AKEYCODE_BUTTON_L1,
                              AKEYCODE_BUTTON_R1, AKEYCODE_BUTTON_START, AKEYCODE_BUTTON_L2, AKEYCODE_BUTTON_R2};
    mapping.throttleInvert = mapping.brakeInvert = false;
    if (activity->externalDataPath) {
        configPath=std::filesystem::path(activity->externalDataPath)/"wheel.cfg";
        mapping.load(configPath);
    }
    if (activity->internalDataPath) {
        configPath=std::filesystem::path(activity->internalDataPath)/"wheel.cfg";
        mapping.load(configPath);
    }
}

bool QuestWheel::inspect(int id, bool configure) {
    LocalJava scope(activity->vm);
    auto* env = scope.get();
    if (!env) return false;
    auto deviceClass = env->FindClass("android/view/InputDevice");
    if (!deviceClass) return false;
    auto getDevice = env->GetStaticMethodID(deviceClass, "getDevice", "(I)Landroid/view/InputDevice;");
    if (!getDevice) return false;
    auto input = env->CallStaticObjectMethod(deviceClass, getDevice, id);
    if (!input || env->ExceptionCheck()) return false;
    if (!configure) return true;
    auto sources = env->GetMethodID(deviceClass, "getSources", "()I");
    if (!sources || !(env->CallIntMethod(input, sources) & AINPUT_SOURCE_CLASS_JOYSTICK)) return false;
    if (!mapping.device.empty() || mapping.trace) {
        auto getName = env->GetMethodID(deviceClass, "getName", "()Ljava/lang/String;");
        if (!getName) return false;
        auto name = static_cast<jstring>(env->CallObjectMethod(input, getName));
        if (!name || env->ExceptionCheck()) return false;
        const char* chars = env->GetStringUTFChars(name, nullptr);
        if (!chars) return false;
        const bool matches = std::string(chars).find(mapping.device) != std::string::npos;
        if (mapping.trace && matches) __android_log_print(ANDROID_LOG_INFO, "FZWheel", "Device %d: %s", id, chars);
        env->ReleaseStringUTFChars(name, chars);
        if (!matches) return false;
    }
    auto rangeClass = env->FindClass("android/view/InputDevice$MotionRange");
    if (!rangeClass) return false;
    auto getRange = env->GetMethodID(deviceClass, "getMotionRange", "(II)Landroid/view/InputDevice$MotionRange;");
    auto min = env->GetMethodID(rangeClass, "getMin", "()F");
    auto max = env->GetMethodID(rangeClass, "getMax", "()F");
    if (!getRange || !min || !max) return false;
    const auto findAxis = [&](int candidate) {
        if (candidate < 0 || env->ExceptionCheck()) return Axis{};
        auto range = env->CallObjectMethod(input, getRange, candidate, AINPUT_SOURCE_JOYSTICK);
        if (!range || env->ExceptionCheck()) return Axis{};
        const float lo = env->CallFloatMethod(range, min);
        const float hi = env->CallFloatMethod(range, max);
        return hi > lo ? Axis{candidate, lo, hi} : Axis{};
    };
    const auto resolve = [&](int requested, std::initializer_list<int> defaults) {
        if (requested != -2) return findAxis(requested);
        for (int candidate : defaults) {
            Axis axis = findAxis(candidate);
            if (axis.id >= 0) return axis;
        }
        return Axis{};
    };
    steer = resolve(mapping.steer, {AMOTION_EVENT_AXIS_WHEEL, AMOTION_EVENT_AXIS_X});
    throttle = resolve(mapping.throttle, {AMOTION_EVENT_AXIS_GAS, AMOTION_EVENT_AXIS_THROTTLE, AMOTION_EVENT_AXIS_RTRIGGER});
    brake = resolve(mapping.brake, {AMOTION_EVENT_AXIS_BRAKE, AMOTION_EVENT_AXIS_LTRIGGER});
    combined = resolve(mapping.combined, {});
    if (mapping.trace) __android_log_print(ANDROID_LOG_INFO, "FZWheel", "steer %d, throttle %d, brake %d, combined %d", steer.id, throttle.id, brake.id, combined.id);
    return !env->ExceptionCheck() && (steer.id >= 0 || throttle.id >= 0 || brake.id >= 0 || combined.id >= 0);
}

void QuestWheel::pause() {
    raw.pause();
    held={};
    navigation={};
    armed=haveMotion=false;
}

void QuestWheel::clear() {
    pause();
    device=-1;
}

void QuestWheel::poll() {
    const bool previouslyRaw = raw.active();
    raw.poll();
    if (raw.active() != previouslyRaw) {
        device=-1;
        held={};
        navigation={};
        armed=haveMotion=false;
    }
    if (raw.active()) return;
    if (device < 0) return;
    const auto now = std::chrono::steady_clock::now();
    if (now < nextPoll) return;
    nextPoll = now + std::chrono::milliseconds(200);
    if (!inspect(device, false)) clear();
}

bool QuestWheel::event(const AInputEvent* event) {
    if (raw.active()) return false;
    const int id = AInputEvent_getDeviceId(event);
    if (id < 0 || (device >= 0 && id != device)) return false;
    const int source = AInputEvent_getSource(event);
    const int type = AInputEvent_getType(event);
    const bool motion = type == AINPUT_EVENT_TYPE_MOTION && (source & AINPUT_SOURCE_CLASS_JOYSTICK);
    const bool key = type == AINPUT_EVENT_TYPE_KEY && ((source & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD || id == device);
    if (!motion && !key) return false;
    if (device < 0 && (!motion || !inspect(id, true))) return false;
    device = id;
    if (motion) {
        const int action = AMotionEvent_getAction(event) & AMOTION_EVENT_ACTION_MASK;
        if (action == AMOTION_EVENT_ACTION_CANCEL) { clear(); return true; }
        if (!AMotionEvent_getPointerCount(event)) return false;
        const auto axis = [&](Axis a) {
            const float raw = AMotionEvent_getAxisValue(event, a.id, 0);
            return std::clamp(2.f * (raw - a.lo) / (a.hi - a.lo) - 1.f, -1.f, 1.f);
        };
        if (steer.id >= 0) held.steer = mapping.steering(axis(steer));
        if (mapping.combined >= 0) {
            if (combined.id >= 0) mapping.splitPedals(held, axis(combined));
        } else {
            if (throttle.id >= 0) held.throttle = mapping.pedal(axis(throttle), mapping.throttleInvert, mapping.throttleHalf);
            if (brake.id >= 0) held.brake = mapping.pedal(axis(brake), mapping.brakeInvert, mapping.brakeHalf);
        }
        const float hat=AMotionEvent_getAxisValue(event,AMOTION_EVENT_AXIS_HAT_Y,0);
        navigation.sample(7,hat<-.5f,armed);
        navigation.sample(8,hat>.5f,armed);
        haveMotion = true;
    } else {
        const int code = AKeyEvent_getKeyCode(event);
        const bool down = AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN && !(AKeyEvent_getFlags(event) & AKEY_EVENT_FLAG_CANCELED);
        bool recognized = code == mapping.handbrake || code == mapping.boost;
        for (size_t i = 0; i < mapping.commandButtons.size(); ++i) {
            if (code != mapping.commandButtons[i]) continue;
            recognized = true;
            navigation.sample(i, down, armed && AKeyEvent_getRepeatCount(event) == 0);
        }
        if(code==AKEYCODE_DPAD_UP || code==AKEYCODE_DPAD_DOWN){
            navigation.sample(code==AKEYCODE_DPAD_UP?7:8,down,armed && !AKeyEvent_getRepeatCount(event));
            recognized=true;
        }
        if (!recognized) return false;
        if (code == mapping.handbrake) held.handbrake = down;
        if (code == mapping.boost) held.boost = down;
    }
    armed = armed || (haveMotion && wheelReleased(held));
    return true;
}
}
