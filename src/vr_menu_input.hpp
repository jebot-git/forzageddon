#pragma once

#include "game.hpp"

namespace fz {
// X opens a nearby site, changes service pages, or joins an offered multiplayer race.
// Otherwise it retains its navigation, replay and event-cycle bindings.
inline void routeTouchX(const Game& game,bool menuOpen,bool& cycle,bool& page,bool& interact) {
    if (!cycle || menuOpen || game.replayPlaying()) return;
    if (game.panelOpen() || (game.offeredRace()>=0 && game.onlineAvailable &&
                             isTakedownRace(raceSites().at(game.offeredRace()).mode))) {
        page=true;
        cycle=false;
    } else if (game.mode==Mode::Roam && !game.eventPanelOpen() &&
               (game.nearbyGarage()>=0 || game.nearbyRaceSite()>=0)) {
        interact=true;
        cycle=false;
    }
}

// Touch face buttons and triggers also drive the car. Observe them in both contexts
// so a press belongs to the screen on which it began.
class VrMenuInput {
    struct Button {
        bool held{true}, suppressDrive{true}, wasPressed{};
        bool sample(float level, bool menu, bool entering) {
            if (entering && wasPressed) held=true;
            wasPressed=level>.12f;
            if (level <= .12f) { held = suppressDrive = false; return false; }
            if (menu) suppressDrive = true;
            if (level < .55f || held) return false;
            held = true;
            return menu;
        }
    };
    Button a, b, right, left;
    bool inMenu{};
public:
    struct Result {
        bool accept{}, back{}, handbrake{}, boost{};
        float throttle{}, brake{};
    };
    Result sample(bool menu, bool primary, bool secondary, float gas, float stop) {
        const bool entering=menu && !inMenu;
        inMenu=menu;
        const bool aPress = a.sample(primary,menu,entering), bPress = b.sample(secondary,menu,entering);
        const bool rightPress = right.sample(gas,menu,entering), leftPress = left.sample(stop,menu,entering);
        const bool back = bPress || leftPress;
        return {!back && (aPress || rightPress), back,
                primary && !a.suppressDrive, secondary && !b.suppressDrive,
                right.suppressDrive ? 0.f : gas, left.suppressDrive ? 0.f : stop};
    }
};
}
