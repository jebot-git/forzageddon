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

void verifyTrafficRoutes() {
    using namespace fz;
    Car player;
    player.x=200.f; player.z=200.f;
    Mayhem city;
    const std::array<RoadPoint,7> shortcutFree{{{0,0},{0,30},{0,75},{45,75},{45,-25},{0,-25},{0,0}}};
    const auto& car=city.addTraffic(shortcutFree,0,1.3f,10.f);
    bool crossedJoin=false,turnedAtCorner=false,completedLoop=false;
    for(int i=0;i<6500;++i) {
        const float oldYaw=car.yaw,oldDistance=car.patrolDistance;
        const float x=car.x,z=car.z;
        city.step(player,player.x,player.z,tick);
        require(std::abs(std::remainder(car.yaw-oldYaw,2.f*iron::pi))<.055f,"Traffic turns continuously at connected junctions");
        require(std::hypot(car.x-x,car.z-z)<.1f,"Traffic travels continuously through the loop seam");
        if(z<30.f && car.z>=30.f) crossedJoin|=car.vz>8.f && std::abs(car.vx)<.1f;
        if(car.z>65.f && car.vx>4.f) turnedAtCorner=true;
        if(car.patrolDistance<oldDistance) completedLoop=true;
    }
    require(crossedJoin && turnedAtCorner && completedLoop,"Traffic keeps its heading across straight joins and continues around connected roads");

    Mayhem deadEnd;
    const std::array<RoadPoint,5> lane{{{0,0},{0,12},{0,40},{0,-15},{0,12}}};
    const auto& turnaround=deadEnd.addTraffic(lane,1,1.3f,9.f);
    bool reachedEnd=false,returned=false;
    for(int i=0;i<1500;++i) {
        const float oldYaw=turnaround.yaw;
        deadEnd.step(player,player.x,player.z,tick);
        require(std::abs(std::remainder(turnaround.yaw-oldYaw,2.f*iron::pi))<.04f,"Dead ends use a rolling turnaround");
        if(turnaround.z>36.f) reachedEnd=true;
        if(reachedEnd && turnaround.z<30.f && turnaround.x>1.2f && turnaround.vz< -4.f) returned=true;
    }
    require(reachedEnd && returned,"Traffic returns in the opposite lane after reaching a real road end");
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

void verifyTotalLoss() {
    using namespace fz;
    constexpr WorldBox wall{-4,9,4,10};
    Car player;
    Mayhem city;
    auto frontHit=[&](float speed) {
        player.x=0; player.z=8; player.vz=speed; player.vx=0;
        city.wall(player,0,5,wall.minX,wall.minZ,wall.maxX,wall.maxZ);
        city.step(player,0,player.z,tick);
    };
    frontHit(18);
    require(player.damage.front==2 && player.damage.integrity<1.f &&
            !player.damage.totalled && city.explosions.empty(),"Moderate hit dents the car without an explosion");
    int hits=1;
    while (!player.damage.totalled && hits<9) {
        for (int i=0;i<90;++i) city.step(player,player.x,player.z,tick);
        frontHit(18); ++hits;
    }
    require(hits>2 && player.damage.front==3 && player.damage.integrity==0 &&
            player.damage.totalled && city.score.explosions==1 && city.explosions.size()==1 &&
            city.explosions[0].player && city.explosions[0].age==0,
            "Repeated same-panel blows total the player and emit one located blast");
    const auto points=city.score.total();
    player.vx=player.vz=0; player.wheelspin=1;
    for (int i=0;i<240;++i) city.step(player,player.x,player.z,tick);
    require(city.explosions.empty() && city.score.explosions==1 && city.score.total()==points,
            "Wreck does not earn stationary burnout points or explode again after FX expire");

    Mayhem junction; junction.playerMass=2400;
    junction.add(ActorKind::Traffic,0,6,0,6,0).mass=650;
    junction.add(ActorKind::Traffic,4.2f,6,4.2f,6,0).damage.integrity=.002f;
    junction.add(ActorKind::Breakable,9.3f,6,9.3f,6,0);
    junction.add(ActorKind::Traffic,0,12,0,12,0).damage.integrity=.001f;
    const WorldBox fence{-4,9,3.8f,9.4f};
    player={}; player.vz=39; player.z=2.6f;
    junction.step(player,0,0,tick,nullptr,{&fence,1});
    require(junction.actors[0].damage.totalled && junction.actors[0].loose && junction.actors[0].active &&
            !player.damage.totalled,"A heavy car totals light traffic while the wreck remains physical");
    require(junction.actors[1].damage.totalled && junction.actors[1].vx>0 && !junction.actors[2].active &&
            !junction.actors[3].loose && !junction.actors[3].damage.totalled,
            "Blast pushes and totals weakened traffic; second blast reaches cargo and walls shield traffic");
    require(junction.score.explosions==2 && junction.score.trafficTotalled==2 && junction.score.takedowns==2 &&
            junction.score.crashes==3 && junction.score.crashPoints>=900 && !junction.score.burnoutPoints,
            "Pileup credits each total, takedown and crate once in crash scoring");
    player.x=80; player.vz=0;
    for (int i=0;i<15;++i) junction.step(player,80,player.z,tick,nullptr,{&fence,1});
    require(junction.score.explosions==2 && junction.score.trafficTotalled==2 && junction.actors[0].vz< -3.f &&
            junction.explosions[0].age>0,"Sliding remains rebound from the fence without replaying the detonation");

    Mayhem crowded;
    for(int i=0;i<40;++i) crowded.add(ActorKind::Traffic,float(i*5),0,float(i*5),0,0).damage.integrity=0;
    player={}; player.z=80; crowded.step(player,0,80,tick);
    require(crowded.score.explosions==40 && crowded.score.trafficTotalled==40 && crowded.explosions.size()==32,
            "All total losses resolve even when simultaneous fireballs exceed the visual limit");
}

void verifyWitnessesAndBodies() {
    using namespace fz;
    std::array<bool,240> appearances{};
    Mayhem crowd;
    for(int i=0;i<384;++i) {
        const float x=(i%21)*3.2f,z=(i/21)*2.6f;
        const auto& walker=crowd.add(ActorKind::Pedestrian,x,z,x+1,z,1);
        require(walker.outfit==pedestrianOutfit(x,z) && walker.stridePhase<1.f && walker.perceptionTime<=.11f,
                "Spawn appearance is repeatable and independent of reaction scheduling");
        appearances.at(walker.outfit)=true;
    }
    require(std::count(appearances.begin(),appearances.end(),true)>165,"The population mixes wardrobe, hair, and complexion");
    auto strike=[](Mayhem& m, std::span<const WorldBox> walls) {
        Car car; car.z=2.2f; car.vz=19;
        m.step(car,0,0,tick,nullptr,walls);
    };
    Mayhem city;
    city.add(ActorKind::Pedestrian,0,4,0,4,0);
    city.add(ActorKind::Pedestrian,-3,4,-3,4,0);
    city.add(ActorKind::Pedestrian,5,4,5,4,0);
    city.add(ActorKind::Pedestrian,0,16,0,16,0); // Facing away at a distance.
    city.add(ActorKind::Pedestrian,0,-12,0,-12,0); // Looking toward the impact.
    city.add(ActorKind::Pedestrian,0,-50,0,-50,0);
    city.add(ActorKind::Pedestrian,0,-31,0,-31,0);
    WorldBox walls[]{ {1.5f,1,2.4f,7}, {-5.6f,-6,-5.0f,9} };
    strike(city,walls);
    require(!city.actors[0].active && city.actors[1].panicTime>0 && city.actors[4].panicTime>0 && city.actors[6].panicTime>0,
            "Near and forward-facing witnesses see a runover");
    require(!city.actors[2].panicTime && !city.actors[3].panicTime && !city.actors[5].panicTime,
            "Occluded, distant, and backwards-facing pedestrians keep their patrols");
    bool steered=false;
    Car parked; parked.x=80;
    for (int i=0;i<760;++i) {
        float oldX=city.actors[1].x,oldZ=city.actors[1].z;
        city.step(parked,80,0,tick,nullptr,walls);
        const auto& witness=city.actors[1];
        require(std::hypot(witness.x-oldX,witness.z-oldZ)<.07f,"Fleeing and resuming cannot teleport");
        require(!(witness.x> -5.92f && witness.x< -4.68f && witness.z>-6 && witness.z<9),
                "Witness never enters the wall's footprint");
        steered|=std::abs(witness.z-4)>1.f;
    }
    require(steered && !city.actors[1].panicTime,"A witness scatters around cover and settles");

    auto incoming=[](float x,float yaw,std::span<const WorldBox> walls,float vz=18.f) {
        Mayhem street;auto& actor=street.add(ActorKind::Pedestrian,x,0,x,0,0);
        actor.yaw=yaw;actor.perceptionTime=0;
        Car car;car.z=-20;car.vz=vz;
        street.step(car,car.x,car.z,tick,nullptr,walls);
        return street;
    };
    Mayhem dodging=incoming(0,iron::pi,{});
    const auto& walker=dodging.actors.front();
    require(walker.reactionTime>0 && pedestrianFrame(walker)==3,"An approaching car provokes a planted flinch");
    Car ghost;ghost.x=80;
    for(int frame=0;frame<100;++frame)dodging.step(ghost,80,0,tick);
    require(walker.reactionTime==0 && pedestrianFrame(walker)>=4 && pedestrianFrame(walker)<8 &&
            std::abs(walker.x)>1.f,"Threatened walker sprints across the vehicle path after reacting");
    const WorldBox blind[]{ {-3,-12,3,-10} };
    require(incoming(0,0,{}).actors[0].panicTime==0 && incoming(0,iron::pi,blind).actors[0].panicTime==0 &&
            incoming(6,iron::pi,{}).actors[0].panicTime==0 && incoming(0,iron::pi,{},-18).actors[0].panicTime==0,
            "An unseen, blocked, passing or receding vehicle does not provoke a dodge");
    Mayhem ridge;ridge.add(ActorKind::Pedestrian,0,4,0,4,0);
    ridge.add(ActorKind::Pedestrian,0,-24,0,-24,0);
    Car striker;striker.z=2.2f;striker.vz=19;
    auto ridgeHeight=[](float,float z){return z<-6.f && z>-14.f?7.f:0.f;};
    ridge.step(striker,0,0,tick,ridgeHeight);
    require(!ridge.actors[0].active && !ridge.actors[1].panicTime,"A crest hides an incident from a facing witness");

    float heads[2]{};
    for (int i=0;i<2;++i) {
        Mayhem body;
        body.add(ActorKind::Pedestrian,0,4,0,4,0).pedestrian=static_cast<PedestrianStyle>(i);
        strike(body,{});
        require(body.gibs.size()==6,"Six independent pieces for each pedestrian source");
        int right=0;
        for (const Gib& g:body.gibs) {
            require(int(g.pedestrian)==i,"Debris retains the victim's source mesh");
            right+=g.rightSide;
            if (g.kind==GibKind::Head) heads[i]=g.y;
        }
        require(right==2,"Right arm and leg use their own geometry");
    }
    require(heads[0]>heads[1]+.05f,"Spawn centres come from each original body");
    Mayhem remote;
    Car car; car.vz=26;
    remote.add(ActorKind::Traffic,0,6,0,6,0);
    remote.add(ActorKind::Pedestrian,0,11,0,11,0);
    remote.add(ActorKind::Pedestrian,4,11,4,11,0);
    while (!remote.actors.front().wrecked && car.z<7.f) trajectory(car,remote,1);
    car.x=80; car.vz=0;
    trajectory(car,remote,110);
    require(remote.score.kills==1 && remote.actors[2].panicTime>0,
            "A pedestrian witnesses a death caused by a remote moving wreck");
    require(remote.gibs.size()==6 &&
            std::all_of(remote.gibs.begin(),remote.gibs.end(),[](const Gib& p){return p.pedestrian==PedestrianStyle::Spectator;}),
            "A wreck hitting a spectator produces the spectator's six pieces");
}

void verifyRoadside() {
    using namespace fz;
    const auto impact=[](ActorKind kind,float mass,float speed,float sideSpeed=0.f) {
        Mayhem m;
        m.playerMass=mass;
        m.add(kind,0,4,0,4,0);
        Car c; c.z=2.2f; c.vz=speed; c.vx=sideSpeed;
        m.step(c,0,0,tick);
        return m;
    };
    auto lamp=impact(ActorKind::Lamp,1200,7);
    require(lamp.actors[0].bend>.1f && !lamp.actors[0].loose && lamp.actors[0].z==4,
            "A normal urban impact leaves a bent pole attached at its base");
    auto sign=impact(ActorKind::Sign,1200,4);
    require(sign.actors[0].bend>0 && !sign.actors[0].loose,"Ordinary collision bends a sign");
    require(!impact(ActorKind::Lamp,1200,3,28).actors[0].loose,"High tangential speed does not shear the footing");
    require(!impact(ActorKind::Lamp,600,14).actors[0].loose,"Light striker cannot shear the same pole");
    auto detached=impact(ActorKind::Lamp,1800,14);
    require(detached.actors[0].loose && detached.actors[0].vz>4 && detached.score.crashes==1,
            "High normal energy shears the lamp and transfers momentum");
    Car parked; parked.x=100;
    for (int i=0;i<180;++i) detached.step(parked,100,0,tick);
    const auto& pole=detached.actors[0];
    require(pole.z>7 && pole.bend>1.45f && pole.halfLength>3 && pole.height<.4f,
            "Detached lamp tumbles flat and presents its length as a low obstacle");
    auto signDown=impact(ActorKind::Sign,1200,11);
    require(signDown.actors[0].loose && signDown.actors[0].vz>0,"A severe sign strike dislodges the assembly");

    Mayhem district;
    populateRoadside(district);
    require(district.actors.size()==15+2*(roads().back().points.size()-1),
            "Each boulevard fixture and quarry marker has one dynamic actor");
    for (const auto& a:district.actors) {
        iron::WorldMesh mesh; appendRoadside(mesh,a);
        require(!mesh.empty(),"Every fixture has dynamic render geometry");
        for (const auto& b:colliders())
            require(a.x<b.minX || a.x>b.maxX || a.z<b.minZ || a.z>b.maxZ,
                    "No indestructible collider remains in the fixture socket");
    }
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

void verifyTimedContacts() {
    using namespace fz;
    auto fixture=[](ActorKind kind,CourseProp form) {
        Mayhem course;
        course.awardMayhemPoints=false;
        auto& actor=course.add(kind,0,6,0,6,0);
        actor.courseProp=form;
        actor.mass=form==CourseProp::Barrier?0.f:3.f;
        actor.halfWidth=.25f;
        actor.halfLength=form==CourseProp::Tape?1.5f:.25f;
        actor.height=.8f;
        return course;
    };
    auto approach=[] {
        Car car;
        car.z=12;
        car.vz=23;
        return car;
    };
    for(auto form:{CourseProp::Cone,CourseProp::Tape}) {
        auto course=fixture(ActorKind::Breakable,form);
        auto car=approach();
        course.step(car,0,0,tick);
        require(!course.actors.front().active && car.vz>15.f &&
                course.boundaryPenalty==1 && course.score.total()==0,
                "Timed cones and tape break away with a single time penalty");
        const auto material=form==CourseProp::Cone?ContactMaterial::Plastic:ContactMaterial::Wood;
        require(course.contactCount==1 && course.recentContacts.front().material==material,
                "A broken marker emits the matching physical impact");
        course.step(car,0,0,tick);
        require(course.contactCount==1 && course.boundaryPenalty==1,"Broken markers cannot penalize a second time");
    }

    auto concrete=fixture(ActorKind::Obstacle,CourseProp::Barrier);
    auto car=approach();
    concrete.step(car,0,0,tick);
    require(concrete.actors.front().active && concrete.actors.front().z==6.f &&
            car.z<6.f && car.vz<1.f && car.damage.integrity<1.f &&
            concrete.boundaryPenalty==2 && concrete.score.total()==0,
            "Concrete stays fixed and physically stops the car with a timed penalty");

    auto spectators=fixture(ActorKind::Pedestrian,CourseProp::None);
    car=approach();
    spectators.step(car,0,0,tick);
    require(!spectators.actors.front().active && spectators.score.kills==1 &&
            spectators.score.total()==0 && spectators.latest.empty(),
            "Timed spectator contact keeps its physical consequence with no achievement points");
}

void terrainConsequences() {
    using namespace fz;
    Car car; Mayhem city;
    city.terrainCrash(car,7,0,0);
    require(!city.score.crashes && car.damage.integrity==1,"A normal ramp landing incurs no destruction penalty");
    city.terrainCrash(car,14,-1,0);
    require(city.score.terrainCrashes==1 && city.score.crashes==1 && car.damage.right>0 &&
            car.damage.integrity<1 && !car.damage.totalled && city.latest.find("CLIFF IMPACT")!=std::string::npos,
            "Rock face damages the struck panel and posts a contextual crash");
    city.terrainCrash(car,14,-1,0);
    require(city.score.terrainCrashes==1,"Sustained contact with the same bank scores a single impact");
    for(int i=0;i<120;++i)city.step(car,car.x,car.z,tick);
    city.terrainCrash(car,31,0,0);
    city.step(car,car.x,car.z,tick);
    require(car.damage.totalled && !car.damage.flooded && city.score.explosions==1 && city.latest=="CLIFF WRECK",
            "A destructive dry landing totals the player once with a cliff-specific result");
    Mayhem river; Car sunk;
    river.waterSplash(sunk,2.1f,20);
    river.flood(sunk);river.flood(sunk);
    river.step(sunk,0,0,tick);
    require(river.contactCount==1 && river.recentContacts.front().material==ContactMaterial::Water,
            "River entry emits one splash and flooding emits no chassis crash");
    require(sunk.damage.totalled && sunk.damage.flooded && river.score.riverWrecks==1 && river.score.crashes==1 &&
            !river.score.explosions && !river.score.crashPoints && !river.effects.empty() &&
            std::all_of(river.effects.begin(),river.effects.end(),[](const Effect& p){return p.kind==EffectKind::Spray && p.y>2;}),
            "River wreck stalls the car once and throws spray at the waterline without a fireball");
}

}

int main() {
    verifyTrafficRoutes();
    terrainConsequences();
    verifyTimedContacts();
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
    verifyTotalLoss();
    verifyWitnessesAndBodies();
    verifyRoadside();
    return 0;
}
