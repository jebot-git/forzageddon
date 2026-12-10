#pragma once
#include <atomic>
#include <cstdint>

namespace fz {
class Game;
struct Controls;
// One producer updates driving telemetry, one device callback renders at 48 kHz.
class EngineSound {
public:
    void update(const Game&,const Controls&,bool driving);
    void render(float* samples,int frames);
private:
    std::atomic<float> frequency{31},pedal{},slip{},air{},jet{};
    std::atomic<bool> newCrash{},newKill{};
    std::atomic<float> newBlast{};
    std::atomic<bool> engineRunning{true};
    int lastCrashes{},lastKills{},lastExplosions{};
    float motorLevel{1},blast{},blastPhase{},blastNoise{};
    float rpm{31},load{},skid{},wind{},jetLevel{},motorPhase{},tirePhase{},thudPhase{},crash{},thud{};
    std::uint32_t noiseState{0xd160cf83u};
    float rumbleNoise{},hissNoise{};
};
}
