#include "quest_g29.hpp"
#include <android/log.h>
#include <chrono>

namespace fz {
QuestG29::QuestG29(ANativeActivity* owner) : activity(owner) {
    for (const char* path : {owner->externalDataPath, owner->internalDataPath})
        if (path) input.mapping.load(std::filesystem::path(path) / "g29.cfg");
    if (owner->vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return;
    auto cls = env->GetObjectClass(owner->clazz);
    if (failed() || !cls) return;
    read = env->GetMethodID(cls,"pollG29","([B)I");
    if (!failed()) write = env->GetMethodID(cls,"setG29Output","([B)V");
    if (!failed()) resetSession = env->GetMethodID(cls,"resetG29","()V");
    env->DeleteLocalRef(cls);
    if (failed() || !read || !write || !resetSession) return;
    const auto buffer = [&](int n) -> jbyteArray {
        auto local = env->NewByteArray(n);
        if (!local) return nullptr;
        auto global = static_cast<jbyteArray>(env->NewGlobalRef(local));
        env->DeleteLocalRef(local);
        return global;
    };
    packet = buffer(64);
    if (!failed()) command = buffer(7);
    enabled = !failed() && packet && command;
}

bool QuestG29::failed() {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionDescribe();
    env->ExceptionClear();
    __android_log_print(ANDROID_LOG_ERROR,"FZG29","USB bridge disabled after Java exception");
    enabled = false;
    claimed = sending = false;
    input.reset();
    return true;
}

QuestG29::~QuestG29() {
    pause();
    if (packet) env->DeleteGlobalRef(packet);
    if (command) env->DeleteGlobalRef(command);
}

void QuestG29::disarm() {
    if (sending && enabled) {
        env->CallVoidMethod(activity->clazz, write, nullptr);
        failed();
    }
    sending = false;
    model.reset();
    input.reset();
}

void QuestG29::pause() {
    if (claimed && enabled) {
        env->CallVoidMethod(activity->clazz, resetSession);
        failed();
    }
    disarm();
    claimed = false;
    resuming = true;
}

void QuestG29::poll() {
    if (!enabled) return;
    if (resuming) {
        // Reports collected behind an XR overlay must not become menu presses.
        resuming = false;
        env->CallVoidMethod(activity->clazz, resetSession);
        if (failed()) return;
    }
    std::array<uint8_t,64> bytes{};
    for (int i=0; i<34; ++i) { // One reset marker, 32 queued packets and an empty read.
        const int n = env->CallIntMethod(activity->clazz, read, packet);
        if (failed()) return;
        if (n == -1) {
            if (claimed) disarm();
            claimed = false;
            return;
        }
        claimed = true;
        if (n == 0) return;
        if (n == -2) { disarm(); continue; }
        if (n < 0 || size_t(n) > bytes.size()) { disarm(); return; }
        env->GetByteArrayRegion(packet,0,n,reinterpret_cast<jbyte*>(bytes.data()));
        if (failed()) return;
        auto report = g29::decode(std::span(bytes).first(n));
        if (report) input.sample(*report);
        else disarm();
    }
}

void QuestG29::feedback(const Car& car, bool driving, bool impact) {
    if (!enabled || !claimed || !input.armed() || !driving || input.mapping.forceGain <= 0.f) {
        if (sending) {
            env->CallVoidMethod(activity->clazz,write,nullptr);
            failed();
            sending = false;
            model.reset();
        }
        return;
    }
    using namespace std::chrono;
    const auto now = static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    if (sending && !impact && now-lastSend < 33) return;
    const auto sample = model.sample(car,now,impact,input.mapping.forceGain,input.mapping.forceInvert);
    const auto out = g29::constantForce(sample.torque);
    env->SetByteArrayRegion(command,0,out.size(),reinterpret_cast<const jbyte*>(out.data()));
    if (failed()) return;
    env->CallVoidMethod(activity->clazz,write,command);
    if (failed()) return;
    lastSend = now;
    sending = true;
}
}
