#include "game.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace fz;
constexpr float tick=1.f/120.f;
void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
bool near(float a,float b) { return std::abs(a-b)<.0002f; }
std::string_view notice(const Nitro& n) { return n.notice ? n.notice : ""; }

void chargeSources() {
    Nitro n; n.charge=.1f;
    Car car; Mayhem world;
    for(int i=0;i<120;++i) {
        n.engage(false,tick); n.update(car,world,0,0,tick,0,0,0);
    }
    require(near(n.charge,.1f),"idle driving cannot refill nitro");
    car.vz=15; car.vx=6;
    for(int i=0;i<120;++i) n.update(car,world,0,0,tick,0,0,0);
    require(near(n.charge,.25f),"sustained drift fills 15 percent per second");
    car.airborne=true;
    for(int i=0;i<120;++i) n.update(car,world,0,0,tick,0,0,0);
    require(near(n.charge,.39f),"airtime fills 14 percent per second and excludes drift");
    car.airborne=false; car.vx=0; car.vz=15;
    auto& traffic=world.add(ActorKind::Traffic,3.2f,0.f,3.2f,90.f,0.f);
    traffic.previousX=traffic.x; traffic.previousZ=0; traffic.vz=0;
    car.z=1.f;
    n.update(car,world,0,-1,tick,0,0,0);
    require(near(n.charge,.59f),"close pass earns 20 percent");
    n.update(car,world,0,-1,tick,0,0,0);
    require(near(n.charge,.59f),"a single traffic pass awards once");
    traffic.z=10.f; traffic.previousZ=10.f; traffic.x=1.5f; traffic.vz=-8.f;
    for(int i=0;i<120;++i) n.update(car,world,0,1,tick,0,0,0);
    require(near(n.charge,.71f),"driving against traffic earns oncoming credit");
    n.update(car,world,0,1,tick,1,0,0);
    require(near(n.charge,1.f),"takedown credit caps at one tank");
    n.update(car,world,0,1,tick,0,1,0);
    require(near(n.charge,.78f) && !n.active && !n.chain,"wall impact deducts 22 percent and breaks boost");
}

void tankTransitions() {
    Car car; Mayhem world; Nitro full;
    int ticks=0;
    for(;ticks<600 && !full.chain;++ticks) {
        require(full.engage(true,tick),"full-tank boost stays engaged until depletion");
        full.update(car,world,0,0,tick,ticks==30?1:0,0,0);
    }
    require(full.chain==1 && near(full.charge,1.f) && full.active && ticks>490 && ticks<505,
            "banked driving credit earns another full tank on depletion");
    full.engage(false,tick);
    require(!full.active && !full.chain,"releasing boost ends the current chain");
    Nitro partial; partial.charge=.12f;
    for(int i=0;i<70;++i) {
        partial.engage(true,tick); partial.update(car,world,0,0,tick,i==2?1:0,0,0);
    }
    require(near(partial.charge,.46f) && !partial.chain && !partial.active,
            "partial tank returns banked charge without chaining under a held button");
    partial.update(car,world,0,0,tick,0,1,0);
    require(near(partial.charge,.24f) && !partial.engage(true,tick),
            "hitting a wall while exhausted cannot rearm a held boost button");
    partial.engage(false,tick);
    require(partial.engage(true,tick),"button release rearms renewed partial charge");
    Nitro interrupted;
    interrupted.engage(true,tick); interrupted.update(car,world,0,0,tick,1,0,0);
    interrupted.engage(false,tick);
    require(near(interrupted.charge,1.f),"early release deposits banked credit");
    Nitro empty; empty.charge=.01f;
    for(int i=0;i<30;++i) { empty.engage(true,tick); empty.update(car,world,0,0,tick,0,0,0); }
    require(near(empty.charge,0.f) && !empty.active && empty.chain==0,"ordinary driving cannot chain a dry tank");
}

void liveEvents() {
    // Use normal starts, traffic, collisions and unassisted forward driving. Every
    // credit below comes from world state and player input through Game::step.
    Game circuit; circuit.start(Mode::Circuit);
    const Controls flatOut{.throttle=1.f,.boost=true};
    bool passed=false, refilled=false, lost=false;
    // Cross traffic spins the car toward the eastern yard. Allow time to clear
    // the breakaway street furniture and reach the solid workshop wall.
    for(int i=0;i<15*120 && !lost;++i) {
        const int before=circuit.nitro.chain, points=circuit.mayhem.score.burnoutPoints;
        const int previousWallCrashes=circuit.mayhem.score.wallCrashes;
        circuit.step(flatOut,tick);
        if(circuit.nitro.chain>before)
            require(circuit.mayhem.score.burnoutPoints>=points+100,"Completed nitro chain credits career scoring");
        passed |= notice(circuit.nitro)=="NEAR MISS";
        refilled |= circuit.nitro.chain>=1 && circuit.nitro.charge>.97f;
        lost |= refilled && before>0 && circuit.mayhem.score.wallCrashes>previousWallCrashes &&
                !circuit.nitro.active && !circuit.nitro.chain;
    }
    require(passed && circuit.mayhem.score.takedowns>0,"populated circuit yields a near miss and traffic takedown");
    require(refilled && lost,"populated circuit chains a full boost tank, then a wall hit ends it");
    Game rally; rally.start(Mode::Rally);
    bool airtime=false;
    for(int i=0;i<1200 && rally.jumpDistance<2.f;++i) {
        rally.step(flatOut,tick);
        airtime |= rally.car.airborne && notice(rally.nitro)=="AIR TIME";
    }
    require(airtime && rally.jumpDistance>2.f,"rally crest earns airborne nitro and registers a landing");
}
}
int main() {
    try { chargeSources(); tankTransitions(); liveEvents(); }
    catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
