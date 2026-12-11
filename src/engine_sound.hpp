#pragma once
#include "pace_notes.hpp"
#include "radio_player.hpp"
#include "radio_region.hpp"
#include "mayhem.hpp"
#include <atomic>
#include <array>
#include <optional>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace fz {
class Game;
struct Controls;
// The simulation publishes telemetry and triggers. The device callback owns playback cursors.
class EngineSound {
public:
    explicit EngineSound(const std::filesystem::path& assets);
    void update(const Game&,const Controls&,bool driving);
    void render(float* samples,int frames);
    std::string_view radioTitle(float x,float z) const { return radio.trackTitle(static_cast<int>(radioRegionAt(x,z))); }
private:
    struct Clip {
        Clip(const std::filesystem::path&,bool looping);
        float next(float rate=1.f);
        void trigger() { cursor=0; }

        std::vector<std::int16_t> pcm;
        double cursor{};
        bool looping;
    };

    RadioPlayer radio;
    float musicDuck{1.f};
    enum Motor { Four, Five, Six, Eight, Diesel, MotorCount };
    std::array<Clip,MotorCount> engines;
    Clip engineLoad,v8Load,tires,wind,boost,thud,explosion;
    std::array<Clip,3> rolling;
    Clip shift,reverse;
    std::array<std::atomic<float>,3> rollTarget{};
    std::array<float,3> rollLevel{};
    std::atomic<int> selectedMotor{Four};
    std::atomic<float> treadRate{1.f},reverseTarget{},shiftCommand{};
    int previousGear{},previousModel{-1},playingMotor{Four},fadingMotor{Four};
    unsigned transmissionRun{};
    float motorBlend{1.f},reverseLevel{},shiftGain{},rollingRate{1.f};
    Clip rainRoof,applause;
    std::atomic<float> rainfall{},crowd{};
    float rainLevel{},crowdLevel{},nextCrowdCheck{};
    std::array<Clip,size_t(ContactMaterial::Count)> contactClips;
    std::array<std::atomic<float>,size_t(ContactMaterial::Count)> pendingContact{};
    std::array<float,size_t(ContactMaterial::Count)> contactGain{};
    unsigned lastContact{},contactRun{};
    void updateContacts(const Game&,bool driving);
    std::array<std::optional<Clip>,int(PaceVoice::Count)> voice;
    PaceNotes paceNotes;
    std::atomic<int> voiceCommand{};
    int speaking{}, following{};
    unsigned voiceRun{};
    void playVoice(int);
    std::atomic<float> pitch{1},pedal{},slip{},air{},jet{};
    std::atomic<bool> newKill{};
    std::atomic<float> newBlast{};
    std::atomic<bool> engineRunning{true};
    int lastKills{},lastExplosions{};
    float motorLevel{},blastGain{},motorRate{1},load{},skidLevel{},windLevel{},jetLevel{};
};
}
