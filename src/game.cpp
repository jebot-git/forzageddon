#include "game.hpp"
#include <algorithm>
#include <cmath>

namespace fz {
namespace {
void populate(Mayhem& m) {
    using enum ActorKind;
    m.add(Traffic, 3.2f, 27, 3.2f, 102, 5);
    m.add(Traffic, -2.7f, 95, -2.7f, -72, 10);
    m.add(Traffic, 22, 35, -72, 35, 8);
    m.add(Traffic, -65, 41, 79, 41, 8);
    m.add(Traffic, 82, -64, 82, 102, 7);
    m.add(Traffic, -77, 80, -77, -68, 9);
    m.add(Traffic, 57, -78, -70, -78, 9);
    m.add(Traffic, -57, 107, 78, 107, 11);
    for (float z : {-48.f,12.f,56.f,78.f}) {
        m.add(Pedestrian, -9, z, 9, z, 1.15f);
        m.add(Pedestrian, 9, z+6, 9, z+18, 1.4f);
    }
    for (float x : {-52.f,32.f,66.f}) {
        m.add(Pedestrian, x, 47, x, 31, 1.6f);
        m.add(Pedestrian, x, -84, x + 7, -84, 1.1f);
    }
    for (RoadPoint p : {RoadPoint{5,21}, {7,23}, {-6,57}, {8,61}, {18,44},
                        {21,44}, {24,44}, {80,17}, {-74,64}, {-20,-69}, {49,104}})
        m.add(Breakable, p.x,p.z,p.x,p.z,0);
    // Moveable barriers across the landing zone can transfer their impulse into cross traffic.
    auto barrier=[&](float x,float z,float yaw,bool drums) {
        auto& prop=m.add(Obstacle,x,z,x,z,0);
        prop.mass=drums?110.f:330.f;
        prop.halfWidth=drums?.59f:1.55f;
        prop.halfLength=drums?.59f:.42f;
        prop.height=drums?1.12f:.91f;
        prop.yaw=yaw;
    };
    barrier(-6.3f,36.f,-.18f,false);
    barrier(-8.7f,38.2f,.34f,true);
    barrier(89.5f,-28,0,false);
    barrier(87,-25,0,true);
    barrier(31,43,.18f,false);
    barrier(34.1f,43.8f,0,true);
    populateRoadside(m);

}
}

bool crossedGate(const Gate& g, float width, float x0,float z0,float x1,float z1) {
    const float s = std::sin(g.yaw), c = std::cos(g.yaw);
    const float a = (x0-g.x)*s + (z0-g.z)*c, b = (x1-g.x)*s + (z1-g.z)*c;
    if (a >= 0 || b < 0) return false;
    const float t = -a/(b-a);
    const float across = (x0 + t*(x1-x0) - g.x)*c - (z0 + t*(z1-z0) - g.z)*s;
    return std::abs(across) <= width;
}

Game::Game() { start(Mode::Roam); }
const std::vector<Gate>& Game::gates() const { return mode == Mode::Rally ? gravelGates() : asphaltGates(); }
const Gate* Game::target() const { return racing() && !finished ? &gates().at(checkpoint) : nullptr; }
const char* Game::eventName() const {
    switch (mode) {
    case Mode::Circuit: return "FOUNDRY CIRCUIT";
    case Mode::Rally: return "SWITCHBACK RUN";
    case Mode::Junction: return "CRASH JUNCTION";
    default: return "FREE DRIVE";
    }
}
float Game::best() const {
    if (mode == Mode::Junction) return float(junctionBest);
    return racing() ? records[mode == Mode::Rally].time : 0;
}
Gate Game::startPose() const {
    if (!racing()) return {0,0,0};
    auto g = gates().front();
    g.x -= std::sin(g.yaw)*14;
    g.z -= std::cos(g.yaw)*14;
    return g;
}
const char* Game::bodyName() const { return carSpec(car.modelIndex).name; }
const char* Game::setupName() const {
    switch (car.setup) {
    case RallySetup::Tarmac: return "TARMAC";
    case RallySetup::Gravel: return "GRAVEL";
    case RallySetup::Raid: return "RAID";
    }
    return "";
}
const char* Game::paintName() const {
    constexpr std::array colors{"VERMILION","GLACIER","CITRON","ALPINE"};
    return colors.at(paint);
}
iron::Vec3 Game::paintColor() const {
    constexpr std::array<iron::Vec3,4> colors{{{.94f,.235f,.108f},{.16f,.67f,.82f},{.86f,.83f,.18f},{.31f,.68f,.44f}}};
    return colors.at(paint);
}
void Game::positionCar(Gate pose) {
    const int index=car.modelIndex;
    const auto setup=car.setup;
    const auto tune=car.tune;
    car = {};
    car.setup=setup;
    car.tune=tune; car.modelIndex=index;
    pendingUp=pendingDown=false;
    car.x = pose.x; car.z = pose.z; car.yaw = pose.yaw;
    car.y = groundHeight(car.x,car.z);
}
GhostSample Game::captureGhost() const {
    return {elapsed,car.x,car.y,car.z,car.yaw,car.pitch,car.roll,body,car.setup,car.damage,car.tune,bodyKit};
}
void Game::start(Mode next) {
    mode = next;
    career.beginRun();
    catalog=car.modelIndex;
    inspectedPart=-1;
    mayhem = {};
    populate(mayhem);
    elapsed = worldTime = crashFlash = airborneTime = airDistance = landingNotice = jumpDistance = 0;
    checkpoint = resultScore = 0;
    finished=false;
    nitro={};
    recording.clear();
    positionCar(startPose());
    if (racing()) recording.push_back(captureGhost());
}

void Game::recover() {
    if (racing() && !finished) elapsed += 3;
    auto pose = startPose();
    if (racing() && checkpoint > 0) pose = gates().at(checkpoint-1);
    const auto damage=car.damage;
    positionCar(pose);
    if (!damage.totalled) car.damage=damage;
    mayhem.resetVehicleEffects();
    nitro.interrupt();
    airborneTime=airDistance=jumpDistance=landingNotice=0;
}

void Game::step(Controls input, float dt) {
    const float x = car.x, z = car.z;
    input.shiftUp|=pendingUp; input.shiftDown|=pendingDown;
    pendingUp=pendingDown=false;
    if (car.damage.totalled) input={};
    const Score previous=mayhem.score;
    input.boost=nitro.engage(input.boost && input.throttle>.05f && car.gear>0 && !input.handbrake,dt);
    mayhem.playerMass=vehicleMass(car.setup,car.modelIndex);
    environment.update(dt);
    drive(car,input,driveHeight,driveSurface,dt,environment.road);
    // The elevated back and side of a launch deck stop a car approaching from below.
    // Once the car climbs the deck, its wheels may leave any edge.
    for (const auto& r:ramps()) {
        if (std::abs(x-r.x)>r.halfWidth+3 || z<r.z-2 || z>r.z+r.length+3) continue;
        const float h=std::clamp((z-r.z)/r.length,0.f,1.f)*r.rise;
        if (car.y-groundHeight(x,z)+.48f>=h) continue;
        const float side=r.halfWidth;
        if (z>r.z+r.length)
            mayhem.wall(car,x,z,r.x-side,r.z+r.length-.08f,r.x+side,r.z+r.length);
        else if (std::abs(x-r.x)>side) {
            const float edge=r.x+std::copysign(side,x-r.x);
            mayhem.wall(car,x,z,edge-.04f,r.z,edge+.04f,r.z+r.length);
        }
    }
    for (const auto& b : colliders())
        mayhem.wall(car,x,z,b.minX,b.minZ,b.maxX,b.maxZ);
    constexpr float lim = worldLimit, outer = lim+10;
    if (std::abs(car.x) > lim-2 || std::abs(car.z) > lim-2) {
        mayhem.wall(car,x,z,-outer,-outer,-lim,outer);
        mayhem.wall(car,x,z,lim,-outer,outer,outer);
        mayhem.wall(car,x,z,-outer,-outer,outer,-lim);
        mayhem.wall(car,x,z,-outer,lim,outer,outer);
    }
    mayhem.step(car,x,z,dt,groundHeight,colliders());
    if (car.damage.totalled) {
        nitro.interrupt();
        nitro.charge=0;
        car.rpm=0;
        car.gear=0;
    } else {
        const int chainBefore=nitro.chain;
        nitro.update(car,mayhem,x,z,dt,mayhem.score.takedowns-previous.takedowns,
                     mayhem.score.wallCrashes-previous.wallCrashes,mayhem.score.burnoutPoints-previous.burnoutPoints);
        if (nitro.chain>chainBefore) mayhem.score.burnoutPoints+=100*std::min(nitro.chain,8);
    }
    crashFlash = mayhem.score.crashes > previous.crashes ? 1.f : std::max(0.f,crashFlash - dt*2.7f);
    landingNotice=std::max(0.f,landingNotice-dt);
    if (car.airborne) {
        airborneTime+=dt;
        airDistance+=std::hypot(car.x-x,car.z-z);
    } else {
        if (airborneTime>.18f && airDistance>1.5f) {
            jumpDistance=airDistance;
            landingNotice=2.2f;
        }
        airborneTime=airDistance=0;
    }
    careerNoticeTime=std::max(0.f,careerNoticeTime-dt);
    updateCareer(false);
    worldTime += dt;
    if (finished || mode == Mode::Roam) return;
    elapsed += dt;
    if (racing()) {
        if (recording.empty() || elapsed-recording.back().time >= .095f)
            recording.push_back(captureGhost());
        if (car.damage.totalled || !crossedGate(*target(), mode == Mode::Rally ? 5.5f : 7.5f, x,z,car.x,car.z)) return;
        ++checkpoint;
        if (checkpoint < int(gates().size())) return;
        if (recording.back().time != elapsed)
            recording.push_back(captureGhost());
        auto& record = records[mode == Mode::Rally];
        if (!record.time || elapsed < record.time) record = {elapsed,std::move(recording)};
    } else {
        if (elapsed < junctionDuration) return;
        elapsed = junctionDuration;
        resultScore = mayhem.score.total();
        junctionBest = std::max(junctionBest,resultScore);
    }
    finished = true;
    updateCareer(true);
}

bool Game::ghostAt(float time, GhostSample& out) const {
    if (!racing() || finished) return false;
    const auto& path = records[mode == Mode::Rally].path;
    if (path.size() < 2 || time > path.back().time) return false;
    const auto b = std::lower_bound(path.begin(),path.end(),time,
        [](const GhostSample& a,float t){return a.time < t;});
    if (b == path.begin() || b->time == time) { out = *b; return true; }
    const auto& a = *(b-1);
    const float t = (time-a.time)/(b->time-a.time);
    out = {time,std::lerp(a.x,b->x,t),std::lerp(a.y,b->y,t),std::lerp(a.z,b->z,t),
           a.yaw+t*std::remainder(b->yaw-a.yaw,2*iron::pi),
           std::lerp(a.pitch,b->pitch,t),std::lerp(a.roll,b->roll,t),a.body,a.setup,a.damage,a.tune,a.bodyKit};
    return true;
}
}
