#include "game.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
}
int main() {
    using namespace fz;
    char pattern[]="/tmp/forzageddon-garage-XXXXXX";
    if (!mkdtemp(pattern)) return 1;
    const auto path=std::filesystem::path(pattern)/"garage.cfg";
    try {
        Game game;
        game.useGarageFile(path);
        game.adjustTune(1);
        game.toggleShifting();
        game.service(false,true,true);
        game.tuneRow=int(TuneItem::Count);
        game.adjustTune(-1);
        require(game.bodyKit==0 && !game.partLock().empty(),"Locked kit displays its goal without equipping");
        game.career.observe(3500,0,0,0);
        game.career.finish(CareerEvent::Circuit);
        game.selectTune(1); game.selectTune(-1);
        game.adjustTune(-1);
        game.start(Mode::Rally);
        game.recover();
        require(isManual(game.car.tune) && game.bodyKit==2,"Event and recovery retain build");
        game.paddles(false,false,true);
        game.step({},1.f/120);
        require(game.car.gear==2,"Buffered paddle reaches next simulation tick");
        game.step({},1.f/120);
        require(game.car.gear==2,"Paddle produces one shift");
        game.service(true,false,false);
        require(!isManual(game.car.tune) && game.paint==0 && game.bodyKit==0,"Coupe has independent settings");
        game.selectTune(1);
        game.garageButtons(true,false,true);
        game.garageButtons(true,false,true);
        require(game.tuneRow==1,"Held garage button advances one row");
        game.paddles(true,true,false);
        require(tuneIndex(game.car.tune,TuneItem::Gearbox)==2,"Garage paddle wraps previous option");
        Game loaded;
        loaded.useGarageFile(path);
        require(loaded.body==ModelKind::Coupe && tuneIndex(loaded.car.tune,TuneItem::Gearbox)==2,"Restore last body and its parts");
        loaded.browseCar(-1);
        require(loaded.body==ModelKind::Car && loaded.paint==1 && loaded.bodyKit==2 && isManual(loaded.car.tune) &&
                loaded.car.setup==RallySetup::Gravel && tuneIndex(loaded.car.tune,TuneItem::Engine)==1,"Restore all per-body choices");
        require(loaded.career.points==3500 && loaded.career.circuits==1,"Career progress survives relaunch");
        loaded.browseCar(2);
        require(loaded.car.modelIndex==2 && !loaded.browsingLocked(),"Earned third car equips its physical chassis");
        loaded.browseCar(13);
        require(loaded.catalog==15 && loaded.browsingLocked() && loaded.car.modelIndex==2,"Inspecting a locked car preserves driven chassis");
        loaded.garagePage=Game::GaragePage::Guide;
        loaded.paddles(true,true,false);
        loaded.paddles(true,false,true);
        require(loaded.environment.weather==Weather::Rain && loaded.environment.hour==18,"Paused guide changes weather and time");
        // The v0.4.0 default was persisted at the end of an otherwise valid FZ2 save.
        std::ofstream(path,std::ios::app)<<"SHARED_GIBS 1\n";
        Game upgraded;
        upgraded.useGarageFile(path);
        require(upgraded.car.modelIndex==2 && upgraded.career.circuits==1,"Upgrade retains chassis and career");
        upgraded.start(Mode::Roam);
        upgraded.mayhem={};
        upgraded.mayhem.add(ActorKind::Pedestrian,60,60,60,60,0);
        upgraded.mayhem.add(ActorKind::Pedestrian,0,4,0,4,0);
        upgraded.car.x=upgraded.car.z=upgraded.car.yaw=0;
        upgraded.car.vz=20.f;
        for(int i=0;i<60 && upgraded.mayhem.gibs.empty();++i) upgraded.step({},1.f/120);
        require(upgraded.mayhem.gibs.size()==6,"Legacy save reaches a live spectator impact");
        for(const auto& part:upgraded.mayhem.gibs)
            require(part.pedestrian==PedestrianStyle::Spectator,"Legacy shared setting cannot override the struck spectator");
        std::ofstream(path,std::ios::trunc)<<"FZ1 1\n2 1 1 2";
        Game truncated;
        truncated.useGarageFile(path);
        require(truncated.body==ModelKind::Car && truncated.paint==0,"Partial save does not partially apply");
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        std::filesystem::remove_all(pattern);
        return 1;
    }
    std::filesystem::remove_all(pattern);
}
