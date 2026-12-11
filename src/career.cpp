#include "career.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <istream>
#include <limits>
#include <ostream>

namespace fz {
namespace {

enum class Metric { Open, Points, Takedowns, Circuit, Rally, Races, Junction, Chain, JumpCm };
using enum Metric;
struct Goal { Metric metric = Open; int target{}; };
struct Rule { Goal first{}, second{}, third{}; };

constexpr Goal firstFinish{Races,1}, trafficCheck{Takedowns,3}, pileup{Chain,3}, airMail{JumpCm,800};
constexpr Rule firstBoth{{Circuit,1},{Rally,1}};
constexpr Rule worksKit{{Points,3500},firstFinish};

// Stable indices match the garage roster and its saved per-car builds.
constexpr std::array<Rule,16> carRules{{
    {}, {}, {{Points,500}}, {{Circuit,1}}, {{Rally,1}}, {{Points,2500}},
    {trafficCheck}, {pileup}, {{Junction,1}}, {airMail},
    {{Rally,2},{Points,3000}}, {{Circuit,2},{Points,5000}},
    {{Takedowns,6},{Points,6000}}, {{Rally,3},{Circuit,2}},
    {{JumpCm,1500},{Rally,2}}, {{Points,12000},{Races,5},{Chain,4}}
}};

struct Achievement { const char* name; Rule rule; };
constexpr std::array<Achievement,Career::achievementCount> achievements{{
    {"FIRST FINISH",{firstFinish}}, {"TRAFFIC CHECK",{trafficCheck}},
    {"PILEUP",{pileup}}, {"AIRMAIL",{airMail}}, {"DOUBLE DISCIPLINE",firstBoth}
}};

struct Parts { std::array<Rule,3> option{}; int count = 3; };
constexpr std::array<Parts,static_cast<int>(TuneItem::Count)> partRules = [] {
    std::array<Parts,static_cast<int>(TuneItem::Count)> parts{};
    auto set = [&](TuneItem item, int choice, Rule rule) {
        parts[static_cast<int>(item)].option[choice] = rule;
    };
    set(TuneItem::Engine,2,{{Points,2000}});
    set(TuneItem::Gearbox,1,{firstFinish});
    set(TuneItem::Drive,2,{trafficCheck});
    set(TuneItem::FinalDrive,2,{{Points,800}});
    set(TuneItem::Tires,1,{{Circuit,1}});
    set(TuneItem::Tires,2,{{Rally,1}});
    set(TuneItem::Suspension,1,{airMail});
    set(TuneItem::Suspension,2,{{Circuit,1}});
    set(TuneItem::Differential,2,{{Rally,1}});
    set(TuneItem::AntiRoll,2,{firstFinish});
    parts[static_cast<int>(TuneItem::Shifting)].count = 2;
    return parts;
}();

std::int64_t add(std::int64_t base, std::int64_t increase) {
    return base + std::min(increase,std::numeric_limits<std::int64_t>::max()-base);
}

std::int64_t value(const Career& career, Metric metric) {
    switch (metric) {
        case Open: return 0;
        case Points: return career.points;
        case Takedowns: return career.takedowns;
        case Circuit: return career.circuits;
        case Rally: return career.rallies;
        case Races: return add(add(career.circuits,career.rallies),add(career.urbanRaces,career.driftRaces));
        case Junction: return career.junctions;
        case Chain: return career.bestChain;
        case JumpCm: return career.bestJumpCm;
    }
    return 0;
}

Goal missing(const Career& career, Rule rule) {
    for (Goal goal : {rule.first,rule.second,rule.third})
        if (value(career,goal.metric)<goal.target) return goal;
    return {};
}

const char* label(Metric metric) {
    switch (metric) {
        case Open: return "";
        case Points: return "SCORE";
        case Takedowns: return "TAKEDOWNS";
        case Circuit: return "CIRCUITS";
        case Rally: return "RALLIES";
        case Races: return "RACES";
        case Junction: return "JUNCTIONS";
        case Chain: return "CHAIN";
        case JumpCm: return "JUMP";
    }
    return "";
}

std::string progress(const Career& career, Rule rule) {
    const auto goal=missing(career,rule);
    if (goal.metric==Open) return "UNLOCKED";
    auto current=value(career,goal.metric);
    auto target=goal.target;
    if (goal.metric==JumpCm) {
        return "JUMP "+std::to_string(current/100)+"/"+std::to_string(target/100)+" M";
    }
    return std::string(label(goal.metric))+" "+std::to_string(current)+"/"+std::to_string(target);
}

template<class T, std::size_t N>
bool inRange(int index,const std::array<T,N>&) { return index>=0 && std::size_t(index)<N; }

const Rule* partRule(TuneItem item, int option) {
    int index=static_cast<int>(item);
    if (!inRange(index,partRules) || option<0 || option>=partRules[index].count) return nullptr;
    return &partRules[index].option[option];
}
} // namespace

void Career::beginRun() {
    seenScore=0;
    seenTakedowns=0;
    runFinished=false;
}

bool Career::observe(int runScore, int runTakedowns, int chain, float landedJumpMetres) {
    if (runFinished) return false;
    const int nextScore=std::max(runScore,seenScore);
    const int nextTakedowns=std::max(runTakedowns,seenTakedowns);
    const auto nextPoints=add(points,nextScore-seenScore);
    const auto nextTotal=add(takedowns,nextTakedowns-seenTakedowns);
    const int nextChain=std::max(bestChain,std::clamp(chain,0,8));
    int nextJump=bestJumpCm;
    if (std::isfinite(landedJumpMetres) && landedJumpMetres>0) {
        const double cm=std::min(100.*landedJumpMetres,double(std::numeric_limits<int>::max()));
        nextJump=std::max(bestJumpCm,static_cast<int>(std::floor(cm)));
    }
    const bool changed=nextPoints!=points || nextTotal!=takedowns || nextChain!=bestChain || nextJump!=bestJumpCm;
    points=nextPoints;
    takedowns=nextTotal;
    bestChain=nextChain;
    bestJumpCm=nextJump;
    seenScore=nextScore;
    seenTakedowns=nextTakedowns;
    return changed;
}

bool Career::finish(CareerEvent event) {
    if (runFinished) return false;
    switch (event) {
        case CareerEvent::Circuit: circuits=add(circuits,1); break;
        case CareerEvent::Rally: rallies=add(rallies,1); break;
        case CareerEvent::Urban: urbanRaces=add(urbanRaces,1); break;
        case CareerEvent::Drift: driftRaces=add(driftRaces,1); break;
        case CareerEvent::Junction: junctions=add(junctions,1); break;
        default: return false;
    }
    runFinished=true;
    return true;
}

bool Career::carUnlocked(int index) const {
    return inRange(index,carRules) && missing(*this,carRules[index]).metric==Open;
}
std::string Career::carProgress(int index) const {
    return inRange(index,carRules)?progress(*this,carRules[index]):"UNKNOWN CAR";
}
bool Career::partUnlocked(TuneItem item,int option) const {
    const Rule* rule=partRule(item,option);
    return rule && missing(*this,*rule).metric==Open;
}
std::string Career::partProgress(TuneItem item,int option) const {
    const Rule* rule=partRule(item,option);
    return rule?progress(*this,*rule):"UNKNOWN PART";
}
bool Career::kitUnlocked(int option) const {
    return option>=0 && option<3 && (option<2 || missing(*this,worksKit).metric==Open);
}
std::string Career::kitProgress(int option) const {
    if (option<0 || option>=3) return "UNKNOWN KIT";
    return progress(*this,option==2?worksKit:Rule{});
}

const char* Career::achievementName(int index) const {
    return inRange(index,achievements)?achievements[index].name:"";
}
bool Career::achievementEarned(int index) const {
    return inRange(index,achievements) && missing(*this,achievements[index].rule).metric==Open;
}
std::string Career::achievementProgress(int index) const {
    return inRange(index,achievements)?progress(*this,achievements[index].rule):"UNKNOWN AWARD";
}

void Career::write(std::ostream& out) const {
    out<<"CAREER2 "<<points<<' '<<takedowns<<' '<<circuits<<' '<<rallies<<' '<<junctions
       <<' '<<bestChain<<' '<<bestJumpCm<<' '<<urbanRaces<<' '<<driftRaces<<'\n';
}

bool Career::read(std::istream& in) {
    std::string tag;
    Career next;
    if (!(in>>tag>>next.points>>next.takedowns>>next.circuits>>next.rallies>>next.junctions
            >>next.bestChain>>next.bestJumpCm) || (tag!="CAREER1" && tag!="CAREER2") || next.points<0 ||
        next.takedowns<0 || next.circuits<0 || next.rallies<0 || next.junctions<0 ||
        next.bestChain<0 || next.bestChain>8 || next.bestJumpCm<0) return false;
    if (tag=="CAREER2" && (!(in>>next.urbanRaces>>next.driftRaces) ||
        next.urbanRaces<0 || next.driftRaces<0)) return false;
    // The stream contains lifetime stats. Keep the current attempt's cursors if
    // a garage is re-opened during play.
    next.seenScore=seenScore;
    next.seenTakedowns=seenTakedowns;
    next.runFinished=runFinished;
    *this=next;
    return true;
}
} // namespace fz
