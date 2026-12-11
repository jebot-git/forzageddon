#include "game.hpp"

#include <algorithm>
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
    // Start on Foundry Boulevard and let player input and ordinary traffic
    // generate each credit through Game::step.
    Game boulevard;
    boulevard.car.z=10.f;
    boulevard.car.y=driveHeight(boulevard.car.x,boulevard.car.z);
    const Controls flatOut{.throttle=1.f,.boost=true};
    bool passed=false, refilled=false, lost=false;
    // Cross traffic spins the car. Aim at the eastern workshop once the
    // driver earns a new tank, keeping the boost button held through impact.
    for(int i=0;i<15*120 && !lost;++i) {
        const int before=boulevard.nitro.chain, points=boulevard.mayhem.score.burnoutPoints;
        const int previousWallCrashes=boulevard.mayhem.score.wallCrashes;
        Controls controls=flatOut;
        if(refilled) {
            const float targetYaw=std::atan2(21.f-boulevard.car.x,75.f-boulevard.car.z);
            const float yawError=std::remainder(targetYaw-boulevard.car.yaw,2.f*iron::pi);
            controls.steer=std::clamp(1.6f*yawError-.15f*boulevard.car.yawRate,-1.f,1.f);
        }
        boulevard.step(controls,tick);
        if(boulevard.nitro.chain>before)
            require(boulevard.mayhem.score.burnoutPoints>=points+100,"Completed nitro chain credits career scoring");
        passed |= notice(boulevard.nitro)=="NEAR MISS";
        refilled |= boulevard.nitro.chain>=1 && boulevard.nitro.charge>.97f;
        lost |= refilled && before>0 && boulevard.mayhem.score.wallCrashes>previousWallCrashes &&
                !boulevard.nitro.active && !boulevard.nitro.chain;
    }
    require(passed && boulevard.mayhem.score.takedowns>0,"Boulevard traffic yields a near miss and traffic takedown");
    require(refilled && lost,"Boulevard driving chains a full boost tank, then a wall hit ends it");
    for (Mode mode:{Mode::Circuit,Mode::Rally}) {
        Game closed;
        closed.start(mode);
        for (int i=0;i<60;++i) {
            closed.step(flatOut,tick);
            require(!closed.nitro.active && !closed.nitro.charge,"Circuit and rally lock boost and recharge");
        }
        closed.requestLeave();
        closed.handleEventPanel(true,false);
        closed.step(flatOut,tick);
        require(closed.nitro.active,"Leaving a regulated event restores free-drive boost");
    }
    Game stunt; stunt.start(Mode::Stunt);
    bool airtime=false;
    for(int i=0;i<1200 && stunt.jumpDistance<2.f;++i) {
        stunt.step(flatOut,tick);
        airtime |= stunt.car.airborne && notice(stunt.nitro)=="AIR TIME";
    }
    require(airtime && stunt.jumpDistance>2.f,"timed stunt ramp earns airborne nitro and registers a landing");
    require(stunt.mayhem.score.total()==0 && stunt.career.points==0,
            "Timed stunt keeps aerial driving and achievement points separate");
}
}
int main() {
    try { chargeSources(); tankTransitions(); liveEvents(); }
    catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
