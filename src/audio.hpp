#pragma once

#include <SDL_audio.h>
#include "engine_sound.hpp"

namespace fz {

class DriveAudio {
public:
    DriveAudio();
    ~DriveAudio();
    DriveAudio(const DriveAudio&) = delete;
    DriveAudio& operator=(const DriveAudio&) = delete;

    void update(const Game&,const Controls&,bool driving);

private:
    static void SDLCALL callback(void* self, Uint8* bytes, int length);
    EngineSound synth;

    SDL_AudioDeviceID device{};
    bool initialized{};
};

} // namespace fz
