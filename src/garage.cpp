#include "game.hpp"
#include "map_navigation.hpp"
#include "workshop_layout.hpp"
#include <algorithm>
#include <limits>

namespace fz {
namespace {
constexpr std::array kits{"CLUB","SPORT","WORKS"};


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
void Game::updateCareer(bool finishedEvent) {
    if (finished && !finishedEvent) return;
    const Career previous=career;
    bool changed=!racing() && career.observe(mayhem.score.total(),mayhem.score.takedowns,mayhem.score.chain,jumpDistance);
    if (isTakedownRace(mode))
        changed=career.observe(resultScore,sharedRace.phase==OnlineRacePhase::None?mayhem.score.takedowns:onlineTakedowns,0,0);
    if (finishedEvent) {
        if (stats.eventsFinished<std::numeric_limits<std::int64_t>::max()) ++stats.eventsFinished;
        changed=true;
        if(mode==Mode::Circuit) career.finish(CareerEvent::Circuit);
        if(mode==Mode::Rally) career.finish(CareerEvent::Rally);
        if(mode==Mode::Junction) career.finish(CareerEvent::Junction);
        if(mode==Mode::Urban) career.finish(CareerEvent::Urban);
        if(mode==Mode::Drift) career.finish(CareerEvent::Drift);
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
}
