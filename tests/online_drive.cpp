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
void raceTogether() {
    OnlineServer server("127.0.0.1",0);
    const auto endpoint="127.0.0.1:"+std::to_string(server.port());
    OnlineDrive host,guest;
    Game a,b;
    auto pump=[&]{
        server.poll();host.update(a,true);guest.update(b,true);
        std::this_thread::sleep_for(2ms);
    };
    auto until=[&](auto condition,const char* why){
        const auto limit=std::chrono::steady_clock::now()+6s;
        while(!condition() && std::chrono::steady_clock::now()<limit)pump();
        check(condition(),why);
    };
    const int site=cardiffSiteForCourse(1);
    host.start(endpoint);guest.start(endpoint);
    until([&]{return a.onlineAvailable && b.onlineAvailable;},"Race room connection failed");
    a.environment.setWeather(Weather::Snow,true);
    check(host.joinCardiff(a,site),"Host could not request Cardiff race");
    until([&]{return a.sharedRace.phase==OnlineRacePhase::Lobby;},"Missing host lobby");
    check(guest.joinCardiff(b,site),"Guest could not request Cardiff race");
    until([&]{return a.sharedRace.drivers.size()==2 && b.sharedRace.drivers.size()==2;},"Grid roster mismatch");
    check(a.handleEventPanel(true,false),"Race start button ignored");
    until([&]{return a.sharedRace.phase==OnlineRacePhase::Countdown && b.sharedRace.phase==OnlineRacePhase::Countdown;},
          "Missing common countdown");
    auto grid=a.car;
    a.step({.throttle=1.f},.2f);
    check(a.car.x==grid.x && a.car.z==grid.z && std::hypot(a.car.x-b.car.x,a.car.z-b.car.z)>2.0f,
          "Countdown moved a car or assigned duplicate grid spots");
    check(a.environment.weather==Weather::Clear && b.environment.weather==Weather::Clear &&
          a.environment.road.wetness==0,"Unequal race weather");
    until([&]{return a.sharedRace.phase==OnlineRacePhase::Running && b.sharedRace.phase==OnlineRacePhase::Running &&
                    a.onlineCars.size()==1 && b.onlineCars.size()==1;},"Drivers missing after race start");
    constexpr float tick=1.f/120;
    a.step({},tick);b.step({},tick);
    auto rival=[](Game& g)->Actor& {return *std::find_if(g.mayhem.actors.begin(),g.mayhem.actors.end(),
                                                          [](const Actor& x){return x.raceRival;});};
    auto& first=rival(a);
    check(std::hypot(first.x-rival(b).x,first.z-rival(b).z)<.75f,"Rivals disagree across drivers");
    const float sn=std::sin(first.yaw),cs=std::cos(first.yaw);
    a.car.x=first.x-sn*12;a.car.z=first.z-cs*12;a.car.y=driveHeight(a.car.x,a.car.z);
    a.car.vx=sn*36;a.car.vz=cs*36;a.car.yaw=first.yaw+.53f;
    for(int i=0;i<120 && !a.claimedRivals;++i)a.step({.throttle=1.f},tick);
    check(a.claimedRivals && a.driftRivals,"Rival collision did not claim a drift takedown");
    until([&]{return a.resultScore==2000 && b.sharedRace.wreckMask && !rival(b).active;},"Shared rival wreck or award missing");

    // Feed the attacker's actual published motion through the network interpolator into the victim's physics.
    until([&]{return b.sharedRace.elapsedMs>=2200;},"Contact grace clock did not expire");
    const auto gate=b.gates().front();
    const float sx=std::sin(gate.yaw),sz=std::cos(gate.yaw);
    b.car={};b.car.x=gate.x;b.car.z=gate.z;b.car.y=driveHeight(gate.x,gate.z);b.car.yaw=gate.yaw;
    b.car.damage.integrity=.03f;
    a.car.x=gate.x-23.f*sx;a.car.z=gate.z-23.f*sz;
    a.car.y=driveHeight(a.car.x,a.car.z);a.car.yaw=gate.yaw;
    // Moving to the fixture via a large jump invokes remote recovery protection.
    const auto protectedUntil=std::chrono::steady_clock::now()+2400ms;
    while(std::chrono::steady_clock::now()<protectedUntil)pump();
    const auto approach=std::chrono::steady_clock::now();
    for(;;){
        const float t=std::chrono::duration<float>(std::chrono::steady_clock::now()-approach).count();
        if(t>2.f || b.car.damage.totalled)break;
        a.car.x=gate.x+sx*(26*t-23);a.car.z=gate.z+sz*(26*t-23);
        a.car.y=driveHeight(a.car.x,a.car.z);a.car.yaw=gate.yaw;
        pump();b.step({},tick);
    }
    check(b.car.damage.totalled,"Network player impact failed to wreck damaged car");
    until([&]{return a.sharedRace.drivers[0].playerTakedowns==1 && a.resultScore==3000;},
          "Victim-confirmed player takedown did not reach standings");
    // Remote pose extrapolation alone cannot collide a newly recovered driver.
    b.recover();check(!b.car.damage.totalled,"Recovering from online contact failed");
    b.onlineCars.clear();a.onlineCars.clear();
    auto finish=[&](Game& g) {
        while(g.target()){
            auto gate=*g.target();const int checkpoint=g.checkpoint;
            const float dx=std::sin(gate.yaw),dz=std::cos(gate.yaw);
            g.car={};g.car.x=gate.x-.07f*dx;g.car.z=gate.z-.07f*dz;
            g.car.y=driveHeight(g.car.x,g.car.z);g.car.yaw=gate.yaw;
            g.car.vx=18.f*dx;g.car.vz=18.f*dz;g.step({},tick);
            check(g.checkpoint==checkpoint+1,"Failed to cross Cardiff checkpoint");
        }
    };
    finish(b);finish(a);
    until([&]{return a.finished && b.finished && a.sharedRace.phase==OnlineRacePhase::Results &&
                   b.sharedRace.phase==OnlineRacePhase::Results;},"Server results lost");
    check(a.best()==3000 && b.best()==0 && a.career.takedowns==2 && b.career.takedowns==0 &&
          a.sharedRace.drivers[0].score==b.sharedRace.drivers[0].score && b.elapsed>=3.f,
          "Score, takedowns, penalty time or local records diverged");
    a.handleEventPanel(true,false);b.handleEventPanel(true,false);
    until([&]{return a.mode==Mode::Roam && b.mode==Mode::Roam;},"Race results did not return to free drive");
    check(a.environment.weather==Weather::Snow,"Free-drive weather lost at race exit");
}

}
int main() {
    try {checkFreeRoamVisibility();raceTogether();}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Free roam visibility and two-driver Cardiff race, impacts, standings and return passed.\n";
}
