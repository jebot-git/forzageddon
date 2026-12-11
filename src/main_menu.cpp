#include "main_menu.hpp"
#include "online_drive.hpp"
#include "radio_region.hpp"
#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstdlib>

namespace fz {
namespace {
bool validAddress(std::string_view text) {
    auto colon=text.find(':');
    auto host=text.substr(0,colon);
    if(host.empty() || host.size()>253)return false;
    while(!host.empty()) {
        auto dot=host.find('.');
        auto label=host.substr(0,dot);
        if(label.empty() || label.size()>63 || label.front()=='-' || label.back()=='-')return false;
        for(unsigned char c:label)if(!std::isalnum(c) && c!='-')return false;
        if(dot==host.npos)break;
        host.remove_prefix(dot+1);
        if(host.empty())break; // Fully qualified DNS names may end with a dot.
    }
    if(colon==text.npos)return true;
    unsigned port{};
    auto last=text.data()+text.size();
    auto [end,error]=std::from_chars(text.data()+colon+1,last,port);
    return error==std::errc{} && end==last && port>0 && port<=65535;
}
}

bool MainMenu::playbackInput(Game& game,bool accept,bool back,int seek) {
    if(!game.replayPlaying())return false;
    if(back){game.stopReplay();refreshPlayback(game);}
    else if(accept)game.toggleReplayPause();
    else if(seek)game.seekReplay(float(seek)*5.f);
    return true;
}
void MainMenu::refreshPlayback(Game& game) {
    if(watching && !game.replayPlaying()) {
        watching=false;
        visible=true;
        enter(MenuPage::Clip);
    }
}
WheelCommands MainMenu::wheel(const Controls& input,WheelCommands buttons,bool focused,Game& game,bool physicalWheel) {
    auto edge=[](float value,bool& held) {
        if(value<.30f) held=false;
        if(value<.70f || held)return false;
        held=true;return true;
    };
    if(!focused || !(open() || game.panelOpen() || game.eventPanelOpen() || game.replayPlaying())) {
        wheelTurnHeld=gasHeld=brakeHeld=true;
        return buttons;
    }
    const int turn=edge(std::abs(input.steer),wheelTurnHeld)?(input.steer>0?1:-1):0;
    buttons.restart|=edge(input.throttle,gasHeld) || buttons.menuAccept;
    buttons.guide|=edge(input.brake,brakeHeld);
    if(open()) {
        wheelHints=physicalWheel;
        if(editing() && turn)horizontal(turn);
        else if(turn)move(turn);
    } else if(game.panelOpen()) {
        const int row=turn+int(buttons.menuDown)-int(buttons.menuUp);
        if(row)game.selectTune(row>0?1:-1);
    }
    return buttons;
}
void MainMenu::enter(MenuPage target,int selected) {
    page=target;selection=selected;notice.clear();
}
std::string MainMenu::defaultEndpoint(const Game& game) {
#ifndef __ANDROID__
    // An explicit launch override takes precedence over the last address.
    if(const char* overrideEndpoint=std::getenv("FZ_ONLINE_ENDPOINT")) return overrideEndpoint;
#endif
    const auto& savedEndpoint=game.serverEndpoint();
    return savedEndpoint.empty()?configuredOnlineEndpoint():savedEndpoint;
}

void MainMenu::beginEdit(MenuField target) {
    field=target;returnPage=page;
    buffer=field==MenuField::Address?endpoint:field==MenuField::Name?draft.name:draft.registration;
    uppercase=field==MenuField::Registration;replaceInput=true;
    enter(MenuPage::Keyboard);
}

std::string MainMenu::keyLabel(int key) const {
    if(key<int(letters.size())) {
        char c=letters[key];
        if(uppercase && c>='a' && c<='z')c=char(c-'a'+'A');
        return std::string(1,c);
    }
    constexpr const char* controls[]{"Space","Aa","Del","Clear","OK","Back"};
    return controls[key-letters.size()];
}
void MainMenu::type(std::string_view text) {
    if(!editing())return;
    const size_t limit=field==MenuField::Address?259u:field==MenuField::Name?20u:8u;
    for(unsigned char c:text) {
        if(c<32 || c>126)continue;
        if(field==MenuField::Registration) {
            c=static_cast<unsigned char>(std::toupper(c));
            if(!std::isalnum(c) && c!='-' && c!=' ')continue;
        }
        if(replaceInput){buffer.clear();replaceInput=false;}
        if(buffer.size()<limit)buffer+=char(c);
    }
    notice.clear();
}
void MainMenu::erase() {
    if(replaceInput)buffer.clear();
    else if(!buffer.empty())buffer.pop_back();
    replaceInput=false;notice.clear();
}
void MainMenu::keyPress() {
    if(selection<int(letters.size())){type(keyLabel(selection));return;}
    switch(selection-int(letters.size())) {
    case 0:type(" ");break;
    case 1:uppercase=!uppercase;break;
    case 2:erase();break;
    case 3:buffer.clear();replaceInput=false;break;
    case 4:acceptText();break;
    case 5:cancel();break;
    }
}
void MainMenu::acceptText() {
    if(field==MenuField::Address) {
        if(!validAddress(buffer)){notice="Enter a hostname or IPv4 address, optionally with a port";return;}
        endpoint=buffer;enter(returnPage,1);
    } else {
        auto identity=draft;
        if(field==MenuField::Name)identity.name=buffer;
        else identity.registration=buffer;
        if(!validDriverIdentity(identity)){
            notice=field==MenuField::Name?"Enter a driver name":"Include a letter or digit on the plate";return;
        }
        draft=std::move(identity);enter(returnPage,field==MenuField::Name?0:1);
    }
}
bool MainMenu::cancel() {
    switch(page){
    case MenuPage::Home:return false;
    case MenuPage::Replays:enter(MenuPage::Home,4);break;
    case MenuPage::Clip:enter(MenuPage::Replays,1+int(completedRace)+int(clip-firstClip));break;
    case MenuPage::ConfirmDelete:enter(MenuPage::Clip,1);break;
    case MenuPage::Server:enter(MenuPage::Home,2);break;
    case MenuPage::Cardiff:enter(MenuPage::Server,2);break;
    case MenuPage::Profiles:enter(MenuPage::Home,3);break;
    case MenuPage::Keyboard:enter(returnPage,field==MenuField::Registration?1:0);break;
    case MenuPage::Identity:enter(MenuPage::Profiles,creating?2:1);break;
    case MenuPage::Statistics:enter(MenuPage::Profiles,3);break;
    case MenuPage::Drivers:enter(MenuPage::Profiles);break;
    }
    return true;
}
MenuAction MainMenu::choose(Game& game,OnlineDrive& online) {
    if(page==MenuPage::Home) {
        auto action=activate();
        if(action==MenuAction::Online) {
            if(endpoint.empty())endpoint=defaultEndpoint(game);
            enter(MenuPage::Server,endpoint.empty()?0:1);
        } else if(action==MenuAction::Profiles)enter(MenuPage::Profiles);
        else if(action==MenuAction::Replays) {
            completedRace=game.hasCompletedReplay();
            clips=game.replayNames();firstClip=0;enter(MenuPage::Replays);
        } else return action;
    } else if(page==MenuPage::Replays) {
        const int count=int(std::min<size_t>(clipsPerPage,clips.size()-firstClip));
        const int first=1+int(completedRace);
        if(selection<first) {
            if(selection==0?game.saveReplay():game.saveCompletedReplay()){clips=game.replayNames();firstClip=0;notice="Replay saved";}
            else notice="No recording available or save failed";
        } else if(selection<first+count) {
            clip=firstClip+selection-first;enter(MenuPage::Clip);
        } else if(clips.size()>clipsPerPage && selection==count+first) {
            firstClip+=count;if(firstClip==clips.size())firstClip=0;
            enter(MenuPage::Replays,first);
        } else cancel();
    } else if(page==MenuPage::Clip) {
        if(selection==0){
            if(game.playReplay(clip)){watching=true;visible=false;}
            else notice="Could not open recording";
        } else if(selection==1)enter(MenuPage::ConfirmDelete);
        else cancel();
    } else if(page==MenuPage::ConfirmDelete) {
        if(!selection)cancel();
        else if(game.deleteReplay(clip)){
            clips=game.replayNames();firstClip=0;enter(MenuPage::Replays);notice="Replay deleted";
        } else notice="Could not delete recording";
    } else if(page==MenuPage::Server) {
        if(selection==0) beginEdit(MenuField::Address);
        else if(selection==3) cancel();
        else if(selection==2) {
            cardiffSites.clear();
            const auto& sites=raceSites();
            for(size_t i=0;i<sites.size();++i)
                if(isTakedownRace(sites[i].mode))cardiffSites.push_back(int(i));
            enter(MenuPage::Cardiff);
        }
        else if(online.enabled())online.stop();
        else if(!validAddress(endpoint)){beginEdit(MenuField::Address);notice="Enter a hostname or IPv4 address"; }
        else {
            const bool persisted=game.setServerEndpoint(endpoint);
            online.start(endpoint);
            notice=persisted?"":"Address saved for this session only";
        }
    } else if(page==MenuPage::Cardiff) {
        if(selection==int(cardiffSites.size()))cancel();
        else if(game.mode!=Mode::Roam)notice="Return to free drive to join a race";
        else if(online.joinCardiff(game,cardiffSites[selection]))visible=false;
        else notice=online.enabled()?"Waiting for server connection":"Connect to a server to join a race";
    } else if(page==MenuPage::Profiles) {
        if(selection==0) {
            driverCount=int(game.driverProfiles().size());
            firstDriver=(game.activeProfile()/pageSize)*pageSize;
            enter(MenuPage::Drivers,game.activeProfile()-firstDriver);
        } else if(selection==1 || selection==2) {
            creating=selection==2;
            if(creating){
                int n=int(game.driverProfiles().size()+1);
                draft={"Driver "+std::to_string(n),0,"FZ"+std::to_string(n)};
            } else draft=game.driverIdentity();
            enter(MenuPage::Identity);
        } else if(selection==3)enter(MenuPage::Statistics,4);
        else cancel();
    } else if(page==MenuPage::Drivers) {
        int count=std::min(pageSize,driverCount-firstDriver);
        if(selection<count) {
            if(!game.selectDriverProfile(firstDriver+selection))notice="Could not switch driver";
            else enter(MenuPage::Profiles);
        } else if(selection==count && driverCount>pageSize) {
            firstDriver=(firstDriver+pageSize>=driverCount)?0:firstDriver+pageSize;
            enter(MenuPage::Drivers);
        } else cancel();
    } else if(page==MenuPage::Identity) {
        if(selection==0)beginEdit(MenuField::Name);
        else if(selection==1)beginEdit(MenuField::Registration);
        else if(selection==2)draft.icon=(draft.icon+1)%int(driverIconNames.size());
        else if(selection==3) {
            const bool ok=creating?game.createDriverProfile(draft):game.updateDriverProfile(draft);
            if(ok)enter(MenuPage::Profiles);else notice="Could not save this driver";
        } else cancel();
    } else if(page==MenuPage::Statistics) {
        if(selection==4){visible=false;game.openPanel(Game::GaragePage::Career,true);}
        else if(selection==5)cancel();
    } else keyPress();
    return MenuAction::None;
}
std::string_view MainMenu::title() const {
    switch(page){
    case MenuPage::Home:return "FORZAGEDDON";
    case MenuPage::Replays:return "REPLAY MANAGER";
    case MenuPage::Clip:return "REPLAY";
    case MenuPage::ConfirmDelete:return "DELETE REPLAY?";
    case MenuPage::Server:return "CONNECT TO SERVER";
    case MenuPage::Cardiff:return "CARDIFF RACES";
    case MenuPage::Profiles:return "DRIVER PROFILE";
    case MenuPage::Drivers:return "SELECT DRIVER";
    case MenuPage::Identity:return creating?"NEW DRIVER":"EDIT DRIVER";
    case MenuPage::Statistics:return "DRIVER RECORD";
    case MenuPage::Keyboard:return field==MenuField::Name?"DRIVER NAME":field==MenuField::Address?"SERVER ADDRESS":"REGISTRATION";
    }
    return {};
}
std::string MainMenu::subtitle(const Game& game) const {
    if(editing()) {
        const auto text=buffer.size()>36?"..."+buffer.substr(buffer.size()-33):buffer;
        return text.empty()?"_":text+(replaceInput?"":"_");
    }
    if(page==MenuPage::Clip || page==MenuPage::ConfirmDelete)return clips[clip];
    if(page==MenuPage::Replays)return std::to_string(clips.size())+" saved recordings";
    if(page==MenuPage::Server || page==MenuPage::Cardiff)
        return onlineDetail.empty()?"Free drive and Cardiff races":onlineDetail;
    return game.driverIdentity().name+"  /  "+game.driverIdentity().registration;
}
std::string_view MainMenu::hint(bool touch) const {
    if(!notice.empty())return notice;
    if(!saved && page==MenuPage::Home)return "Steering changed for this session";
    if(wheelHints){
        if(editing())return "Wheel selects key   /   Paddles change row   /   Gas enters";
        return "Wheel selects   /   Gas confirms   /   Brake goes back";
    }
    if(editing())return touch?"Stick selects a key   /   A or RT enters   /   B goes back":"Type or click keys   /   Enter saves   /   Esc cancels";
    if(page==MenuPage::Identity)return "Save driver to apply your changes";
    return touch?"X/Y   Select    A/RT   Choose    B/LT   Back":"Arrows / D-pad   Select      Enter / A   Choose";
}
MenuLine MainMenu::line(const Game& g,int row) const {
    const auto& id=g.driverIdentity();
    if(page==MenuPage::Home) {
        switch(item(row)){
        case MenuAction::Drive:return {"DRIVE",{}};
        case MenuAction::Workshop:return {"WORKSHOP",{}};
        case MenuAction::Online:return {"CONNECT TO SERVER",onlineDetail};
        case MenuAction::Profiles:return {"DRIVER PROFILE",id.name+"   /   "+id.registration,id.icon};
        case MenuAction::Replays:return {"REPLAYS",{}};
        case MenuAction::Steering:return {"STEERING",trackedWheel?"Tracked wheel":"Thumbstick"};
        case MenuAction::Radio:{
            std::string station(radioStationName(radioRegionAt(g.car.x,g.car.z)));
            if(g.radioEnabled && !radioTitle.empty())station+="  /  "+std::string(radioTitle);
            return {g.radioEnabled?"RADIO   /   ON":"RADIO   /   OFF",station};
        }
        default:return {"QUIT GAME",{}};
        }
    }
    if(page==MenuPage::Replays){
        const int count=int(std::min<size_t>(clipsPerPage,clips.size()-firstClip));
        const int first=1+int(completedRace);
        if(!row)return {"SAVE RECENT DRIVE",{}};
        if(completedRace && row==1)return {"SAVE LAST COMPLETED RACE",{}};
        if(row<count+first)return {"RECORDING",clips[firstClip+row-first]};
        if(row==count+first && clips.size()>clipsPerPage)return {"MORE RECORDINGS",{}};
    }
    if(page==MenuPage::Clip){
        if(!row)return {"PLAY","Paddles seek   /   Confirm pauses   /   Back exits"};
        if(row==1)return {"DELETE",{}};
    }
    if(page==MenuPage::ConfirmDelete)return {row?"DELETE RECORDING":"KEEP RECORDING",{}};
    if(page==MenuPage::Server){
        if(row==0)return {"SERVER ADDRESS",endpoint.empty()?"Enter host or host:port":endpoint};
        if(row==1)return {connected?"DISCONNECT":"CONNECT",{}};
        if(row==2)return {"CARDIFF RACES","Multiplayer   /   2 to 8 drivers"};
    }
    if(page==MenuPage::Cardiff && row<int(cardiffSites.size())){
        const auto& site=raceSites().at(cardiffSites[row]);
        return {site.name,site.mode==Mode::Drift?"Drift takedown":"Urban takedown"};
    }
    if(page==MenuPage::Profiles){
        if(row==0)return {"SELECT DRIVER",id.name,id.icon};
        if(row==1)return {"EDIT DRIVER","Name, icon and registration"};
        if(row==2)return {"NEW DRIVER",{}};
        if(row==3)return {"STATISTICS AND UNLOCKS",{}};
    }
    if(page==MenuPage::Drivers){
        int count=std::min(pageSize,driverCount-firstDriver);
        if(row<count) {
            const auto& driver=g.driverProfiles()[firstDriver+row];
            return {driver.name,(g.activeProfile()==firstDriver+row?"Active   /   ":"")+driver.registration,driver.icon};
        }
        if(row==count && driverCount>pageSize)return {"MORE DRIVERS",{}};
    }
    if(page==MenuPage::Identity){
        if(row==0)return {"NAME",draft.name};
        if(row==1)return {"REGISTRATION",draft.registration};
        if(row==2)return {"ICON",std::string(driverIconNames[draft.icon]),draft.icon};
        if(row==3)return {creating?"CREATE DRIVER":"SAVE DRIVER",{}};
    }
    if(page==MenuPage::Statistics){
        const auto& stats=g.driverStats();
        if(row==0){
            char details[96];std::snprintf(details,sizeof(details),"%.1f km   /   %.1f hours",stats.distanceMetres*.001,stats.drivingSeconds/3600.);
            return {"DISTANCE AND DRIVE TIME",details};
        }
        if(row==1)return {"TOP SPEED AND FINISHES",std::to_string(std::lround(stats.topSpeedKph))+" km/h   /   "+std::to_string(stats.eventsFinished)+" events"};
        if(row==2)return {"CAREER",std::to_string(g.career.points)+" points   /   "+std::to_string(g.career.takedowns)+" takedowns"};
        if(row==3){
            int earned=0;for(int i=0;i<Career::achievementCount;++i)if(g.career.achievementEarned(i))++earned;
            return {"UNLOCKS",std::to_string(g.unlockedCars())+"/"+std::to_string(carCount)+" cars   /   "+std::to_string(earned)+"/"+std::to_string(Career::achievementCount)+" achievements"};
        }
        if(row==4)return {"VIEW CAREER REWARDS",{}};
    }
    return {"BACK",{}};
}
}
