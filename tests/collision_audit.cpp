#include "game.hpp"
#include "region.hpp"
#include "regional_buildings.hpp"
#include "traffic.hpp"
#include "vehicle_contact.hpp"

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
    int rampSides=0;
    for(const auto& r:ramps()) for(int steps:{1,4,15,30}) for(int face:{-1,0,1}) {
        const float x=face?r.x+face*(r.halfWidth+6.f):r.x;
        const float z=face?r.z+r.length*.78f:r.z+r.length+6.f;
        const float yaw=face?-face*pi*.5f:pi;
        Game run;run.car=approach({x,z},yaw,28.f);
        for(int i=0;i<60;i+=steps) run.step({},std::min(steps,60-i)*tick);
        const float separation=face?face*(run.car.x-r.x)-r.halfWidth:run.car.z-r.z-r.length;
        require(run.mayhem.score.wallCrashes==1 && separation>1.3f,
                "Low car entered a launch deck through a side or back at timestep "+std::to_string(steps));
        ++rampSides;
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
    std::cout<<jumps<<" physical ramp launches, "<<rampSides<<" solid ramp faces, "<<landings<<" mapped hillside drops (deepest "<<largestDrop<<" m)\n";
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

void wreckHeightClearance() {
    // Two parallel ledges bring horizontal silhouettes into contact. Both axles
    // stay on their own ledge. The flat and gently banked controls must still hit.
    const GroundSampler split=[](float x,float) {return x<0.f?0.f:5.f;};
    const GroundSampler bank=[](float x,float z) {return .12f*x+.16f*z;};
    for(auto ground:{split,bank,GroundSampler(nullptr)}) for(float side:{-1.f,1.f})
        for(auto kind:{ActorKind::Traffic,ActorKind::Breakable}) {
            Mayhem world;
            auto& mover=world.add(ActorKind::Traffic,side*.80f,-6.f,side*.80f,-6.f,0.f);
            mover.loose=true;
            mover.vz=16.f;
            const float targetX=-side*(kind==ActorKind::Traffic?.80f:.45f);
            world.add(kind,targetX,0.f,targetX,0.f,0.f);
            Car player;
            player.x=80.f;
            for(int i=0;i<78;++i) world.step(player,player.x,player.z,tick,ground);
            const auto& target=world.actors[1];
            require((target.loose || !target.active)==(ground!=split),
                    "Wreck contact disagrees with visible elevation");
            if(ground==split) require(world.score.crashes==0,"Separated wreck started a crash chain");
        }
    std::cout<<"12 loose-wreck contacts and clearances across flat, banked and split-height roads\n";
}

void crushedWreckPasses() {
    for(int variant:{0,8,12}) for(int end:{-1,1}) for(float gap:{-.08f,.025f}) {
        Mayhem world;
        auto& mover=world.add(ActorKind::Traffic,-4,0,-4,0,0);
        const auto& spec=trafficSpec(variant);
        mover.trafficVariant=variant;
        mover.halfWidth=spec.width*.5f;
        mover.halfLength=spec.length*.5f;
        mover.height=spec.height;
        mover.loose=true;
        mover.vx=20.f;
        (end>0?mover.damage.front:mover.damage.rear)=3;
        TrafficContour storage;
        auto hull=trafficContactOutline(variant,mover.damage,storage);
        float reach=0;
        for(auto point:hull) reach=std::max(reach,end*point.z);
        const float edge=end*(reach+gap);
        const WorldBox wall{-.9f,std::min(edge,edge+end*.15f),.9f,std::max(edge,edge+end*.15f)};
        Car player;
        player.x=80;
        for(int i=0;i<60;++i) world.step(player,player.x,player.z,tick,nullptr,{&wall,1});
        require((world.score.wallCrashes || world.score.crashes)==(gap<0),
                "Traffic wreck wall contact disagrees with crushed bumper");
    }
    std::cout<<"12 front and rear crushed-bumper wall strikes and grazing passes\n";
}

void bridgePasses() {
    // Mapped abutments of a paved crossing, a gravel crossing and the dam.
    for(const auto span:std::array<std::array<RoadPoint,2>,3>{{
            {{{3384.3f,-3556.4f},{3375.1f,-3510.2f}}},
            {{{5819.5f,542.5f},{5796.1f,551.5f}}},
            {{{10417.f,-4898.34f},{10185.5f,-4961.76f}}}}}) {
        for(int direction:{0,1}) for(bool liveLane:{false,true}) {
            auto a=span[direction],b=span[1-direction];float length=distance(a,b);
            // Short crossings use the surveyed centreline. On the two-lane dam
            // also run against normal traffic from the driver's left lane.
            if(liveLane && length<200.f)continue;
            float dx=(b.x-a.x)/length,dz=(b.z-a.z)/length;
            const float yaw=std::atan2(dx,dz);
            if(liveLane) { a.x-=1.55f*dz; a.z+=1.55f*dx; }
            Game g; g.car=approach(a,yaw,11);
            if(!liveLane && length>=200.f) {
                for(auto& actor:g.mayhem.actors)
                    if(actor.kind==ActorKind::Traffic)actor.active=false;
            }
            float advanceMetres=0;
            for(int i=0;i<int(length*24)&&advanceMetres<length-1.f;++i) {
                float across=(g.car.x-a.x)*dz-(g.car.z-a.z)*dx;
                float steer=1.8f*std::remainder(yaw-g.car.yaw,2*pi)-.22f*across;
                float speed=std::hypot(g.car.vx,g.car.vz);
                g.step({.throttle=std::clamp(.24f+.4f*(11.f-speed),0.f,1.f),
                        .steer=std::clamp(steer,-1.f,1.f)},tick);
                require(!g.submerged && g.waterImmersion==0 && !g.car.damage.totalled,"Flooded or wrecked on mapped bridge");
                require(!g.mayhem.score.wallCrashes,"Bridge traversal contacted a parapet");
                if(liveLane)require(!g.mayhem.score.crashes,"Traffic struck the car in its dam lane");
                advanceMetres=(g.car.x-a.x)*dx+(g.car.z-a.z)*dz;
            }
            require(advanceMetres>=length-1.f,"Failed to cross mapped bridge");
        }
    }
    std::cout<<"Six bridge/dam centreline checks and two left-lane dam crossings with traffic\n";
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

WorldBox workshopRoof() {
    for(const auto& b:colliders()) if(b.contains(-56,-38)) return b;
    throw std::runtime_error("Foundry workshop fixture missing");
}

void roofGeometry() {
    int houses=0,faces=0,urbanRoofs=0;
    for(const auto& town:regionSettlements()) {
        const int cx=int(std::floor(town.center.x/256)),cz=int(std::floor(town.center.z/256));
        for(const auto& house:regionBuildings(cx,cz)) {
            const auto& b=house.footprint;
            const auto& walls=regionColliders(int(std::floor((b.minX+b.maxX)/512)),int(std::floor((b.minZ+b.maxZ)/512)));
            const auto match=std::find_if(walls.begin(),walls.end(),[&](const auto& w) {
                return b.minX==w.minX && b.minZ==w.minZ && b.maxX==w.maxX && b.maxZ==w.maxZ;
            });
            require(match!=walls.end(),"Missing village collider");
            iron::WorldMesh mesh;appendVillageBuilding(mesh,house);
            int count=0;
            for(size_t i=0;i<mesh.size();i+=3) {
                const auto roofing=house.urban?Material::Tar:Material::Slate;
                if(mesh[i].oneSided!=float(roofing)) continue;
                if(house.urban)
                    require(mesh[i].position.y==mesh[i+1].position.y && mesh[i].position.y==mesh[i+2].position.y,
                            "City roof face must be horizontal");
                const auto p=(mesh[i].position+mesh[i+1].position+mesh[i+2].position)*(1.f/3);
                require(std::abs(match->heightAt(p.x,p.z)-p.y)<.007f,"Physical roof departs from rendered triangle");
                ++count;
            }
            if(house.urban){require(count==2,"Expected both flat roof triangles");++urbanRoofs;}
            else require(count==4,"Expected both pitched roof faces");
            faces+=count;++houses;
        }
    }
    require(houses-urbanRoofs>=10 && urbanRoofs>0,"Insufficient city or village roof coverage");
    const auto b=workshopRoof();
    int tarFaces=0;
    const auto foundry=staticWorld();
    for(size_t i=0;i<foundry.size();i+=3) {
        const auto& a=foundry[i];auto c=foundry[i+1].position,d=foundry[i+2].position;
        if(a.oneSided!=float(Material::Tar) || a.position.y!=c.y || c.y!=d.y) continue;
        const auto p=(a.position+c+d)*(1.f/3);
        if(b.contains(p.x,p.z)) {require(std::abs(p.y-b.topY)<.005f,"Workshop has a floating roof");++tarFaces;}
    }
    require(tarFaces==2,"Expected both horizontal workshop triangles");
    std::cout<<houses<<" regional roofs, "<<faces<<" roof triangles and 2 workshop roof triangles match their contact surfaces\n";
}

void sweptWallHeight() {
    // At 100 m/s the car crosses the entire box in a single coarse step.
    // Rising and descending passes have opposite vertical order at entry/exit.
    const WorldBox b{-1,-8,1,8,7.f};
    constexpr float oldX=-12,newX=12;
    const float entry=(b.minX-1.94f-oldX)/(newX-oldX);
    for(const float dY:{-17.f,-3.f,0.f,3.f,17.f}) for(const float clearance:{-.6f,.6f}) {
        Car c;c.x=newX;c.yaw=pi/2;c.vx=100;
        float startY=b.topY+clearance-entry*dY;c.y=startY+dY;
        Mayhem m;
        require(m.wall(c,oldX,startY,0,b)==(clearance<0),"Incorrect contact order during lofted side crossing");
        if(clearance<0)require(c.x<b.minX && c.vx<0 && m.score.wallCrashes==1,"High speed tunneled through wall");
        else require(c.x==newX && c.vx==100 && !m.score.wallCrashes,"High flight struck a wall");
    }
    std::cout<<"10 rising, level and falling high-speed side crossings ordered by entry time\n";
}

void roofDrops(bool report) {
    const auto house=villageHouse();
    for(const auto b:{workshopRoof(),villageRoof(house)}) {
        const float x=(b.minX+b.maxX)*.5f,z=(b.minZ+b.maxZ)*.5f;
        const bool pitched=b.roofSlope>0;
        require(driveAtWall(b,groundHeight(b.minX-2.5f,z)),"Building side failed to stop a ground-level car");
        require(!driveAtWall(b,b.topY+12.f),"Car hit a building above its roof");
        for(const float downward:{-5.f,-40.f,-85.f}) {
            Game g; g.car.x=x;g.car.z=z;g.car.y=b.topY+7.f;g.car.verticalSpeed=downward;
            float lowest=g.car.y,impact=0;
            for(int i=0;i<3*120;++i) {
                g.step({},tick);validState(g.car,"roof drop");
                lowest=std::min(lowest,g.car.y);impact=std::max(impact,g.car.landingSpeed);
                require(std::hypot(g.car.x-x,g.car.z-z)<.15f,"Vertical landing ejected the car sideways");
            }
            require(lowest>b.topY-.25f && g.car.y<=b.topY+.1f && impact>6.f,"Vertical fall missed rooftop");
            require(g.mayhem.score.wallCrashes==0,"Pure vertical landing scored a side collision");
            if(report && downward==-40.f)std::cout<<(pitched?"Village ridge":"Workshop roof")<<" Y "<<b.topY
                <<" m, lowest chassis origin "<<lowest<<" m, landing "<<impact<<" m/s\n";
        }
    }

    // Fall onto the flat workshop roof, settle on all four tires, accelerate
    // south over its edge, and wait for an independent landing on the street.
    const auto b=workshopRoof();
    Game g;g.car.x=(b.minX+b.maxX)*.5f;g.car.z=(b.minZ+b.maxZ)*.5f;g.car.y=b.topY+3.f;g.car.yaw=pi;
    for(int i=0;i<200;++i)g.step({},tick);
    require(std::all_of(g.car.wheels.begin(),g.car.wheels.end(),[](auto& w){return w.grounded && w.normalLoad>500;}),
            "Workshop does not support four loaded tires");
    bool flew=false,landed=false;
    for(int i=0;i<1000 && !landed;++i) {
        g.step({.throttle=1.f},tick);
        if(g.car.z<b.minZ-2.f) {
            flew|=g.car.airborne && g.car.y>groundHeight(g.car.x,g.car.z)+3.f;
            landed=flew && !g.car.airborne && g.car.y<groundHeight(g.car.x,g.car.z)+.4f;
        }
        require(!g.mayhem.score.wallCrashes,"Workshop side caught the departing car");
    }
    require(landed,"Car failed to drive off workshop roof and land on the road");

    // Cross the eave with horizontal velocity while descending. The wheels
    // and skid plate must reach the top before the chassis meets the facade.
    Game edge;edge.car.x=b.minX-6.f;edge.car.z=(b.minZ+b.maxZ)*.5f;edge.car.y=b.topY+3.f;
    edge.car.vx=22.f;edge.car.yaw=pi/2;edge.car.verticalSpeed=-9.f;
    float peakLanding=0;
    for(int i=0;i<66;++i) {
        edge.step({},tick);peakLanding=std::max(peakLanding,edge.car.landingSpeed);
        require(edge.car.y>b.topY-.23f && !edge.mayhem.score.wallCrashes,"Descending entrant clipped the eave or facade");
    }
    require(b.contains(edge.car.x,edge.car.z) && peakLanding>7.f,"Descending edge entry never landed");
    const auto slate=villageRoof(house);
    const bool acrossZ=slate.maxX-slate.minX>=slate.maxZ-slate.minZ;
    for(float side:{-1.f,1.f}) {
        const float dx=acrossZ?0.f:side,dz=acrossZ?side:0.f;
        const float cx=(slate.minX+slate.maxX)*.5f,cz=(slate.minZ+slate.maxZ)*.5f;
        Game run;auto& c=run.car;
        c.x=cx+dx*2.f;c.z=cz+dz*2.f;c.yaw=std::atan2(dx,dz);
        c.y=slate.heightAt(c.x,c.z)+1.2f;c.pitch=-std::atan(slate.roofSlope);
        c.verticalSpeed=-5.f;c.vx=dx*2.f;c.vz=dz*2.f;
        bool touched=false,departed=false,street=false;
        for(int i=0;i<700 && !street;++i) {
            run.step({.throttle=.5f},tick);
            if(slate.contains(c.x,c.z)) {
                if(!c.airborne && c.landingSpeed>1.f)touched=true;
                require(c.y>slate.heightAt(c.x,c.z)-.5f,"Car crossed slate face");
            } else {
                departed|=touched && c.airborne && c.y>groundHeight(c.x,c.z)+2.f;
                street=departed && !c.airborne && c.y<groundHeight(c.x,c.z)+.45f;
            }
        }
        require(street,"Car failed to land on, descend and leave a pitched roof face");
    }
    // A grazing bumper briefly clears this edge; it descends below the
    // facade top before either leading tire reaches the roof.
    for(const int ticks:{1,4,8,15,30}) {
        Game grazing;Car& c=grazing.car;
        constexpr float speed=14.f,vy=-15.f;
        const float arrive=(6.f-1.32f)/speed;
        c.x=b.minX-6.f;c.z=(b.minZ+b.maxZ)*.5f;c.yaw=pi/2;
        c.y=b.topY-1.f-vy*arrive+.5f*9.81f*arrive*arrive;
        c.vx=speed;c.verticalSpeed=vy;c.airborne=true;
        for(int frame=0;frame<60;frame+=ticks) grazing.step({},std::min(60-frame,ticks)*tick);
        require(c.x<b.minX && grazing.mayhem.score.wallCrashes==1,"Grazing eave tunneled at timestep "+std::to_string(ticks));
    }
    std::cout<<"6 vertical roof drops, 3 roof-to-road descents and a descending eave entry\n";
}

void bridgeRailHeight() {
    int passes=0;
    for(const auto span:std::array<std::array<RoadPoint,2>,2>{{
            {{{3384.3f,-3556.4f},{3375.1f,-3510.2f}}},{{{5819.5f,542.5f},{5796.1f,551.5f}}}}}) {
        const auto a=span[0],end=span[1];
        const float len=distance(a,end),dx=(end.z-a.z)/len,dz=(a.x-end.x)/len;
        const RoadPoint mid{.5f*(a.x+end.x),.5f*(a.z+end.z)};
        const WorldBox* cap=nullptr;float closest=100.f;
        const auto& walls=regionColliders(int(std::floor(mid.x/256)),int(std::floor(mid.z/256)));
        for(const auto& w:walls) {
            const float ox=(w.maxX+w.minX)*.5f-mid.x,oz=(w.maxZ+w.minZ)*.5f-mid.z;
            const float d=std::hypot(ox,oz);
            if(std::isfinite(w.topY) && w.maxX-w.minX<1.6f && w.maxZ-w.minZ<1.6f &&
               d<closest) {closest=d;cap=&w;}
        }
        require(cap && closest<10.f,"Mapped bridge cap missing");
        Game drop;
        drop.car.x=(cap->maxX+cap->minX)*.5f;drop.car.z=(cap->maxZ+cap->minZ)*.5f;
        drop.car.y=cap->topY+2.f;drop.car.verticalSpeed=-12.f;
        drop.car.yaw=std::atan2(-dz,dx);
        float lowest=drop.car.y,impact=0;
        for(int i=0;i<75;++i) {
            drop.step({},tick);lowest=std::min(lowest,drop.car.y);impact=std::max(impact,drop.car.landingSpeed);
        }
        require(lowest>cap->topY-.29f && drop.car.y<=cap->topY+.1f && impact>8.f &&
                std::hypot(drop.car.x-(cap->minX+cap->maxX)*.5f,drop.car.z-(cap->minZ+cap->maxZ)*.5f)<.2f &&
                !drop.mayhem.score.wallCrashes,
                "Falling chassis failed to land on the narrow parapet");
        for(float sign:{-1.f,1.f})for(float up:{0.f,8.f}) {
            Game g;g.car=approach(mid,std::atan2(sign*dx,sign*dz),28.f);
            g.car.y+=up;
            float travel=0;
            for(int i=0;i<75 && !g.mayhem.score.wallCrashes && travel<12.f;++i) {
                g.step({},tick);
                travel=sign*((g.car.x-mid.x)*dx+(g.car.z-mid.z)*dz);
            }
            if(up==0)require(g.mayhem.score.wallCrashes==1 && travel<9.f,"Ground car crossed a bridge parapet");
            else require(!g.mayhem.score.wallCrashes && travel>=12.f,"Bridge parapet stopped a clear flight");
            ++passes;
        }
    }
    std::cout<<passes<<" lateral bridge-rail impacts/clearances and 2 drops onto parapets\n";
}

void heights(bool report) {
    roofGeometry();sweptWallHeight();roofDrops(report);bridgeRailHeight();
}

}

int main(int argc,char** argv) {
    try {
        if(argc==2 && (std::string_view(argv[1])=="--heights" || std::string_view(argv[1])=="--known-limits")) { heights(true);return 0; }
        if(argc!=1)throw std::runtime_error("Usage: forza_test_collision_audit [--heights]");
        roadMatrix();rampsAndFalls();sweptPosts();wreckHeightClearance();crushedWreckPasses();
        bridgePasses();wetAndDryLandings();
        heights(false);
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
