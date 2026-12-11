#include "audio.hpp"

#include <SDL.h>

namespace fz {
DriveAudio::DriveAudio(const std::filesystem::path& assets):synth(assets) {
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
}

DriveAudio::~DriveAudio() {
    if (device) SDL_CloseAudioDevice(device);
    if (initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void DriveAudio::update(const Game& game,const Controls& input,bool driving,bool inMenu) {
    if (!device) return;
    synth.update(game,input,driving);
    if (playing==inMenu) {
        playing=!inMenu;
        SDL_PauseAudioDevice(device,playing?0:1);
    }
}

void SDLCALL DriveAudio::callback(void* self, Uint8* bytes, int length) {
    static_cast<DriveAudio*>(self)->synth.render(reinterpret_cast<float*>(bytes),length/static_cast<int>(sizeof(float)));
}
}
