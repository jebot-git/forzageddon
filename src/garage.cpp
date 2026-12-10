#include "game.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <unistd.h>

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
void Game::nextGaragePage() {
    garagePage=static_cast<GaragePage>((int(garagePage)+1)%3);
    if (garagePage==GaragePage::Workshop && browsingLocked()) catalog=car.modelIndex;
    inspectedPart=-1;
}
void Game::browseCar(int delta) {
    catalog=(catalog+carCount+delta%carCount)%carCount;
    inspectedPart=-1;
    if (browsingLocked()) { garagePage=GaragePage::Career; return; }
    rememberBuild();
    car.modelIndex=catalog;
    body=modelForCar(catalog);
    applyBuild();
    saveGarage();
}
void Game::service(bool changeBody,bool changeSetup,bool changePaint) {
    if (garagePage==GaragePage::Guide && changePaint) {
        sharedGibs=!sharedGibs;
        saveGarage();
        changePaint=false;
    }
    if (changeBody) browseCar(1);
    if (browsingLocked() || (!changeSetup && !changePaint)) return;
    if (changeSetup) car.setup=static_cast<RallySetup>((int(car.setup)+1)%3);
    if (changePaint) paint=(paint+1)%4;
    saveGarage();
}
void Game::selectTune(int delta) {
    if (!delta || garagePage==GaragePage::Guide) return;
    if (garagePage==GaragePage::Career || browsingLocked()) { browseCar(delta); return; }
    tuneRow=(tuneRow+optionCount+delta%optionCount)%optionCount;
    inspectedPart=-1;
}
const char* Game::optionName(int row) const {
    return row==int(TuneItem::Count)?"BODY KIT":tuneName(static_cast<TuneItem>(row));
}
const char* Game::optionValue(int row) const {
    if (row==int(TuneItem::Count))
        return kits[(row==tuneRow && inspectedPart>=0)?inspectedPart:bodyKit];
    auto item=static_cast<TuneItem>(row);
    auto tune=car.tune;
    if (row==tuneRow && inspectedPart>=0) setTuneIndex(tune,item,inspectedPart);
    return tuneValue(tune,item,car.modelIndex);
}
std::string Game::partLock() const {
    if (inspectedPart<0) return {};
    return tuneRow==int(TuneItem::Count)?career.kitProgress(inspectedPart):
                                         career.partProgress(static_cast<TuneItem>(tuneRow),inspectedPart);
}
void Game::adjustTune(int delta) {
    if (garagePage==GaragePage::Guide) return;
    if (garagePage==GaragePage::Career || browsingLocked()) { browseCar(delta); return; }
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
void Game::useGarageFile(const std::filesystem::path& path) {
    garagePath=path;
    std::ifstream file(path);
    std::string type; int selected;
    if (!(file>>type>>selected) || (type!="FZ1" && type!="FZ2")) return;
    const int slots=type=="FZ1"?2:carCount;
    if (selected<0 || selected>=slots) return;
    Career savedCareer;
    if (type=="FZ2" && !savedCareer.read(file)) return;
    auto loaded=builds;
    for (int slot=0;slot<slots;++slot) {
        auto& build=loaded[slot];
        int base,color,kit;
        if (!(file>>base>>color>>kit) || base<0 || base>2 || color<0 || color>3 || kit<0 || kit>2) return;
        build.setup=static_cast<RallySetup>(base); build.paint=color; build.kit=savedCareer.kitUnlocked(kit)?kit:0;
        for (int i=0;i<int(TuneItem::Count);++i) {
            int value;
            if (!(file>>value)) return;
            auto item=static_cast<TuneItem>(i);
            setTuneIndex(build.tune,item,value);
            if (tuneIndex(build.tune,item)!=value) return;
            if (!savedCareer.partUnlocked(item,value)) setTuneIndex(build.tune,item,0);
        }
    }
    // Earlier FZ1/FZ2 files end immediately after the garage.
    std::string option;
    int shared{};
    sharedGibs=!(file>>option>>shared && option=="SHARED_GIBS" && shared==0);
    career=savedCareer;
    car.modelIndex=career.carUnlocked(selected)?selected:0;
    catalog=car.modelIndex;
    builds=loaded; body=modelForCar(catalog); applyBuild();
}
void Game::updateCareer(bool finishedEvent) {
    if (finished && !finishedEvent) return;
    const Career previous=career;
    bool changed=career.observe(mayhem.score.total(),mayhem.score.takedowns,mayhem.score.chain,jumpDistance);
    if (finishedEvent) {
        const auto event=mode==Mode::Circuit?CareerEvent::Circuit:mode==Mode::Rally?CareerEvent::Rally:CareerEvent::Junction;
        changed|=career.finish(event);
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
    out<<"FZ2 "<<car.modelIndex<<'\n';
    career.write(out);
    for (const auto& build:builds) {
        out<<int(build.setup)<<' '<<build.paint<<' '<<build.kit;
        for (int i=0;i<int(TuneItem::Count);++i) out<<' '<<tuneIndex(build.tune,static_cast<TuneItem>(i));
        out<<'\n';
    }
    out<<"SHARED_GIBS "<<int(sharedGibs)<<'\n';
    out.close();
    std::error_code ec;
    if (out) std::filesystem::rename(temp,garagePath,ec);
    if (!out || ec) std::cerr<<"Could not save garage to "<<garagePath<<'\n';
}
}
