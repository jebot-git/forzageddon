#pragma once
#include <atomic>
#include <cstdint>

namespace fz {
// One producer updates driving telemetry, one device callback renders at 48 kHz.
class EngineSound {
public:
    void update(float engineRpm,float speedMps,float throttle,float wheelspin,bool boosting,int crashes,int kills,int cylinders);
    void render(float* samples,int frames);
private:
    std::atomic<float> frequency{31},pedal{},slip{},air{},jet{};
    std::atomic<bool> newCrash{},newKill{};
    int lastCrashes{},lastKills{};
    float rpm{31},load{},skid{},wind{},jetLevel{},motorPhase{},tirePhase{},thudPhase{},crash{},thud{};
    std::uint32_t noiseState{0xd160cf83u};
    float rumbleNoise{},hissNoise{};
};
}
