#include "desktop_xr.hpp"
#include "desktop_garage.hpp"
#include "online_drive.hpp"
#include "menu_sdl.hpp"
#include "xr64.hpp"

#include <iostream>
#include <stdexcept>

#if XR64_HAS_XR
#include "audio.hpp"
#include "desktop_preview.hpp"
#ifdef _WIN32
#include "windows_gl.hpp"
#endif
#include "world_renderer.hpp"
#include "wheel.hpp"
#include "map_navigation.hpp"
#include "xr.hpp"
#include "xr_view.hpp"
#include "virtual_wheel.hpp"
#include "vr_menu_input.hpp"
#include <SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <numeric>
#include <vector>

namespace fz {
namespace {
using Clock = std::chrono::steady_clock;

struct SpectatorWindow {
    SDL_Window* window{};
    SDL_GLContext context{},renderContext{};
    SDL_Window* renderWindow{};
    DesktopPreview preview;
    bool asynchronous{},video{};

    void open() {
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) throw std::runtime_error(SDL_GetError());
        video = true;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        window = SDL_CreateWindow("Forzageddon | OpenXR mirror",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,
                                  720,792,SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN|SDL_WINDOW_ALLOW_HIGHDPI|SDL_WINDOW_RESIZABLE);
        if (!window) throw std::runtime_error(SDL_GetError());
        context = SDL_GL_CreateContext(window);
        if (!context) throw std::runtime_error(SDL_GetError());
#ifdef _WIN32
        initializeWindowsGL();
#endif
        SDL_GL_SetSwapInterval(0); // xrWaitFrame already paces the headset.
        if(std::strcmp(SDL_GetCurrentVideoDriver(),"wayland")==0) startWaylandPreview();
    }
    void startWaylandPreview() {
        // Both contexts must have their own Wayland EGL surface. Keep the
        // OpenXR binding current on this thread's hidden window throughout play.
        renderWindow=SDL_CreateWindow("Forzageddon OpenXR context",SDL_WINDOWPOS_UNDEFINED,SDL_WINDOWPOS_UNDEFINED,
                                      16,16,SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN);
        if(!renderWindow) return;
        SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT,1);
        renderContext=SDL_GL_CreateContext(renderWindow);
        SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT,0);
        if(renderContext && preview.start(window,context)) {
            asynchronous=true;
            return;
        }
        if(SDL_GL_MakeCurrent(window,context)!=0) throw std::runtime_error(SDL_GetError());
        if(renderContext) SDL_GL_DeleteContext(renderContext);
        SDL_DestroyWindow(renderWindow);
        renderContext=nullptr;
        renderWindow=nullptr;
    }
    SDL_Window* headsetWindow() const { return renderWindow?renderWindow:window; }
    bool blitEye(int eyeWidth,int eyeHeight) {
        int width{},height{};
        SDL_GL_GetDrawableSize(window,&width,&height);
        if(width<=0 || height<=0) return false;
        if(asynchronous) return preview.capture(eyeWidth,eyeHeight,width,height);
        GLint source{},readTarget{};
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&source);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&readTarget);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,source);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
        const float scale=std::min(float(width)/eyeWidth,float(height)/eyeHeight);
        const int w=int(eyeWidth*scale),h=int(eyeHeight*scale);
        const int x=(width-w)/2,y=(height-h)/2;
        if(w!=width || h!=height) {
            constexpr GLfloat black[]{0,0,0,1};
            glClearBufferfv(GL_COLOR,0,black);
        }
        glBlitFramebuffer(0,0,eyeWidth,eyeHeight,x,y,x+w,y+h,GL_COLOR_BUFFER_BIT,GL_LINEAR);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,readTarget);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,source);
        return true;
    }
    void present() { if(!asynchronous) SDL_GL_SwapWindow(window); }
    ~SpectatorWindow() {
        preview.stop();
        if (renderContext) SDL_GL_DeleteContext(renderContext);
        if (renderWindow) SDL_DestroyWindow(renderWindow);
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

int playOpenXR(const std::filesystem::path& assets, Mode mode, bool strict, int frameLimit, const Environment& initialEnvironment, int route, int garage, bool startMap, bool startMenu, bool startService, bool startOnline) {
    SpectatorWindow mirror;
    avp::XR headset;
    try {
        mirror.open();
        headset.initialize(mirror.headsetWindow());
    } catch (const std::exception& e) {
        return unavailable(strict,e.what());
    }
    SDL_ShowWindow(mirror.window);
    std::cout << "Forzageddon stereo | " << headset.description() << '\n';
    Scene scene(assets);
    WorldRenderer geometry(scene,assets);
    Game game;
    loadDesktopGarage(game);
    game.start(mode,route);
    if (garage>=0 && !game.travelToGarage(garage)) throw std::invalid_argument("Unknown garage");
    game.environment=initialEnvironment;
    Wheel wheel;
    DriveAudio audio(assets);
    HudOptions hud{.vr=true,.touch=true};
    if(startService)game.openPanel(Game::GaragePage::Workshop);
    if (startMap) {
        game.openPanel(Game::GaragePage::Map);
        game.mapSelection=game.activeRaceSite();
    }
    MainMenu menu(startMenu,true);
    OnlineDrive online;
    bool textInput=false;
    if(startOnline)online.start(MainMenu::defaultEndpoint(game));
    menu.trackedWheel=wheel.virtualWheelEnabled();
    SeatedView seat;
    VirtualWheel virtualWheel;
    VrMenuInput menuInput;
    avp::Tracking previous{};
    constexpr double tick = 1./120;
    double accumulator = 0;
    XrTime lastDisplayTime = 0;
    const auto start = Clock::now();
    int presented = 0;
    Clock::time_point lastPresent{},nextMirror{};
    std::vector<double> frameTimes,appTimes;
    constexpr int warmupFrames=30;
    bool centerRequested = false;
    bool closing = false;
    auto selectMenu=[&]{
        switch(menu.choose(game,online)){
        case MenuAction::Drive: break;
        case MenuAction::Workshop: game.openPanel(Game::GaragePage::Workshop,true); break;
        default: break;
        case MenuAction::Radio: game.toggleRadio(); break;
        case MenuAction::Steering:
            menu.trackedWheel=!menu.trackedWheel;
            menu.saved=wheel.setVirtualWheel(menu.trackedWheel);
            break;
        case MenuAction::Quit: closing=true; break;
        }
    };
    auto mapAction=[&](bool pressed) {
        if (!pressed || game.garagePage!=Game::GaragePage::Map || !game.confirmMap()) return false;
        accumulator=0; return true;
    };
    auto interact=[&]() {
        game.interact();
    };
    while (!closing && (!frameLimit || presented < frameLimit)) {
        menu.refreshPlayback(game);
        const bool menuFrame=menu.open(),panelFrame=game.panelOpen();
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT || (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE))
                closing = true;
            if(handleMenuText(menu,event))continue;
            if (event.type != SDL_KEYDOWN || event.key.repeat) continue;
            const auto key=event.key.keysym.scancode;
            if(menu.open()){
                if(key==SDL_SCANCODE_UP)menu.move(-1);
                if(key==SDL_SCANCODE_DOWN)menu.move(1);
                if(key==SDL_SCANCODE_RETURN)selectMenu();
                if(key==SDL_SCANCODE_ESCAPE && !menu.cancel())closing=true;
                continue;
            }
            if(menuFrame)continue;
                if(menu.playbackInput(game,key==SDL_SCANCODE_SPACE || key==SDL_SCANCODE_RETURN,key==SDL_SCANCODE_ESCAPE,
                                      int(key==SDL_SCANCODE_RIGHT)-int(key==SDL_SCANCODE_LEFT)))continue;
            if (!game.panelOpen() && online.eventInput(game,key==SDL_SCANCODE_RETURN,key==SDL_SCANCODE_ESCAPE || key==SDL_SCANCODE_F,key==SDL_SCANCODE_TAB)) continue;
            switch (event.key.keysym.scancode) {
            case SDL_SCANCODE_ESCAPE: menu.back(game); break;
            case SDL_SCANCODE_G: menu.shortcut(game,Game::GaragePage::Workshop); break;
            case SDL_SCANCODE_H: menu.shortcut(game,Game::GaragePage::Guide); break;
            case SDL_SCANCODE_B:
                menu.shortcut(game,Game::GaragePage::Map);
                break;
            case SDL_SCANCODE_N: if (!game.panelOpen()) game.nextEvent(); break;
            case SDL_SCANCODE_TAB: if (game.panelOpen()) game.nextGaragePage(); break;
            case SDL_SCANCODE_Q: game.paddles(game.panelOpen(),true,false); break;
            case SDL_SCANCODE_E: game.paddles(game.panelOpen(),false,true); break;
            case SDL_SCANCODE_Y: if (game.sharedRace.phase==OnlineRacePhase::None && (!game.panelOpen() || game.garagePage==Game::GaragePage::Guide)) game.environment.cycleWeather(); break;
            case SDL_SCANCODE_T: if (game.sharedRace.phase==OnlineRacePhase::None && (!game.panelOpen() || game.garagePage==Game::GaragePage::Guide)) game.environment.cycleTime(); break;
            case SDL_SCANCODE_M: if (!game.panelOpen() || (game.workshopOpen() && !game.browsingLocked())) game.toggleShifting(); break;
            case SDL_SCANCODE_DOWN: if (game.panelOpen()) game.selectTune(1); break;
            case SDL_SCANCODE_UP: if (game.panelOpen()) game.selectTune(-1); break;
            case SDL_SCANCODE_RIGHT: if (game.panelOpen()) game.adjustTune(1); break;
            case SDL_SCANCODE_LEFT: if (game.panelOpen()) game.adjustTune(-1); break;
            case SDL_SCANCODE_C: centerRequested=true; break;
            case SDL_SCANCODE_4: if (game.workshopOpen() || (game.panelOpen() && game.garagePage==Game::GaragePage::Career)) game.browseCar(-1); break;
            case SDL_SCANCODE_1: if (game.panelOpen()) game.service(true,false,false); else game.pinEvent(Mode::Circuit); break;
            case SDL_SCANCODE_2: if (game.panelOpen()) game.service(false,true,false); else game.pinEvent(Mode::Rally); break;
            case SDL_SCANCODE_3: if (game.panelOpen()) game.service(false,false,true); else game.pinEvent(Mode::Junction); break;
            case SDL_SCANCODE_F: if (!game.panelOpen()) game.requestLeave(); break;
            case SDL_SCANCODE_RETURN: if (game.panelOpen()) mapAction(true); else interact(); break;
            case SDL_SCANCODE_R: if (!game.panelOpen()) game.recover(); break;
            default: break;
            }
        }
        if (closing) break;
        bool running = false;
        try {
            running = headset.beginFrame(frameLimit>0);
        } catch (const std::exception& e) {
            if (!presented) return unavailable(strict,e.what());
            throw;
        }
        if (!running) {
            if (!presented) return unavailable(strict,"session ended before the first stereo frame");
            break;
        }
        const auto workStart=Clock::now();
        const auto& tracking = headset.tracking();
        const auto timing = headset.frameTiming();
        const bool active = headset.focused() && tracking.headValid;
        if (!active) menuInput={};
        const bool ui=menuFrame || panelFrame || menu.open() || game.panelOpen() || game.eventPanelOpen() || game.replayPlaying();
        const auto touchButtons=active ? menuInput.sample(ui,tracking.facePrimary[1],tracking.faceSecondary[1],
                                                          tracking.triggerHeld[1],tracking.triggerHeld[0]) : VrMenuInput::Result{};
        if (active) {
            bool cycle=tracking.facePrimary[0] && !previous.facePrimary[0];
            bool recover=tracking.faceSecondary[0] && !previous.faceSecondary[0];
            bool replay=touchButtons.accept || (tracking.inventory && !previous.inventory);
            const bool back=touchButtons.back || (tracking.menu && !previous.menu);
            bool page=tracking.recenter && !previous.recenter;
            const bool offer=game.offeredRace()>=0;
            routeTouchX(game,menu.open(),cycle,page,replay);
            if(menu.open()){
                if(cycle)menu.move(-1);
                if(recover)menu.move(1);
                menu.stick(tracking.move.y,tracking.move.x);
                if(back)menu.cancel();
                else if(replay)selectMenu();
            } else if (!menuFrame && !menu.playbackInput(game,replay,back,int(recover)-int(cycle)) && (game.panelOpen() || !online.eventInput(game,replay,back || cycle || recover,page))) {
                if(back)menu.back(game);
                else if (game.panelOpen()) { if (!mapAction(replay)) game.service(cycle,recover,replay); }
                else if (cycle) game.nextEvent();
                else if (replay) interact();
                else if (recover) game.recover();
            }
            if (page && !offer && !back && !menuFrame && !menu.open() && !game.replayPlaying()) {
                if (game.panelOpen()) game.nextGaragePage();
                else centerRequested=true;
            }
        }
        if (tracking.headValid && (!seat.ready() || centerRequested)) {
            seat.recenter(headset.headPose());
            virtualWheel.reset();
            virtualWheel.shift(0.f,false);
            centerRequested=false;
        }
        Controls input{};
        if (active) {
            const Uint8* keys=SDL_GetKeyboardState(nullptr);
            input.steer = float(keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT])
                        - float(keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT]);
            input.throttle = keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP] || touchButtons.throttle;
            input.brake = keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN] || touchButtons.brake;
            float pedal = axis(tracking.turn.y);
            input.throttle = std::max(input.throttle,pedal);
            input.brake = std::max(input.brake,-pedal);
            if (!input.steer) input.steer = axis(tracking.move.x);
            input.handbrake = keys[SDL_SCANCODE_SPACE] || touchButtons.handbrake;
            input.boost = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT] || touchButtons.boost;
        }
        const auto physicalInput=wheel.sample(active,wheel.virtualWheelEnabled());
        const auto buttons=menu.wheel(physicalInput,wheel.commands(),active,game,wheel.hasPhysicalSteering());
        const bool wheelOffer=game.offeredRace()>=0;
        if(menu.open() && active){
            if(buttons.cycle || buttons.shiftDown || buttons.menuUp)menu.move(-1);
            if(buttons.recover || buttons.shiftUp || buttons.menuDown)menu.move(1);
            if(buttons.guide)menu.cancel();
            else if(buttons.restart)selectMenu();
        } else if (!menuFrame && !menu.playbackInput(game,buttons.restart,buttons.guide,int(buttons.shiftUp)-int(buttons.shiftDown)) && (game.panelOpen() || !online.eventInput(game,buttons.restart,buttons.guide || buttons.cycle || buttons.recover,buttons.recenter))) {
            if(buttons.guide){ menu.back(game); }
            if (game.panelOpen()) { if (!mapAction(buttons.restart)) game.service(buttons.cycle,buttons.recover,buttons.restart); }
            else if (buttons.cycle) game.nextEvent();
            else if (buttons.restart) interact();
            else if (buttons.recover) game.recover();
        }
        if (buttons.recenter && !wheelOffer) {
            if (game.panelOpen()) game.nextGaragePage();
            else if (tracking.headValid) {
                seat.recenter(headset.headPose());
                virtualWheel.reset();
                virtualWheel.shift(0.f,false);
            }
        }
        const bool virtualMode=wheel.virtualWheelEnabled();
        const bool physicalSteering=wheel.hasPhysicalSteering();
        const bool drivingInput=active && !panelFrame && !menuFrame && !menu.open() && !game.panelOpen() && !game.eventPanelOpen();
        const bool useVirtual=virtualMode && drivingInput && seat.ready() && !physicalSteering;
        if(virtualMode && drivingInput && physicalSteering) input.steer=0.f;
        const auto [seatRightX,seatRightZ]=seat.seatRightXZ();
        std::array<TrackedGrip,2> grips{};
        for(size_t hand=0;hand<grips.size();++hand) {
            const auto p=tracking.grips[hand].position;
            grips[hand]={p.x,p.y,p.z,tracking.gripValid[hand],tracking.squeezeHeld[hand]};
        }
        if(const auto steer=virtualWheel.steer(grips,seatRightX,seatRightZ,useVirtual,seat.wheelHub(game.car.modelIndex))) input.steer=*steer;
        const int trackedShift=virtualWheel.shift(tracking.move.y,useVirtual);
        input=mergeControls(input,physicalInput);
        if(active && game.workshopOpen()) {
            game.workshopSticks(tracking.move.y,tracking.turn.x);
            const Uint8* keys=SDL_GetKeyboardState(nullptr);
            const float desktop=float(keys[SDL_SCANCODE_D])-float(keys[SDL_SCANCODE_A]);
            const float steer=desktop!=0?desktop:(std::abs(physicalInput.steer)>.08f?physicalInput.steer:axis(tracking.move.x));
            game.rotateShowroom(steer*1.7f*float(std::clamp(double(timing.predictedDisplayPeriod)*1.e-9,0.,.1)));
        }
        game.garageButtons(active && !menuFrame && !menu.open() && game.panelOpen(),input.handbrake,input.boost);
        if(active && !menuFrame && !menu.open() && !game.replayPlaying()) {
            const bool gripPaddles=game.panelOpen() || !virtualMode || physicalSteering;
            game.paddles(game.panelOpen(),buttons.shiftDown || trackedShift<0 ||
                         (gripPaddles && tracking.squeezeHeld[0] && !previous.squeezeHeld[0]),
                         buttons.shiftUp || trackedShift>0 ||
                         (gripPaddles && tracking.squeezeHeld[1] && !previous.squeezeHeld[1]));
        }
        int crashes=game.mayhem.score.crashes;
        bool wasTotalled=game.car.damage.totalled;
        if (active && !panelFrame && !menuFrame && !menu.open() && !game.panelOpen() && !game.eventPanelOpen() && lastDisplayTime) {
            accumulator += std::clamp(double(timing.predictedDisplayTime-lastDisplayTime)*1.e-9,0.,.125);
            while (accumulator >= tick) {
                const bool playback=game.replayPlaying();
                game.step(input,float(tick));
                if(playback && !game.replayPlaying()){menu.refreshPlayback(game);accumulator=0;break;}
                accumulator -= tick;
            }
        } else {
            accumulator=0;
        }
        previous=tracking;
        lastDisplayTime=timing.predictedDisplayTime;
        if (!game.replayPlaying() && !wasTotalled && game.car.damage.totalled) headset.haptic(.7f,120);
        else if (!game.replayPlaying() && game.mayhem.score.crashes > crashes) headset.haptic(.4f,65);
        bool driving = !game.replayPlaying() && active && !panelFrame && !menuFrame && !menu.open() && !game.panelOpen() && !game.eventPanelOpen();
        online.update(game,driving);
        syncMenuText(menu,textInput);
        if(menu.open()){menu.connected=online.enabled();menu.onlineDetail=online.status();}
        wheel.feedback(game.car,driving,game.mayhem.score.crashes>crashes || (!wasTotalled && game.car.damage.totalled));
        audio.update(game,input,driving,menu.open());
        if(menu.open())menu.radioTitle=audio.radioTitle(game.car.x,game.car.z);
        hud.help=game.panelOpen();
        hud.menu=menu.open()?&menu:nullptr;
        hud.virtualWheel=virtualMode;
        const auto cockpit=(game.replayPlaying() || game.crashShotActive())?replayCamera(game,1.f):seatCamera(game);
        if (tracking.headValid) {
            const auto view=seat.headCamera(cockpit,headset.headPose());
            geometry.update(scene,cockpit,game,hud,&view);
        }
        // A desktop preview can wait on the desktop compositor. Keep it at
        // 30 Hz so that a slower monitor does not pace every headset frame.
        const auto mirrorTime=Clock::now();
        const bool updateMirror=mirrorTime>=nextMirror && !(SDL_GetWindowFlags(mirror.window)&SDL_WINDOW_MINIMIZED);
        bool captured=false;
        int eyes = 0;
        try {
            headset.endFrame([&](const XrView& view,int eye,int width,int height) {
                const auto seatProjection=seat.projectionForSeat(view);
                geometry.draw(seat.projection(cockpit,view),width,height,&seatProjection);
                online.recordDraws(geometry.stats().onlineDrawn);
                if(eye==0 && updateMirror) captured=mirror.blitEye(width,height);
                ++eyes;
            },false);
        } catch (const std::exception& e) {
            if (!presented) return unavailable(strict,e.what());
            throw;
        }
        if (eyes == 2) {
            if(updateMirror) {
                if(captured) mirror.present();
                nextMirror=mirrorTime+std::chrono::milliseconds(33);
            }
            ++presented;
            if(frameLimit>0) {
                const auto now=Clock::now();
                using Milliseconds=std::chrono::duration<double,std::milli>;
                if(presented>warmupFrames) {
                    const auto runtimeWait=std::chrono::nanoseconds(headset.frameTiming().waitSwapchain);
                    appTimes.push_back(std::max(0.,Milliseconds(now-workStart-runtimeWait).count()));
                    frameTimes.push_back(Milliseconds(now-lastPresent).count());
                }
                lastPresent=now;
            }
        } else if (!presented && Clock::now()-start > std::chrono::seconds(10)) {
            return unavailable(strict,"runtime supplied no tracked stereo views within ten seconds");
        } else if (!timing.predictedDisplayTime) {
            SDL_Delay(8); // Session startup and standby do not call xrWaitFrame.
        }
    }
    game.flushProfileStatistics();
    if(textInput)SDL_StopTextInput();
    if(frameLimit>0 && !online.summary().empty())std::cout<<online.summary()<<'\n';
    if(frameLimit>0 && mirror.asynchronous)
        std::cout<<"Desktop preview (Wayland worker): "<<mirror.preview.framesPresented()<<" frames\n";
    if(!frameTimes.empty()) {
        auto summarize=[](std::vector<double>& times) {
            const double sum=std::accumulate(times.begin(),times.end(),0.);
            std::sort(times.begin(),times.end());
            return std::pair{sum/times.size(),times[(times.size()-1)*95/100]};
        };
        const auto [interval,interval95]=summarize(frameTimes);
        const auto [app,app95]=summarize(appTimes);
        const double budget=headset.frameTiming().predictedDisplayPeriod/1.e6;
        std::cout<<std::fixed<<std::setprecision(2)<<"VR performance ("<<frameTimes.size()
                 <<" stereo frames after "<<warmupFrames<<" warmup): "<<1000./interval<<" FPS submitted, "
                 <<interval<<" / "<<interval95<<" ms frame interval (mean / p95), "
                 <<app<<" / "<<app95<<" ms application and submission (mean / p95), "
                 <<budget<<" ms runtime display budget\n";
    }
    return 0;
}
}
#else
namespace fz {
int playOpenXR(const std::filesystem::path&, Mode, bool strict, int, const Environment&, int, int, bool, bool, bool, bool) {
    if (strict) throw std::runtime_error("This build of XR64 lacks OpenXR support");
    return -1;
}
}
#endif
