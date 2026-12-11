#pragma once

#include <SDL_audio.h>
#include "engine_sound.hpp"

namespace fz {

class DriveAudio {
public:
    explicit DriveAudio(const std::filesystem::path& assets);
    ~DriveAudio();
    DriveAudio(const DriveAudio&) = delete;
    DriveAudio& operator=(const DriveAudio&) = delete;

    std::string_view radioTitle(float x,float z) const { return synth.radioTitle(x,z); }
    void update(const Game&,const Controls&,bool driving,bool inMenu=false);

private:
    static void SDLCALL callback(void* self, Uint8* bytes, int length);
    EngineSound synth;

    SDL_AudioDeviceID device{};
    bool initialized{},playing{};
};

} // namespace fz
