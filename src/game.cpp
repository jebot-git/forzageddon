#include "game.hpp"
#include "region.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <limits>
#include <map>
#include <tuple>

namespace fz {
namespace {
int regionCell(float position) { return int(std::floor(position/regionChunkSize)); }
bool clearVerge(RoadPoint a,RoadPoint b) {
    const WorldBox area{std::min(a.x,b.x)-.4f,std::min(a.z,b.z)-.4f,
                        std::max(a.x,b.x)+.4f,std::max(a.z,b.z)+.4f};
    for (int z=regionCell(area.minZ);z<=regionCell(area.maxZ);++z) {
        for (int x=regionCell(area.minX);x<=regionCell(area.maxX);++x) {
            for (const auto& building:regionColliders(x,z))
                if (area.maxX>=building.minX && area.minX<=building.maxX &&
                    area.maxZ>=building.minZ && area.minZ<=building.maxZ) return false;
        }
    }
    return true;
}

struct PatrolLine { RoadPoint center,along; float halfLength{},roadWidth{}; };

// Keep sparse rural traffic on real straight sections. The uploaded road graph
// has thousands of segments, so select one suitable length per half-kilometre
// cell once. Preserve actor indices during a run and wake them near the driver.
const std::vector<Actor>& regionalPopulation() {
    static const std::vector<Actor> population=[] {
        std::map<std::pair<int,int>,PatrolLine> lines;
        for (const Road& road:regionRoads()) {
            if (road.surface!=Surface::Asphalt || road.halfWidth<2.1f) continue;
            for (size_t i=1;i<road.points.size();++i) {
                auto p=road.points[i-1],q=road.points[i];
                float dx=q.x-p.x,dz=q.z-p.z,len=std::hypot(dx,dz);
                RoadPoint center{(p.x+q.x)*.5f,(p.z+q.z)*.5f};
                if (len<26 || (std::abs(center.x)<worldLimit+30 && std::abs(center.z)<worldLimit+30)) continue;
                auto& line=lines[{int(std::floor(center.x/512.f)),int(std::floor(center.z/512.f))}];
                float usable=std::min(85.f,(len-9.f)*.5f);
                if (usable>line.halfLength) line={center,{dx/len,dz/len},usable,road.halfWidth};
            }
        }
        Mayhem seeded;
        for (const auto& entry:lines) {
            const auto& line=entry.second;
            auto at=[&](float forward,float right) {
                return RoadPoint{line.center.x+line.along.x*forward+line.along.z*right,
                                 line.center.z+line.along.z*forward-line.along.x*right};
            };
            const float lane=std::min(line.roadWidth*.48f,line.roadWidth-1.f);
            RoadPoint p=at(-line.halfLength,-lane),q=at(line.halfLength,-lane);
            bool blocksGrid=false;
            for (const auto& site:raceSites())
                if (std::hypot(site.start.x-p.x,site.start.z-p.z)<15) blocksGrid=true;
            for (const auto& garage:regionGarages())
                if (std::hypot(garage.spawn.x-p.x,garage.spawn.z-p.z)<12) blocksGrid=true;
            if (!blocksGrid) seeded.add(ActorKind::Traffic,p.x,p.z,q.x,q.z,7.f+std::min(5.f,line.halfLength*.09f));
            const auto& towns=regionSettlements();
            if (std::none_of(towns.begin(),towns.end(),[&](const auto& town) {
                return std::hypot(town.center.x-line.center.x,town.center.z-line.center.z)<540.f;
            })) continue;
            p=at(-7.f,line.roadWidth+.85f); q=at(7.f,line.roadWidth+.85f);
            // Skip verges inside mapped buildings, including footprints shared
            // by two neighbouring cells.
            if (clearVerge(p,q)) seeded.add(ActorKind::Pedestrian,p.x,p.z,q.x,q.z,1.25f);
        }
        return seeded.actors;
    }();
    return population;
}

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
    const auto& regional=regionalPopulation();
    m.actors.insert(m.actors.end(),regional.begin(),regional.end());

}
}

const std::vector<RaceSite>& raceSites() {
    static const std::vector<RaceSite> sites=[] {
        std::vector<RaceSite> result;
        auto legacy=[&](Mode mode,const char* name,const std::vector<Gate>& gates) {
            Gate grid=gates.front();
            grid.x-=std::sin(grid.yaw)*14.f;
            grid.z-=std::cos(grid.yaw)*14.f;
            result.push_back({mode,0,-1,name,grid});
        };
        legacy(Mode::Circuit,"FOUNDRY CIRCUIT",asphaltGates());
        legacy(Mode::Rally,"SWITCHBACK RUN",gravelGates());
        std::array<int,2> count{1,1};
        const auto& routes=regionRoutes();
        for (size_t i=0;i<routes.size();++i) {
            const auto& r=routes[i];
            result.push_back({r.circuit?Mode::Circuit:Mode::Rally,count[!r.circuit]++,int(i),r.name,r.start});
        }
        return result;
    }();
    return sites;
}

namespace {
float distanceSquared(const Car& car,Gate p) {
    const float dx=car.x-p.x,dz=car.z-p.z;
    return dx*dx+dz*dz;
}
int closestGarage(const Car& car,float maxDistanceSquared) {
    int selected=-1;
    const auto& garages=regionGarages();
    for (size_t i=0;i<garages.size();++i) {
        const float distance=distanceSquared(car,garages[i].spawn);
        if (distance<=maxDistanceSquared) { selected=int(i); maxDistanceSquared=distance; }
    }
    return selected;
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

Game::Game():records(raceSites().size()) { start(Mode::Roam); }

int Game::routeIndex() const { return raceSite>=0?raceSites()[raceSite].routeIndex:-1; }
const std::vector<Gate>& Game::gates() const {
    if (raceSite>=0 && raceSites()[raceSite].regionIndex>=0)
        return regionRoutes()[raceSites()[raceSite].regionIndex].gates;
    return mode==Mode::Rally?gravelGates():asphaltGates();
}
const Gate* Game::target() const { return racing() && !finished ? &gates().at(checkpoint) : nullptr; }
const char* Game::eventName() const {
    if (racing()) return raceSites()[raceSite].name.c_str();
    return mode==Mode::Junction?"CRASH JUNCTION":"FREE DRIVE";
}
float Game::best() const {
    if (mode==Mode::Junction) return float(junctionBest);
    return racing()?records[raceSite].time:0;
}
Gate Game::startPose() const {
    if (racing()) return raceSites()[raceSite].start;
    if (mode==Mode::Roam && servicedGarage>=0) return regionGarages()[servicedGarage].spawn;
    return {0,0,0};
}

int Game::nearbyGarage() const {
    return std::hypot(car.vx,car.vz)<=2.5f && !car.airborne?closestGarage(car,10.f*10.f):-1;
}
int Game::nearbyRaceSite() const {
    if (std::hypot(car.vx,car.vz)>2.5f || car.airborne || car.damage.totalled) return -1;
    int chosen=-1;
    float nearest=10.f*10.f;
    const auto& sites=raceSites();
    for (size_t i=0;i<sites.size();++i) {
        if (int(i)==raceSite && !finished) continue;
        float d=distanceSquared(car,sites[i].start);
        if (d<=nearest) { chosen=int(i); nearest=d; }
    }
    return chosen;
}
SiteAction Game::nearbySite(int& index) const {
    const int garage=nearbyGarage(),race=nearbyRaceSite();
    if (garage>=0 && (race<0 || distanceSquared(car,regionGarages()[garage].spawn)<=
                                distanceSquared(car,raceSites()[race].start))) {
        index=garage;
        return SiteAction::Garage;
    }
    index=race;
    return race<0?SiteAction::None:SiteAction::Race;
}
std::string Game::sitePrompt() const {
    int index;
    switch (nearbySite(index)) {
        case SiteAction::Garage: return std::string("SERVICE  ")+regionGarages()[index].name;
        case SiteAction::Race: return "START  "+raceSites()[index].name;
        default: return {};
    }
}
SiteAction Game::interact() {
    int index;
    const auto action=nearbySite(index);
    if (action==SiteAction::Garage) {
        servicedGarage=index;
        positionCar(regionGarages()[index].spawn);
        mayhem.resetVehicleEffects();
        nitro={};
        airborneTime=airDistance=jumpDistance=landingNotice=0;
        garagePage=GaragePage::Workshop;
        catalog=car.modelIndex;
        inspectedPart=-1;
    } else if (action==SiteAction::Race) {
        const auto& selected=raceSites()[index];
        start(selected.mode,selected.routeIndex);
    }
    return action;
}
bool Game::travelToGarage(int index) {
    if (index<0 || size_t(index)>=regionGarages().size()) return false;
    servicedGarage=index;
    start(Mode::Roam);
    return true;
}
void Game::nextEvent() {
    if (mode==Mode::Junction) { start(Mode::Roam); return; }
    const int next=raceSite+1;
    if (next>=int(raceSites().size())) { start(Mode::Junction); return; }
    const auto& s=raceSites()[next];
    start(s.mode,s.routeIndex);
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
    car.y = driveHeight(car.x,car.z);
}
GhostSample Game::captureGhost() const {
    return {elapsed,car.x,car.y,car.z,car.yaw,car.pitch,car.roll,body,car.setup,car.damage,car.tune,bodyKit};
}
void Game::start(Mode next) { start(next,preferredRoute[next==Mode::Rally]); }
void Game::start(Mode next,int selected) {
    int id=-1;
    if (next==Mode::Rally || next==Mode::Circuit) {
        const auto& sites=raceSites();
        const auto found=std::find_if(sites.begin(),sites.end(),[&](const RaceSite& s) {
            return s.mode==next && s.routeIndex==selected;
        });
        if (found==sites.end()) throw std::out_of_range("Unknown route for that event");
        id=int(found-sites.begin());
        preferredRoute[next==Mode::Rally]=selected;
    }
    raceSite=id;
    mode = next;
    career.beginRun();
    catalog=car.modelIndex;
    inspectedPart=-1;
    mayhem = {};
    mayhem.simulationRadius=224.f;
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
    if (mode==Mode::Roam) {
        const int garage=closestGarage(car,std::numeric_limits<float>::max());
        if (garage>=0) pose=regionGarages()[garage].spawn;
    }
    const auto damage=car.damage;
    positionCar(pose);
    if (!damage.totalled) car.damage=damage;
    mayhem.resetVehicleEffects();
    nitro.interrupt();
    airborneTime=airDistance=jumpDistance=landingNotice=0;
}

void Game::refreshWalls() {
    constexpr float cellSize=regionChunkSize;
    const int cx=regionCell(car.x),cz=regionCell(car.z);
    const std::pair cell{cx,cz};
    if (physicsCell==cell) return;
    physicsCell=cell;
    localWalls.clear();
    const float left=(cx-1)*cellSize,right=(cx+2)*cellSize;
    const float near=(cz-1)*cellSize,far=(cz+2)*cellSize;
    for (const WorldBox& b:colliders())
        if (b.maxX>=left && b.minX<=right && b.maxZ>=near && b.minZ<=far) localWalls.push_back(b);
    for (int z=cz-1;z<=cz+1;++z) for (int x=cx-1;x<=cx+1;++x) {
        const auto& walls=regionColliders(x,z);
        localWalls.insert(localWalls.end(),walls.begin(),walls.end());
    }
    // A solid spanning two streamed cells still delivers just one collision.
    auto key=[](const WorldBox& b){return std::tuple{b.minX,b.minZ,b.maxX,b.maxZ};};
    std::sort(localWalls.begin(),localWalls.end(),[&](const WorldBox& a,const WorldBox& b){return key(a)<key(b);});
    localWalls.erase(std::unique(localWalls.begin(),localWalls.end(),[&](const WorldBox& a,const WorldBox& b){
        return key(a)==key(b);
    }),localWalls.end());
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
    refreshWalls();
    const float minX=std::min(x,car.x)-3.f,maxX=std::max(x,car.x)+3.f;
    const float minZ=std::min(z,car.z)-3.f,maxZ=std::max(z,car.z)+3.f;
    for (const auto& b:localWalls)
        if (b.maxX>=minX && b.minX<=maxX && b.maxZ>=minZ && b.minZ<=maxZ)
            mayhem.wall(car,x,z,b.minX,b.minZ,b.maxX,b.maxZ);
    const auto& bounds=regionBounds();
    constexpr float pad=100.f;
    if (minX<bounds.minX) mayhem.wall(car,x,z,bounds.minX-pad,bounds.minZ-pad,bounds.minX,bounds.maxZ+pad);
    if (maxX>bounds.maxX) mayhem.wall(car,x,z,bounds.maxX,bounds.minZ-pad,bounds.maxX+pad,bounds.maxZ+pad);
    if (minZ<bounds.minZ) mayhem.wall(car,x,z,bounds.minX-pad,bounds.minZ-pad,bounds.maxX+pad,bounds.minZ);
    if (maxZ>bounds.maxZ) mayhem.wall(car,x,z,bounds.minX-pad,bounds.maxZ,bounds.maxX+pad,bounds.maxZ+pad);
    mayhem.step(car,x,z,dt,groundHeight,localWalls);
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
        auto& record = records[raceSite];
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
    const auto& path = records[raceSite].path;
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
