#include "game.hpp"
#include "map_navigation.hpp"
#include "workshop_layout.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <unistd.h>

namespace fz {
namespace {
constexpr std::array kits{"CLUB","SPORT","WORKS"};

std::string_view discoverySaveName(const RaceSite& site) {
    // These rally slots predate the map-based stage names. Keep the existing
    // on-disk identifiers when loading and saving a player's discoveries.
    if (site.mode==Mode::Rally && site.routeIndex==0) return "SWITCHBACK RUN";
    if (site.mode==Mode::Rally && site.routeIndex==2) return "Glyn Forest Traverse";
    if (site.mode==Mode::Rally && site.routeIndex==3) return "Corris Slate Climb";
    if (site.mode==Mode::Rally && site.routeIndex==5) return "North Moor Rally";
    if (site.mode==Mode::Rally && site.routeIndex==6) return "Glyn East Rally";
    return site.name;
}
}
void Game::rememberBuild() {
    builds[car.modelIndex]={paint,car.setup,car.tune,bodyKit};
}
void Game::applyBuild() {
    const auto& build=builds[car.modelIndex];
    paint=build.paint;
    car.setup=build.setup;
    car.tune=build.tune;
    bodyKit=build.kit;
}
int Game::unlockedCars() const {
    int count=0;
    for (int i=0;i<carCount;++i) count+=career.carUnlocked(i);
    return count;
}
void Game::openPanel(GaragePage page,bool fromMainMenu) {
    if(!inPanel) {
        panelFromMenu=fromMainMenu;backToWorkshop=false;showroomYaw=0;
        if(page==GaragePage::Workshop)catalog=car.modelIndex;
        pendingUp=pendingDown=false;
    }
    if(workshopOpen() && page!=GaragePage::Workshop)backToWorkshop=true;
    if(page==GaragePage::Workshop)backToWorkshop=false;
    garagePage=page;inPanel=true;inspectedPart=-1;
    rowStickHeld=carStickHeld=true;
}
bool Game::closePanel() {
    if(!inPanel)return false;
    if(backToWorkshop) {openPanel(GaragePage::Workshop);return false;}
    const bool menu=panelFromMenu;
    inPanel=panelFromMenu=false;catalog=car.modelIndex;inspectedPart=-1;
    pendingUp=pendingDown=false;
    return menu;
}
bool Game::togglePanel(GaragePage page) {
    if(inPanel && garagePage==page)return closePanel();
    openPanel(page);return false;
}
bool Game::confirmMap() {
    if(!inPanel || garagePage!=GaragePage::Map)return false;
    const bool service=mapSelection>=int(raceSites().size());
    if(!activateMapDestination(*this))return false;
    inPanel=backToWorkshop=panelFromMenu=false;
    if(service)openPanel(GaragePage::Workshop);
    return true;
}
void Game::rotateShowroom(float radians) {
    if(workshopOpen() && std::isfinite(radians))showroomYaw=std::remainder(showroomYaw+radians,2*iron::pi);
}
void Game::workshopSticks(float rowAxis,float carAxis) {
    if(!workshopOpen())return;
    auto edge=[](float value,bool& held) {
        if(std::abs(value)<.32f)held=false;
        if(held || std::abs(value)<.68f)return 0;
        held=true;return value>0?1:-1;
    };
    const int row=edge(-rowAxis,rowStickHeld),vehicle=edge(carAxis,carStickHeld);
    if(row)selectTune(row);
    if(vehicle)browseCar(vehicle);
}
VehicleTune Game::previewTune() const {
    VehicleTune tune=browsingLocked()?VehicleTune{}:car.tune;
    if(!browsingLocked() && inspectedPart>=0 && tuneRow<int(TuneItem::Count))
        setTuneIndex(tune,static_cast<TuneItem>(tuneRow),inspectedPart);
    return tune;
}
int Game::previewKit() const {
    return browsingLocked()?0:(inspectedPart>=0 && tuneRow==int(TuneItem::Count)?inspectedPart:bodyKit);
}
void Game::nextGaragePage() {
    openPanel(static_cast<GaragePage>((int(garagePage)+1)%4));
}
void Game::browseCar(int delta) {
    catalog=(catalog+carCount+delta%carCount)%carCount;
    inspectedPart=-1;
    if (browsingLocked()) return;
    rememberBuild();
    car.modelIndex=catalog;
    body=modelForCar(catalog);
    applyBuild();
    saveGarage();
}
void Game::service(bool changeBody,bool changeSetup,bool changePaint) {
    if (garagePage==GaragePage::Guide || garagePage==GaragePage::Map) return;
    if (changeBody) browseCar(1);
    if (garagePage!=GaragePage::Workshop || browsingLocked() || (!changeSetup && !changePaint)) return;
    if (changeSetup) car.setup=static_cast<RallySetup>((int(car.setup)+1)%3);
    if (changePaint) paint=(paint+1)%4;
    saveGarage();
}
void Game::selectTune(int delta) {
    if (garagePage==GaragePage::Map) { selectMapDestination(*this,delta); return; }
    if (!delta || garagePage==GaragePage::Guide) return;
    if (garagePage==GaragePage::Career) { browseCar(delta); return; }
    selectTuneRow(workshopNextRow(tuneRow,delta));
}
void Game::selectTuneRow(int row) {
    tuneRow=std::clamp(row,0,optionCount-1);
    inspectedPart=-1;
}
const char* Game::optionName(int row) const {
    return row==int(TuneItem::Count)?"BODY KIT":tuneName(static_cast<TuneItem>(row));
}
const char* Game::optionValue(int row) const {
    if (row==int(TuneItem::Count))
        return kits[previewKit()];
    auto item=static_cast<TuneItem>(row);
    return tuneValue(previewTune(),item,catalog);
}
std::string Game::partLock() const {
    if (inspectedPart<0) return {};
    return tuneRow==int(TuneItem::Count)?career.kitProgress(inspectedPart):
                                         career.partProgress(static_cast<TuneItem>(tuneRow),inspectedPart);
}
void Game::adjustTune(int delta) {
    if (garagePage==GaragePage::Map) { selectMapDestination(*this,delta); return; }
    if (garagePage==GaragePage::Guide) return;
    if (garagePage==GaragePage::Career) { browseCar(delta); return; }
    if (browsingLocked())return;
    if (tuneRow==int(TuneItem::Count)) {
        const int base=inspectedPart>=0?inspectedPart:bodyKit;
        const int next=(base+3+delta%3)%3;
        if (!career.kitUnlocked(next)) { inspectedPart=next; return; }
        bodyKit=next;
    } else {
        const auto item=static_cast<TuneItem>(tuneRow);
        auto tune=car.tune;
        if (inspectedPart>=0) setTuneIndex(tune,item,inspectedPart);
        cycleTune(tune,item,delta);
        const int next=tuneIndex(tune,item);
        if (!career.partUnlocked(item,next)) { inspectedPart=next; return; }
        car.tune=tune;
    }
    inspectedPart=-1;
    saveGarage();
}
void Game::toggleShifting() {
    inspectedPart=-1;
    cycleTune(car.tune,TuneItem::Shifting);
    saveGarage();
}
void Game::paddles(bool garage,bool down,bool up) {
    if (down==up) return;
    if (garage && garagePage==GaragePage::Guide) {
        if (down) environment.setHour(float((int(environment.hour)/6+1)*6));
        else environment.setWeather(Weather((int(environment.weather)+1)%4),true);
    } else if (garage) adjustTune(up?1:-1);
    else { pendingDown|=down; pendingUp|=up; }
}
void Game::garageButtons(bool garage,bool previous,bool next) {
    if (garage) {
        selectTune(int(next && !nextRow)-int(previous && !previousRow));
        pendingUp=pendingDown=false;
    }
    if (garageWasOpen && !garage) { catalog=car.modelIndex; inspectedPart=-1; }
    garageWasOpen=garage;
    previousRow=previous; nextRow=next;
}
void Game::toggleRadio() {
    radioEnabled=!radioEnabled;
    saveGarage();
}
void Game::useGarageFile(const std::filesystem::path& path) {
    garagePath=path;
    radioEnabled=true;
    std::ifstream file(path);
    std::string type; int selected;
    if (!(file>>type>>selected) || (type!="FZ1" && type!="FZ2" && type!="FZ3" && type!="FZ4")) return;
    const int slots=type=="FZ1"?2:carCount;
    if (selected<0 || selected>=slots) return;
    Career savedCareer;
    if (type!="FZ1" && !savedCareer.read(file)) return;
    int tuneCount=int(TuneItem::Count);
    if(type=="FZ1" || type=="FZ2") tuneCount=int(TuneItem::Differential);
    if(type=="FZ3") tuneCount=int(TuneItem::AntiRoll);
    auto loaded=builds;
    for (int slot=0;slot<slots;++slot) {
        auto& build=loaded[slot];
        int base,color,kit;
        if (!(file>>base>>color>>kit) || base<0 || base>2 || color<0 || color>3 || kit<0 || kit>2) return;
        build.setup=static_cast<RallySetup>(base); build.paint=color; build.kit=savedCareer.kitUnlocked(kit)?kit:0;
        build.tune={};
        for (int i=0;i<tuneCount;++i) {
            int value;
            if (!(file>>value)) return;
            auto item=static_cast<TuneItem>(i);
            setTuneIndex(build.tune,item,value);
            if (tuneIndex(build.tune,item)!=value) return;
            if (!savedCareer.partUnlocked(item,value)) setTuneIndex(build.tune,item,0);
        }
    }
    // Older FZ2 saves end after the vehicle builds. Persist names independently
    // of catalog order so adding a course cannot transfer a discovery.
    bool savedRadio=true;
    std::string section;
    if (file>>section && section=="DISCOVERED") {
        std::string name;
        const auto& sites=raceSites();
        while (file>>std::quoted(name)) {
            if (name=="RADIO") {
                int value;
                if (file>>value && (value==0 || value==1)) savedRadio=value!=0;
                continue;
            }
            const auto found=std::find_if(sites.begin(),sites.end(),[&](const RaceSite& s){ return discoverySaveName(s)==name || s.name==name; });
            if (found!=sites.end()) discoveries[size_t(found-sites.begin())]=true;
        }
    }
    radioEnabled=savedRadio;
    career=savedCareer;
    car.modelIndex=career.carUnlocked(selected)?selected:0;
    catalog=car.modelIndex;
    builds=loaded; body=modelForCar(catalog); applyBuild();
}
void Game::updateCareer(bool finishedEvent) {
    if (finished && !finishedEvent) return;
    const Career previous=career;
    bool changed=!racing() && career.observe(mayhem.score.total(),mayhem.score.takedowns,mayhem.score.chain,jumpDistance);
    if (finishedEvent) {
        if(mode==Mode::Circuit) changed|=career.finish(CareerEvent::Circuit);
        if(mode==Mode::Rally) changed|=career.finish(CareerEvent::Rally);
        if(mode==Mode::Junction) changed|=career.finish(CareerEvent::Junction);
    }
    if (!changed) return;
    for (int i=0;i<carCount;++i) {
        if (career.carUnlocked(i) && !previous.carUnlocked(i)) {
            careerNotice=std::string("UNLOCKED   ")+carSpec(i).name;
            careerNoticeTime=4.f;
        }
    }
    saveGarage();
}
void Game::saveGarage() {
    rememberBuild();
    if (garagePath.empty()) return;
    auto temp=garagePath; temp+="."+std::to_string(getpid())+".tmp";
    std::ofstream out(temp,std::ios::trunc);
    out<<"FZ4 "<<car.modelIndex<<'\n';
    career.write(out);
    for (const auto& build:builds) {
        out<<int(build.setup)<<' '<<build.paint<<' '<<build.kit;
        for (int i=0;i<int(TuneItem::Count);++i) out<<' '<<tuneIndex(build.tune,static_cast<TuneItem>(i));
        out<<'\n';
    }
    out<<"DISCOVERED\n";
    for (size_t i=0;i<discoveries.size();++i)
        if (discoveries[i]) out<<std::quoted(discoverySaveName(raceSites()[i]))<<'\n';
    out<<"RADIO "<<int(radioEnabled)<<'\n';
    out.close();
    std::error_code ec;
    if (out) std::filesystem::rename(temp,garagePath,ec);
    if (!out || ec) std::cerr<<"Could not save garage to "<<garagePath<<'\n';
}
}
