#include <bit>
#include "game.hpp"
#include "region.hpp"
#include "traffic.hpp"
#include "vehicle_contact.hpp"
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

struct PatrolLine { RoadPoint center,along,from,to; float halfLength{},roadWidth{}; };

// The regional mesh already supplies paved OSM centreline segments. Shared
// endpoints connect its ways, while grade-separated crossings stay separate.
class TrafficRoads {
    struct Node { RoadPoint point; std::vector<int> links; };
    std::vector<Node> nodes;
    std::map<std::pair<int,int>,int> indices;
    static auto key(RoadPoint p) {return std::pair{int(std::lround(10*p.x)),int(std::lround(10*p.z))};}
    static float gap(RoadPoint a,RoadPoint b) {return std::hypot(a.x-b.x,a.z-b.z);}
    int addNode(RoadPoint p) {
        auto [it,inserted]=indices.try_emplace(key(p),int(nodes.size()));
        if(inserted) nodes.push_back({p,{}});
        return it->second;
    }
    int continuation(int from,int through) const {
        const auto a=nodes[from].point,b=nodes[through].point;
        int best=from;
        float dotBest=-2.f;
        for(int next:nodes[through].links) {
            if(next==from) continue;
            const auto c=nodes[next].point;
            const float dot=((b.x-a.x)*(c.x-b.x)+(b.z-a.z)*(c.z-b.z))/(gap(a,b)*gap(b,c));
            if(dot>dotBest) {dotBest=dot;best=next;}
        }
        return best;
    }
    void follow(Mayhem& m,int from,int to,RoadPoint origin,float lane,float speed,int variant) const {
        const auto start=nodes[from].point,next=nodes[to].point;
        const float length=gap(start,next);
        // Leave space for the first junction even when an event spawns a car
        // almost on top of it. Subsequent links follow their whole geometry.
        const float initial=std::min(gap(start,origin)/length,.90f);
        origin={std::lerp(start.x,next.x,initial),std::lerp(start.z,next.z,initial)};
        std::vector<RoadPoint> road{origin};
        std::map<std::pair<int,int>,size_t> visited;
        for(;;) {
            const auto [it,fresh]=visited.try_emplace({from,to},road.size());
            if(!fresh) {
                road.push_back(road[it->second]);
                m.addTraffic(road,it->second,lane,speed,variant);
                return;
            }
            const auto a=road.back(),b=nodes[to].point;
            road.push_back({(a.x+b.x)*.5f,(a.z+b.z)*.5f});
            road.push_back(b);
            const int onward=continuation(from,to);
            from=to;
            to=onward;
        }
    }
public:
    explicit TrafficRoads(Surface surface,bool cityOnly=false) {
        for(const auto& road:regionRoads()) if((!cityOnly || road.hasSidewalk) && road.surface==surface && (surface!=Surface::Gravel || road.halfWidth>=2.6f)) {
            for(size_t i=1;i<road.points.size();++i) {
                const auto a=road.points[i-1],b=road.points[i];
                if(gap(a,b)<.15f) continue;
                const int from=addNode(a),to=addNode(b);
                if(from==to) continue;
                if(std::find(nodes[from].links.begin(),nodes[from].links.end(),to)==nodes[from].links.end()) {
                    nodes[from].links.push_back(to);
                    nodes[to].links.push_back(from);
                }
            }
        }
    }

    void seed(Mayhem& m,const PatrolLine& line,RoadPoint origin,float lane,float speed,int variant,bool reverse=false) const {
        int from=indices.at(key(line.from)),to=indices.at(key(line.to));
        follow(m,reverse?to:from,reverse?from:to,origin,lane,speed,variant);
    }
    void oncoming(Mayhem& m,RoadPoint point,RoadPoint heading,float lane,float speed) const {
        int bestFrom=-1,bestTo=-1;
        RoadPoint origin{};
        float best=18.f;
        for(int from=0;from<int(nodes.size());++from) for(int to:nodes[from].links) {
            const auto a=nodes[from].point,b=nodes[to].point;
            const float dx=b.x-a.x,dz=b.z-a.z;
            if(dx*heading.x+dz*heading.z<=0.f) continue;
            const float t=std::clamp(((point.x-a.x)*dx+(point.z-a.z)*dz)/(dx*dx+dz*dz),0.f,.90f);
            const RoadPoint hit{a.x+t*dx,a.z+t*dz};
            const float distance=gap(point,hit);
            if(distance<best) {best=distance;bestFrom=from;bestTo=to;origin=hit;}
        }
        if(bestFrom>=0) follow(m,bestFrom,bestTo,origin,lane,speed,0);
    }
};
const TrafficRoads& trafficRoads(Surface surface=Surface::Asphalt,bool cityOnly=false) {
    if(cityOnly){static const TrafficRoads city(Surface::Asphalt,true);return city;}
    if(surface==Surface::Gravel){static const TrafficRoads gravel(Surface::Gravel);return gravel;}
    static const TrafficRoads asphalt(Surface::Asphalt);return asphalt;
}

void populateVillages(Mayhem& seeded) {
    struct Sidewalk { RoadPoint start,end; float priority; };
    for (const auto& town:regionSettlements()) {
        std::vector<Sidewalk> routes;
        for (const Road& road:regionRoads()) {
            if (road.surface!=Surface::Asphalt) continue;
            for (size_t i=1;i<road.points.size();++i) {
                const auto a=road.points[i-1],b=road.points[i];
                float dx=b.x-a.x,dz=b.z-a.z;
                const float length=std::hypot(dx,dz);
                if (length<8.f) continue;
                dx/=length; dz/=length;
                // Serve each block on long and short OSM ways alike.
                const int blocks=std::max(1,int(length/42.f));
                for (int j=0;j<blocks;++j) {
                    const float along=length*(j+.5f)/blocks;
                    const float x=a.x+dx*along,z=a.z+dz*along;
                    const float radius=std::hypot(x-town.center.x,z-town.center.z);
                    if (radius>340.f) continue;
                    const float reach=std::min(9.f,length/(2.f*blocks)-1.f);
                    for (int side:{-1,1}) {
                        const float edge=side*(road.halfWidth+1.15f);
                        RoadPoint start{x+edge*dz-dx*reach,z-edge*dx-dz*reach};
                        RoadPoint end{x+edge*dz+dx*reach,z-edge*dx+dz*reach};
                        if (side>0) std::swap(start,end);
                        routes.push_back({start,end,radius+side*.1f});
                    }
                }
            }
        }
        std::stable_sort(routes.begin(),routes.end(),[](const Sidewalk& a,const Sidewalk& b){return a.priority<b.priority;});
        std::vector<RoadPoint> occupied;
        for (const auto& route:routes) {
            const auto a=route.start,b=route.end;
            const RoadPoint center{(a.x+b.x)*.5f,(a.z+b.z)*.5f};
            if (std::any_of(occupied.begin(),occupied.end(),[&](RoadPoint p){return std::hypot(p.x-center.x,p.z-center.z)<10.f;}))
                continue;
            if (!clearVerge(a,b) || !regionPedestrianVerge(center.x,center.z) ||
                !regionPedestrianVerge(a.x,a.z) || !regionPedestrianVerge(b.x,b.z) ||
                regionWater(a.x,a.z).depth>0 || regionWater(center.x,center.z).depth>0 || regionWater(b.x,b.z).depth>0) continue;
            if (std::abs(groundHeight(a.x,a.z)-groundHeight(b.x,b.z))>.34f*std::hypot(b.x-a.x,b.z-a.z)) continue;
            const size_t n=occupied.size();
            seeded.add(ActorKind::Pedestrian,a.x,a.z,b.x,b.z,.88f+.10f*(n%7));
            occupied.push_back(center);
            if (occupied.size()==24) break;
        }
    }
}

// Reserve sidewalk patrols block by block across Cardiff, including streets
// away from the civic centre. Long edges can serve more than one block.
void populateCityWalkers(Mayhem& seeded) {
    constexpr float blockSize=98.f;
    auto block=[](RoadPoint p){return std::pair{int(std::floor(p.x/blockSize)),int(std::floor(p.z/blockSize))};};
    std::map<std::pair<int,int>,std::vector<RoadPoint>> occupied;
    for(const auto& actor:seeded.actors)if(actor.kind==ActorKind::Pedestrian) {
        const RoadPoint center{(actor.startX+actor.endX)*.5f,(actor.startZ+actor.endZ)*.5f};
        occupied[block(center)].push_back(center);
    }
    for(const auto& road:regionRoads()) {
        if(!road.hasSidewalk)continue;
        for(size_t i=1;i<road.points.size();++i) {
            const auto a=road.points[i-1],b=road.points[i];
            const float length=std::hypot(b.x-a.x,b.z-a.z);
            if(length<11.f)continue;
            const float dx=(b.x-a.x)/length,dz=(b.z-a.z)/length;
            const int sections=std::max(1,int(std::ceil(length/44.f)));
            for(int j=0;j<sections;++j) {
                const float along=length*(j+.5f)/sections;
                const float reach=std::min(16.f,length/(2*sections)-2.5f);
                for(int side:{-1,1}) {
                    const float offset=side*(road.halfWidth+1.15f);
                    const RoadPoint center{a.x+along*dx+offset*dz,a.z+along*dz-offset*dx};
                    auto& nearby=occupied[block(center)];
                    if(nearby.size()>=2 || std::any_of(nearby.begin(),nearby.end(),[&](RoadPoint p){
                        return std::hypot(center.x-p.x,center.z-p.z)<15.f;
                    }))continue;
                    RoadPoint start{center.x-reach*dx,center.z-reach*dz},end{center.x+reach*dx,center.z+reach*dz};
                    if(!clearVerge(start,end))continue;
                    // Sample the entire walk. Sidewalks end where side streets
                    // intersect and where rounded junctions take their place.
                    const int steps=int(std::ceil(2*reach/1.5f));
                    bool paved=true;
                    for(int k=0;k<=steps && paved;++k) {
                        const float t=float(k)/steps;
                        paved=regionSidewalk(std::lerp(start.x,end.x,t),std::lerp(start.z,end.z,t));
                    }
                    if(!paved)continue;
                    if(side>0)std::swap(start,end);
                    seeded.add(ActorKind::Pedestrian,start.x,start.z,end.x,end.z,.92f+.09f*((i+j+nearby.size())%6));
                    nearby.push_back(center);
                }
            }
        }
    }
}

// Seed sparse rural traffic on long straights, then let it continue through the
// connected road network. Actor slots stay stable as traffic wakes near the driver.
const std::vector<Actor>& regionalPopulation() {
    static const std::vector<Actor> population=[] {
        std::map<std::tuple<Surface,bool,int,int>,PatrolLine> lines;
        for (const Road& road:regionRoads()) {
            const bool gravel=road.surface==Surface::Gravel;
            if (road.halfWidth<(gravel?2.6f:2.1f)) continue;
            const float spacing=road.hasSidewalk?135.f:gravel?1400.f:512.f;
            for (size_t i=1;i<road.points.size();++i) {
                auto p=road.points[i-1],q=road.points[i];
                float dx=q.x-p.x,dz=q.z-p.z,len=std::hypot(dx,dz);
                RoadPoint center{(p.x+q.x)*.5f,(p.z+q.z)*.5f};
                if (len<(road.hasSidewalk?14.f:26.f) || (std::abs(center.x)<worldLimit+30 && std::abs(center.z)<worldLimit+30)) continue;
                auto& line=lines[{road.surface,road.hasSidewalk,int(std::floor(center.x/spacing)),int(std::floor(center.z/spacing))}];
                float usable=std::min(85.f,(len-9.f)*.5f);
                if (usable>line.halfLength) line={center,{dx/len,dz/len},p,q,usable,road.halfWidth};
            }
        }
        Mayhem seeded;
        for (const auto& entry:lines) {
            const auto& line=entry.second;
            auto at=[&](float forward,float right) {
                return RoadPoint{line.center.x+line.along.x*forward+line.along.z*right,
                                 line.center.z+line.along.z*forward-line.along.x*right};
            };
            const auto [surface,city,cx,cz]=entry.first;
            const auto hash=std::uint32_t(cx)*2654435761u ^ std::uint32_t(cz)*2246822519u;
            const bool town=city || std::any_of(regionSettlements().begin(),regionSettlements().end(),[&](const auto& t){
                return std::hypot(t.center.x-line.center.x,t.center.z-line.center.z)<540.f;
            });
            constexpr std::array forest{9,10,12,22,23,2};
            constexpr std::array village{2,3,4,5,6,7,8,15,16,17,18,19,20,21};
            const bool gravel=surface==Surface::Gravel;
            const float lane=std::min(line.roadWidth*.48f,line.roadWidth-1.10f);
            auto addPatrol=[&](bool reverse,int variant) {
                const float along=reverse?line.halfLength:-line.halfLength;
                const RoadPoint p=at(along,reverse?lane:-lane);
                for(const auto& site:raceSites())if(std::hypot(site.start.x-p.x,site.start.z-p.z)<15)return;
                for(const auto& garage:regionGarages())if(std::hypot(garage.spawn.x-p.x,garage.spawn.z-p.z)<12)return;
                if(!clearVerge(p,p))return;
                const float cruise=gravel?5.3f:city?6.8f:town?7.f:9.f;
                const float speed=cruise+std::min(4.f,line.halfLength*.062f)-(trafficLook(variant).body==8?1.2f:0.f);
                trafficRoads(surface,city).seed(seeded,line,at(along,0),lane,speed,variant,reverse);
                seeded.actors.back().cityTraffic=city;
            };
            const int variant=gravel?forest[hash%forest.size()]:town?village[hash%village.size()]:int(hash%trafficVariants);
            addPatrol(false,variant);
            if(!gravel && town && line.roadWidth>=3.3f && line.halfLength>=(city?12.f:25.f) && (hash&1u))
                addPatrol(true,village[(hash/19+3)%village.size()]);
            if(gravel || !town || city)continue;
            RoadPoint p,q;
            p=at(-7.f,line.roadWidth+.85f); q=at(7.f,line.roadWidth+.85f);
            // Skip verges inside mapped buildings, including footprints shared
            // by two neighbouring cells.
            if (clearVerge(p,q)) seeded.add(ActorKind::Pedestrian,p.x,p.z,q.x,q.z,1.25f);
        }
        populateVillages(seeded);
        populateCityWalkers(seeded);
        return seeded.actors;
    }();
    return population;
}

void seedDistrict(Mayhem& m) {
    using enum ActorKind;
    auto traffic=[&](std::initializer_list<RoadPoint> road,float speed,int variant) {
        m.addTraffic({road.begin(),road.size()},0,0,speed,variant);
    };
    traffic({{3.2f,27},{3.2f,107},{82,107},{82,-78},{3.2f,-78},{3.2f,27}},5,2);
    traffic({{-2.7f,95},{-2.7f,-72},{-77,-72},{-77,113},{-2.7f,113},{-2.7f,95}},10,0);
    traffic({{22,35},{-83,35},{-83,-78},{88,-78},{88,35},{22,35}},8,4);
    traffic({{-65,41},{88,41},{88,113},{-83,113},{-83,41},{-65,41}},8,5);
    traffic({{82,-64},{82,110},{-2.7f,110},{-2.7f,-72},{82,-72},{82,-64}},7,3);
    traffic({{-77,80},{-77,-78},{-3,-78},{-3,107},{-77,107},{-77,80}},9,8);
    traffic({{57,-78},{-77,-78},{-77,35},{87,35},{87,-78},{57,-78}},9,12);
    traffic({{-57,107},{88,107},{88,41},{-83,41},{-83,107},{-57,107}},11,6);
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
const std::vector<Actor>& districtPopulation() {
    static const std::vector<Actor> initial=[] {
        Mayhem seed;
        seedDistrict(seed);
        return std::move(seed.actors);
    }();
    return initial;
}

bool publicRoadUser(const Actor& actor) {
    return actor.kind==ActorKind::Traffic || actor.kind==ActorKind::Pedestrian;
}

void populateScoreTrial(Mayhem& m,Gate grid) {
    auto point=[&](float forward,float across) {
        const float s=std::sin(grid.yaw),c=std::cos(grid.yaw);
        return RoadPoint{grid.x+s*forward+c*across,grid.z+c*forward-s*across};
    };
    trafficRoads().oncoming(m,point(39,0),{-std::sin(grid.yaw),-std::cos(grid.yaw)},1.25f,3.8f);
    for(auto offset:{RoadPoint{23.f,1.35f},{32.f,1.9f},{38.f,1.35f}}) {
        const auto crate=point(offset.x,offset.z);
        m.add(ActorKind::Breakable,crate.x,crate.z,crate.x,crate.z,0);
    }
}

}

const std::vector<RaceSite>& raceSites() {
    static const std::vector<RaceSite> sites=[] {
        std::vector<RaceSite> result;
        auto legacy=[&](Mode mode,const char* name,Gate grid) {
            grid.x-=std::sin(grid.yaw)*14.f;
            grid.z-=std::cos(grid.yaw)*14.f;
            result.push_back({mode,0,-1,name,grid});
        };
        legacy(Mode::Circuit,"FOUNDRY CIRCUIT",asphaltGates().back());

        std::array<int,size_t(Mode::Count)> count{};
        count[size_t(Mode::Circuit)]=1;
        const auto& routes=regionRoutes();
        auto regional=[&](size_t i) {
            const auto& r=routes[i];
            Mode mode=Mode::Circuit;
            switch (r.kind) {
            case RegionEvent::Circuit: break;
            case RegionEvent::Urban: mode=Mode::Urban; break;
            case RegionEvent::Drift: mode=Mode::Drift; break;
            case RegionEvent::Rally: mode=Mode::Rally; break;
            case RegionEvent::Drag: mode=Mode::Drag; break;
            case RegionEvent::TimeAttack: mode=Mode::TimeAttack; break;
            case RegionEvent::Stunt: mode=Mode::Stunt; break;
            }
            result.push_back({mode,count[size_t(mode)]++,int(i),r.name,r.start});
        };
        const size_t starterIndex=starterRallyRoute();
        regional(starterIndex);
        constexpr size_t originalRegionalCount=8;
        for (size_t i=0;i<originalRegionalCount;++i) regional(i);
        // The northeast approach to the paved Foundry connector has room for
        // the burnout launch and oncoming traffic before the junction itself.
        result.push_back({Mode::Junction,0,-1,"CRASH JUNCTION",{379.38f,161.824f,std::atan2(-48.5f,-24.8f)}});
        int scoreTrial=1;
        const auto& scoreSites=regionScoreSites();
        auto score=[&](size_t i) {
            const auto& site=scoreSites[i];
            result.push_back({Mode::Junction,scoreTrial++,-1,site.name,site.start});
        };
        constexpr size_t originalScoreCount=4;
        for (size_t i=0;i<originalScoreCount;++i) score(i);
        // Preserve the original 24 site IDs when appending city events.
        constexpr size_t preCityRoutes=16;
        for (size_t i=originalRegionalCount;i<preCityRoutes;++i) if(i!=starterIndex) regional(i);
        for (size_t i=originalScoreCount;i<scoreSites.size();++i) score(i);
        for (size_t i=preCityRoutes;i<routes.size();++i) regional(i);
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

Game::Game():discoveries(raceSites().size()),records(raceSites().size()) {
    const auto& sites=raceSites();
    for (size_t i=0;i<sites.size();++i) {
        const auto& site=sites[i];
        discoveries[i]=site.routeIndex==0 && (site.mode==Mode::Circuit || site.mode==Mode::Rally || site.mode==Mode::Junction);
    }
    start(Mode::Roam);
}

bool Game::eventDiscovered(int index) const {
    return index>=0 && size_t(index)<discoveries.size() && discoveries[index];
}

void Game::discoverEvent(int index) {
    if (index<0 || eventDiscovered(index)) return;
    discoveries[index]=true;
    saveGarage();
}

void Game::discoverNearbyEvents() {
    const auto& sites=raceSites();
    for (size_t i=0;i<sites.size();++i) {
        if (!discoveries[i] && distanceSquared(car,sites[i].start)<=55.f*55.f) {
            discoverEvent(int(i));
            careerNotice="DISCOVERED   "+sites[i].name;
            careerNoticeTime=4.f;
        }
    }
}

int cardiffCourseForSite(int site) {
    if(site<0 || size_t(site)>=raceSites().size())return -1;
    const auto& s=raceSites()[site];
    return isTakedownRace(s.mode)?2*s.routeIndex+int(s.mode==Mode::Drift):-1;
}
int cardiffSiteForCourse(int course) {
    if(course<0 || course>=int(cardiffRaceGates.size()))return -1;
    for(size_t i=0;i<raceSites().size();++i) if(cardiffCourseForSite(int(i))==course)return int(i);
    return -1;
}
bool Game::sharedRacePanel() const {
    return sharedRace.phase==OnlineRacePhase::Lobby || sharedRace.phase==OnlineRacePhase::Countdown ||
           sharedRace.phase==OnlineRacePhase::Results || awaitingFinish;
}
void Game::placeOnGrid(size_t slot) {
    const auto& path=regionRoutes()[raceSites()[raceSite].regionIndex].path;
    float back=2.f+5.3f*float(slot/2);
    for(size_t i=path.size()-1;i>0;--i) {
        const auto a=path[i-1],b=path[i];
        const float dx=b.x-a.x,dz=b.z-a.z,len=std::hypot(dx,dz);
        if(len<=.001f)continue;
        if(back>len){back-=len;continue;}
        const float lateral=(slot%2?1.f:-1.f)*1.25f;
        positionCar({b.x+(lateral*dz-back*dx)/len,b.z-(lateral*dx+back*dz)/len,std::atan2(dx,dz)});
        return;
    }
}
void Game::syncCardiff(const OnlineRaceState& next) {
    const bool joined=sharedRace.phase!=OnlineRacePhase::None;
    if(next.phase==OnlineRacePhase::None) {
        if(joined){
            if(isTakedownRace(mode))resumeRoam();
            if(preRaceWeather){environment=*preRaceWeather;preRaceWeather.reset();}
            sharedRace={};awaitingFinish=false;
        }
        sharedRace.notice=next.notice;
        raceRequest=RaceRequest::None;
        return;
    }
    const auto me=std::find_if(next.drivers.begin(),next.drivers.end(),[&](const auto& d){return d.id==next.self;});
    if(me==next.drivers.end())return;
    const auto slot=size_t(me-next.drivers.begin());
    const unsigned newWrecks=next.wreckMask&~sharedRace.wreckMask;
    if(!joined || sharedRace.serial!=next.serial || sharedRace.course!=next.course) {
        const auto site=cardiffSiteForCourse(next.course);
        if(site<0)return;
        const auto& race=raceSites()[site];
        if(!preRaceWeather)preRaceWeather=environment;
        environment=Environment{};environment.setHour(12.f);environment.setWeather(Weather::Clear,true);
        start(race.mode,race.routeIndex);
        awaitingFinish=false;claimedRivals=driftRivals=wreckedBy=0;onlineTakedowns=0;contactEnableTime=2.f;
        placeOnGrid(slot);
    } else if(sharedRace.phase==OnlineRacePhase::Lobby &&
              (slot>=sharedRace.drivers.size() || sharedRace.drivers[slot].id!=next.self))
        placeOnGrid(slot);
    sharedRace=next;
    if(me->score>resultScore) {
        const int award=me->score-resultScore;
        mayhem.latest="TAKEDOWN +"+std::to_string(award);
        mayhem.noticeTime=2.f;
    }
    resultScore=me->score;
    onlineTakedowns=std::popcount(me->claimedMask)+me->playerTakedowns;
    if(!finished && next.phase==OnlineRacePhase::Running && !awaitingFinish)
        elapsed=next.elapsedMs*.001f+racePenalty;
    mayhem.raceClock=next.elapsedMs*.001f;
    if(newWrecks) {
        unsigned rival=0;
        for(auto& actor:mayhem.actors)if(actor.raceRival){
            if(newWrecks&(1u<<rival))actor.active=false;
            ++rival;
        }
    }
    if(me->finished && !finished){
        elapsed=me->finishMs*.001f;recordCourseFinish();
        awaitingFinish=false;finished=true;completeReplay();updateCareer(true);
    }
}
int Game::routeIndex() const { return raceSite>=0?raceSites()[raceSite].routeIndex:-1; }
const std::vector<Gate>& Game::gates() const {
    if (raceSite>=0 && raceSites()[raceSite].regionIndex>=0)
        return regionRoutes()[raceSites()[raceSite].regionIndex].gates;
    return mode==Mode::Rally?gravelGates():asphaltGates();
}
const Gate* Game::target() const { return racing() && !finished && !awaitingFinish && checkpoint<int(gates().size()) && !replayPlaying() ? &gates().at(checkpoint) : nullptr; }
const char* Game::eventName() const {
    return raceSite>=0?raceSites()[raceSite].name.c_str():"FREE DRIVE";
}
float Game::best() const {
    if (isScoreEvent(mode)) return float(records[raceSite].score);
    return racing()?records[raceSite].time:0;
}
Gate Game::startPose() const {
    if (raceSite>=0) return raceSites()[raceSite].start;
    if (mode==Mode::Roam && servicedGarage>=0) return regionGarages()[servicedGarage].spawn;
    return {0,0,0};
}

int Game::nearbyGarage() const {
    return std::hypot(car.vx,car.vz)<=2.5f && !car.airborne?closestGarage(car,10.f*10.f):-1;
}
int Game::nearbyRaceSite() const {
    if (mode!=Mode::Roam || std::hypot(car.vx,car.vz)>2.5f || car.airborne || car.damage.totalled) return -1;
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
    if (mode!=Mode::Roam) return SiteAction::None;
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
        case SiteAction::Race: return raceSites()[index].name;
        default: return {};
    }
}
SiteAction Game::interact() {
    if (finished || leaving) { resumeRoam(); return SiteAction::Continue; }
    if (offered>=0) {
        const auto& site=raceSites()[offered];
        const float clock=worldTime;
        start(site.mode,site.routeIndex);
        worldTime=clock;
        mapSelection=-1;
        return SiteAction::Race;
    }
    int index;
    const auto action=nearbySite(index);
    if (action==SiteAction::Garage) {
        servicedGarage=index;
        positionCar(regionGarages()[index].spawn);
        mayhem.resetVehicleEffects();
        nitro={};
        airborneTime=airDistance=jumpDistance=landingNotice=0;
        openPanel(GaragePage::Workshop);
        catalog=car.modelIndex;
        inspectedPart=-1;
    } else if (action==SiteAction::Race) {
        discoverEvent(index);
        offered=index;
        return SiteAction::Preview;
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
    if (mode!=Mode::Roam) { requestLeave(); return; }
    const int count=int(raceSites().size());
    const int current=mapSelection>=0 && mapSelection<count ? mapSelection : -1;
    for (int step=1;step<=count;++step) {
        const int id=(current+step)%count;
        if (eventDiscovered(id)) { mapSelection=id; return; }
    }
}

void Game::pinEvent(Mode discipline) {
    if (mode!=Mode::Roam) return;
    const auto& sites=raceSites();
    const int count=int(sites.size());
    if (mapSelection>=0 && mapSelection<count && sites[mapSelection].mode==discipline) {
        for (int step=1;step<=count;++step) {
            const int i=(mapSelection+step)%count;
            if (eventDiscovered(i) && sites[i].mode==discipline) { mapSelection=i; return; }
        }
    }
    float nearest=std::numeric_limits<float>::max();
    for (int i=0;i<count;++i) {
        const float d=distanceSquared(car,sites[i].start);
        if (eventDiscovered(i) && sites[i].mode==discipline && d<nearest) { nearest=d; mapSelection=i; }
    }
}

void Game::resumeRoam() {
    mayhem.raceClock=-1.f;
    if (finished) replay.completed=std::move(replay.capture);
    replay.capture={};
    replay.clock=replay.nextSample=replay.shotLeft=0;
    replay.cut=true;
    const bool reopenRoads=racing();
    if (!allowsNitro(mode)) nitro={};
    if (isTakedownRace(mode)) std::erase_if(mayhem.actors,[](const Actor& a){return a.raceRival;});
    clearRaceCourse();
    if (reopenRoads) {
        for (const auto& actor:districtPopulation()) {
            if (publicRoadUser(actor) && std::hypot(actor.x-car.x,actor.z-car.z)>35.f)
                mayhem.actors.push_back(actor);
        }
    }
    mayhem.awardMayhemPoints=true;
    finished=leaving=false;
    offered=raceSite=-1;
    mode=Mode::Roam;
    elapsed=0;
    checkpoint=resultScore=0;
    recording.clear();
    mayhem.score={};
    career.beginRun();
}

bool Game::handleEventPanel(bool confirm,bool dismiss) {
    if (!eventPanelOpen()) return false;
    if(sharedRace.phase!=OnlineRacePhase::None) {
        if(leaving){
            if(confirm)raceRequest=RaceRequest::Leave;
            else if(dismiss)leaving=false;
        } else if(dismiss || (confirm && (finished || sharedRace.phase==OnlineRacePhase::Results)))
            raceRequest=RaceRequest::Leave;
        else if(confirm && sharedRace.phase==OnlineRacePhase::Lobby && sharedRace.self==sharedRace.host &&
                sharedRace.drivers.size()>=2)raceRequest=RaceRequest::Start;
        return true;
    }
    if (confirm || (dismiss && finished)) interact();
    else if (dismiss) { offered=-1; leaving=false; }
    return true;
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
    return paintColor(paint);
}
iron::Vec3 Game::paintColor(unsigned index) {
    constexpr std::array<iron::Vec3,4> colors{{{.94f,.235f,.108f},{.16f,.67f,.82f},{.86f,.83f,.18f},{.31f,.68f,.44f}}};
    return colors.at(index);
}
iron::Vec3 Game::previewPaint() const {
    return browsingLocked()?iron::Vec3{.94f,.235f,.108f}:paintColor();
}
void Game::positionCar(Gate pose) {
    replay.cut=true;
    submerged=false;waterImmersion=waterRecoveryTime=splashCooldown=0;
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
void Game::start(Mode next) {
    start(next,preferredRoute.at(size_t(next)));
}
void Game::start(Mode next,int selected) {
    stopReplay();
    if (finished) replay.completed=std::move(replay.capture);
    inPanel=backToWorkshop=panelFromMenu=false;
    int id=-1;
    if (next!=Mode::Roam) {
        const auto& sites=raceSites();
        const auto found=std::find_if(sites.begin(),sites.end(),[&](const RaceSite& s) {
            return s.mode==next && s.routeIndex==selected;
        });
        if (found==sites.end()) throw std::out_of_range("Unknown route for that event");
        id=int(found-sites.begin());
        preferredRoute.at(size_t(next))=selected;
    }
    clearRaceCourse();
    offered=-1;
    leaving=false;
    raceSite=id;
    discoverEvent(id);
    mode = next;
    ++runSequence;
    career.beginRun();
    catalog=car.modelIndex;
    inspectedPart=-1;
    mayhem = {};
    mayhem.simulationRadius=224.f;
    const auto& population=districtPopulation();
    if (racing()) {
        for (const auto& actor:population)
            if (!publicRoadUser(actor)) mayhem.actors.push_back(actor);
    } else {
        mayhem.actors=population;
    }
    if (mode==Mode::Junction) populateScoreTrial(mayhem,startPose());
    elapsed = worldTime = crashFlash = airborneTime = airDistance = landingNotice = jumpDistance = 0;
    stuntLaunch=jumpQualified=false;
    checkpoint = resultScore = 0;
    finished=false;
    nitro={};
    if (!allowsNitro(mode)) nitro.charge=0.f;
    driftWindow=0;
    recording.clear();
    replay.capture={};
    replay.clock=replay.nextSample=replay.shotLeft=0;
    replay.cut=true;
    positionCar(startPose());
    prepareRaceCourse();
    if (racing()) recording.push_back(captureGhost());
}

void Game::recover() {
    if(sharedRace.phase==OnlineRacePhase::Running)contactEnableTime=mayhem.raceClock+2.f;
    replay.shotLeft=0;
    replay.cut=true;
    addRacePenalty(3,"RECOVERY");
    auto pose = startPose();
    if (racing() && checkpoint > 0) pose = gates().at(checkpoint-1);
    if (mode==Mode::Roam) {
        const int garage=closestGarage(car,std::numeric_limits<float>::max());
        if (garage>=0) pose=regionGarages()[garage].spawn;
    }
    const auto damage=car.damage;
    positionCar(pose);
    refreshRaceCourse();
    if (!damage.totalled) car.damage=damage;
    mayhem.resetVehicleEffects();
    nitro.interrupt();
    airborneTime=airDistance=jumpDistance=landingNotice=0;
    stuntLaunch=jumpQualified=false;
}

std::optional<CircuitGuidance> Game::circuitGuidance() const {
    if(mode!=Mode::Circuit || eventPanelOpen() || panelOpen() || crashShotActive()) return {};
    const auto* gate=target();
    return gate?circuitGuide.sample(checkpoint,car,*gate):std::nullopt;
}

void Game::clearRaceCourse() {
    circuitGuide={};
    if(courseCell) std::erase_if(mayhem.actors,[](const Actor& actor){return actor.courseIndex>=0;});
    courseProps.clear();
    courseChunks.clear();
    courseCell.reset();
    racePenalty=0;
    penaltyNotice.clear();
    penaltyNoticeTime=0;
}

void Game::prepareRaceCourse() {
    mayhem.awardMayhemPoints=!racing();
    if(!racing() || raceSite<0) return;
    const auto& site=raceSites()[raceSite];
    std::vector<RoadPoint> localPath;
    std::span<const RoadPoint> line;
    if(site.regionIndex>=0) {
        line=regionRoutes()[site.regionIndex].path;
    } else {
        const auto finish=gates().back();
        if(mode==Mode::Circuit) {
            localPath={{site.start.x,site.start.z},{-80,-75},{0,-75},{0,110},{-80,110},{finish.x,finish.z}};
        } else if(mode==Mode::Rally) {
            localPath=roads().back().points;
            localPath.front()={site.start.x,site.start.z};
            localPath.back()={finish.x,finish.z};
        } else {
            localPath.push_back({site.start.x,site.start.z});
            for(const auto& gate:gates()) localPath.push_back({gate.x,gate.z});
        }
        line=localPath;
    }

    if(mode==Mode::Circuit) circuitGuide.prepare(line,gates());

    if (isTakedownRace(mode)) {
        // Stagger the pack along the racing line so every target starts clear of the grid.
        constexpr std::array variants{2,5,8,11,14,18};
        for (size_t i=0;i<variants.size();++i) {
            mayhem.addTraffic(line,0,(i%2)*1.6f,12.f+i*.75f,variants[i],12.f+i*10.f,true);
        }
    }

    const bool cityCourse=isTakedownRace(mode);
    auto offCourse=[&](float x,float z) {
        return cityCourse?regionPedestrianVerge(x,z):driveSurface(x,z)==Surface::Grass;
    };
    auto place=[&](Actor actor) {
        const float c=std::abs(std::cos(actor.yaw)),s=std::abs(std::sin(actor.yaw));
        const float rx=actor.halfWidth*c+actor.halfLength*s+.18f,rz=actor.halfWidth*s+actor.halfLength*c+.18f;
        const WorldBox footprint{actor.x-rx,actor.z-rz,actor.x+rx,actor.z+rz};
        const auto bounds=regionBounds();
        if(footprint.minX<bounds.minX || footprint.maxX>bounds.maxX || footprint.minZ<bounds.minZ ||
           footprint.maxZ>bounds.maxZ || regionWater(actor.x,actor.z).depth>.14f) return;
        auto blocked=[&](const WorldBox& wall) {
            return footprint.maxX>=wall.minX && footprint.minX<=wall.maxX &&
                   footprint.maxZ>=wall.minZ && footprint.minZ<=wall.maxZ;
        };
        if(std::any_of(colliders().begin(),colliders().end(),blocked)) return;
        for(int z=regionCell(footprint.minZ);z<=regionCell(footprint.maxZ);++z)
            for(int x=regionCell(footprint.minX);x<=regionCell(footprint.maxX);++x) {
                const auto& walls=regionColliders(x,z);
                if(std::any_of(walls.begin(),walls.end(),blocked)) return;
            }
        if(actor.courseProp==CourseProp::Barrier || actor.kind==ActorKind::Pedestrian) {
            // At a bend or junction the local verge can lead back onto the road.
            // Keep the fixed obstacle and standing area outside the carriageway.
            const float margin=actor.courseProp==CourseProp::Barrier?1.05f:.35f;
            for(float x:{footprint.minX-margin,actor.x,footprint.maxX+margin})
                for(float z:{footprint.minZ-margin,actor.z,footprint.maxZ+margin})
                    if(!offCourse(x,z)) return;
        }
        const float center=groundHeight(actor.x,actor.z);
        for(float x:{footprint.minX,footprint.maxX}) for(float z:{footprint.minZ,footprint.maxZ})
            if(std::abs(groundHeight(x,z)-center)>.65f) return;
        actor.startX=actor.endX=actor.previousX=actor.x;
        actor.startZ=actor.endZ=actor.previousZ=actor.z;
        actor.courseIndex=int(courseProps.size());
        courseChunks[{regionCell(actor.x),regionCell(actor.z)}].push_back(courseProps.size());
        courseProps.push_back(actor);
    };
    auto station=[&](RoadPoint p,float dx,float dz,int number) {
        if(driveSurface(p.x,p.z)==Surface::Grass) return;
        const float yaw=std::atan2(dx,dz);
        for(float side:{-1.f,1.f}) {
            auto point=[&](float across,float along=0.f) {
                return RoadPoint{p.x+dz*across*side+dx*along,p.z-dx*across*side+dz*along};
            };
            float edge=1.5f;
            for(;edge<=7.5f;edge+=.5f) {
                const auto at=point(edge);
                if(offCourse(at.x,at.z)) break;
            }
            // An open junction needs its whole crossing clear.
            if(edge>7.5f) continue;
            const bool audience=number%6==0 && side==(number%12==0?-1.f:1.f);
            const bool taped=audience || number%3==1;
            const auto marker=point(edge+(taped?.12f:-.23f));
            Actor prop;
            prop.kind=ActorKind::Breakable;
            prop.courseProp=taped?CourseProp::Tape:CourseProp::Cone;
            prop.x=marker.x; prop.z=marker.z; prop.yaw=yaw;
            prop.mass=taped?5.f:2.f;
            prop.halfWidth=taped?.17f:.22f;
            prop.halfLength=taped?1.55f:.22f;
            prop.height=taped?.80f:.54f;
            place(prop);
            if(!audience) continue;
            if(mode==Mode::Circuit || mode==Mode::Drag || mode==Mode::TimeAttack) {
                const auto barrier=point(edge+2.25f,4.6f);
                prop={};
                prop.kind=ActorKind::Obstacle; prop.courseProp=CourseProp::Barrier;
                prop.x=barrier.x; prop.z=barrier.z; prop.yaw=yaw;
                prop.halfWidth=.30f; prop.halfLength=1.80f; prop.height=.92f;
                place(prop);
            }
            for(float along:{-1.6f,.2f,2.1f}) {
                const auto watcher=point(edge+(cityCourse?1.25f:2.6f),along);
                Actor spectator;
                spectator.kind=ActorKind::Pedestrian;
                spectator.outfit=pedestrianOutfit(watcher.x,watcher.z);
                spectator.stridePhase=(spectator.outfit%8+.5f)/8.f;
                spectator.perceptionTime=.015f*(spectator.outfit%8);
                spectator.pedestrian=along<0?PedestrianStyle::Marshal:PedestrianStyle::Spectator;
                spectator.x=watcher.x; spectator.z=watcher.z;
                spectator.yaw=yaw-side*iron::pi*.5f;
                spectator.mass=1.f; spectator.halfWidth=spectator.halfLength=.32f;
                spectator.height=along<0?1.78f:1.70f;
                place(spectator);
            }
        }
    };
    float next=9.f,travelled=0.f;
    int number=0;
    for(size_t i=1;i<line.size();++i) {
        const auto a=line[i-1],b=line[i];
        const float dx=b.x-a.x,dz=b.z-a.z,length=std::hypot(dx,dz);
        if(length<=.01f) continue;
        for(;next<=travelled+length;next+=18.f) {
            const auto t=(next-travelled)/length;
            station({a.x+dx*t,a.z+dz*t},dx/length,dz/length,number++);
        }
        travelled+=length;
    }
    refreshRaceCourse();
}

void Game::refreshRaceCourse() {
    if(courseChunks.empty()) return;
    const std::pair cell{regionCell(car.x),regionCell(car.z)};
    if(courseCell==cell) return;
    for(const Actor& actor:mayhem.actors)
        if(actor.courseIndex>=0) courseProps[size_t(actor.courseIndex)]=actor;
    std::erase_if(mayhem.actors,[](const Actor& actor){return actor.courseIndex>=0;});
    courseCell=cell;
    for(int z=cell.second-1;z<=cell.second+1;++z) for(int x=cell.first-1;x<=cell.first+1;++x) {
        const auto chunk=courseChunks.find({x,z});
        if(chunk==courseChunks.end()) continue;
        for(const auto index:chunk->second) {
            if(!courseProps[index].active) continue;
            mayhem.actors.push_back(courseProps[index]);
        }
    }
}

void Game::addRacePenalty(int seconds,const char* reason) {
    if(!racing() || finished || seconds<=0) return;
    racePenalty+=seconds;
    elapsed+=seconds;
    penaltyNotice=std::string(reason)+" +"+std::to_string(seconds)+"S";
    penaltyNoticeTime=2.2f;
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
    elevatedWalls.clear();
    for(size_t i=0;i<localWalls.size();++i)
        if(std::isfinite(localWalls[i].topY)) elevatedWalls.push_back(i);
}

void Game::driveWithWalls(const Controls& input,float dt) {
    refreshWalls();
    nearbyRoofs.clear();
    const float span=std::min(dt,.25f);
    const float x=car.x,z=car.z,endX=x+car.vx*span,endZ=z+car.vz*span;
    for(const size_t index:elevatedWalls) {
        const auto& b=localWalls[index];
        if(b.maxX>=std::min(x,endX)-4 && b.minX<=std::max(x,endX)+4 &&
           b.maxZ>=std::min(z,endZ)-4 && b.minZ<=std::max(z,endZ)+4) nearbyRoofs.push_back(b);
    }
    const bool nearRamp=std::any_of(ramps().begin(),ramps().end(),[&](const Ramp& r) {
        return r.x+r.halfWidth>=std::min(x,endX)-4 && r.x-r.halfWidth<=std::max(x,endX)+4 &&
               r.z+r.length>=std::min(z,endZ)-4 && r.z<=std::max(z,endZ)+4;
    });
    if(nearbyRoofs.empty() && !nearRamp) {
        drive(car,input,driveHeight,driveSurface,dt,environment.road,groundHeight);
        return;
    }
    // A bumper may enter an eave's vertical range after clearing its outer
    // edge but before a wheel reaches the roof. Resolve sides on the same
    // clock as the suspension, including for a low-frame-rate caller.
    const int steps=std::max(1,int(std::ceil(span*120.f)));
    TerrainImpact hardest{};
    float landing=0;
    for(int i=0;i<steps;++i) {
        const float ox=car.x,oy=car.y,oz=car.z;
        drive(car,input,driveHeight,driveSurface,span/steps,environment.road,groundHeight,nearbyRoofs);
        // The elevated back and side of a launch deck stop a car approaching from below.
        // Once the car climbs the deck, its wheels may leave any edge.
        if(nearRamp) for (const auto& r:ramps()) {
            if (std::abs(ox-r.x)>r.halfWidth+3 || oz<r.z-2 || oz>r.z+r.length+3) continue;
            const float h=std::clamp((oz-r.z)/r.length,0.f,1.f)*r.rise;
            if (car.y-groundHeight(ox,oz)+.48f>=h) continue;
            const float side=r.halfWidth;
            if (oz>r.z+r.length)
                mayhem.wall(car,ox,oz,r.x-side,r.z+r.length-.08f,r.x+side,r.z+r.length);
            else if (std::abs(ox-r.x)>side) {
                const float edge=r.x+std::copysign(side,ox-r.x);
                mayhem.wall(car,ox,oz,edge-.04f,r.z,edge+.04f,r.z+r.length);
            }
        }
        for(const auto& b:nearbyRoofs)
            if(b.maxX>=std::min(ox,car.x)-3 && b.minX<=std::max(ox,car.x)+3 &&
               b.maxZ>=std::min(oz,car.z)-3 && b.minZ<=std::max(oz,car.z)+3)
                mayhem.wall(car,ox,oy,oz,b);
        landing=std::max(landing,car.landingSpeed);
        if(car.terrainImpact.speed>hardest.speed) hardest=car.terrainImpact;
    }
    car.landingSpeed=landing;car.terrainImpact=hardest;
}

void Game::updateWater(float oldX,float oldY,float oldZ,float fallSpeed,float dt) {
    const float prior=waterImmersion;
    splashCooldown=std::max(0.f,splashCooldown-dt);
    waterImmersion=0;
    RegionWater touched;
    float deepest=0;
    const int steps=std::max(1,int(std::ceil(std::hypot(car.x-oldX,car.z-oldZ)/.75f)));
    for (int i=1;i<=steps;++i) {
        const float t=float(i)/steps;
        const auto water=regionWater(std::lerp(oldX,car.x,t),std::lerp(oldZ,car.z,t));
        const float immersion=std::clamp(water.surfaceY-std::lerp(oldY,car.y,t),0.f,water.depth);
        if (immersion>deepest) { touched=water;deepest=immersion; }
        if (i==steps) waterImmersion=immersion;
    }
    if (deepest>.05f) {
        if (prior<=.05f && splashCooldown<=0 && !submerged) {
            mayhem.waterSplash(car,touched.depth,std::max(fallSpeed,std::hypot(car.vx,car.vz)));
            splashCooldown=.8f;
        }
        // Water resists motion relative to the current. An unpowered car
        // settles onto the physical stream bed and remains visible until towed.
        const float drag=1.f-std::exp(-dt*std::min(5.f,deepest*4.f));
        car.vx=std::lerp(car.vx,touched.flowX,drag);
        car.vz=std::lerp(car.vz,touched.flowZ,drag);
        if (car.verticalSpeed<-.65f) car.verticalSpeed=std::lerp(car.verticalSpeed,-.65f,drag);
        if (deepest>=.82f && !submerged) {
            mayhem.flood(car);
            submerged=true;
            waterRecoveryTime=3.5f;
        }
    }
    if (submerged) waterRecoveryTime=std::max(0.f,waterRecoveryTime-dt);
}

void Game::contactRaceDrivers(float previousX,float previousZ,float dt) {
    if(mayhem.raceClock<contactEnableTime || car.damage.totalled || car.damage.integrity<=0.f)return;
    for(const auto& remote:onlineCars){
        const auto& p=remote.pose;
        if(!remote.motionKnown || remote.ageSeconds>.4f || std::abs(p.x-car.x)>8 ||
           std::abs(p.z-car.z)>8 || std::abs(p.y-car.y)>1.65f)continue;
        const auto row=std::find_if(sharedRace.drivers.begin(),sharedRace.drivers.end(),[&](const auto& d){return d.id==remote.id;});
        if(row==sharedRace.drivers.end() || row->dnf || row->finished)continue;
        Car peer;
        peer.x=p.x;peer.z=p.z;peer.yaw=p.yaw;peer.modelIndex=p.body;peer.setup=RallySetup(p.setup);
        peer.vx=remote.vx;peer.vz=remote.vz;
        if(mayhem.raceContact(car,previousX,previousZ,peer,dt)){wreckedBy=remote.id;break;}
    }
}
void Game::step(Controls input, float dt) {
    if (replayPlaying()) { updateReplay(dt); return; }
    if(panelOpen())return;
    if (mode==Mode::Roam) discoverNearbyEvents();
    if (eventPanelOpen() || !std::isfinite(dt) || dt<=0.f) return;
    if (submerged && waterRecoveryTime<=0.f) recover();
    const float x=car.x,y=car.y,z=car.z,fallSpeed=-car.verticalSpeed;
    input.shiftUp|=pendingUp; input.shiftDown|=pendingDown;
    pendingUp=pendingDown=false;
    const bool alreadyWrecked=car.damage.totalled;
    if (car.damage.totalled) input={};
    const Score previous=mayhem.score;
    const int boundaryPenalty=mayhem.boundaryPenalty;
    penaltyNoticeTime=std::max(0.f,penaltyNoticeTime-dt);
    input.boost=allowsNitro(mode) && nitro.engage(input.boost && input.throttle>.05f && car.gear>0 && !input.handbrake && input.handbrakePressure<.05f,dt);
    mayhem.playerMass=vehicleMass(car.setup,car.modelIndex);
    environment.update(dt);
    driveWithWalls(input,dt);
    const float minX=std::min(x,car.x)-3.f,maxX=std::max(x,car.x)+3.f;
    const float minZ=std::min(z,car.z)-3.f,maxZ=std::max(z,car.z)+3.f;
    for (const auto& b:localWalls)
        if (!std::isfinite(b.topY) && b.maxX>=minX && b.minX<=maxX && b.maxZ>=minZ && b.minZ<=maxZ)
            mayhem.wall(car,x,y,z,b);
    const auto& bounds=regionBounds();
    constexpr float pad=100.f;
    if (minX<bounds.minX) mayhem.wall(car,x,z,bounds.minX-pad,bounds.minZ-pad,bounds.minX,bounds.maxZ+pad);
    if (maxX>bounds.maxX) mayhem.wall(car,x,z,bounds.maxX,bounds.minZ-pad,bounds.maxX+pad,bounds.maxZ+pad);
    if (minZ<bounds.minZ) mayhem.wall(car,x,z,bounds.minX-pad,bounds.minZ-pad,bounds.maxX+pad,bounds.minZ);
    if (maxZ>bounds.maxZ) mayhem.wall(car,x,z,bounds.minX-pad,bounds.maxZ,bounds.maxX+pad,bounds.maxZ+pad);
    updateWater(x,y,z,fallSpeed,dt);
    const auto hit=car.terrainImpact;
    const float landing=airborneTime>.18f?car.landingSpeed:0.f;
    if (!submerged) {
        const float damping=std::clamp(1.f-.55f*waterImmersion,.3f,1.f);
        mayhem.terrainCrash(car,std::max(landing,hit.speed)*damping,hit.normalX,hit.normalZ);
    }
    if (mode==Mode::Drift) {
        const float s=std::sin(car.yaw),c=std::cos(car.yaw);
        const float forward=car.vx*s+car.vz*c, sideways=std::abs(car.vx*c-car.vz*s);
        const bool sliding=!car.airborne && !car.damage.totalled && forward>7.f && sideways>forward*.27f;
        driftWindow=sliding?.75f:std::max(0.f,driftWindow-dt);
    }
    refreshRaceCourse();
    if(sharedRace.phase==OnlineRacePhase::Running) {
        mayhem.raceClock+=dt;
        contactRaceDrivers(x,z,dt);
    }
    mayhem.step(car,x,z,dt,groundHeight,localWalls);
    if (isTakedownRace(mode)) {
        const int hits=mayhem.score.takedowns-previous.takedowns;
        if(hits>0 && sharedRace.phase==OnlineRacePhase::Running){
            unsigned index=0;
            for(const auto& actor:mayhem.actors)if(actor.raceRival){
                const unsigned bit=1u<<index++;
                if(actor.active && actor.wrecked && !(claimedRivals&bit)){
                    claimedRivals|=bit;
                    if(mode==Mode::Drift && driftWindow>0)driftRivals|=bit;
                }
            }
        } else if (hits>0) {
            const bool sliding=mode==Mode::Drift && driftWindow>0;
            const int award=hits*(sliding?2000:1000);
            resultScore+=award;
            mayhem.latest=std::string(sliding?"DRIFT TAKEDOWN +":"TAKEDOWN +")+std::to_string(award);
            mayhem.noticeTime=2.f;
        }
    }
    if(racing()) {
        const int boundary=mayhem.boundaryPenalty-boundaryPenalty;
        const int people=mayhem.score.kills-previous.kills;
        addRacePenalty(boundary+5*people,people?"SPECTATOR HIT":"BOUNDARY HIT");
    }
    if (car.damage.totalled) {
        nitro.interrupt();
        nitro.charge=0;
        car.rpm=0;
        car.gear=0;
    } else if (allowsNitro(mode)) {
        const int chainBefore=nitro.chain;
        nitro.update(car,mayhem,x,z,dt,isTimedRace(mode)?0:mayhem.score.takedowns-previous.takedowns,
                     mayhem.score.wallCrashes-previous.wallCrashes+mayhem.score.terrainCrashes-previous.terrainCrashes,
                     mayhem.score.burnoutPoints-previous.burnoutPoints);
        if (!racing() && nitro.chain>chainBefore) mayhem.score.burnoutPoints+=100*std::min(nitro.chain,8);
    }
    crashFlash = mayhem.score.crashes > previous.crashes ? 1.f : std::max(0.f,crashFlash - dt*2.7f);
    landingNotice=std::max(0.f,landingNotice-dt);
    if (car.airborne) {
        if(mode==Mode::Stunt && airborneTime==0) {
            const auto& ramp=stuntRamp();
            const float lip=ramp.z+ramp.length;
            stuntLaunch=std::abs(x-ramp.x)<=ramp.halfWidth && z>=ramp.z && z<=lip+3.f && car.vz>0;
        }
        airborneTime+=dt;
        airDistance+=std::hypot(car.x-x,car.z-z);
    } else {
        if (airborneTime>.18f && airDistance>1.5f) {
            jumpDistance=airDistance;
            landingNotice=2.2f;
            if(stuntLaunch && !car.damage.totalled && !submerged && airDistance>=stuntJumpDistance)
                jumpQualified=true;
        }
        stuntLaunch=false;
        airborneTime=airDistance=0;
    }
    const double speed=std::hypot(car.vx,car.vz);
    if (speed>.1 && std::isfinite(speed)) {
        stats.distanceMetres+=std::hypot(car.x-x,car.z-z);
        stats.topSpeedKph=std::max(stats.topSpeedKph,speed*3.6);
        stats.drivingSeconds+=dt;
        unsavedDrivingSeconds+=dt;
        if (unsavedDrivingSeconds>=30.0) flushProfileStatistics();
    }
    careerNoticeTime=std::max(0.f,careerNoticeTime-dt);
    updateCareer(false);
    worldTime += dt;
    captureReplay(dt,!alreadyWrecked && car.damage.totalled);
    if (finished || mode == Mode::Roam) return;
    elapsed += dt;
    if (racing()) {
        if (recording.empty() || elapsed-recording.back().time >= .095f)
            recording.push_back(captureGhost());
        if (car.damage.totalled || !crossedGate(*target(), mode == Mode::Rally ? 5.5f : 7.5f, x,z,car.x,car.z)) return;
        if(checkpoint+1==int(gates().size()) && !canFinishCourse()) return;
        ++checkpoint;
        if (checkpoint < int(gates().size())) return;
        if (recording.back().time != elapsed)
            recording.push_back(captureGhost());
        if(sharedRace.phase==OnlineRacePhase::Running){awaitingFinish=true;return;}
        recordCourseFinish();
    } else {
        if (elapsed < junctionDuration) return;
        elapsed = junctionDuration;
        resultScore = mayhem.score.total();
        auto& bestScore=records[raceSite].score;
        bestScore=std::max(bestScore,resultScore);
    }
    finished = true;
    completeReplay();
    updateCareer(true);
}

void Game::recordCourseFinish() {
    auto& record=records[raceSite];
    if(!record.time || resultScore>record.score || (resultScore==record.score && elapsed<record.time))
        record={elapsed,std::move(recording),resultScore};
}
bool Game::ghostAt(float time, GhostSample& out) const {
    if (replayPlaying() || sharedRace.phase!=OnlineRacePhase::None) return false;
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
