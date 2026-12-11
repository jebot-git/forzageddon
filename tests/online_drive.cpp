#include "game.hpp"
#include "online_drive.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace fz;
using namespace std::chrono_literals;

void check(bool valid,const char* message) {
    if(!valid)throw std::runtime_error(message);
}
void checkFreeRoamVisibility() {
    OnlineServer server("127.0.0.1",0);
    const auto endpoint="127.0.0.1:"+std::to_string(server.port());
    OnlineClient observer;
    OnlineDrive driver;
    Game game;
    bool driving=true;
    const OnlinePose parked{10,1,25,1.2f,0,0,5,1,1,2};
    auto until=[&](auto condition,const char* message) {
        const auto deadline=std::chrono::steady_clock::now()+3s;
        do {
            server.poll();
            observer.update(parked);
            driver.update(game,driving);
            if(condition())return;
            std::this_thread::sleep_for(2ms);
        } while(std::chrono::steady_clock::now()<deadline);
        throw std::runtime_error(message);
    };
    auto visible=[&]{return observer.drivers().size()==1 && game.onlineCars.size()==1;};
    auto hidden=[&]{return observer.drivers().empty() && game.onlineCars.empty() && observer.memberCount()==2;};
    observer.connect(endpoint);
    until([&]{return observer.memberCount()==1;},"Observer could not join the room");
    check(!driver.enabled() && game.onlineCars.empty() && game.onlineStatus.empty(),"Solo mode displayed an online driver");
    driver.start(endpoint);
    game.car.x=27.32f;game.car.y=4.5f;game.car.z=-3.3f;
    game.car.yaw=-.73f;game.car.pitch=.13f;game.car.roll=-.25f;
    game.car.modelIndex=8;game.car.setup=RallySetup::Raid;game.paint=3;game.bodyKit=2;
    until(visible,"Free-roaming drivers did not see each other");
    const auto p=observer.drivers().front().pose;
    check(std::abs(p.x-game.car.x)<.011f && std::abs(p.y-game.car.y)<.011f && std::abs(p.z-game.car.z)<.011f &&
          std::abs(p.yaw-game.car.yaw)<.001f && std::abs(p.pitch-game.car.pitch)<.001f &&
          std::abs(p.roll-game.car.roll)<.001f && p.body==8 && p.paint==3 && p.setup==2 && p.kit==2,
          "The observer saw the wrong transform or build");
    check(game.onlineCars.front().pose.body==parked.body && driver.actionLabel()=="LEAVE ONLINE","Local view or menu state disagrees");
    game.openPanel(Game::GaragePage::Workshop);
    until(hidden,"Workshop failed to hide both local and remote cars");
    game.closePanel();
    until(visible,"Leaving the workshop failed to restore both cars");
    driving=false;
    until(hidden,"Paused or unfocused driver remained visible");
    driving=true;
    until(visible,"Focused free-roam driver failed to reappear");
    game.start(Mode::Rally);
    until(hidden,"Solo race leaked a pose or showed a remote driver");
    game.start(Mode::Roam);
    until(visible,"Returning to free roam failed to restore the ghost");
    driver.toggle();
    until([&]{return server.memberCount()==1 && observer.drivers().empty() && game.onlineCars.empty();},
          "Leaving online failed to clear membership and both cars");
    check(!driver.enabled() && driver.actionLabel()=="JOIN ONLINE" && game.onlineStatus.empty(),"Leaving retained a stale menu/HUD status");
}
}
int main() {
    try {checkFreeRoamVisibility();}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Free roam, workshop, pause, solo race, return and leave visibility passed.\n";
}
