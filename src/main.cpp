#include "audio.hpp"
#include "desktop_xr.hpp"
#include "wheel.hpp"
#include "render.hpp"
#include <SDL.h>
#include <SDL_opengl.h>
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
    bool offscreen{},desktop{},strictXR{},seat{},demo{},verify{},service{};
    int frames{};
    std::filesystem::path screenshot,assets;
    Mode mode=Mode::Roam;
};
void usage() {
    std::cout << "forzageddon [--vr | --desktop | --offscreen] [--mode roam|circuit|rally|junction]\n"
                 "            [--frames N] [--screenshot FILE.ppm] [--assets DIRECTORY] [--demo] [--service] [--seat-view] [--verify-frame]\n"
                 "OpenXR by default. Touch, USB wheel, WASD or arrows to drive. H opens the driver guide. Escape to quit.\n";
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
        else if (flag=="--service") opts.service=true;
        else if (flag=="--seat-view") opts.seat=true;
        else if (flag=="--demo") opts.demo=true;
        else if (flag=="--verify-frame") opts.verify=true;
        else if (flag=="--screenshot") opts.screenshot=argument();
        else if (flag=="--assets") opts.assets=argument();
        else if (flag=="--frames") {
            auto arg=argument();
            auto [ptr,err]=std::from_chars(arg.data(),arg.data()+arg.size(),opts.frames);
            if (err!=std::errc{} || ptr!=arg.data()+arg.size() || opts.frames<1)
                throw std::invalid_argument("--frames needs a positive integer");
        } else if (flag=="--mode") {
            auto mode=argument();
            if (mode=="circuit") opts.mode=Mode::Circuit;
            else if (mode=="rally") opts.mode=Mode::Rally;
            else if (mode=="junction") opts.mode=Mode::Junction;
            else if (mode!="roam") throw std::invalid_argument("Unknown mode "+mode);
        } else throw std::invalid_argument("Unknown option "+flag);
    }
    if (int(opts.strictXR)+int(opts.desktop)+int(opts.offscreen)>1)
        throw std::invalid_argument("Choose one presentation mode");
    if (opts.strictXR && (opts.service || opts.verify || !opts.screenshot.empty() || opts.demo))
        throw std::invalid_argument("Frame capture and scripted demos use --offscreen or --desktop");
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
void capture(xr64::Engine& engine,int width,int height,const Options& opts) {
    engine.pixel(0,0); // XR64 binds its resolved color framebuffer.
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
        int result=playOpenXR(assetsPath(opts),opts.mode,opts.strictXR,opts.frames);
        if (result>=0) return result;
    }
    xr64::Config config;
    config.title="Forzageddon | Cinder Vale";
    config.present=opts.offscreen?xr64::Present::Offscreen:xr64::Present::Desktop;
    xr64::Engine engine(config);
    Game game; game.start(opts.mode);
    Scene scene(assetsPath(opts));
    std::unique_ptr<DriveAudio> sound;
    std::unique_ptr<Wheel> wheel;
    if (!opts.offscreen) { sound=std::make_unique<DriveAudio>(); wheel=std::make_unique<Wheel>(); }
    HudOptions hud;
    hud.help=opts.service;
    xr64::Input input;
    bool seated=opts.seat;
    float cameraYaw=game.car.yaw;
    int width=config.width,height=config.height;
    bool wasDown[SDL_NUM_SCANCODES]{};
    using Clock=std::chrono::steady_clock;
    auto last=Clock::now();
    double accumulator=0;
    for (int frame=0;!opts.frames || frame<opts.frames;++frame) {
        auto now=Clock::now();
        double delta=opts.offscreen?1./60:std::clamp(std::chrono::duration<double>(now-last).count(),0.,.125);
        last=now;
        Controls controls;
        controls.steer=input.steer;
        controls.throttle=std::max(0.f,input.forward);
        controls.brake=std::max(0.f,-input.forward);
        if (!opts.offscreen) {
            const Uint8* keys=SDL_GetKeyboardState(nullptr);
            auto pressed=[&](SDL_Scancode key) {
                bool was=wasDown[key]; wasDown[key]=keys[key]; return keys[key] && !was;
            };
            auto* window=SDL_GL_GetCurrentWindow();
            bool focused=SDL_GetWindowFlags(window)&SDL_WINDOW_INPUT_FOCUS;
            auto wheelInput=wheel->sample(focused);
            auto commands=wheel->commands();
            if (pressed(SDL_SCANCODE_ESCAPE)) {
                if (hud.help) hud.help=false; else break;
            }
            bool guide=pressed(SDL_SCANCODE_H), garage=pressed(SDL_SCANCODE_G);
            if (guide || garage || commands.guide) hud.help=!hud.help;
            if (pressed(SDL_SCANCODE_V)) seated=!seated;
            if (pressed(SDL_SCANCODE_TAB)) hud.showScores=!hud.showScores;
            bool recover=pressed(SDL_SCANCODE_R) || commands.recover;
            auto start=[&](Mode mode) {game.start(mode);cameraYaw=game.car.yaw;hud.help=false;};
            if (commands.cycle && !hud.help) start(static_cast<Mode>((int(game.mode)+1)%4));
            bool one=pressed(SDL_SCANCODE_1),two=pressed(SDL_SCANCODE_2),three=pressed(SDL_SCANCODE_3);
            if (hud.help) game.service(one||commands.cycle,two||commands.recover,three||commands.restart);
            else if (one) start(Mode::Circuit);
            else if (two) start(Mode::Rally);
            else if (three) start(Mode::Junction);
            if (pressed(SDL_SCANCODE_F)) start(Mode::Roam);
            if (pressed(SDL_SCANCODE_RETURN) || (commands.restart && !hud.help)) start(game.mode);
            if (recover && !hud.help) {game.recover();cameraYaw=game.car.yaw;}
            controls.handbrake=keys[SDL_SCANCODE_SPACE];
            controls.boost=keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
            controls=mergeControls(controls,wheelInput);
            if (!focused) controls={};
            SDL_GL_GetDrawableSize(window,&width,&height);
        }
        if (opts.demo) {
            controls.throttle=1;
            controls.handbrake=game.worldTime<1.6f;
            controls.steer=game.worldTime>2.65f && game.worldTime<3.12f?.47f:0;
        }
        if (!hud.help) {
            accumulator+=delta;
            while (accumulator+1.e-8>=tick) {
                game.step(controls,tick);
                cameraYaw+=std::remainder(game.car.yaw-cameraYaw,2*iron::pi)*(1.f-std::exp(-8*tick));
                accumulator-=tick;
            }
        }
        if (sound) sound->update(game.car.rpm,std::hypot(game.car.vx,game.car.vz),hud.help?0:controls.throttle,
            hud.help?0:game.car.wheelspin,!hud.help && game.boosting,game.mayhem.score.crashes,game.mayhem.score.kills);
        const float aspect=float(std::max(width,1))/std::max(height,1);
        auto cam=seated?seatCamera(game):chaseCamera(game,cameraYaw,aspect);
        cam.aspect=aspect;
        hud.vr=seated;
        scene.draw(engine,cam,game,hud);
        input=engine.frame();
        if (input.close) break;
        if (!opts.offscreen) std::this_thread::sleep_until(now+std::chrono::microseconds(16667));
    }
    if (opts.verify || !opts.screenshot.empty()) capture(engine,width,height,opts);
    if (opts.frames || opts.offscreen || opts.demo)
        std::cout<<game.eventName()<<" | position "<<game.car.x<<", "<<game.car.z
                 <<" | speed "<<std::round(3.6f*std::hypot(game.car.vx,game.car.vz))<<" km/h | score "
                 <<game.mayhem.score.total()<<" (kill "<<game.mayhem.score.killPoints<<", crash "
                 <<game.mayhem.score.crashPoints<<", burnout "<<game.mayhem.score.burnoutPoints<<", gore "
                 <<game.mayhem.score.gorePoints<<")\n";
    return 0;
}
}
int main(int argc,char** argv) {
    try {
        if (argc==2 && std::string_view(argv[1])=="--help") {usage();return 0;}
        return play(parse(argc,argv));
    } catch (const std::exception& e) {std::cerr<<"forzageddon: "<<e.what()<<'\n';return 1;}
}
