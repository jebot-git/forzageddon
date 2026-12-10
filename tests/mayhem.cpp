#include "driving.hpp"
#include "mayhem.hpp"
#include "world.hpp"

#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <iostream>

namespace {
void require(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}
constexpr float tick = 1.f / 120.f;

void trajectory(fz::Car& car,fz::Mayhem& world,int steps) {
    for (int i=0;i<steps;++i) {
        float x=car.x,z=car.z;
        fz::drive(car,{},fz::Surface::Asphalt,0.f,tick);
        world.step(car,x,z,tick);
    }
}

float carAfterImpact(float targetMass,float offset) {
    using namespace fz;
    Car car{};
    car.x=offset; car.vz=20.f;
    Mayhem city;
    auto& traffic=city.add(ActorKind::Traffic,0,6,0,6,0);
    traffic.mass=targetMass;
    for (int i=0;i<60 && !traffic.wrecked;++i) trajectory(car,city,1);
    require(traffic.wrecked && traffic.vz>0 && car.vz<20,"Traffic receives player impulse");
    require(car.damage.front>0 && traffic.damage.rear>0 && !traffic.damage.front,
            "Opposing contact faces dent different vehicle panels");
    if (offset>.1f)
        require(std::abs(car.yawRate)>.1f && std::abs(traffic.spin)>.1f,"Off-center traffic check spins both cars");
    return car.vz;
}

void verifyImpacts() {
    using namespace fz;
    Car car{};
    Mayhem city;
    // A series of moderate impacts accumulates three discrete stages per panel.
    auto frontHit=[&] {
        car.x=0; car.z=8; car.vz=6; car.vx=0;
        city.wall(car,0,5,-4,9,4,10);
    };
    for (int stage=1; stage<=3; ++stage) {
        frontHit();
        require(car.damage.front==stage,"Progressive front damage");
    }
    frontHit();
    require(car.damage.front==3,"Panel deformation capped");
    car.x=-2; car.z=0; car.vx=-6; car.vz=0;
    city.wall(car,0,0,-3,-5,-2,5);
    require(car.damage.left==1 && !car.damage.right && !car.damage.rear,"Left side damage is independent");
    car.x=2; car.z=0; car.vx=6;
    city.wall(car,0,0,2,-5,3,5);
    car.x=0; car.z=-2; car.vx=0; car.vz=-6;
    city.wall(car,0,2,-4,-4,4,-3);
    require(car.damage.rear==1 && car.damage.right==1,"Reverse and side approaches dent the exposed panels");
    float light=carAfterImpact(600,0),heavy=carAfterImpact(1800,0);
    require(light>heavy+2.f,"Lighter traffic carries more momentum away and the player loses less speed");
    carAfterImpact(1180,.65f);

    car={}; car.x=0; car.z=3; car.vz=30;
    Mayhem junction;
    junction.add(ActorKind::Obstacle,0,5,0,5,0).mass=280;
    junction.add(ActorKind::Traffic,0,10,0,10,0).mass=730;
    const WorldBox wall{-4,13.2f,4,14};
    junction.step(car,0,0,tick);
    car.x=50;
    bool rebound=false;
    for (int i=0;i<220;++i) {
        junction.step(car,car.x,car.z,tick,nullptr,{&wall,1});
        const auto& traffic=junction.actors[1];
        if (traffic.wrecked && traffic.vz<-.5f) rebound=true;
    }
    require(junction.actors[0].loose && junction.actors[1].wrecked && junction.score.crashes>=3 &&
            junction.actors[1].damage.front>0 && rebound,"An obstacle knocks traffic into a solid wall and it rebounds");
}

void verifyRunovers() {
    using namespace fz;
    Car car{}; car.vz=18;
    Mayhem city;
    city.add(ActorKind::Pedestrian,0,6,0,6,0);
    trajectory(car,city,72);
    require(city.score.kills==1 && city.gibs.size()==6 && !city.windshield.empty() && !city.tracks.empty(),
            "Frontal runover leaves articulated debris, glass splashes and tire prints");
    require(std::any_of(city.gibs.begin(),city.gibs.end(),[](const Gib& p){return p.kind==GibKind::Head && p.y>1.f;}),
            "Head mesh travels on a ballistic trajectory");
    require(std::any_of(city.tracks.begin(),city.tracks.end(),[](const TireTrack& t){return t.x0<-.4f;}) &&
            std::any_of(city.tracks.begin(),city.tracks.end(),[](const TireTrack& t){return t.x0>.4f;}),
            "Contaminated left and right tires leave independent tracks");
    float visible=city.windshield.front().strength;
    trajectory(car,city,24);
    require(city.windshield.front().strength<visible,"Windshield splashes fade");
    const auto tracksBeforeRecovery=city.tracks.size();
    city.resetVehicleEffects();
    car.x+=3.f;
    trajectory(car,city,10);
    require(city.tracks.size()==tracksBeforeRecovery && !city.gibs.empty() && !city.windshield.empty(),
            "Recovery preserves existing debris and markings without joining tracks across a teleport");
    trajectory(car,city,2100);
    require(city.windshield.empty() && city.gibs.empty() && city.tracks.empty(),"Mesh debris, tracks and splashes expire");

    Mayhem reverse;
    car={}; car.vz=-11;
    reverse.add(ActorKind::Pedestrian,0,-4,0,-4,0);
    trajectory(car,reverse,58);
    require(reverse.score.kills==1 && reverse.windshield.empty(),"Reverse strike leaves the windshield clear");
    Mayhem side;
    car={}; car.vx=12;
    side.add(ActorKind::Pedestrian,2.1f,0,2.1f,0,0);
    trajectory(car,side,45);
    require(side.score.kills==1 && side.windshield.empty(),"Side strike leaves the windshield clear");
    Mayhem remote;
    car={}; car.vz=25;
    remote.add(ActorKind::Traffic,0,6,0,6,0);
    remote.add(ActorKind::Pedestrian,0,11,0,11,0);
    while (!remote.actors.front().wrecked && car.z<7.f) trajectory(car,remote,1);
    car.x=50; car.vz=0;
    trajectory(car,remote,160);
    require(remote.score.kills==1 && remote.windshield.empty() && remote.tracks.empty(),
            "A distant pileup scores without contaminating the player's windshield or tires");
    Mayhem ramp;
    car={}; car.vz=20; car.y=3.f; car.verticalSpeed=2.f;
    ramp.add(ActorKind::Pedestrian,0,4,0,4,0);
    ramp.add(ActorKind::Obstacle,0,5,0,5,0);
    trajectory(car,ramp,42);
    require(car.airborne && car.z>5 && ramp.actors[0].active && !ramp.actors[1].loose &&
            !ramp.score.total(),"Car jumps over low obstacles and pedestrians");

    // Both the car and collision target stand on raised terrain. The first
    // sweep clears the pedestrian and the second clips it while still airborne.
    auto plateau=[](float,float) {return 8.f;};
    car={}; car.vz=19; car.y=10.4f; car.z=6; car.airborne=true;
    Mayhem hill;
    hill.add(ActorKind::Pedestrian,0,4,0,4,0);
    hill.step(car,0,0,tick,plateau);
    require(hill.actors.front().active,"Height rejection is relative to the actor's terrain");
    car.y=9.0f;
    hill.step(car,0,0,tick,plateau);
    require(!hill.actors.front().active && hill.gibs.front().y>9.f,
            "A low airborne strike uses world-space gore spawn heights");

    Mayhem crowd;
    car={}; car.vz=21; car.z=5;
    for (int i=0;i<70;++i) crowd.add(ActorKind::Pedestrian,.06f*(i%4),4,0,4,0);
    crowd.step(car,0,0,tick);
    require(crowd.score.kills==70 && crowd.gibs.size()<=96 && crowd.effects.size()<=384 &&
            crowd.windshield.size()<=20,"Dense collisions preserve one kill per actor and bounded FX buffers");
    for (const auto& p:crowd.gibs) require(std::isfinite(p.vx+p.vy+p.vz+p.life),"Gib simulation remains finite");
}

}

int main() {
    using namespace fz;
    Car car{};
    Mayhem city;
    city.add(ActorKind::Pedestrian, 0,3, 0,3, 0);
    car.vz = 1;
    car.z = 2;
    city.step(car, 0, 1, tick);
    require(city.actors[0].active && !city.score.kills, "Creeping past a pedestrian");
    car.z = 12; car.vz = 28;
    city.step(car, 0, -6, tick);
    require(!city.actors[0].active && city.score.kills == 1, "Swept pedestrian hit");
    require(city.score.killPoints == 100 && city.score.gorePoints > 0, "Kill and gore points");
    require(std::any_of(city.effects.begin(), city.effects.end(), [](const Effect& p) {
        return p.kind == EffectKind::Gore;
    }), "Gore particles");
    const int first = city.score.total();
    city.step(car, 0,-6, tick);
    require(city.score.total() == first, "A removed pedestrian scores once");
    for (int i = 0; i < 1450; ++i) city.step(car, car.x,car.z,tick);
    require(city.effects.empty(), "Effects expire");

    Mayhem yard;
    car = Car{};
    yard.add(ActorKind::Traffic, 0,6, 0,6,0);
    yard.add(ActorKind::Breakable, 0,12, 0,12,0);
    car.vz = 35; car.z = 2.4f;
    yard.step(car, 0,1.9f,tick);
    require(yard.actors[0].wrecked && yard.score.crashes == 1, "Traffic takedown");
    require(car.vz < 35.f && yard.actors[0].vz > 10.f, "Momentum transfers into traffic");
    car.x = 50;
    for (int i=0; i < 75; ++i) yard.step(car, car.x,car.z,tick);
    require(!yard.actors[1].active && yard.score.chain == 2 && yard.score.crashes == 2,
            "A sliding wreck destroys a second object after the player leaves");
    require(yard.score.total() == yard.score.crashPoints, "Traffic chain credited to crash score");
    for (int i=0; i < 450; ++i) yard.step(car, car.x,car.z,tick);
    require(yard.score.chain == 0 && yard.score.crashes == 2, "Chain expires");

    Mayhem parked;
    car = {};
    Controls controls{};
    controls.handbrake = true; controls.throttle = 1;
    for (int i=0; i < 180; ++i) {
        float oldX = car.x, oldZ = car.z;
        drive(car, controls, Surface::Asphalt, 0, tick);
        parked.step(car, oldX,oldZ,tick);
    }
    require(parked.score.burnouts == 1 && parked.score.burnoutPoints >= 50, "Sustained tire burnout");
    require(!parked.effects.empty(), "Wheel smoke");
    controls = {};
    for (int i=0; i < 150; ++i) {
        drive(car, controls, Surface::Asphalt, 0, tick);
        parked.step(car, car.x,car.z,tick);
    }
    require(parked.effects.empty(), "Clearing wheel smoke");

    Mayhem wall;
    car = {}; car.vz = 30; car.z = 16;
    require(wall.wall(car, 0,0, -3,8,3,9), "High speed building contact");
    require(car.z < 8 && car.vz < 0 && wall.score.crashes == 1, "Building rebound and scoring");
    car.x = 11; car.z = 16;
    require(!wall.wall(car, 11,0, -3,8,3,9), "Parallel pass");
    verifyImpacts();
    verifyRunovers();
    return 0;
}
