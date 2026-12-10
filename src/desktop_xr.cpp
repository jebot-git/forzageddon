#include "desktop_xr.hpp"
#include "desktop_garage.hpp"
#include "xr64.hpp"

#include <iostream>
#include <stdexcept>

#if XR64_HAS_XR
#include "audio.hpp"
#include "world_renderer.hpp"
#include "wheel.hpp"
#include "map_navigation.hpp"
#include "xr.hpp"
#include "xr_view.hpp"
#include <SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>

namespace fz {
namespace {
using Clock = std::chrono::steady_clock;

struct SpectatorWindow {
    SDL_Window* window{};
    SDL_GLContext context{};
    bool video{};

    void open() {
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) throw std::runtime_error(SDL_GetError());
        video = true;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        window = SDL_CreateWindow("Forzageddon | OpenXR stereo mirror",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,
                                  1080,540,SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN|SDL_WINDOW_ALLOW_HIGHDPI|SDL_WINDOW_RESIZABLE);
        if (!window) throw std::runtime_error(SDL_GetError());
        context = SDL_GL_CreateContext(window);
        if (!context) throw std::runtime_error(SDL_GetError());
        SDL_GL_SetSwapInterval(0); // xrWaitFrame already paces the headset.
    }
    ~SpectatorWindow() {
        if (context) SDL_GL_DeleteContext(context);
        if (window) SDL_DestroyWindow(window);
        if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
};

float axis(float value) {
    constexpr float dead = .12f;
    return std::copysign(std::clamp((std::abs(value)-dead)/(1.f-dead),0.f,1.f),value);
}

int unavailable(bool strict, const std::string& reason) {
    if (strict) throw std::runtime_error("OpenXR: "+reason);
    std::cerr << "OpenXR unavailable (" << reason << "). Opening desktop mode.\n";
    return -1;
}
}

int playOpenXR(const std::filesystem::path& assets, Mode mode, bool strict, int frameLimit, const Environment& initialEnvironment, int route, int garage, bool startMap) {
    SpectatorWindow mirror;
    avp::XR headset;
    try {
        mirror.open();
        headset.initialize(mirror.window);
    } catch (const std::exception& e) {
        return unavailable(strict,e.what());
    }
    SDL_ShowWindow(mirror.window);
    std::cout << "Forzageddon stereo | " << headset.description() << '\n';
    Scene scene(assets);
    WorldRenderer geometry(scene.environment());
    Game game;
    loadDesktopGarage(game);
    game.start(mode,route);
    if (garage>=0 && !game.travelToGarage(garage)) throw std::invalid_argument("Unknown garage");
    game.environment=initialEnvironment;
    Wheel wheel;
    DriveAudio audio;
    HudOptions hud{.help=startMap,.vr=true,.touch=true};
    if (startMap) {
        game.garagePage=Game::GaragePage::Map;
        game.mapSelection=game.activeRaceSite();
    }
    SeatedView seat;
    avp::Tracking previous{};
    constexpr double tick = 1./120;
    double accumulator = 0;
    XrTime lastDisplayTime = 0;
    const auto start = Clock::now();
    int presented = 0;
    bool centerRequested = false;
    bool closing = false;
    auto mapAction=[&](bool pressed) {
        if (!pressed || game.garagePage!=Game::GaragePage::Map || !activateMapDestination(game)) return false;
        hud.help=false; accumulator=0; return true;
    };
    auto interact=[&]() {
        auto action=game.interact();
        if (action==SiteAction::Garage) hud.help=true;
    };
    while (!closing && (!frameLimit || presented < frameLimit)) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT || (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE))
                closing = true;
            if (event.type != SDL_KEYDOWN || event.key.repeat) continue;
            const auto key=event.key.keysym.scancode;
            if (game.handleEventPanel(key==SDL_SCANCODE_RETURN,key==SDL_SCANCODE_ESCAPE || key==SDL_SCANCODE_F)) continue;
            switch (event.key.keysym.scancode) {
            case SDL_SCANCODE_ESCAPE: if (hud.help) hud.help=false; else closing=true; break;
            case SDL_SCANCODE_G:
            case SDL_SCANCODE_H: hud.help=!hud.help; break;
            case SDL_SCANCODE_B:
                hud.help=!(hud.help && game.garagePage==Game::GaragePage::Map);
                game.garagePage=hud.help?Game::GaragePage::Map:Game::GaragePage::Workshop;
                break;
            case SDL_SCANCODE_N: if (!hud.help) game.nextEvent(); break;
            case SDL_SCANCODE_TAB: if (hud.help) game.nextGaragePage(); else hud.showScores=!hud.showScores; break;
            case SDL_SCANCODE_Q: game.paddles(hud.help,true,false); break;
            case SDL_SCANCODE_E: game.paddles(hud.help,false,true); break;
            case SDL_SCANCODE_Y: game.environment.cycleWeather(); break;
            case SDL_SCANCODE_T: game.environment.cycleTime(); break;
            case SDL_SCANCODE_M: game.toggleShifting(); break;
            case SDL_SCANCODE_DOWN: if (hud.help) game.selectTune(1); break;
            case SDL_SCANCODE_UP: if (hud.help) game.selectTune(-1); break;
            case SDL_SCANCODE_RIGHT: if (hud.help) game.adjustTune(1); break;
            case SDL_SCANCODE_LEFT: if (hud.help) game.adjustTune(-1); break;
            case SDL_SCANCODE_C: centerRequested=true; break;
            case SDL_SCANCODE_4: if (hud.help) game.browseCar(-1); break;
            case SDL_SCANCODE_1: if (hud.help) game.service(true,false,false); else game.pinEvent(Mode::Circuit); break;
            case SDL_SCANCODE_2: if (hud.help) game.service(false,true,false); else game.pinEvent(Mode::Rally); break;
            case SDL_SCANCODE_3: if (hud.help) game.service(false,false,true); else game.pinEvent(Mode::Junction); break;
            case SDL_SCANCODE_F: if (!hud.help) game.requestLeave(); break;
            case SDL_SCANCODE_RETURN: if (hud.help) mapAction(true); else interact(); break;
            case SDL_SCANCODE_R: if (!hud.help) game.recover(); break;
            default: break;
            }
        }
        if (closing) break;
        bool running = false;
        try {
            running = headset.beginFrame();
        } catch (const std::exception& e) {
            if (!presented) return unavailable(strict,e.what());
            throw;
        }
        if (!running) {
            if (!presented) return unavailable(strict,"session ended before the first stereo frame");
            break;
        }
        const auto& tracking = headset.tracking();
        const auto timing = headset.frameTiming();
        const bool active = headset.focused() && tracking.headValid;
        if (active) {
            bool cycle=tracking.facePrimary[0] && !previous.facePrimary[0];
            bool recover=tracking.faceSecondary[0] && !previous.faceSecondary[0];
            bool replay=tracking.inventory && !previous.inventory;
            if (!game.handleEventPanel(replay,(tracking.menu && !previous.menu) || cycle || recover)) {
                if (tracking.menu && !previous.menu) hud.help=!hud.help;
                if (hud.help) { if (!mapAction(replay)) game.service(cycle,recover,replay); }
                else if (cycle) game.nextEvent();
                else if (replay) interact();
                else if (recover) game.recover();
            }
            if (tracking.recenter && !previous.recenter) {
                if (hud.help) game.nextGaragePage();
                else centerRequested=true;
            }
        }
        if (tracking.headValid && (!seat.ready() || centerRequested)) {
            seat.recenter(headset.headPose());
            centerRequested=false;
        }
        Controls input{};
        if (active) {
            const Uint8* keys=SDL_GetKeyboardState(nullptr);
            input.steer = float(keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT])
                        - float(keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT]);
            input.throttle = keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP] || tracking.triggerHeld[1];
            input.brake = keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN] || tracking.triggerHeld[0];
            float pedal = axis(tracking.turn.y);
            input.throttle = std::max(input.throttle,pedal);
            input.brake = std::max(input.brake,-pedal);
            if (!input.steer) input.steer = axis(tracking.move.x);
            input.handbrake = keys[SDL_SCANCODE_SPACE] || tracking.facePrimary[1];
            input.boost = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT] || tracking.faceSecondary[1];
        }
        input = mergeControls(input,wheel.sample(active));
        const auto buttons = wheel.commands();
        if (!game.handleEventPanel(buttons.restart,buttons.guide || buttons.cycle || buttons.recover)) {
            if (buttons.guide) hud.help=!hud.help;
            if (hud.help) { if (!mapAction(buttons.restart)) game.service(buttons.cycle,buttons.recover,buttons.restart); }
            else if (buttons.cycle) game.nextEvent();
            else if (buttons.restart) interact();
            else if (buttons.recover) game.recover();
        }
        game.garageButtons(active && hud.help,input.handbrake,input.boost);
        if (active) game.paddles(hud.help,buttons.shiftDown||(tracking.squeezeHeld[0]&&!previous.squeezeHeld[0]),
                                          buttons.shiftUp||(tracking.squeezeHeld[1]&&!previous.squeezeHeld[1]));
        if (buttons.recenter) {
            if (hud.help) game.nextGaragePage();
            else if (tracking.headValid) seat.recenter(headset.headPose());
        }
        int crashes=game.mayhem.score.crashes;
        bool wasTotalled=game.car.damage.totalled;
        if (active && !hud.help && !game.eventPanelOpen() && lastDisplayTime) {
            accumulator += std::clamp(double(timing.predictedDisplayTime-lastDisplayTime)*1.e-9,0.,.125);
            while (accumulator >= tick) {
                game.step(input,float(tick));
                accumulator -= tick;
            }
        } else {
            accumulator=0;
        }
        previous=tracking;
        lastDisplayTime=timing.predictedDisplayTime;
        if (!wasTotalled && game.car.damage.totalled) headset.haptic(.7f,120);
        else if (game.mayhem.score.crashes > crashes) headset.haptic(.4f,65);
        bool driving = active && !hud.help && !game.eventPanelOpen();
        audio.update(game,input,driving);
        const auto cockpit=seatCamera(game);
        if (tracking.headValid) geometry.update(scene,cockpit,game,hud);
        int eyes = 0;
        try {
            headset.endFrame([&](const XrView& view,int,int width,int height) {
                geometry.draw(seat.projection(cockpit,view),width,height);
                ++eyes;
            },true);
        } catch (const std::exception& e) {
            if (!presented) return unavailable(strict,e.what());
            throw;
        }
        if (eyes == 2) {
            SDL_GL_SwapWindow(mirror.window);
            ++presented;
        } else if (!presented && Clock::now()-start > std::chrono::seconds(10)) {
            return unavailable(strict,"runtime supplied no tracked stereo views within ten seconds");
        } else if (!timing.predictedDisplayTime) {
            SDL_Delay(8); // Session startup and standby do not call xrWaitFrame.
        }
    }
    return 0;
}
}
#else
namespace fz {
int playOpenXR(const std::filesystem::path&, Mode, bool strict, int, const Environment&, int, int, bool) {
    if (strict) throw std::runtime_error("This build of XR64 lacks OpenXR support");
    return -1;
}
}
#endif
