#include "game.hpp"
#include "main_menu.hpp"
#include "map_navigation.hpp"
#include "region.hpp"
#include "workshop_layout.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
void verifyWorkshopNavigation() {
    using namespace fz;
    using Page=Game::GaragePage;
    Game g;
    MainMenu menu;
    menu.move(1);
    require(menu.activate()==MenuAction::Workshop && !menu.open(),"Workshop opens from launcher");
    g.openPanel(Page::Workshop,true);
    auto site=g.activeRaceSite();float clock=g.worldTime,x=g.car.x,z=g.car.z,yaw=g.car.yaw;
    g.rotateShowroom(.8f);
    g.step({.throttle=1.f,.boost=true},.2f);
    require(g.workshopOpen() && g.worldTime==clock && g.car.x==x && g.car.z==z && g.car.yaw==yaw &&
            g.activeRaceSite()==site && g.showroomYaw==.8f,"Showroom inspection freezes the driving world");
    g.workshopSticks(0,0);g.workshopSticks(0,.9f);g.workshopSticks(0,.9f);
    require(g.catalog==1 && g.car.modelIndex==1,"Thumbstick advances catalog once per deflection");
    g.selectTuneRow(int(TuneItem::Differential));g.adjustTune(1);g.adjustTune(1);
    require(tuneIndex(g.previewTune(),TuneItem::Differential)==2 && tuneIndex(g.car.tune,TuneItem::Differential)==1,
            "Locked component is inspectable without fitting it");
    g.selectTuneRow(int(TuneItem::Count));g.adjustTune(-1);
    require(g.previewKit()==2 && g.bodyKit==0,"Locked kit has its own showroom preview");
    g.browseCar(1);
    require(g.workshopOpen() && g.browsingLocked() && g.car.modelIndex==1 && g.previewKit()==0 &&
            tuneIndex(g.previewTune(),TuneItem::Differential)==0,"Inspecting a locked chassis preserves the equipped build");
    g.nextGaragePage();require(!g.workshopOpen() && g.garagePage==Page::Career,"Career is a separate page");
    g.nextGaragePage();require(g.garagePage==Page::Guide,"Guide is a separate page");
    g.nextGaragePage();require(g.garagePage==Page::Map,"Page key reaches the regional map");
    g.nextGaragePage();require(g.workshopOpen(),"Page key wraps the map to the showroom");
    g.openPanel(Page::Career);
    menu.back(g);require(g.workshopOpen() && !menu.open(),"Information returns to the showroom");
    menu.back(g);require(menu.open() && menu.item(menu.selected())==MenuAction::Workshop && !g.panelOpen(),
                         "Closing title-launched garage returns to original menu");
    g.openPanel(Page::Map);
    const auto& garage=regionGarages().back();
    g.mapSelection=int(mapPins().size())-1;
    require(g.confirmMap() && g.workshopOpen() && std::hypot(g.car.x-garage.spawn.x,g.car.z-garage.spawn.z)<.05f,
            "Activating a garage pin opens that service point's workshop");
    require(!g.closePanel() && !g.panelOpen(),"Back from regional service returns to driving");
    g.car.vz=9;
    require(g.interact()!=SiteAction::Garage && !g.workshopOpen(),"A moving car passes the service entrance");
    g.car.vz=0;
    require(g.interact()==SiteAction::Garage && g.workshopOpen(),"Stopped service interaction opens showroom");
    require(!g.closePanel() && !g.panelOpen() && std::abs(g.car.vz)<.001f,"Local service exits into the repaired car");
    g.start(Mode::Rally);g.openPanel(Page::Workshop);clock=g.elapsed;
    g.step({.throttle=1.f},.2f);
    require(g.elapsed==clock && g.mode==Mode::Rally,"Opening showroom during a live rally preserves its timer and progress");
    g.closePanel();g.step({},.05f);require(g.elapsed>clock,"Rally resumes after closing the showroom");
}
}
int main() {
    using namespace fz;
    char pattern[]="/tmp/forzageddon-garage-XXXXXX";
    if (!mkdtemp(pattern)) return 1;
    const auto path=std::filesystem::path(pattern)/"garage.cfg";
    try {
        verifyWorkshopNavigation();
        Game game;
        game.useGarageFile(path);
        require(game.radioEnabled,"Fresh profile enables the radio");
        for(bool xr:{false,true}) {
            MainMenu menu(false,xr);
            menu.show();
            menu.move(2);
            require(menu.activate()==MenuAction::Online && menu.open(),"Online toggle keeps the launcher open for connection status");
            const float onlineY=MainMenu::firstRow+2*MainMenu::stride+MainMenu::buttonHeight*.5f;
            require(menu.point(menu.left(800)+32,onlineY,800) && menu.item(menu.selected())==MenuAction::Online,
                    "Desktop and headset menus share the online action");
            menu.show();
            menu.move(menu.rows()-2);
            require(menu.activate()==MenuAction::Radio && menu.open(),"Radio toggle keeps the pause menu open");
            const float width=800.f;
            const float radioY=MainMenu::firstRow+(menu.rows()-2)*MainMenu::stride+MainMenu::buttonHeight*.5f;
            menu.move(-1);
            require(menu.point(menu.left(width)+32.f,radioY,width) && menu.activate()==MenuAction::Radio,
                    "Radio row pointer hit matches keyboard and controller selection");
            menu.move(1);
            require(menu.activate()==MenuAction::Quit && !menu.open(),"Quit remains the final menu action");
        }
        game.toggleRadio();
        game.adjustTune(1);
        game.toggleShifting();
        game.tuneRow=int(TuneItem::Differential);
        game.adjustTune(1);
        require(tuneIndex(game.car.tune,TuneItem::Differential)==1,"Workshop fits an open differential");
        game.adjustTune(1);
        require(!game.partLock().empty() && tuneIndex(game.car.tune,TuneItem::Differential)==1,
                "Tight differential shows its rally unlock goal");
        game.selectTune(-1);
        game.tuneRow=int(TuneItem::AntiRoll);
        game.adjustTune(1);
        require(tuneIndex(game.car.tune,TuneItem::AntiRoll)==1,"Workshop fits front-stiff bars");
        game.adjustTune(1);
        require(!game.partLock().empty() && tuneIndex(game.car.tune,TuneItem::AntiRoll)==1,
                "Rear-stiff bars show their first race finish requirement");
        game.selectTune(-1);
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
        game.start(Mode::Roam);
        const auto& sites=raceSites();
        int hidden=0;
        while (hidden<int(sites.size()) && game.eventDiscovered(hidden)) ++hidden;
        require(hidden<int(sites.size()),"Regional course initially undiscovered");
        game.car.x=sites[hidden].start.x; game.car.z=sites[hidden].start.z;
        game.car.y=driveHeight(game.car.x,game.car.z);
        game.step({},1.f/120.f);
        // Save names written before the regional rallies were reworked.
        std::ofstream(path,std::ios::app)<<"\"Glyn Forest Traverse\"\n\"Corris Slate Climb\"\n\"North Moor Rally\"\n\"Glyn East Rally\"\n";
        Game loaded;
        loaded.useGarageFile(path);
        require(!loaded.radioEnabled,"Radio stays off across race changes and reloads");
        Game another;
        another.useGarageFile(path);
        another.useGarageFile(std::filesystem::path(pattern)/"another-player.cfg");
        require(another.radioEnabled,"A new profile has its own radio preference");
        loaded.toggleRadio();
        Game enabled; enabled.useGarageFile(path);
        require(enabled.radioEnabled,"Turning the radio back on persists");
        require(loaded.eventDiscovered(hidden),"Exploration survives garage reload");
        int migrated=0;
        for (size_t i=0;i<sites.size();++i) {
            if (sites[i].mode==Mode::Rally && (sites[i].routeIndex==2 || sites[i].routeIndex==3 ||
                                               sites[i].routeIndex==5 || sites[i].routeIndex==6)) {
                require(loaded.eventDiscovered(int(i)),"Pre-rework rally discovery carries to its replacement");
                ++migrated;
            }
        }
        require(migrated==4,"All four hidden replacement rally slots exist");
        require(loaded.body==ModelKind::Coupe && tuneIndex(loaded.car.tune,TuneItem::Gearbox)==2,"Restore last body and its parts");
        loaded.browseCar(-1);
        require(loaded.body==ModelKind::Car && loaded.paint==1 && loaded.bodyKit==2 && isManual(loaded.car.tune) &&
                loaded.car.setup==RallySetup::Gravel && tuneIndex(loaded.car.tune,TuneItem::AntiRoll)==1 &&
                tuneIndex(loaded.car.tune,TuneItem::Differential)==1 && tuneIndex(loaded.car.tune,TuneItem::Engine)==1,"Restore all per-body choices");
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
        require(upgraded.radioEnabled,"Legacy garage defaults to radio on");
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
        for (int version : {1,2,3}) {
            {
                std::ofstream legacy(path,std::ios::trunc);
                legacy<<"FZ"<<version<<" 1\n";
                if (version>=2) upgraded.career.write(legacy);
                for (int slot=0;slot<(version==1?2:carCount);++slot) {
                    legacy<<"1 2 0  0 0 0 0 0 0 0 0 1";
                    if (version==3) legacy<<" 1";
                    legacy<<'\n';
                }
                if (version>=2) legacy<<"DISCOVERED\nRADIO 0\n";
            }
            Game old;
            old.useGarageFile(path);
            require(old.car.modelIndex==1 && old.car.setup==RallySetup::Gravel && old.paint==2 && isManual(old.car.tune) &&
                    tuneIndex(old.car.tune,TuneItem::Differential)==(version==3?1:0) &&
                    tuneIndex(old.car.tune,TuneItem::AntiRoll)==0 && old.radioEnabled==(version==1),
                    "Legacy garage keeps its drivetrain and migrates to stage-balanced bars");
            old.toggleRadio();
            Game migrated;
            migrated.useGarageFile(path);
            require(migrated.car.modelIndex==1 && migrated.car.tune==old.car.tune && migrated.paint==2,
                    "A migrated build survives its first save");
        }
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
