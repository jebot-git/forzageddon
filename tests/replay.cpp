#include "game.hpp"
#include "region.hpp"
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>

using namespace fz;
namespace fs=std::filesystem;
static void check(bool accepted,const char* why) {
    if (!accepted) {std::cerr<<why<<'\n'; std::exit(1);}
}
int main() {
    const auto folder=fs::temp_directory_path()/("fz-replay-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder);
    const auto garage=folder/"garage";
    Game g; g.useGarageFile(garage);
    check(!g.saveReplay(),"empty capture saved");
    g.start(Mode::Rally,0);
    Controls input;input.throttle=1;
    g.onlineCars.push_back({19,{10,2,20,0,0,0,1,1,0,0},{}});
    for (int i=0;i<180;++i) {
        g.onlineCars[0].pose.x=10+i;
        g.step(input,1.f/60);
    }
    check(g.saveReplay() && g.replayNames().size()==1,"recording not saved");
    const auto live=g.car;
    const auto population=g.mayhem.actors.size();
    const auto time=g.elapsed;
    const auto distance=g.driverStats().distanceMetres;
    g.requestLeave();
    check(g.eventPanelOpen() && g.playReplay(0) && !g.eventPanelOpen(),"cannot play from event panel");
    check(g.replayDuration()>2.7 && g.onlineCars.size()==1 && g.onlineCars[0].pose.x<12,"wrong initial frame");
    g.step(input,.25);
    check(g.onlineCars[0].pose.x>20 && g.onlineCars[0].pose.x<30,"remote car not interpolated");
    g.toggleReplayPause();const auto paused=g.replayPosition();g.step(input,1);
    check(g.replayPaused() && g.replayPosition()==paused,"pause advanced");
    g.seekReplay(1);
    check(g.replayPosition()>1 && g.elapsed==time && g.driverStats().distanceMetres==distance,"scrub changed live race");
    g.seekReplay(100);g.toggleReplayPause();g.step({},.05);
    check(!g.replayPlaying() && g.eventPanelOpen() && g.car.x==live.x && g.car.vz==live.vz &&
          g.mayhem.actors.size()==population && g.onlineCars[0].pose.x==189,"live state lost");
    Game loaded;loaded.useGarageFile(garage);
    check(loaded.playReplay(0),"persistent replay failed");
    loaded.stopReplay();
    const auto files=fs::path(garage.string()+".replays");
    const auto file=fs::directory_iterator(files)->path();
    fs::resize_file(file,20);
    check(!loaded.playReplay(0) && !loaded.replayPlaying(),"truncated recording accepted");
    check(loaded.deleteReplay(0) && loaded.replayNames().empty(),"remove replay failed");
    g.start(Mode::Circuit);
    for (int i=0;i<60;++i) g.step({},1.f/120);
    g.car.x=regionBounds().maxX-2.1f;g.car.z=15;g.car.y=driveHeight(g.car.x,g.car.z);
    g.car.yaw=iron::pi/2;g.car.vx=42;g.car.vz=0;
    g.step({},1.f/120);
    check(g.crashShotActive() && g.car.damage.totalled,"fatal collision missed its crash shot");
    auto anchor=g.crashShotAnchor();
    for (int i=0;i<100;++i) g.step({},1.f/120);
    check(g.crashShotAnchor().x==anchor.x && g.crashShotAnchor().z==anchor.z,"moving impact camera");
    check(g.saveReplay() && g.playReplay(0),"cannot play crash");
    g.seekReplay(.55);
    const auto before=g.replayPosition();
    g.step({},.25);
    check(g.crashShotActive() && std::abs(g.replayPosition()-before-.095)<.001,"crash replay lost slow motion");
    g.stopReplay();g.recover();
    check(!g.crashShotActive(),"recovery retained crash camera");
    g.start(Mode::Junction);
    for (int i=0;i<6000 && !g.finished;++i) g.step({},1.f/120);
    check(g.finished && g.hasCompletedReplay(),"no completed event recording");
    g.interact();
    check(g.mode==Mode::Roam && g.hasCompletedReplay() && g.saveCompletedReplay() && g.playReplay(0) &&
          g.replayDuration()>44.9f,"completed event lost on returning to free drive");
    g.stopReplay();
    check(!g.replayNames().empty(),"missing saved race");
    const auto count=g.replayNames().size();
    auto added=files/"9999999999999999999_New session.fzr";
    { std::ofstream out(added);out<<"other instance"; }
    check(g.deleteReplay(0) && fs::exists(added) && g.replayNames().size()==count,
          "another instance's save changed which file was deleted");
    fs::remove_all(folder);
}
