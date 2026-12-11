#include "game.hpp"
#include "region.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <set>

namespace {
using namespace fz;
constexpr float tick = 1.f / 120.f;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

bool near(float a, float b) { return std::abs(a-b) < .001f; }

void idle(Game& game, int ticks) {
    for (int i = 0; i < ticks; ++i) game.step({}, tick);
}

// Isolate gate geometry by setting the approach, then let the live game drive
// through the gate, resolve world contacts, and decide whether to count it.
void cross(Game& game, Gate gate, float direction = 1.f, float offset = 0.f) {
    float s = std::sin(gate.yaw), c = std::cos(gate.yaw);
    game.car = {};
    game.car.x = gate.x + offset*c - direction*.07f*s;
    game.car.z = gate.z - offset*s - direction*.07f*c;
    game.car.y = groundHeight(game.car.x,game.car.z);
    game.car.yaw = gate.yaw;
    game.car.vx = direction*18.f*s;
    game.car.vz = direction*18.f*c;
    game.step({}, tick);
}

void finish(Game& game) {
    int count = int(game.gates().size());
    while (game.checkpoint < count) {
        int before = game.checkpoint;
        require(game.target() == &game.gates().at(before), "Active gate matches the route order");
        cross(game, *game.target());
        require(game.checkpoint == before+1, "Forward crossing advances exactly one gate");
    }
    require(game.finished && !game.target(), "Final checkpoint finishes the stage");
}

void verifyTakedownRaces() {
    Game g;
    for (Mode mode:{Mode::Urban,Mode::Drift}) {
        g.start(mode);
        const auto rival=[](const Actor& a){return a.raceRival;};
        require(std::count_if(g.mayhem.actors.begin(),g.mayhem.actors.end(),rival)==6,
                "Six opponents follow the closed takedown course");
        auto target=std::find_if(g.mayhem.actors.begin(),g.mayhem.actors.end(),rival);
        const float initialDistance=target->patrolDistance;
        g.step({.throttle=1.f,.boost=true},tick);
        require(g.nitro.active && target->patrolDistance>initialDistance,"Rivals drive the route while boost is available");
        // Catch the rear bumper with a physically attainable closing speed.
        // On the drift grid the car is travelling forwards at an angle to its body.
        const float s=std::sin(target->yaw),c=std::cos(target->yaw);
        g.car.x=target->x-s*12; g.car.z=target->z-c*12;
        g.car.y=driveHeight(g.car.x,g.car.z);
        g.car.yaw=target->yaw+(mode==Mode::Drift?.53f:0.f);
        g.car.vx=s*36; g.car.vz=c*36;
        for (int i=0;i<120 && !g.resultScore;++i) g.step({.throttle=1.f},tick);
        const int expected=mode==Mode::Drift?2000:1000;
        require(g.resultScore==expected && g.mayhem.score.total()==0 && g.mayhem.score.takedowns==1,
                "Drifting doubles a takedown and unrelated mayhem points never enter the result");
        finish(g);
        require(g.best()==expected,"Score is recorded at the last checkpoint");
        require(g.handleEventPanel(true,false) && std::none_of(g.mayhem.actors.begin(),g.mayhem.actors.end(),rival),
                "Free drive removes the race pack");
        g.start(mode);
        finish(g);
        require(g.best()==expected,"Faster zero-score run preserves the higher scoring record");
    }
    require(g.career.urbanRaces==2 && g.career.driftRaces==2 && g.career.takedowns==2,
            "Driver career counts urban and drift finishes separately");
}

void verifyTrafficTotalLoss() {
    Game g;
    g.car.z=10.f;
    g.car.y=driveHeight(g.car.x,g.car.z);
    // Follow the centre of the oncoming lane through a point 18 metres ahead.
    // Traffic, car mass, damage, gear selection and velocities all arise in play.
    const auto incoming=std::find_if(g.mayhem.actors.begin(),g.mayhem.actors.end(),[](const Actor& a) {
        return a.kind==ActorKind::Traffic && std::abs(a.x)<5.f && a.vz< -5.f;
    });
    require(incoming!=g.mayhem.actors.end(),"Oncoming boulevard traffic is moving");
    bool headOn=false;
    for (int i=0;i<600 && !incoming->damage.totalled;++i) {
        const float vz=g.car.vz,trafficVz=incoming->vz;
        const float relative=std::hypot(g.car.vx-incoming->vx,vz-trafficVz);
        const float desiredYaw=std::atan2(incoming->x-g.car.x,18.f);
        const float steer=std::clamp(1.3f*std::remainder(desiredYaw-g.car.yaw,2*iron::pi),-.4f,.4f);
        g.step({.throttle=1.f,.steer=steer,.boost=true},tick);
        if (incoming->damage.totalled)
            headOn=vz>15.f && trafficVz< -5.f && relative<40.f &&
                std::hypot(incoming->x-g.car.x,incoming->z-g.car.z)<5.f;
    }
    require(headOn && g.mayhem.score.trafficTotalled==1 && g.mayhem.score.takedowns==1 &&
            g.mayhem.score.explosions==1 && !g.car.damage.totalled && g.career.points==g.mayhem.score.total(),
            "Boulevard driving totals oncoming traffic at an attainable speed and credits it once");
}

void verifyTotalledRecovery() {
    Game g; g.start(Mode::Circuit);
    cross(g,*g.target());
    const int checkpoint=g.checkpoint;
    const auto build=g.car.modelIndex;
    // Drive into the eastern world wall at normal highway speed.
    g.car.x=regionBounds().maxX-2.1f; g.car.z=15; g.car.y=driveHeight(g.car.x,g.car.z);
    g.car.yaw=iron::pi/2; g.car.vx=42; g.car.vz=0;
    g.step({.throttle=1.f,.boost=true},tick);
    require(g.car.damage.totalled && g.car.damage.integrity==0 && !g.nitro.active && !g.nitro.charge &&
            g.mayhem.score.explosions==1 && g.mayhem.explosions.front().player,
            "Fatal wall hit disables the player and ends boost in the impact tick");
    const auto gate=*g.target();
    const float s=std::sin(gate.yaw),c=std::cos(gate.yaw);
    g.car.x=gate.x-.07f*s; g.car.z=gate.z-.07f*c; g.car.y=groundHeight(g.car.x,g.car.z);
    g.car.yaw=gate.yaw; g.car.vx=18*s; g.car.vz=18*c;
    g.step({.throttle=1.f,.boost=true},tick);
    require(g.checkpoint==checkpoint && g.car.rpm==0 && !g.car.gear && !g.nitro.active,
            "A coasting totalled chassis cannot take a checkpoint or engage the engine");
    g.car.x=35; g.car.z=38; g.car.y=driveHeight(g.car.x,g.car.z);
    g.car.vx=g.car.vz=g.car.yawRate=0; g.car.wheels={}; g.car.initialized=false;
    for(int i=0;i<90;++i) g.step({.throttle=1.f,.boost=true,.shiftUp=true},tick);
    require(std::hypot(g.car.vx,g.car.vz)<.15f && !g.nitro.active && g.car.rpm==0,
            "Accelerator, boost and paddles cannot power a total loss");
    float time=g.elapsed;
    g.recover();
    const auto pose=g.gates().at(checkpoint-1);
    require(!g.car.damage.totalled && near(g.car.damage.integrity,1) && g.car.damage.front==0 &&
            near(g.car.x,pose.x) && near(g.car.z,pose.z) && near(g.elapsed,time+3) &&
            g.career.points==g.mayhem.score.total() && g.car.modelIndex==build,
            "Recovery replaces the totalled chassis at the earned checkpoint with the usual penalty");
    for(int i=0;i<90;++i) g.step({.throttle=1.f},tick);
    require(std::hypot(g.car.vx,g.car.vz)>2 && g.mayhem.score.explosions==1,"Recovered engine drives without another blast");
    g.start(Mode::Junction);
    require(!g.car.damage.totalled && g.mayhem.explosions.empty() && !g.mayhem.score.explosions &&
            near(g.nitro.charge,1),"Restart resets wreck state, explosion effects and per-run stats");
}

void verifyRegionalCollisions() {
    Game g;
    // Drive through the old perimeter on the connecting road.
    bool crossed=false;
    for (const auto& network:{&regionRoads(),&roads()}) {
        for (const Road& road:*network) {
            for (size_t j=1;j<road.points.size() && !crossed;++j) {
                RoadPoint a=road.points[j-1],b=road.points[j];
                auto inside=[](RoadPoint p){return std::max(std::abs(p.x),std::abs(p.z))<worldLimit;};
                if (inside(a)==inside(b)) continue;
                if (!inside(a)) std::swap(a,b);
                const float dx=b.x-a.x,dz=b.z-a.z,len=std::hypot(dx,dz);
                float t=1;
                if (dx) t=std::min(t,(std::copysign(worldLimit,dx)-a.x)/dx);
                if (dz) t=std::min(t,(std::copysign(worldLimit,dz)-a.z)/dz);
                const float x=a.x+t*dx,z=a.z+t*dz;
                g.car={}; g.car.x=x-2.f*dx/len; g.car.z=z-2.f*dz/len; g.car.y=driveHeight(g.car.x,g.car.z);
                g.car.yaw=std::atan2(dx,dz); g.car.vx=14*dx/len; g.car.vz=14*dz/len;
                for (int k=0;k<52;++k) g.step({.throttle=.6f},tick);
                crossed=std::max(std::abs(g.car.x),std::abs(g.car.z))>worldLimit+.5f && !g.mayhem.score.wallCrashes;
            }
        }
        if (crossed) break;
    }
    require(crossed,"The playable connector crosses the former Foundry boundary without a collision");

    bool hit=false;
    for (const auto& town:regionSettlements()) {
        const int cx=int(std::floor(town.center.x/regionChunkSize)),cz=int(std::floor(town.center.z/regionChunkSize));
        for (int dz=-1;dz<=1 && !hit;++dz) for (int dx=-1;dx<=1 && !hit;++dx)
            for (const auto& box:regionColliders(cx+dx,cz+dz)) {
                if (box.maxX-box.minX<3.f || box.maxZ-box.minZ<4.f) continue;
                g.car={}; g.car.x=box.minX-2.04f; g.car.z=(box.minZ+box.maxZ)*.5f;
                g.car.y=driveHeight(g.car.x,g.car.z); g.car.yaw=iron::pi/2; g.car.vx=18;
                const int before=g.mayhem.score.wallCrashes;
                g.step({},tick);
                hit=g.mayhem.score.wallCrashes>before && g.car.damage.front>0 && g.car.x<box.minX;
                if (hit) break;
            }
        if (hit) break;
    }
    require(hit,"A real regional building stops a car after its physics cell is loaded");

    Game traffic;
    auto patrol=std::find_if(traffic.mayhem.actors.begin(),traffic.mayhem.actors.end(),[](const Actor& a) {
        return a.kind==ActorKind::Traffic && std::max(std::abs(a.x),std::abs(a.z))>worldLimit+120.f;
    });
    require(patrol!=traffic.mayhem.actors.end(),"Mapped regional roads carry traffic");
    const auto distance=patrol->patrolDistance;
    idle(traffic,30);
    require(near(patrol->patrolDistance,distance),"Remote traffic is dormant outside the simulation cells");
    traffic.car.x=patrol->x+18; traffic.car.z=patrol->z+12; traffic.car.y=driveHeight(traffic.car.x,traffic.car.z);
    idle(traffic,20);
    require(patrol->patrolDistance>distance+.2f,"Approaching a region wakes its road traffic");
}

// Keep the stock car under pedal and steering control while it crosses real
// streamed cells. This exercises contacts, hills, traffic and gate timing
// together from the grid without setting the car's pose or velocity.
void verifyRegionalDrive() {
    const auto& sites=raceSites();
    const auto site=std::find_if(sites.begin(),sites.end(),[](const RaceSite& s) {
        return s.name=="Tal-y-llyn Pass";
    });
    require(site!=sites.end(),"Tal-y-llyn circuit is present");
    Game game;
    game.start(site->mode,site->routeIndex);
    const auto& path=regionRoutes().at(site->regionIndex).path;
    std::set<std::pair<int,int>> cells;
    size_t segment=1;
    for (int step=0;step<120*220 && game.checkpoint<4 && !game.car.damage.totalled;++step) {
        const auto& car=game.car;
        const auto a=path[segment-1],b=path[segment];
        float dx=b.x-a.x,dz=b.z-a.z,length=std::hypot(dx,dz);
        const float distance=((car.x-a.x)*dx+(car.z-a.z)*dz)/length;
        if (segment+1<path.size() && distance>length-2) {
            ++segment;
            continue;
        }
        const float ahead=std::clamp(distance+4.f,0.f,length);
        const float yaw=std::atan2(a.x+dx*ahead/length-car.x,a.z+dz*ahead/length-car.z);
        const float error=std::remainder(yaw-car.yaw,2*iron::pi);
        const float speed=std::hypot(car.vx,car.vz),desired=8.f/(1.f+1.4f*std::abs(error));
        Controls pedals;
        pedals.throttle=std::clamp(.24f+.65f*(desired-speed),0.f,1.f);
        pedals.brake=std::clamp(.4f*(speed-desired-.25f),0.f,1.f);
        pedals.steer=std::clamp(2.7f*error-.1f*car.yawRate,-1.f,1.f);
        game.step(pedals,tick);
        cells.emplace(int(std::floor(car.x/regionChunkSize)),int(std::floor(car.z/regionChunkSize)));
    }
    require(game.checkpoint==4 && cells.size()>=3,"Pedal and steering input reaches four regional gates across several streamed chunks");
}

void verifyRegionalGameplay() {
    Game g;
    const auto& sites=raceSites();
    const auto& routes=regionRoutes();
    require(sites.size()==2+routes.size()+regionScoreSites().size(),
            "Legacy and regional courses and score trials appear in the event catalogue");
    std::array<int,size_t(Mode::Count)> counts{};
    for (size_t i=0;i<sites.size();++i) {
        ++counts[size_t(sites[i].mode)];
        for (size_t j=0;j<i;++j)
            if(std::hypot(sites[i].start.x-sites[j].start.x,sites[i].start.z-sites[j].start.z)<100.f) {
                std::cerr<<sites[i].name<<" crowds "<<sites[j].name<<'\n';
                require(false,"Event grids must be at least 100 metres apart");
            }
    }
    require(counts==std::array{0,7,7,7,1,1,1,2,2},"Balanced circuits, rallies and score attacks plus three timed challenges");
    int circuitCount=0,rallyCount=0;
    for (size_t id=2;id<sites.size();++id) {
        const auto& site=sites[id];
        if (site.mode==Mode::Junction || site.mode==Mode::Stunt) continue;
        const auto& authored=routes.at(site.regionIndex);
        g.start(site.mode,site.routeIndex);
        if (isTimedRace(g.mode)) require(std::none_of(g.mayhem.actors.begin(),g.mayhem.actors.end(),
            [](const Actor& a){return a.kind==ActorKind::Traffic || (a.kind==ActorKind::Pedestrian && a.courseIndex<0);}),
            "Closed timed courses admit only course spectators and officials");
        require(g.activeRaceSite()==int(id) && g.routeIndex()==site.routeIndex && &g.gates()==&authored.gates &&
                near(g.car.x,site.start.x) && near(g.car.z,site.start.z) && near(g.car.y,driveHeight(g.car.x,g.car.z)),
                "Selected event starts on its physical grid and uses its own gate sequence");
        require(!g.best() && std::string(g.eventName())==site.name,"Each new course has independent timing");
        require(surfaceAt(g.car.x,g.car.z)!=Surface::Grass,"Regional grid lies on a drivable road");
        for (Gate gate:g.gates())
            require(surfaceAt(gate.x,gate.z)!=Surface::Grass,"Regional course gates lie on mapped roads");
        cross(g,g.gates().front(),-1);
        require(g.checkpoint==0,"A reversed regional start gate grants no credit");
        if(site.mode==Mode::Drag) {
            require(g.gates().size()==1,"A drag sprint uses one finish line");
            finish(g);
            require(g.best()>0 && !g.resultScore,"A drag sprint records a time");
            continue;
        }
        cross(g,*g.target());
        const auto reached=g.gates().front();
        const auto before=g.elapsed;
        g.recover();
        require(g.checkpoint==1 && near(g.elapsed,before+3.f) && near(g.car.x,reached.x) && near(g.car.z,reached.z),
                "Regional recovery places the car at its own last timed gate");
        finish(g);
        const float best=g.best();
        require(g.finished && (best>0 || isTakedownRace(site.mode)),"Complete regional event through the live checkpoint transitions");
        auto finishPose=g.car;
        auto points=g.career.points;
        g.step({},tick);
        require(g.eventPanelOpen() && g.handleEventPanel(true,false) && g.mode==Mode::Roam &&
                g.car.x==finishPose.x && g.car.z==finishPose.z && g.career.points==points,
                "The finish card banks the result once and returns the driver to the finish location");
        if(site.mode==Mode::Circuit) ++circuitCount;
        if(site.mode==Mode::Rally) ++rallyCount;
        g.start(site.mode);
        GhostSample ghost;
        require(g.activeRaceSite()==int(id) && near(g.best(),best) && g.ghostAt(0,ghost) &&
                near(ghost.x,site.start.x) && near(ghost.z,site.start.z),
                "Restart retains the selected route, record and matching ghost");
    }
    require(circuitCount>=2 && rallyCount>=2 && g.career.circuits==circuitCount && g.career.rallies==rallyCount,
            "Several circuit and rally finishes each grant one career completion");
    g.start(Mode::Circuit,0);
    require(!g.best(),"Regional circuit times stay out of the Foundry record book");
    g.start(Mode::Rally,0);
    require(!g.best(),"Regional rally times stay out of the starter rally record book");

    for (const auto& site:sites) {
        if (site.mode!=Mode::Junction) continue;
        g.start(site.mode,site.routeIndex);
        require(!g.best() && near(g.car.x,site.start.x) && near(g.car.z,site.start.z)
                && std::string(g.eventName())==site.name,"Each score trial has its own identity and blank record");
        for (int step=0;step<200;++step) g.step({.throttle=1.f,.handbrake=true},tick);
        require(g.mayhem.score.burnoutPoints>0,"A score grid supports a physical burnout");
        g.elapsed=Game::junctionDuration-tick*.5f;
        g.step({},tick);
        const auto best=g.best();
        require(g.finished && best>0 && near(best,float(g.resultScore)),"Each score trial banks a result");
        g.start(Mode::Junction);
        require(g.routeIndex()==site.routeIndex && near(g.best(),best) && !g.resultScore,
                "Score trial repeat retains its own record");
    }

    // Stop at each start and choose the on-site event with no menu or teleport.
    for (size_t i=0;i<sites.size();++i) {
        const auto& s=sites[i];
        g.start(Mode::Roam); g.car.x=s.start.x; g.car.z=s.start.z; g.car.y=driveHeight(g.car.x,g.car.z);
        g.car.vz=9;
        require(g.interact()==SiteAction::None,"Passing a physical site at road speed cannot activate it");
        g.car.vz=0;
        require(g.nearbyRaceSite()==int(i) && g.sitePrompt().find(s.name)!=std::string::npos &&
                g.interact()==SiteAction::Preview && g.offeredRace()==int(i) && g.mode==Mode::Roam,
                "A stopped driver can inspect a site before committing");
        require(g.handleEventPanel(false,true) && !g.eventPanelOpen() && g.mode==Mode::Roam,
                "Dismissing an event card stays in free drive");
        require(g.interact()==SiteAction::Preview && g.interact()==SiteAction::Race && g.activeRaceSite()==int(i),
                "A parked driver can start the named race from its physical marker");
        auto traffic=[](const Actor& a){return a.kind==ActorKind::Traffic && !a.raceRival;};
        if (g.racing()) {
            require(std::none_of(g.mayhem.actors.begin(),g.mayhem.actors.end(),traffic),"No civilian cars at a closed race grid");
            g.requestLeave(); g.handleEventPanel(true,false);
            require(std::any_of(g.mayhem.actors.begin(),g.mayhem.actors.end(),traffic),"Public traffic returns after a closed course");
            for (const auto& a:g.mayhem.actors)
                if(traffic(a)) require(std::hypot(a.x-g.car.x,a.z-g.car.z)>35.f,"Reopening road cannot spawn a car on the player");
        } else {
            require(std::any_of(g.mayhem.actors.begin(),g.mayhem.actors.end(),traffic),"Burnout events retain traffic");
        }
    }
    const auto& garages=regionGarages();
    require(garages.size()>=2,"Region contains multiple functional service points");
    for (size_t i=0;i<garages.size();++i) {
        const auto& garage=garages[i];
        g.start(Mode::Roam); g.car.x=garage.spawn.x; g.car.z=garage.spawn.z; g.car.y=driveHeight(g.car.x,g.car.z);
        g.car.damage.front=3; g.car.damage.totalled=true; g.car.damage.integrity=0; g.nitro.charge=.1f;
        g.garagePage=Game::GaragePage::Guide;
        require(g.nearbyGarage()==int(i) && g.sitePrompt().find(garage.name)!=std::string::npos &&
                g.interact()==SiteAction::Garage && !g.car.damage.totalled && g.car.damage.integrity==1 &&
                g.nitro.charge==1 && g.garagePage==Game::GaragePage::Workshop,
                "Parking at the named garage repairs, refills and opens its workshop");
        g.car.x+=12; g.car.z+=7;
        g.recover();
        require(near(g.car.x,garage.spawn.x) && near(g.car.z,garage.spawn.z),"Free-drive recovery uses the local workshop");
    }
    g.start(Mode::Rally,1);
    const auto points=g.career.points;
    require(!g.travelToGarage(-1) && !g.travelToGarage(int(garages.size())) && g.racing(),
            "Invalid map travel leaves the active race untouched");
    const auto& remote=garages.back().spawn;
    require(g.travelToGarage(int(garages.size())-1) && g.mode==Mode::Roam &&
            near(g.car.x,remote.x) && near(g.car.z,remote.z) && near(g.car.y,driveHeight(remote.x,remote.z)) &&
            !g.car.damage.totalled && !g.checkpoint && g.career.points==points &&
            g.nearbyGarage()==int(garages.size())-1,
            "Map travel starts free drive parked at the chosen service point and keeps the career");
    g.start(Mode::Roam);
    g.mapSelection=-1;
    for (size_t i=0;i<sites.size();++i) {
        if (!g.eventDiscovered(int(i))) continue;
        g.nextEvent();
        require(g.mapSelection==int(i) && g.mode==Mode::Roam && g.car.x==remote.x && g.car.z==remote.z,
                "Cycling destinations in free drive sets the pin without moving the car");
    }
    g.pinEvent(Mode::Rally);
    require(sites[g.mapSelection].mode==Mode::Rally,"The discipline shortcut pins a rally");
    g.start(Mode::Junction);
    g.car.x+=5;
    float parked=g.car.x;
    g.nextEvent();
    require(g.confirmingLeave() && g.handleEventPanel(false,true) && g.mode==Mode::Junction,"Cancel leaving an event");
    g.requestLeave();
    require(g.handleEventPanel(true,false) && g.mode==Mode::Roam && g.car.x==parked,"Leaving an event resumes on site");

}

void verifyStraightChallenges() {
    Game g;
    for (Mode mode:{Mode::Drag,Mode::Stunt}) {
        g.start(mode);
        require(g.gates().size()==1,"A straight challenge has one finish line");
        if(mode==Mode::Stunt) {
            cross(g,g.gates().back());
            require(!g.finished && !g.checkpoint && !g.best(),"Stunt finish requires a qualified jump");
            g.start(mode);
        }
        for(int i=0;i<120*15 && !g.finished && !g.car.damage.totalled;++i)
            g.step({.throttle=1.f,.boost=true},tick);
        require(g.finished && g.checkpoint==1 && g.best()>0 && !g.resultScore,
                "A stock car completes the straight challenge with steering centered and throttle applied");
        if(mode==Mode::Stunt)
            require(g.jumpDistance>=Game::stuntJumpDistance && !g.car.airborne,
                    "The stunt timer finishes after a qualifying landing");
    }
}

void verifyTimedCourseFurniture() {
    Game g;
    g.start(Mode::Circuit);
    std::set<int> visited;
    int struck=-1;
    for(const auto& actor:g.mayhem.actors) {
        if(actor.courseIndex<0) continue;
        visited.insert(actor.courseIndex);
        if(actor.courseProp==CourseProp::Cone && struck<0) struck=actor.courseIndex;
    }
    require(!visited.empty() && struck>=0 && !g.mayhem.awardMayhemPoints,
            "The active timed course has roadside furniture near the player");
    const auto actorFor=[&](int index) {
        return std::find_if(g.mayhem.actors.begin(),g.mayhem.actors.end(),
                            [&](const Actor& actor) { return actor.courseIndex==index; });
    };
    const auto position=[&](float x,float z) {
        g.car={};
        g.car.x=x; g.car.z=z; g.car.y=driveHeight(x,z);
    };
    const auto cone=*actorFor(struck);
    const auto initial=g.car;
    const float s=std::sin(cone.yaw),c=std::cos(cone.yaw);
    position(cone.x-3.f*s,cone.z-3.f*c);
    g.car.yaw=cone.yaw;
    g.car.vx=19.f*s; g.car.vz=19.f*c;
    for(int count=0;count<25 && !g.racePenalty;++count) idle(g,1);
    require(g.racePenalty==1 && g.elapsed>=1.f && g.penaltyNotice=="BOUNDARY HIT +1S" &&
            g.mayhem.score.total()==0 && g.career.points==0 &&
            actorFor(struck)!=g.mayhem.actors.end() && !actorFor(struck)->active,
            "Driving through a live cone breaks it and adds only a time penalty");

    position(-4*regionChunkSize,-4*regionChunkSize);
    idle(g,1);
    for(const auto& actor:g.mayhem.actors)
        require(actor.courseIndex<0,"Remote roadside furniture is unloaded");
    position(initial.x,initial.z);
    idle(g,1);
    require(actorFor(struck)==g.mayhem.actors.end() &&
            std::any_of(g.mayhem.actors.begin(),g.mayhem.actors.end(),
                        [](const Actor& actor) { return actor.courseIndex>=0; }),
            "The nearby course reloads and already broken markers stay gone");

    g.requestLeave();
    require(g.handleEventPanel(true,false) && g.mode==Mode::Roam &&
            g.mayhem.awardMayhemPoints && g.racePenalty==0 &&
            std::none_of(g.mayhem.actors.begin(),g.mayhem.actors.end(),
                         [](const Actor& actor) { return actor.courseIndex>=0; }),
            "Leaving the timed event removes its furniture and restores roaming scores");
}

void verifyCourse(const std::vector<Gate>& gates, Surface surface) {
    for (const Gate& gate : gates) {
        for (float distance : {-2.f, 0.f, 2.f}) {
            float x = gate.x + std::sin(gate.yaw)*distance;
            float z = gate.z + std::cos(gate.yaw)*distance;
            require(surfaceAt(x,z) == surface, "Gate approach and exit lie on the route surface");
            for (const WorldBox& b : colliders()) {
                require(x < b.minX-1 || x > b.maxX+1 || z < b.minZ-1 || z > b.maxZ+1,
                        "Gate centerline clears solid scenery");
            }
        }
    }
}
}

static void verifyCircuitGuidance() {
    using namespace fz;
    Game game;
    require(!game.circuitGuidance(),"Free drive has no circuit guide");
    for(const auto& site:raceSites()) {
        if(site.mode!=Mode::Circuit) continue;
        game.start(site.mode,site.routeIndex);
        const auto initial=game.circuitGuidance();
        require(initial && initial->count && initial->metres>20,"Circuit grid has no route to first gate");
        for(size_t i=0;i<game.gates().size();++i) {
            const Gate gate=game.gates()[i];
            game.checkpoint=int(i);
            game.car.yaw=gate.yaw;
            const float dx=std::sin(gate.yaw),dz=std::cos(gate.yaw);
            game.car.x=gate.x-2.f*dx; game.car.z=gate.z-2.f*dz;
            auto before=game.circuitGuidance();
            require(before && before->metres<3.f && std::abs(before->bearing)<.12f,
                    "Guide must lead through the current gate on its approach");
            game.car.x=gate.x+4.f*dx; game.car.z=gate.z+4.f*dz;
            auto missed=game.circuitGuidance();
            require(missed && std::abs(missed->bearing)>1.5f,"Missed gate must guide back to its approach");
        }
        game.finished=true;
        require(!game.circuitGuidance(),"Finished circuit still has guidance");
    }
    game.start(Mode::Circuit,0);
    game.checkpoint=1;
    game.car.x=-80; game.car.z=-56; game.car.yaw=iron::pi;
    auto corner=game.circuitGuidance();
    require(corner && std::abs(corner->bearing)<.05f && corner->metres>72.f && corner->count>=3,
            "Foundry guidance must follow the road round the corner");
    require(std::abs(corner->arrows[0].x+80.f)<.01f && std::abs(corner->arrows[2].z+75.f)<.01f,
            "Foundry chevrons must appear on both sides of the turn");
    game.car.yaw=0;
    require(std::abs(game.circuitGuidance()->bearing)>3.f,"Cockpit cue must show a turn-around");
    game.requestLeave();
    require(!game.circuitGuidance(),"Hide circuit navigation on event prompts");
    game.start(Mode::Rally);
    require(!game.circuitGuidance(),"Circuit guide enabled in rally");
}

int main() {
    verifyCircuitGuidance();
    verifyTakedownRaces();
    verifyRegionalDrive();
    verifyRegionalGameplay();
    verifyStraightChallenges();
    verifyRegionalCollisions();
    verifyTotalledRecovery();
    verifyTrafficTotalLoss();
    verifyTimedCourseFurniture();
    using namespace fz;
    verifyCourse(asphaltGates(), Surface::Asphalt);
    verifyCourse(gravelGates(), Surface::Gravel);
    Game game;
    require(game.mode == Mode::Roam && !game.target() && game.nearbyRaceSite()<0 && game.sitePrompt().empty() &&
            game.interact()==SiteAction::None,"Free drive opens clear of event prompts");
    const RoadPoint roamSpawn{game.car.x,game.car.z};
    game.start(Mode::Circuit);
    const auto& route = game.gates();
    require(route.size()>=3 && std::hypot(game.car.x-roamSpawn.x,game.car.z-roamSpawn.z)>60.f &&
            std::hypot(game.car.x-route.back().x,game.car.z-route.back().z)>10.f,
            "The Foundry Circuit grid is clear of the free-drive spawn and finish line");
    cross(game, route[1]);
    cross(game, route.back());
    cross(game, route.front(), -1);
    cross(game, route.front(), 1, 10.5f);
    require(!game.finished && game.checkpoint == 0, "Skipping, reversing or missing a gate earns no progress");
    game.start(Mode::Circuit);
    for (int i=0; i<600 && !game.checkpoint; ++i)
        game.step({.throttle = 1.f}, tick);
    require(game.checkpoint == 1, "Initial straight reaches the first gate by driving");

    float before = game.elapsed;
    game.recover();
    require(near(game.elapsed,before+3.f) && game.checkpoint == 1,
            "Recovery preserves progress and adds three seconds");
    require(near(game.car.x, route.front().x) && near(game.car.z, route.front().z)
            && game.car.vx == 0 && game.car.vz == 0, "Recovery stops at the last cleared gate");
    finish(game);
    require(game.career.circuits==1 && game.career.carUnlocked(3),"Circuit completion unlocks the Meridian");
    float circuitRecord = game.elapsed;
    require(near(game.best(),circuitRecord), "First circuit finish records the time");
    game.start(Mode::Circuit);
    require(game.elapsed == 0 && !game.finished && game.checkpoint == 0 && game.target(),
            "Restart resets the race");
    GhostSample ghost;
    require(game.ghostAt(.3f,ghost) && near(.3f,ghost.time) && std::isfinite(ghost.z),
            "Restart exposes an interpolated best-run ghost");
    require(game.ghostAt(circuitRecord,ghost) && std::abs(ghost.x-route.back().x) < .2f
            && std::abs(ghost.z-route.back().z) < .2f, "Ghost reaches the finish at the record time");
    require(!game.ghostAt(circuitRecord+tick,ghost), "Ghost ends after the recorded finish");

    idle(game, int((circuitRecord+1.f)/tick));
    finish(game);
    require(near(game.best(),circuitRecord), "Slower run preserves the record");
    game.start(Mode::Rally);
    require(!game.finished && !game.checkpoint && !game.best() && !game.ghostAt(0,ghost),
            "Gravel rally starts with an independent record");
    idle(game, 26);
    finish(game);
    require(near(game.best(),game.elapsed), "Rally finish records its own time");
    require(game.career.rallies==1 && game.career.carUnlocked(4),"Rally completion unlocks the Pika");
    game.start(Mode::Circuit);
    require(near(game.best(),circuitRecord), "Returning to the circuit restores its record");

    game.start(Mode::Junction);
    for (int i=0; i<200; ++i) game.step({.throttle=1.f,.handbrake=true}, tick);
    require(game.mayhem.score.burnoutPoints > 0, "Junction play earns actual burnout points");
    while (game.elapsed < Game::junctionDuration - 2*tick) game.step({},tick);
    require(!game.finished, "Junction runs until the deadline");
    idle(game, 4);
    require(game.career.junctions==1 && game.career.carUnlocked(8),"Junction awards the Parcel Express once");
    int junctionRecord = game.resultScore;
    require(game.finished && near(game.elapsed,Game::junctionDuration) && junctionRecord > 0
            && junctionRecord == game.mayhem.score.total() && near(game.best(),float(junctionRecord)),
            "Timeout banks the junction score and best");
    game.start(Mode::Junction);
    require(!game.finished && game.resultScore == 0 && !game.mayhem.score.total()
            && near(game.best(),float(junctionRecord)), "Junction restart clears the run and retains the best");
    game.start(Mode::Roam);
    game.service(true,true,true);
    require(game.body==ModelKind::Coupe && game.car.setup==RallySetup::Gravel && game.paint==1,
            "Service controls change body, suspension/tire setup and livery");
    game.car.damage.left=2;
    game.recover();
    require(game.car.damage.left==2 && game.car.setup==RallySetup::Gravel,"Recovery retains body damage and setup");
    game.start(Mode::Junction);
    require(game.body==ModelKind::Coupe && game.car.setup==RallySetup::Gravel && game.paint==1 && !game.car.damage.left,
            "New event repairs damage and keeps garage selections");
    // Compare against a fresh record when switching the body and setup between runs.
    Game ghostGame;
    ghostGame.service(true,true,false);
    ghostGame.start(Mode::Rally);
    ghostGame.car.damage.left=2;
    idle(ghostGame,60);
    finish(ghostGame);
    ghostGame.service(true,true,false);
    ghostGame.start(Mode::Rally);
    require(ghostGame.ghostAt(.3f,ghost) && ghost.body==ModelKind::Coupe &&
            ghost.setup==RallySetup::Gravel && ghost.damage.left==2,
            "Best-run ghost preserves recorded body, setup and damage");
    Game careerDrive;
    require(careerDrive.unlockedCars()==2,"Exactly two cars in a new career");
    for (int i=0;i<14*120;++i) careerDrive.step({.throttle=1.f,.handbrake=true},tick);
    require(careerDrive.career.points==careerDrive.mayhem.score.total() && careerDrive.career.carUnlocked(2),
            "Scoring a standing burnout in free drive unlocks the Larch");
    careerDrive.browseCar(2);
    require(careerDrive.car.modelIndex==2 && careerDrive.body==modelForCar(2),"Unlocked car becomes playable");
    for (const Ramp& ramp:ramps()) {
        Game jump;
        jump.car.x=ramp.x;
        jump.car.z=ramp.z-26;
        jump.car.y=groundHeight(jump.car.x,jump.car.z);
        bool inFlight=false,landed=false;
        for (int i=0;i<1000 && !landed;++i) {
            jump.step({.throttle=1.f},tick);
            if (jump.car.airborne && jump.car.z>ramp.z+ramp.length &&
                jump.car.y-groundHeight(jump.car.x,jump.car.z)>1.5f) inFlight=true;
            landed=inFlight && !jump.car.airborne && jump.jumpDistance>3 && jump.landingNotice>0;
        }
        require(landed,"Player can launch from the mapped ramp and land beyond the obstacle under throttle");
    }

}
