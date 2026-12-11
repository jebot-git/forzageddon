#include "main_menu.hpp"
#include "vr_menu_input.hpp"
#include "online_drive.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace fz;
void require(bool ok,const char* why) { if(!ok)throw std::runtime_error(why); }
void selectRow(MainMenu& menu,int row,Game& game,OnlineDrive& online) {
    constexpr float canvas=800.f;
    require(menu.point(menu.left(canvas)+26,MainMenu::firstRow+MainMenu::stride*row+10,canvas),"Menu row missed pointer");
    menu.choose(game,online);
}
void touchMenuBindings() {
    VrMenuInput controls;
    controls.sample(false,false,false,0,0);
    require(controls.sample(false,false,false,.35f,0).throttle==.35f,"Driving lost analog throttle");
    require(!controls.sample(true,false,false,.75f,0).accept,"Driving trigger selected newly opened menu");
    controls.sample(true,false,false,0,0);
    require(controls.sample(true,false,false,.7f,0).accept,"Right trigger failed to confirm");
    require(!controls.sample(true,false,false,.4f,0).accept &&
            !controls.sample(true,false,false,.8f,0).accept,"Trigger repeated before release");
    require(controls.sample(false,false,false,.8f,0).throttle==0,"Confirm leaked into driving");
    controls.sample(false,false,false,0,0);
    require(controls.sample(false,false,false,.8f,0).throttle==.8f,"Released trigger failed to return to driving");
    controls.sample(true,false,false,0,0);
    require(controls.sample(true,true,false,0,0).accept,"A failed to confirm");
    require(!controls.sample(false,true,false,0,0).handbrake,"A applied handbrake after confirm");
    controls.sample(true,false,false,0,0);
    require(controls.sample(true,false,true,0,0).back,"B failed to go back");
    require(!controls.sample(false,false,true,0,0).boost,"B applied boost after cancelling");
    auto both=controls.sample(true,false,false,.8f,.8f);
    require(both.back && !both.accept,"Simultaneous triggers navigated twice");
    require(controls.sample(false,false,false,0,.8f).brake==0,"Back triggered braking");

    Game game;
    const auto& sites=raceSites();
    const auto location=std::find_if(sites.begin(),sites.end(),[](const auto& site){return isTakedownRace(site.mode);});
    require(location!=sites.end(),"Missing multiplayer event fixture");
    game.start(Mode::Roam);
    game.car.x=location->start.x;
    game.car.z=location->start.z;
    bool cycle=true,page=false,interact=false;
    routeTouchX(game,true,cycle,page,interact);
    require(cycle && !interact && !page,"X on a menu entered the nearby event");
    routeTouchX(game,false,cycle,page,interact);
    require(!cycle && interact && !page && game.interact()==SiteAction::Preview,"X could not open nearby event");
    cycle=true; interact=false; game.onlineAvailable=true;
    routeTouchX(game,false,cycle,page,interact);
    require(!cycle && page && !interact,"X on multiplayer offer selected solo");
    game.handleEventPanel(false,true);
    game.openPanel(Game::GaragePage::Workshop);
    cycle=true; page=false;
    routeTouchX(game,false,cycle,page,interact);
    require(!cycle && page && !interact,"X did not change service page");
}
void wheelAndReplay() {
    Game game; OnlineDrive online; MainMenu menu;
    char pattern[]="/tmp/fz-menu-replay-XXXXXX";
    require(mkdtemp(pattern),"Temporary recording folder unavailable");
    struct Cleanup {
        std::filesystem::path dir;
        ~Cleanup(){std::error_code ec;std::filesystem::remove_all(dir,ec);}
    } cleanup{pattern};
    game.useGarageFile(cleanup.dir/"garage.cfg");
    require(!menu.wheel({.throttle=1.f},{},true,game).restart,"Held throttle accepted on entry");
    menu.wheel({}, {},true,game);
    menu.wheel({.steer=1.f},{},true,game);
    menu.wheel({.steer=1.f},{},true,game);
    require(menu.selected()==1,"Held wheel repeated menu navigation");
    require(menu.wheel({.throttle=1.f},{},true,game).restart,"Accelerator did not confirm");
    require(!menu.wheel({.throttle=1.f},{},true,game).restart,"Accelerator repeated confirm");
    for(int i=0;i<240;++i)game.step({},1.f/120.f);
    selectRow(menu,4,game,online);selectRow(menu,0,game,online);
    require(game.replayNames().size()==1,"Manager did not save recent drive");
    selectRow(menu,1,game,online);selectRow(menu,0,game,online);
    require(game.replayPlaying() && !menu.open(),"Manager did not start playback");
    menu.playbackInput(game,true,false,0);
    require(game.replayPaused(),"Confirm did not pause playback");
    menu.playbackInput(game,false,true,0);
    require(!game.replayPlaying() && menu.currentPage()==MenuPage::Clip && menu.open(),"Back did not restore manager");
    selectRow(menu,1,game,online);selectRow(menu,0,game,online);
    require(game.replayNames().size()==1,"Keeping recording deleted it");
    selectRow(menu,1,game,online);selectRow(menu,1,game,online);
    require(game.replayNames().empty() && menu.currentPage()==MenuPage::Replays,"Delete did not refresh list");
}
void cardiffBrowser() {
    Game game; OnlineDrive online; MainMenu menu;
    selectRow(menu,2,game,online);selectRow(menu,2,game,online);
    require(menu.currentPage()==MenuPage::Cardiff && menu.rows()==5,"Cardiff browser missed a course");
    for(int row=0;row<4;++row){
        require(!menu.line(game,row).label.empty(),"Unnamed Cardiff course");
        selectRow(menu,row,game,online);
        require(menu.open() && game.mode==Mode::Roam && !game.eventPanelOpen(),"Offline browser started an event");
    }
    menu.cancel();
    require(menu.currentPage()==MenuPage::Server && menu.selected()==2,"Back missed Cardiff entry");
}
void connectToServer() {
    OnlineServer server("127.0.0.1",0);
    Game game; OnlineDrive online; MainMenu menu;
    selectRow(menu,2,game,online);
    selectRow(menu,0,game,online);
    menu.type("localhost:99999");menu.submitText();
    require(menu.editing(),"Server editor accepted invalid port");
    menu.selectText();
    const auto endpoint="127.0.0.1:"+std::to_string(server.port());
    menu.type(endpoint);menu.submitText();
    require(menu.currentPage()==MenuPage::Server && menu.selected()==1,"Server address did not apply");
    menu.choose(game,online);
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while(server.memberCount()!=1 && std::chrono::steady_clock::now()<deadline) {
        server.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    require(server.memberCount()==1 && game.serverEndpoint()==endpoint,"Menu connection missed the selected host");
    menu.connected=online.enabled();
    require(menu.line(game,1).label=="DISCONNECT","Connection action did not update");
    menu.choose(game,online);
    require(!online.enabled(),"Disconnect left the session active");
}
void editDriver() {
    Game game; OnlineDrive online; MainMenu menu(true,true);
    selectRow(menu,3,game,online);
    selectRow(menu,2,game,online);
    selectRow(menu,0,game,online);
    menu.horizontal(1);menu.choose(game,online); // Controller key B replaces the default name.
    menu.type("ryn");
    menu.submitText();
    selectRow(menu,1,game,online);
    menu.type("r4-wls");menu.submitText();
    selectRow(menu,2,game,online);
    selectRow(menu,3,game,online);
    DriverIdentity expected{"bryn",1,"R4-WLS"};
    require(menu.currentPage()==MenuPage::Profiles && game.driverIdentity()==expected,"Profile creation lost editor fields");
    selectRow(menu,1,game,online);
    selectRow(menu,0,game,online);menu.type("discard");menu.cancel();
    selectRow(menu,3,game,online);
    require(game.driverIdentity()==expected,"Cancelling text changed the driver");
    selectRow(menu,3,game,online);
    require(menu.currentPage()==MenuPage::Statistics && menu.line(game,3).detail.find("cars")!=std::string::npos,"Profile rewards inaccessible");
    menu.cancel();selectRow(menu,0,game,online);selectRow(menu,0,game,online);
    require(game.activeProfile()==0 && game.driverProfiles().size()==2,"Driver selection lost another profile");
}
}
int main() {
    try {cardiffBrowser();connectToServer();editDriver();wheelAndReplay();touchMenuBindings();}
    catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
