#pragma once
#include "game.hpp"
#include <SDL.h>
#include <cstdlib>

namespace fz {
inline void loadDesktopGarage(Game& game) {
    if (const char* path=std::getenv("FZ_GARAGE_FILE")) { game.useGarageFile(path); return; }
    if (char* base=SDL_GetPrefPath("Cinder Vale","Forzageddon")) {
        game.useGarageFile(std::filesystem::u8path(base)/"garage.cfg");
        SDL_free(base);
    }
}
}
