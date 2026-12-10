#include "engine_sound.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace fz {
namespace {
constexpr int sampleRate = 48000;
constexpr float tau = 2.f * std::numbers::pi_v<float>;

float advancePhase(float phase, float hz) {
    phase += hz / sampleRate;
    return phase >= 1.f ? phase - 1.f : phase;
}
}

void EngineSound::update(float engineRpm,float speedMps,float throttle,float wheelspin,bool boosting,int cumulativeCrashes,int cumulativeKills,int cylinders) {
    const float speed = std::clamp(std::abs(speedMps), 0.f, 100.f);
    const float loadNow = std::clamp(throttle, 0.f, 1.f);
    const float spin = std::clamp(wheelspin, 0.f, 1.f);
    // Each cylinder fires once per two crank revolutions.
    frequency = std::clamp(engineRpm,750.f,8500.f)*cylinders/120.f;
    pedal = loadNow;
    slip = spin;
    jet=boosting?1.f:0.f;
    air = std::min(speed / 48.f + (boosting ? 0.3f : 0.f), 1.f);
    if (cumulativeCrashes > lastCrashes) newCrash = true;
    if (cumulativeKills > lastKills) newKill = true;
    lastCrashes = cumulativeCrashes;
    lastKills = cumulativeKills;
}

void EngineSound::render(float* samples, int frames) {
    const float rpmTarget=frequency.load(std::memory_order_relaxed), loadTarget=pedal.load(std::memory_order_relaxed);
    const float skidTarget=slip.load(std::memory_order_relaxed), windTarget=air.load(std::memory_order_relaxed);
    const float jetTarget=jet.load(std::memory_order_relaxed);
    if (newCrash.exchange(false)) crash=1;
    if (newKill.exchange(false)) {thud=1; thudPhase=0;}
    for (int i = 0; i < frames; ++i) {
        rpm += 0.00027f * (rpmTarget - rpm);
        load += 0.0006f * (loadTarget - load);
        skid += 0.0007f * (skidTarget - skid);
        jetLevel+=.0015f*(jetTarget-jetLevel);
        wind += 0.00045f * (windTarget - wind);
        noiseState = noiseState * 1664525u + 1013904223u;
        const float noise = static_cast<float>(noiseState >> 8) * (2.f / 16777216.f) - 1.f;
        rumbleNoise += 0.06f * (noise - rumbleNoise);
        hissNoise += 0.38f * (noise - hissNoise);
        motorPhase = advancePhase(motorPhase, rpm);
        tirePhase = advancePhase(tirePhase, 700.f + 180.f * skid + 90.f * rumbleNoise);
        thudPhase = advancePhase(thudPhase, 47.f + 60.f * thud);
        const float motor = std::sin(tau * motorPhase) + 0.52f * std::sin(2.f * tau * motorPhase)
                          + 0.22f * std::sin(4.f * tau * motorPhase);
        const float tires = skid * (0.095f * std::sin(tau * tirePhase) + 0.22f * hissNoise);
        const float impact = crash * (0.45f * hissNoise + 0.9f * rumbleNoise)
                           + thud * (0.36f * std::sin(tau * thudPhase) + 0.3f * rumbleNoise);
        samples[i] = std::clamp(jetLevel*.20f*(noise-hissNoise) + motor * (0.047f + 0.065f * load) + tires
                                + 0.13f * wind * rumbleNoise + impact, -0.95f, 0.95f);
        crash = crash > 0.0001f ? crash * 0.99984f : 0.f;
        thud = thud > 0.0001f ? thud * 0.99972f : 0.f;
    }
}
} // namespace fz
