#include "game.hpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }

void verify(const std::filesystem::path& dir) {
    using namespace fz;
    const auto path=dir/"garage.cfg";
    const DriverIdentity one{"Morgan",2,"MOR 42"},two{"Casey",5,"CASEY 9"};
    {
        Game legacy;
        legacy.useGarageFile(path);
        legacy.career.observe(3500,2,3,8);
        legacy.career.finish(CareerEvent::Rally);
        legacy.browseCar(2);
        legacy.toggleRadio();
    }
    // A previous release wrote exactly this prefix without driver statistics.
    std::ifstream input(path);
    std::string prefix,line;
    while (std::getline(input,line) && !line.starts_with("DRIVER_STATS1")) prefix+=line+"\n";
    input.close();
    std::ofstream(path,std::ios::trunc)<<prefix;

    Game g;
    g.useGarageFile(path);
    require(g.driverStats().eventsFinished==1 && g.career.carUnlocked(2) &&
            g.car.modelIndex==2 && !g.radioEnabled,"First driver inherits the legacy garage");
    require(g.updateDriverProfile(one) && !g.updateDriverProfile({"",0,"MOR 42"}),"Edit and validate driver identity");
    require(g.setServerEndpoint("race.example.test:29597"),"Save server address");
    g.start(Mode::Junction);
    g.elapsed=Game::junctionDuration-.001f;
    g.step({},.009f);
    require(g.finished && g.driverStats().eventsFinished==2 && g.career.junctions==1,"Actual event completion tracks finishes");
    g.start(Mode::Drag);
    const auto gate=*g.target();
    const float sn=std::sin(gate.yaw),cs=std::cos(gate.yaw);
    g.car.x=gate.x-.07f*sn;g.car.z=gate.z-.07f*cs;g.car.yaw=gate.yaw;
    g.car.y=driveHeight(g.car.x,g.car.z);
    g.car.vx=18.f*sn;g.car.vz=18.f*cs;
    g.step({},1.f/120.f);
    const float dragTime=g.best();
    require(g.finished && dragTime>0 && g.driverStats().eventsFinished==3,"Short-format events update the driver record");
    g.start(Mode::Roam);
    for (int i=0;i<360;++i) g.step({.throttle=1.f},1.f/120.f);
    auto stats=g.driverStats();
    require(stats.distanceMetres>0 && stats.drivingSeconds>0 && stats.topSpeedKph>0,"Driving updates distance, time and speed");
    g.openPanel(Game::GaragePage::Workshop);
    g.step({},1.f);
    require(stats.drivingSeconds==g.driverStats().drivingSeconds,"Workshop time excluded");
    require(g.createDriverProfile(two) && g.activeProfile()==1 && g.driverIdentity()==two,"Create and activate new driver");
    require(g.unlockedCars()==2 && g.driverStats().distanceMetres==0 && g.career.points==0 &&
            g.car.modelIndex==0 && g.radioEnabled,"Career, stats and garage are isolated");
    require(g.serverEndpoint()=="race.example.test:29597","Service endpoint follows installation");
    require(g.selectDriverProfile(0),"Switch back to first driver");
    g.start(Mode::Drag);
    GhostSample ghost;
    require(g.best()==dragTime && g.ghostAt(0,ghost),"Switching retains the original driver’s in-session ghost");
    require(g.selectDriverProfile(1),"Return to second driver");
    Game relaunched;
    relaunched.useGarageFile(path);
    require(relaunched.activeProfile()==1 && relaunched.driverProfiles().size()==2 &&
            relaunched.driverIdentity()==two,"Last-used profile restored on startup");
    require(relaunched.selectDriverProfile(0) && relaunched.driverIdentity()==one &&
            relaunched.career.carUnlocked(2) && relaunched.driverStats().distanceMetres==stats.distanceMetres &&
            relaunched.driverStats().eventsFinished==3 && !relaunched.radioEnabled,"Switch restores progress and exact driver stats");
    relaunched.start(Mode::Drag);
    require(relaunched.best()==dragTime,"Personal best time survives a restart");
    require(!relaunched.selectDriverProfile(-1) && !relaunched.selectDriverProfile(2),"Invalid driver slot rejected");
    require(!g.updateDriverProfile({"Stale",0,"BAD 1"}),"Concurrent stale profile edit preserves the newer selection");
    require(relaunched.selectDriverProfile(1) && relaunched.driverIdentity()==two,"Driver labels survive a concurrent stale edit");
    // Selecting a damaged save must not replace the active driver or reset it on disk.
    require(relaunched.selectDriverProfile(0),"Reselect original driver");
    std::ofstream(path.string()+".driver-2",std::ios::trunc)<<"FZ4 broken";
    require(!relaunched.selectDriverProfile(1) && relaunched.driverIdentity()==one,"Failed profile switch is atomic");
    Game volatileGame;
    volatileGame.career.observe(1000,0,0,0);
    require(volatileGame.createDriverProfile(two) && volatileGame.career.points==0 &&
            volatileGame.selectDriverProfile(0) && volatileGame.career.points==1000,"In-memory sessions also isolate profiles");
}
}
int main() {
    const auto unique=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir=std::filesystem::temp_directory_path()/("fz-profiles-"+std::to_string(unique));
    if(!std::filesystem::create_directory(dir)) return 1;
    try {verify(dir);}
    catch (const std::exception& e){std::cerr<<e.what()<<'\n';std::filesystem::remove_all(dir);return 1;}
    std::filesystem::remove_all(dir);
}
