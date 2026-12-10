#include "audio.hpp"

#include <SDL.h>

namespace fz {
DriveAudio::DriveAudio() {
    initialized = SDL_InitSubSystem(SDL_INIT_AUDIO) == 0;
    if (!initialized) return;
    SDL_AudioSpec format{};
    format.freq = 48000;
    format.format = AUDIO_F32SYS;
    format.channels = 1;
    format.samples = 512;
    format.callback = callback;
    format.userdata = this;
    device = SDL_OpenAudioDevice(nullptr, 0, &format, nullptr, 0);
    if (device) SDL_PauseAudioDevice(device, 0);
}

DriveAudio::~DriveAudio() {
    if (device) SDL_CloseAudioDevice(device);
    if (initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void DriveAudio::update(float engineRpm,float speedMps, float throttle, float wheelspin, bool boosting,
                        int cumulativeCrashes, int cumulativeKills,int cylinders) {
    if (!device) return;
    synth.update(engineRpm,speedMps,throttle,wheelspin,boosting,cumulativeCrashes,cumulativeKills,cylinders);
}

void SDLCALL DriveAudio::callback(void* self, Uint8* bytes, int length) {
    static_cast<DriveAudio*>(self)->synth.render(reinterpret_cast<float*>(bytes),length/static_cast<int>(sizeof(float)));
}
}
