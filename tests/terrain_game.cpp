#include "game.hpp"
#include "region.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace fz;
constexpr float tick=1.f/120;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}

void population() {
    Game g;
    size_t visited=0;
    for(const auto& town:regionSettlements()) {
        int near=0;
        for(const auto& a:g.mayhem.actors) {
            if(a.kind!=ActorKind::Pedestrian || std::hypot(a.x-town.center.x,a.z-town.center.z)>350)continue;
            ++near;
            require(a.speed>0 && std::hypot(a.startX-a.endX,a.startZ-a.endZ)>1 &&
                    regionWater(a.x,a.z).depth==0,"Village walkers begin on dry, traversable paths");
        }
        require(near>=20,"Each named village has a local pedestrian population");
        g.car.x=town.center.x;g.car.z=town.center.z;g.car.y=driveHeight(g.car.x,g.car.z);
        g.step({},tick);
        visited+=std::count_if(g.mayhem.actors.begin(),g.mayhem.actors.end(),[&](const Actor& a) {
            return a.kind==ActorKind::Pedestrian && a.patrolDistance>0 &&
                   std::hypot(a.x-town.center.x,a.z-town.center.z)<175;
        });
    }
    require(visited>=regionSettlements().size()*6,"Approaching different settlements wakes several nearby pedestrians");
}

void cardiffPopulation() {
    Game g;
    size_t traffic=0,walkers=0;
    for(const auto& actor:g.mayhem.actors) {
        traffic+=actor.cityTraffic;
        if(actor.kind==ActorKind::Pedestrian && regionSidewalk(actor.x,actor.z)) {
            ++walkers;
            for(int j=0;j<=32;++j) {
                const float t=j/32.f;
                require(regionSidewalk(std::lerp(actor.startX,actor.endX,t),std::lerp(actor.startZ,actor.endZ,t)),
                        "Cardiff pedestrian patrol leaves its sidewalk");
            }
        }
    }
    require(traffic>=40 && walkers>=100,"Cardiff needs traffic and pedestrians across its street network");
    for(const auto& route:regionRoutes()) {
        if(route.kind!=RegionEvent::Urban && route.kind!=RegionEvent::Drift)continue;
        int cars=0,people=0;
        for(const auto& actor:g.mayhem.actors) {
            if(std::hypot(actor.x-route.start.x,actor.z-route.start.z)>180.f)continue;
            cars+=actor.cityTraffic;
            people+=actor.kind==ActorKind::Pedestrian;
        }
        require(cars>=1 && people>=2,"Free-roam race neighbourhood lacks public road users");
    }
    // Leave the observer outside Cardiff to exercise the reduced update
    // rate. Every car still moves along a municipal road while offscreen.
    for(int step=0;step<600;++step) {
        g.mayhem.step(g.car,g.car.x,g.car.z,1.f/30,nullptr,{});
        if(step%30!=29)continue;
        for(const auto& actor:g.mayhem.actors)if(actor.cityTraffic) {
            require(actor.patrolDistance>0 && !regionPedestrianVerge(actor.x,actor.z),
                    "Offscreen Cardiff traffic stopped or left the paved road");
        }
    }
    for(Mode mode:{Mode::Urban,Mode::Drift})for(int route=0;route<2;++route) {
        g.start(mode,route);
        bool hasSpectators=false;
        for(const auto& actor:g.mayhem.actors) {
            require(!actor.cityTraffic,"Civilian traffic entered a closed Cardiff course");
            if(actor.kind==ActorKind::Pedestrian && actor.courseIndex>=0 && regionSidewalk(actor.x,actor.z))
                hasSpectators=true;
        }
        require(hasSpectators,"Cardiff spectators missing from course sidewalks");
    }
    std::cout<<traffic<<" city vehicles and "<<walkers<<" walking pedestrians on Cardiff sidewalks\n";
}

void riverRecovery() {
    constexpr RoadPoint channel{3337.4f,-5092.6f};
    const auto water=regionWater(channel.x,channel.z);
    const auto bed=groundHeight(channel.x,channel.z);
    require(water.depth>2.f && std::abs(water.surfaceY-bed-water.depth)<.02f,"Test reach has a separate river surface and bed");
    Game g;
    g.start(Mode::Rally,1);
    const auto grid=raceSites()[g.activeRaceSite()].start;
    g.car.x=channel.x;g.car.z=channel.z;g.car.y=water.surfaceY+9;g.car.verticalSpeed=-12.f;
    float deepest=0;bool splashed=false,disabled=false;
    for(int i=0;i<1000;++i){
        g.step({},tick);
        if(g.submerged) {
            disabled=true;
            require(g.car.damage.flooded && g.car.damage.totalled && g.car.rpm==0 &&
                    !g.mayhem.score.explosions,"Flooded car loses power without a detonation");
        }
        if(!g.submerged && disabled)break;
        deepest=std::max(deepest,g.waterImmersion);
        splashed|=std::any_of(g.mayhem.effects.begin(),g.mayhem.effects.end(),[](const Effect& e){return e.kind==EffectKind::Spray;});
        require(g.car.y>groundHeight(g.car.x,g.car.z)-.3f,"A riverbed arrests the fall below the waterline");
    }
    require(splashed && disabled && deepest>1.8f && !g.submerged && !g.car.damage.totalled &&
            g.mayhem.score.riverWrecks==1 && g.mayhem.score.crashes==1 && !g.checkpoint &&
            std::hypot(g.car.x-grid.x,g.car.z-grid.z)<.2f && g.elapsed>6.5f,
            "A river wreck sinks, then recovers once at the active event grid with its race penalty");

    g.start(Mode::Roam);
    const float flow=std::hypot(water.flowX,water.flowZ);
    const float headingX=water.flowZ/flow,headingZ=-water.flowX/flow;
    g.car.x=channel.x-headingX*15;g.car.z=channel.z-headingZ*15;
    g.car.yaw=std::atan2(headingX,headingZ);g.car.y=driveHeight(g.car.x,g.car.z);
    const float startX=g.car.x,startZ=g.car.z;
    require(regionWater(startX,startZ).depth==0,"Drive into the channel from its dry bank");
    for(int i=0;i<900 && !g.submerged;++i)g.step({.throttle=.76f},tick);
    require(g.submerged && std::hypot(g.car.x-startX,g.car.z-startZ)>7 &&
            g.mayhem.score.riverWrecks==1,"A powered river entry from the bank floods once in deep water");
    g.recover();
    require(!g.submerged && !g.car.damage.flooded && g.waterImmersion==0 && g.nearbyGarage()>=0,
            "Manual recovery from water works immediately and returns free drive to a local garage");
}

void riverCrossing() {
    constexpr RoadPoint shallow{492.5f,870.8f},deep{7288.6f,-6739.6f};
    const auto channel=regionWater(deep.x,deep.z);
    Game g;
    g.car.x=deep.x;g.car.z=deep.z;g.car.y=channel.surfaceY+5;g.car.vx=30;
    for(int i=0;i<35;++i)g.step({},tick);
    require(!g.submerged && !g.mayhem.score.riverWrecks && g.waterImmersion==0,"Jumping over the river leaves the engine dry");
    const auto ford=regionWater(shallow.x,shallow.z);
    require(ford.depth>.2f && ford.depth<.7f,"Test tributary is shallow enough to ford");
    g.car={};g.car.x=shallow.x;g.car.z=shallow.z;g.car.y=driveHeight(shallow.x,shallow.z);
    for(int i=0;i<100;++i)g.step({.throttle=.4f},tick);
    require(!g.submerged && !g.car.damage.totalled && g.car.rpm>500 && !g.mayhem.score.explosions,
            "Shallow water permits powered driving");
}

void cliffDrop() {
    Game g;
    constexpr RoadPoint hillside{5300,-1900};
    g.car.x=hillside.x;g.car.z=hillside.z;g.car.y=driveHeight(hillside.x,hillside.z)+48;
    bool flew=false;
    for(int i=0;i<700;++i) {
        g.step({},tick);flew|=g.car.airborne;
        require(g.car.y>groundHeight(g.car.x,g.car.z)-.35f,"A cliff fall cannot tunnel through the regional terrain");
    }
    require(flew && g.car.damage.totalled && !g.car.damage.flooded && g.mayhem.score.terrainCrashes==1 &&
            g.mayhem.score.explosions==1,"A destructive hillside landing registers one dry terrain wreck");
    g.recover();require(!g.car.damage.totalled,"The cliff wreck can recover");
}
}
int main() {
    try { population();cardiffPopulation();riverRecovery();riverCrossing();cliffDrop(); }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
