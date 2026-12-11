#include "career.hpp"
#include <cstdint>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace {
using namespace fz;
void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }

void freshGarage() {
    Career c;
    for (int i=0;i<16;++i)
        require(c.carUnlocked(i)==(i<2),"Fresh garage must have exactly two starter cars");
    require(!c.carUnlocked(-1) && !c.carUnlocked(16),"Out-of-range roster");
    require(c.carProgress(2)=="SCORE 0/500","Show first car score target");
    for (int i=0;i<int(TuneItem::Count);++i)
        require(c.partUnlocked(TuneItem(i),0),"All stock components available");
    require(c.partUnlocked(TuneItem::Shifting,1) && !c.partUnlocked(TuneItem::Shifting,2),"Manual always available");
    require(!c.partUnlocked(TuneItem::Count,1) && !c.partUnlocked(TuneItem::Tires,-1),"Invalid component choices");
    require(c.kitUnlocked(0) && c.kitUnlocked(1) && !c.kitUnlocked(2),"Two starter kits");
    require(!c.kitUnlocked(-1) && !c.kitUnlocked(3),"Invalid body kit");
    for (int i=0;i<Career::achievementCount;++i)
        require(!c.achievementEarned(i) && *c.achievementName(i),"Starter award state");
}

void attemptsAndProgress() {
    Career c;
    c.beginRun();
    require(c.observe(499,1,2,7.99f),"First drive earns new statistics");
    require(!c.observe(499,1,2,7.99f) && !c.observe(0,0,0,0),"Repeated ticks and lower counters add nothing");
    require(c.observe(500,3,3,8) && c.points==500 && c.takedowns==3,"Only new cumulative increments count");
    require(c.carUnlocked(2) && c.carUnlocked(6) && c.carUnlocked(7) && c.carUnlocked(9),"Separate achievement unlocks");
    require(c.achievementEarned(1) && c.achievementEarned(2) && c.achievementEarned(3),"Takedown, chain and jump awards");
    require(c.finish(CareerEvent::Junction) && !c.finish(CareerEvent::Circuit),"One result per attempt");
    require(c.junctions==1 && c.circuits==0 && !c.achievementEarned(0),"Junction is a distinct event");
    require(!c.observe(8000,10,8,90) && c.points==500,"A finished attempt cannot earn from result screens or ghosts");

    c.beginRun();
    c.observe(3000,0,0,0);
    require(c.points==3500 && c.takedowns==3 && !c.kitUnlocked(2),"Fresh attempt contributes; kit needs a race");
    require(c.kitProgress(2)=="RACES 0/1","Second unmet condition shown");
    require(c.finish(CareerEvent::Circuit) && !c.finish(CareerEvent::Circuit),"Finish transition is idempotent");
    require(c.kitUnlocked(2) && c.carUnlocked(3) && c.achievementEarned(0),"Circuit, kit and first finish unlock");
    require(!c.achievementEarned(4),"Circuit alone cannot earn double discipline");

    c.beginRun();
    c.observe(8500,3,4,15);
    c.finish(CareerEvent::Rally);
    require(c.achievementEarned(4) && c.takedowns==6 && c.points==12000,"Lifetime and bests span race modes");
    require(!c.carUnlocked(15) && c.carProgress(15)=="RACES 2/5","Final unlock still needs completed races");
    for (auto event : {CareerEvent::Rally,CareerEvent::Circuit,CareerEvent::Rally}) {
        c.beginRun();
        c.finish(event);
    }
    for (int i=0;i<16;++i)
        require(c.carUnlocked(i) && c.carProgress(i)=="UNLOCKED","All sixteen cars reachable");
    for (int i=0;i<int(TuneItem::Count);++i)
        for (int j=0;j<(TuneItem(i)==TuneItem::Shifting?2:3);++j)
            require(c.partUnlocked(TuneItem(i),j),"All tune options reachable");
}

void persistence() {
    Career c;
    c.observe(1234,2,3,8.5f);
    c.finish(CareerEvent::Rally);
    c.beginRun();
    c.finish(CareerEvent::Urban);
    c.beginRun();
    c.finish(CareerEvent::Drift);
    std::ostringstream save;
    c.write(save);
    std::istringstream input(save.str()+"NEXT_SECTION");
    Career loaded;
    std::string next;
    require(loaded.read(input) && (input>>next) && next=="NEXT_SECTION","Read one embedded career section");
    require(loaded.points==1234 && loaded.takedowns==2 && loaded.rallies==1 && loaded.bestChain==3 &&
            loaded.bestJumpCm==850 && loaded.urbanRaces==1 && loaded.driftRaces==1 && loaded.carUnlocked(4),"Persist counters, achievements and unlocks");
    std::istringstream loadAgain(save.str());
    require(c.read(loadAgain) && !c.finish(CareerEvent::Rally),"Reload does not clear an active finish latch");
    for (const char* bad : {"CAREER1 9 2","CAREER2 9 2 0 0 1 4 1","CAREER1 -1 0 0 0 0 0 0",
                            "CAREER1 9 2 0 0 1 9 1","CAREER1 9 2 0 0 1 4 -1",
                            "CAREER1 99999999999999999999 0 0 0 0 0 0"}) {
        std::istringstream broken(bad);
        require(!loaded.read(broken) && loaded.points==1234 && loaded.bestJumpCm==850,"Corrupt record is atomic");
    }
    loaded.beginRun();
    loaded.observe(-3,-8,99,std::numeric_limits<float>::quiet_NaN());
    require(loaded.bestChain==8 && loaded.bestJumpCm==850 && loaded.points==1234,"Invalid telemetry cannot poison progress");
    loaded.points=std::numeric_limits<std::int64_t>::max()-3;
    loaded.observe(9,0,0,0);
    require(loaded.points==std::numeric_limits<std::int64_t>::max(),"Lifetime score saturates without overflow");
}
}
int main() {
    try {
        freshGarage();
        attemptsAndProgress();
        persistence();
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
