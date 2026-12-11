#include "audio.hpp"
#include "cockpit.hpp"
#include "desktop_xr.hpp"
#include "desktop_garage.hpp"
#include "wheel.hpp"
#include "map_navigation.hpp"
#include "world_renderer.hpp"
#include <SDL.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <thread>

namespace {
using namespace fz;
constexpr float tick=1.f/120;
struct Options {
    bool offscreen{},desktop{},strictXR{},seat{},demo{},verify{},service{},map{},modeSelected{};
    bool startMenu() const { return !(modeSelected || garage>=0 || demo || service || map || seat); }
    int frames{},route{},garage{-1};
    std::filesystem::path screenshot,assets;
    Mode mode=Mode::Roam;
    Environment environment;
};
void usage() {
    std::cout << "forzageddon [--vr | --desktop | --offscreen] [--mode roam|circuit|rally|junction|drag|time-attack|stunt]\n"
                 "            [--frames N] [--screenshot FILE.ppm] [--assets DIRECTORY] [--demo] [--service] [--seat-view] [--verify-frame]\n"
                 "            [--route INDEX | --garage INDEX] [--map] [--weather clear|rain|fog|snow] [--hour 0..24]\n"
                 "OpenXR by default. Touch, USB wheel, WASD or arrows to drive. B opens the region map. G opens the workshop. Enter to drive from the main menu. Escape returns to the menu.\n";
}
Options parse(int argc,char** argv) {
    Options opts;
    for (int i=1;i<argc;++i) {
        std::string flag=argv[i];
        auto argument=[&]() -> std::string {
            if (++i==argc) throw std::invalid_argument("Missing value for "+flag);
            return argv[i];
        };
        if (flag=="--offscreen") opts.offscreen=true;
        else if (flag=="--desktop") opts.desktop=true;
        else if (flag=="--vr") opts.strictXR=true;
        else if (flag=="--map") opts.map=true;
        else if (flag=="--service") opts.service=true;
        else if (flag=="--seat-view") opts.seat=true;
        else if (flag=="--demo") opts.demo=true;
        else if (flag=="--verify-frame") opts.verify=true;
        else if (flag=="--screenshot") opts.screenshot=argument();
        else if (flag=="--assets") opts.assets=argument();
        else if (flag=="--weather") {
            const auto arg=argument();
            if(arg=="clear") opts.environment.setWeather(Weather::Clear,true);
            else if(arg=="rain") opts.environment.setWeather(Weather::Rain,true);
            else if(arg=="fog") opts.environment.setWeather(Weather::Fog,true);
            else if(arg=="snow") opts.environment.setWeather(Weather::Snow,true);
            else throw std::invalid_argument("Unknown weather "+arg);
        } else if (flag=="--hour") {
            const auto arg=argument();
            float hour{};
            auto [ptr,err]=std::from_chars(arg.data(),arg.data()+arg.size(),hour);
            if(err!=std::errc{} || ptr!=arg.data()+arg.size() || !std::isfinite(hour) || hour<0 || hour>24)
                throw std::invalid_argument("--hour needs a local hour from 0 to 24");
            opts.environment.setHour(hour);
        } else if (flag=="--route" || flag=="--garage") {
            auto arg=argument();
            int& index=flag=="--route"?opts.route:opts.garage;
            auto [ptr,err]=std::from_chars(arg.data(),arg.data()+arg.size(),index);
            if (err!=std::errc{} || ptr!=arg.data()+arg.size() || index<0)
                throw std::invalid_argument(flag+" needs a nonnegative index");
        } else if (flag=="--frames") {
            auto arg=argument();
            auto [ptr,err]=std::from_chars(arg.data(),arg.data()+arg.size(),opts.frames);
            if (err!=std::errc{} || ptr!=arg.data()+arg.size() || opts.frames<1)
                throw std::invalid_argument("--frames needs a positive integer");
        } else if (flag=="--mode") {
            opts.modeSelected=true;
            auto mode=argument();
            if (mode=="circuit") opts.mode=Mode::Circuit;
            else if (mode=="rally") opts.mode=Mode::Rally;
            else if (mode=="junction") opts.mode=Mode::Junction;
            else if (mode=="drag") opts.mode=Mode::Drag;
            else if (mode=="time-attack") opts.mode=Mode::TimeAttack;
            else if (mode=="stunt") opts.mode=Mode::Stunt;
            else if (mode!="roam") throw std::invalid_argument("Unknown mode "+mode);
        } else throw std::invalid_argument("Unknown option "+flag);
    }
    if (int(opts.strictXR)+int(opts.desktop)+int(opts.offscreen)>1)
        throw std::invalid_argument("Choose one presentation mode");
    if (opts.strictXR && (opts.service || opts.verify || !opts.screenshot.empty() || opts.demo))
        throw std::invalid_argument("Frame capture and scripted demos use --offscreen or --desktop");
    if (opts.garage>=0 && opts.mode!=Mode::Roam)
        throw std::invalid_argument("--garage starts in free drive");
    if (opts.route && opts.mode==Mode::Roam)
        throw std::invalid_argument("--route requires an event mode");
    if (!opts.frames && opts.offscreen) opts.frames=1;
    return opts;
}
std::filesystem::path assetsPath(const Options& opts) {
    if (!opts.assets.empty()) return opts.assets;
    char* base=SDL_GetBasePath();
    if (!base) throw std::runtime_error(SDL_GetError());
    std::filesystem::path path(base);
    SDL_free(base);
    return path/"assets";
}
void capture(int width,int height,const Options& opts) {
    std::vector<unsigned char> rgb(size_t(width)*height*3);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,rgb.data());
    if (opts.verify) {
        std::set<unsigned> colors;
        for (int y=height/4;y<3*height/4;y+=5) for (int x=width/5;x<4*width/5;x+=5) {
            auto i=3*(y*width+x);
            colors.insert((unsigned(rgb[i])<<16) | (unsigned(rgb[i+1])<<8) | rgb[i+2]);
        }
        if (colors.size()<36) throw std::runtime_error("XR64 scene framebuffer lacks expected shaded geometry");
    }
    if (!opts.screenshot.empty()) {
        std::ofstream out(opts.screenshot,std::ios::binary);
        out<<"P6\n"<<width<<" "<<height<<"\n255\n";
        for (int y=height-1;y>=0;--y) out.write(reinterpret_cast<char*>(rgb.data()+size_t(y)*width*3),width*3);
        if (!out) throw std::runtime_error("Could not write "+opts.screenshot.string());
    }
}

int play(const Options& opts) {
    if (!opts.desktop && !opts.offscreen && !opts.demo && !opts.verify && !opts.service && opts.screenshot.empty()) {
        int result=playOpenXR(assetsPath(opts),opts.mode,opts.strictXR,opts.frames,opts.environment,opts.route,opts.garage,opts.map,opts.startMenu());
        if (result>=0) return result;
    }
    xr64::Config config;
    config.title="Forzageddon | Dyfi Forest";
    config.present=opts.offscreen?xr64::Present::Offscreen:xr64::Present::Desktop;
    xr64::Engine engine(config);
    SDL_Window* window=opts.offscreen ? nullptr : SDL_GL_GetCurrentWindow();
    if(opts.offscreen) engine.pixel(0,0); // Bind XR64's offscreen color/depth target once.
    else glBindFramebuffer(GL_FRAMEBUFFER,0);
    Game game;
    if (!opts.offscreen) loadDesktopGarage(game);
    game.start(opts.mode,opts.route);
    if (opts.garage>=0 && !game.travelToGarage(opts.garage)) throw std::invalid_argument("Unknown garage");
    game.environment=opts.environment;
    const auto assets=assetsPath(opts);
    Scene scene(assets);
    WorldRenderer renderer(scene,assets);
    std::unique_ptr<DriveAudio> sound;
    std::unique_ptr<Wheel> wheel;
    if (!opts.offscreen) { sound=std::make_unique<DriveAudio>(assets); wheel=std::make_unique<Wheel>(); }
    MainMenu menu(opts.startMenu());
    HudOptions hud;
    hud.help=opts.service || opts.map;
    if (opts.map) {
        game.garagePage=Game::GaragePage::Map;
        game.mapSelection=game.activeRaceSite();
    }
    bool seated=opts.seat;
    float cameraYaw=game.car.yaw;
    int width=config.width,height=config.height;
    using Clock=std::chrono::steady_clock;
    Camera cam=chaseCamera(game,cameraYaw,float(width)/height);
    avp::Matrix projection{};
    auto last=Clock::now();
    double accumulator=0;
    for (int frame=0;!opts.frames || frame<opts.frames;++frame) {
        auto now=Clock::now();
        double delta=opts.offscreen?1./60:std::clamp(std::chrono::duration<double>(now-last).count(),0.,.125);
        last=now;
        Controls controls;
        bool focused=false;
        const bool menuFrame=menu.open();
        if (!opts.offscreen) {
            SDL_PumpEvents();
            const Uint8* keys=SDL_GetKeyboardState(nullptr);
            focused=SDL_GetWindowFlags(window)&SDL_WINDOW_INPUT_FOCUS;
            auto wheelInput=wheel->sample(focused);
            auto commands=wheel->commands();
            auto interact=[&]() {
                auto action=game.interact();
                if (action==SiteAction::Garage) hud.help=true;
                cameraYaw=game.car.yaw;
            };
            bool quit=false;
            auto selectMenu=[&]{
                switch(menu.activate()){
                case MenuAction::Workshop: hud.help=true; game.garagePage=Game::GaragePage::Workshop; break;
                case MenuAction::Drive: hud.help=false; break;
                case MenuAction::Quit: quit=true; break;
                case MenuAction::Radio: game.toggleRadio(); break;
                case MenuAction::Steering: break;
                }
            };
            SDL_Event event;
            while(SDL_PollEvent(&event)) {
                if(event.type==SDL_QUIT || (event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_CLOSE)) quit=true;
                if(focused && menu.open() && (event.type==SDL_MOUSEMOTION ||
                    (event.type==SDL_MOUSEBUTTONDOWN && event.button.button==SDL_BUTTON_LEFT))){
                    int winW,winH;
                    SDL_GetWindowSize(window,&winW,&winH);
                    const bool click=event.type==SDL_MOUSEBUTTONDOWN;
                    const float scale=720.f/std::max(winH,1);
                    if(menu.point((click?event.button.x:event.motion.x)*scale,
                                  (click?event.button.y:event.motion.y)*scale,winW*scale) && click)selectMenu();
                    continue;
                }
                if(!focused || event.type!=SDL_KEYDOWN || event.key.repeat) continue;
                if(event.key.keysym.sym==SDLK_w && (event.key.keysym.mod&KMOD_CTRL)) quit=true;
                const auto key=event.key.keysym.scancode;
                if(menu.open()){
                    if(key==SDL_SCANCODE_UP || key==SDL_SCANCODE_W)menu.move(-1);
                    if(key==SDL_SCANCODE_DOWN || key==SDL_SCANCODE_S)menu.move(1);
                    if(key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_SPACE)selectMenu();
                    if(key==SDL_SCANCODE_ESCAPE)quit=true;
                    continue;
                }
                if(menuFrame)continue;
                if (game.handleEventPanel(key==SDL_SCANCODE_RETURN,key==SDL_SCANCODE_ESCAPE || key==SDL_SCANCODE_F)) continue;
                switch(event.key.keysym.scancode) {
                case SDL_SCANCODE_ESCAPE: if (hud.help) hud.help=false; else menu.show(); break;
                case SDL_SCANCODE_H:
                case SDL_SCANCODE_G: hud.help=!hud.help; break;
                case SDL_SCANCODE_B:
                    hud.help=!(hud.help && game.garagePage==Game::GaragePage::Map);
                    game.garagePage=hud.help?Game::GaragePage::Map:Game::GaragePage::Workshop;
                    break;
                case SDL_SCANCODE_N: if (!hud.help) { game.nextEvent(); cameraYaw=game.car.yaw; } break;
                case SDL_SCANCODE_V: seated=!seated; break;
                case SDL_SCANCODE_TAB: if (hud.help) game.nextGaragePage(); else hud.showScores=!hud.showScores; break;
                case SDL_SCANCODE_1: if (hud.help) game.service(true,false,false); else game.pinEvent(Mode::Circuit); break;
                case SDL_SCANCODE_2: if (hud.help) game.service(false,true,false); else game.pinEvent(Mode::Rally); break;
                case SDL_SCANCODE_3: if (hud.help) game.service(false,false,true); else game.pinEvent(Mode::Junction); break;
                case SDL_SCANCODE_4: if (hud.help) game.browseCar(-1); break;
                case SDL_SCANCODE_F: if (!hud.help) game.requestLeave(); break;
                case SDL_SCANCODE_RETURN:
                    if (!hud.help) interact();
                    else if (game.garagePage==Game::GaragePage::Map && activateMapDestination(game)) {
                        hud.help=false; cameraYaw=game.car.yaw;
                    }
                    break;
                case SDL_SCANCODE_R: if (!hud.help) { game.recover();cameraYaw=game.car.yaw; } break;
                case SDL_SCANCODE_UP: if (hud.help) game.selectTune(-1); break;
                case SDL_SCANCODE_DOWN: if (hud.help) game.selectTune(1); break;
                case SDL_SCANCODE_LEFT: if (hud.help) game.adjustTune(-1); break;
                case SDL_SCANCODE_RIGHT: if (hud.help) game.adjustTune(1); break;
                case SDL_SCANCODE_Q: game.paddles(hud.help,true,false); break;
                case SDL_SCANCODE_E: game.paddles(hud.help,false,true); break;
                case SDL_SCANCODE_Y: game.environment.cycleWeather(); break;
                case SDL_SCANCODE_T: game.environment.cycleTime(); break;
                case SDL_SCANCODE_M: game.toggleShifting(); break;
                default: break;
                }
            }
            if (quit) break;
            if(menu.open() && focused){
                if(commands.cycle || commands.shiftDown || commands.menuUp)menu.move(-1);
                if(commands.recover || commands.shiftUp || commands.menuDown)menu.move(1);
                if(commands.restart || commands.menuAccept)selectMenu();
            } else if (!menuFrame && !game.handleEventPanel(commands.restart,commands.guide || commands.cycle || commands.recover)) {
                if(commands.guide){ if(hud.help)hud.help=false; else menu.show(); }
                if (hud.help) {
                    if (commands.recenter) game.nextGaragePage();
                    if (game.garagePage==Game::GaragePage::Map && commands.restart && activateMapDestination(game)) {
                        hud.help=false; cameraYaw=game.car.yaw;
                    } else game.service(commands.cycle,commands.recover,commands.restart);
                } else if (commands.cycle) { game.nextEvent(); cameraYaw=game.car.yaw; }
                else if (commands.restart) interact();
                else if (commands.recover) { game.recover();cameraYaw=game.car.yaw; }
            }
            controls.steer=float(keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT])-float(keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT]);
            controls.throttle=keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP];
            controls.brake=keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN];
            controls.handbrake=keys[SDL_SCANCODE_SPACE];
            controls.boost=keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
            controls=mergeControls(controls,wheelInput);
            if(quit)break;
            game.garageButtons(!menuFrame && !menu.open() && hud.help && focused,controls.handbrake,controls.boost);
            if (focused && !menuFrame && !menu.open()) game.paddles(hud.help,commands.shiftDown,commands.shiftUp);
            if (!focused) controls={};
            SDL_GL_GetDrawableSize(window,&width,&height);
        }
        if (opts.demo) {
            controls.throttle=1;
            controls.handbrake=game.worldTime<1.6f;
            controls.steer=game.worldTime>2.65f && game.worldTime<3.12f?.47f:0;
        }
        const int crashes=game.mayhem.score.crashes;
        const bool wasTotalled=game.car.damage.totalled;
        if (!menuFrame && !menu.open() && !hud.help && !game.eventPanelOpen()) {
            accumulator+=delta;
            while (accumulator+1.e-8>=tick) {
                game.step(controls,tick);
                cameraYaw+=std::remainder(game.car.yaw-cameraYaw,2*iron::pi)*(1.f-std::exp(-8*tick));
                accumulator-=tick;
            }
        }
        const bool driving=focused && !menuFrame && !menu.open() && !hud.help && !game.eventPanelOpen();
        if (wheel) wheel->feedback(game.car,driving,game.mayhem.score.crashes>crashes || (!wasTotalled && game.car.damage.totalled));
        if (sound) sound->update(game,controls,driving,menu.open());
        const float aspect=float(std::max(width,1))/std::max(height,1);
        cam=seated?seatCamera(game):chaseCamera(game,cameraYaw+(menu.open()?2.45f:0.f),aspect);
        if(menu.open() && !seated){
            // Frame the parked car alongside the title at desktop aspect ratios.
            const float angle=std::min(.24f,std::max(0.f,aspect-1.f)*.32f);
            const auto forward=cam.forward;
            cam.forward=forward*std::cos(angle)-cam.right*std::sin(angle);
            cam.right=cam.right*std::cos(angle)+forward*std::sin(angle);
            cam.slope*=.87f;
        }
        cam.aspect=aspect;
        hud.vr=seated;
        if(menu.open() && sound)menu.radioTitle=sound->radioTitle(game.car.x,game.car.z);
        hud.menu=menu.open()?&menu:nullptr;
        const bool seatedDriving=seated && !hud.help && !menu.open() && !game.eventPanelOpen();
        projection=(seatedDriving ? desktopDriverView(cam) : cam).projection();
        renderer.update(scene,cam,game,hud);
        renderer.draw(projection,width,height);
        if (opts.verify) {
            const auto& stats=renderer.stats();
            if (stats.cells!=residentLimit || stats.gpuVertices==0 || stats.drawCalls==0 ||
                stats.batches!=stats.drawn+stats.frustumCulled+stats.occluded)
                throw std::runtime_error("Regional streaming or visibility verification failed");
        }
        if(window) SDL_GL_SwapWindow(window);
        if (!opts.offscreen) std::this_thread::sleep_until(now+std::chrono::microseconds(16667));
    }
    if (opts.verify || !opts.screenshot.empty()) {
        // A swap invalidates the desktop back buffer. Redraw it for a requested readback.
        if(window) renderer.draw(projection,width,height);
        capture(width,height,opts);
    }
    if (opts.frames || opts.offscreen || opts.demo) {
        std::cout<<game.eventName()<<" | position "<<game.car.x<<", "<<game.car.z
                 <<" | speed "<<std::round(3.6f*std::hypot(game.car.vx,game.car.vz))<<" km/h";
        if(game.racing()) std::cout<<" | time "<<game.elapsed<<" s | penalty "<<game.racePenalty<<" s\n";
        else std::cout<<" | score "<<game.mayhem.score.total()<<" (kill "<<game.mayhem.score.killPoints<<", crash "
                      <<game.mayhem.score.crashPoints<<", burnout "<<game.mayhem.score.burnoutPoints<<", gore "
                      <<game.mayhem.score.gorePoints<<")\n";
    }
    if (opts.verify) {
        const auto& stats=renderer.stats();
        std::cout<<"World stream | "<<stats.cells<<" resident chunks, "<<stats.bakedDistantTiles<<"/"<<stats.distantTiles<<" distant terrain tiles from bake, "<<stats.gpuVertices<<" static vertices, "
                 <<stats.drawn<<" batches in "<<stats.drawCalls<<" GPU draws, "<<stats.frustumCulled<<" outside view, "
                 <<stats.occluded<<" occluded\n";
    }
    return 0;
}
}
int main(int argc,char** argv) {
    try {
        if (argc==2 && std::string_view(argv[1])=="--help") {usage();return 0;}
        return play(parse(argc,argv));
    } catch (const std::exception& e) {std::cerr<<"forzageddon: "<<e.what()<<'\n';return 1;}
}
