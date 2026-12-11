#include "game.hpp"
#include "region.hpp"
#include "regional_buildings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string_view>

namespace {
using namespace fz;
constexpr float tick=1.f/120.f;
constexpr float pi=std::numbers::pi_v<float>;

void require(bool ok,const std::string& message) {
    if(!ok) throw std::runtime_error(message);
}

float distance(RoadPoint a,RoadPoint b) { return std::hypot(b.x-a.x,b.z-a.z); }

Car approach(RoadPoint p,float yaw,float speed) {
    Car c;
    c.x=p.x;c.z=p.z;c.yaw=yaw;c.y=driveHeight(p.x,p.z);
    const float sn=std::sin(yaw),cs=std::cos(yaw);
    c.vx=sn*speed;c.vz=cs*speed;
    auto h=[&](float x,float z){return driveHeight(p.x+cs*x+sn*z,p.z-sn*x+cs*z);};
    c.pitch=std::atan((h(0,1.32f)-h(0,-1.32f))/2.64f);
    c.roll=std::atan((h(.78f,0)-h(-.78f,0))/1.56f);
    return c;
}

void advance(Car& c,Controls input,float dt=tick,RoadCondition weather={}) {
    drive(c,input,driveHeight,driveSurface,dt,weather,groundHeight);
}

void validState(const Car& c,const std::string& where) {
    require(std::isfinite(c.x+c.y+c.z+c.vx+c.vz+c.verticalSpeed+c.pitch+c.roll+c.yaw),where+" nonfinite motion");
    for(const auto& w:c.wheels)
        require(std::isfinite(w.normalLoad+w.compression+w.slip+w.rimSpeed) && w.normalLoad>=0 &&
                w.compression>=0 && w.slip>=0 && w.slip<=1,where+" invalid wheel contact");
}

void roadMatrix() {
    int samples=0,routes=0,asphalt=0,gravel=0,banked=0;
    for(const auto& route:regionRoutes()) {
        if(route.kind==RegionEvent::Stunt) continue;
        float offset=0,next=7.f;
        int local=0;
        for(size_t i=1;i<route.path.size();++i) {
            const auto a=route.path[i-1],b=route.path[i];
            const float length=distance(a,b);
            while(next<offset+length) {
                const float f=(next-offset)/length;
                RoadPoint p{std::lerp(a.x,b.x,f),std::lerp(a.z,b.z,f)};
                const float yaw=std::atan2(b.x-a.x,b.z-a.z);
                Car seed=approach(p,yaw,9.f+float(samples%16));
                const auto initial=driveSurface(p.x,p.z);
                asphalt+=initial==Surface::Asphalt;gravel+=initial==Surface::Gravel;
                banked+=std::abs(seed.pitch)>.05f || std::abs(seed.roll)>.045f;
                const Controls controls{.throttle=.31f,.steer=.04f*float(samples%3-1)};
                const std::array<RoadCondition,3> weather{{{}, {1,0}, {0,1}}};
                Car fine=seed,coarse=seed;
                std::string where=route.name+" at "+std::to_string(int(next))+" m";
                for(int frame=0;frame<12;++frame) {
                    for(int sub=0;sub<4;++sub) {
                        advance(fine,controls,tick,weather[samples%3]);validState(fine,where);
                        require(fine.y>=groundHeight(fine.x,fine.z)-.38f,where+" body penetrated road");
                    }
                    advance(coarse,controls,4*tick,weather[samples%3]);
                }
                require((fine.x-p.x)*std::sin(yaw)+(fine.z-p.z)*std::cos(yaw)>2.f,where+" no forward travel");
                require(std::hypot(fine.x-coarse.x,fine.z-coarse.z)<.025f &&
                        std::abs(fine.y-coarse.y)<.025f,where+" 30/120 Hz contact disagreement");
                ++samples;++local;next+=275.f;
            }
            offset+=length;
        }
        require(local>0,route.name+" has no driven sample");++routes;
    }
    require(routes>=10 && samples>150 && asphalt>50 && gravel>50 && banked>15,"Insufficient road and slope coverage");
    std::cout<<samples<<" road runs over "<<routes<<" routes ("<<asphalt<<" asphalt, "<<gravel<<" gravel, "
             <<banked<<" banked/graded), dry/rain/snow at 30 and 120 Hz\n";
}

void rampsAndFalls() {
    int jumps=0,landings=0;
    float largestDrop=0;
    for(const auto& ramp:ramps()) {
        for(float speed:{14.f,24.f,36.f}) {
            Car c=approach({ramp.x,ramp.z-9.f},0,speed);
            float airtime=0,apex=0,impact=0;
            for(int i=0;i<720;++i) {
                advance(c,{});validState(c,"launch deck");
                if(c.airborne && c.z>ramp.z+ramp.length-2.f) {
                    airtime+=tick;apex=std::max(apex,c.y-groundHeight(c.x,c.z));
                }
                if(airtime>.08f && !c.airborne && c.z>ramp.z+ramp.length+1.f) {
                    impact=c.landingSpeed;break;
                }
            }
            require(airtime>.15f && apex>1.f && impact>1.f,"Mapped ramp launch or landing failed at "+std::to_string(speed));
            ++jumps;
        }
    }
    // Offset from the stage grids onto the actual hillside. Probe vertical and
    // oblique drops independently of the event's traffic, checkpoints, and UI.
    for(const auto& course:regionRoutes()) {
        for(float lane:{-28.f,28.f}) {
            auto g=course.start;
            RoadPoint p{g.x+lane*std::cos(g.yaw),g.z-lane*std::sin(g.yaw)};
            if(regionWater(p.x,p.z).depth>.05f) continue;
            Car c=approach(p,g.yaw+lane*.05f,lane<0?0.f:12.f);
            c.y+=lane<0?12.f:28.f;c.verticalSpeed=lane<0?-65.f:-18.f;
            c.pitch=.15f;c.roll=-.17f;
            const float startY=c.y;
            bool launched=false;float impact=0;
            for(int i=0;i<10*120 && impact==0;++i) {
                advance(c,{});validState(c,course.name);
                launched|=c.airborne;impact=c.landingSpeed;
                require(c.y>=groundHeight(c.x,c.z)-.38f,course.name+" drop passed below terrain");
            }
            require(launched && impact>5.f,course.name+" missed the hillside");++landings;
            largestDrop=std::max(largestDrop,startY-c.y);
        }
    }
    require(landings>=20,"Insufficient hillside coverage");
    require(largestDrop>75.f,"Expected a coastal cliff fall");
    std::cout<<jumps<<" physical ramp launches, "<<landings<<" mapped hillside drops (deepest "<<largestDrop<<" m)\n";
}

// A small static post, yawed chassis and a long segment distinguish a swept
// oriented rectangle from the larger envelope aligned to the map axes.
void sweptPosts() {
    constexpr float post=.15f;
    const WorldBox box{-post,-post,post,post};
    for(float yaw:{-2.67f,-1.84f,-1.12f,-.41f,.24f,pi/4,1.13f,2.1f,2.48f,3.01f}) {
        const float fx=std::sin(yaw),fz=std::cos(yaw);
        for(float clearance:{-.25f,.025f,.55f}) {
            const float across=.92f+post*(std::abs(fx)+std::abs(fz))+clearance;
            const RoadPoint from{fz*across-fx*6,-fx*across-fz*6},to{fz*across+fx*6,-fx*across+fz*6};
            Mayhem world;Car c;
            c.x=to.x;c.z=to.z;c.vx=fx*60;c.vz=fz*60;c.yaw=yaw;
            const bool hit=world.wall(c,from.x,from.z,box.minX,box.minZ,box.maxX,box.maxZ);
            require(hit==(clearance<0),"Static post clearance at yaw "+std::to_string(yaw)+", gap "+std::to_string(clearance));
            if(!hit) require(c.x==to.x && c.z==to.z && !world.score.wallCrashes,"Post near miss changed player motion");
            Mayhem wrecks;
            auto& w=wrecks.add(ActorKind::Traffic,from.x,from.z,from.x,from.z,0);
            w.loose=true;w.yaw=yaw;w.vx=fx*60;w.vz=fz*60;
            Car spectator;spectator.x=80;
            for(int i=0;i<27;++i)wrecks.step(spectator,spectator.x,spectator.z,tick,nullptr,{&box,1});
            require((wrecks.score.crashes>0)==(clearance<0),"Loose traffic post clearance");
        }
    }
    std::cout<<"60 swept high-speed player/wreck pass and strike scenarios\n";
}

void bridgePasses() {
    // Mapped abutments of a paved crossing, a gravel crossing and the dam.
    for(const auto span:std::array<std::array<RoadPoint,2>,3>{{
            {{{3384.3f,-3556.4f},{3375.1f,-3510.2f}}},
            {{{5819.5f,542.5f},{5796.1f,551.5f}}},
            {{{10417.f,-4898.34f},{10185.5f,-4961.76f}}}}}) {
        for(int direction:{0,1}) {
            auto a=span[direction],b=span[1-direction];float length=distance(a,b);
            float dx=(b.x-a.x)/length,dz=(b.z-a.z)/length;
            const float yaw=std::atan2(dx,dz);
            Game g; g.car=approach(a,yaw,11);
            float advanceMetres=0;
            for(int i=0;i<int(length*24)&&advanceMetres<length-1.f;++i) {
                float across=(g.car.x-a.x)*dz-(g.car.z-a.z)*dx;
                float steer=1.8f*std::remainder(yaw-g.car.yaw,2*pi)-.22f*across;
                float speed=std::hypot(g.car.vx,g.car.vz);
                g.step({.throttle=std::clamp(.24f+.4f*(11.f-speed),0.f,1.f),
                        .steer=std::clamp(steer,-1.f,1.f)},tick);
                require(!g.submerged && g.waterImmersion==0 && !g.car.damage.totalled,"Flooded or wrecked on mapped bridge");
                require(!g.mayhem.score.wallCrashes,"Bridge centreline contacted a parapet");
                advanceMetres=(g.car.x-a.x)*dx+(g.car.z-a.z)*dz;
            }
            require(advanceMetres>=length-1.f,"Failed to cross mapped bridge");
        }
    }
    std::cout<<"Six bidirectional bridge/dam crossings with live world collisions\n";
}

void wetAndDryLandings() {
    for(const auto p:{RoadPoint{5169.65f,5.2f},RoadPoint{10158,-4415},RoadPoint{-1719,1392}}) {
        const auto w=regionWater(p.x,p.z);
        require(w.depth>1.3f,"River, reservoir and sea fixtures must remain wet");
        Game g;g.car.x=p.x;g.car.z=p.z;g.car.y=w.surfaceY+8;g.car.verticalSpeed=-18;
        for(int i=0;i<360 && !g.submerged;++i)g.step({},tick);
        require(g.submerged && g.car.damage.flooded && !g.mayhem.score.explosions,"Deep-water fall should flood the engine once");
        require(g.mayhem.score.riverWrecks==1,"Missing or duplicate river wreck");
        g.recover();require(!g.submerged && !g.car.damage.totalled,"Recovery after immersion");
    }
    std::cout<<"Three deep water entries and recoveries in flowing and still water\n";
}

RegionBuilding villageHouse() {
    for(const auto& town:regionSettlements()) {
        int cx=int(std::floor(town.center.x/256)),cz=int(std::floor(town.center.z/256));
        for(const auto& b:regionBuildings(cx,cz))
            if(b.footprint.maxX-b.footprint.minX>5 && b.footprint.maxZ-b.footprint.minZ>4) return b;
    }
    throw std::runtime_error("Regional village building fixture missing");
}

bool driveAtWall(WorldBox b,float height) {
    Game g;
    g.car=approach({b.minX-2.5f,.5f*(b.minZ+b.maxZ)},pi*.5f,28.f);
    g.car.y=height;
    for(int i=0;i<6;++i)g.step({},tick);
    return g.mayhem.score.wallCrashes>0;
}

void knownLimits() {
    const auto house=villageHouse();
    iron::WorldMesh mesh;appendVillageBuilding(mesh,house);
    float roof=mesh.front().position.y;
    for(const auto& v:mesh)roof=std::max(roof,v.position.y);
    const auto b=house.footprint;
    std::cout<<"Observation only: cottage at "<<b.minX<<", "<<b.minZ
             <<" highest rendered point "<<roof<<" m. Starting 12 m above that point: "
             <<(driveAtWall(b,roof+12)?"side collision":"clear")<<".\n";
    Game drop;
    drop.car.x=.5f*(b.minX+b.maxX);drop.car.z=.5f*(b.minZ+b.maxZ);
    drop.car.y=roof+12.f;drop.car.verticalSpeed=-5.f;
    float low=drop.car.y;
    for(int i=0;i<4*120;++i) {
        drop.step({},tick);
        low=std::min(low,drop.car.y);
    }
    std::cout<<"Observation only: vertical drop over cottage centre reached "<<low
             <<" m, "<<roof-low<<" m below its highest rendered point.\n";
    // The stone/rail top in bridgeParapet() is 0.81 m above its deck.
    const RoadPoint a{3384.3f,-3556.4f},end{3375.1f,-3510.2f};
    const float length=distance(a,end),dx=(end.x-a.x)/length,dz=(end.z-a.z)/length;
    const RoadPoint mid{.5f*(a.x+end.x),.5f*(a.z+end.z)};
    Game g;g.car=approach(mid,std::atan2(dz,-dx),22);g.car.y+=8.f;
    float start=g.car.y;
    for(int i=0;i<75&&!g.mayhem.score.wallCrashes;++i)g.step({},tick);
    std::cout<<"Observation only: paved bridge at "<<mid.x<<", "<<mid.z<<"; started 8 m above the road, "
             <<(g.mayhem.score.wallCrashes?"hit barrier":"no barrier hit")<<" at "
             <<g.car.y-(start-8.f+.81f)<<" m above nominal rail top.\n";
}
}

int main(int argc,char** argv) {
    try {
        if(argc==2 && std::string_view(argv[1])=="--known-limits") { knownLimits();return 0; }
        if(argc!=1)throw std::runtime_error("Usage: forza_test_collision_audit [--known-limits]");
        roadMatrix();rampsAndFalls();sweptPosts();bridgePasses();wetAndDryLandings();
        const auto b=villageHouse().footprint;
        require(driveAtWall(b,groundHeight(b.minX-2.5f,(b.minZ+b.maxZ)*.5f)),"Mapped house did not stop a ground-level car");
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
