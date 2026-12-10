#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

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

void verifyTrafficTotalLoss() {
    Game g; g.start(Mode::Circuit);
    // From the stock grid, ease left into the oncoming lane and hold boost.
    // Traffic, car mass, damage, gear selection and velocities all arise in play.
    const auto incoming=std::find_if(g.mayhem.actors.begin(),g.mayhem.actors.end(),[](const Actor& a) {
        return a.kind==ActorKind::Traffic && std::abs(a.x)<5.f && a.vz< -5.f;
    });
    require(incoming!=g.mayhem.actors.end(),"Oncoming boulevard traffic is moving at the circuit start");
    bool headOn=false;
    for (int i=0;i<600 && !incoming->damage.totalled;++i) {
        const float vz=g.car.vz,trafficVz=incoming->vz;
        const float relative=std::hypot(g.car.vx-incoming->vx,vz-trafficVz);
        g.step({.throttle=1.f,.steer=i<90?-.08f:0.f,.boost=true},tick);
        if (incoming->damage.totalled)
            headOn=vz>15.f && trafficVz< -5.f && relative<40.f &&
                std::hypot(incoming->x-g.car.x,incoming->z-g.car.z)<5.f;
    }
    require(headOn && g.mayhem.score.trafficTotalled==1 && g.mayhem.score.takedowns==1 &&
            g.mayhem.score.explosions==1 && !g.car.damage.totalled && g.career.points==g.mayhem.score.total(),
            "Stock circuit start totals oncoming moving traffic at an attainable speed and credits it once");
}

void verifyTotalledRecovery() {
    Game g; g.start(Mode::Circuit);
    cross(g,*g.target());
    const int checkpoint=g.checkpoint;
    const auto build=g.car.modelIndex;
    // Drive into the eastern world wall at normal highway speed.
    g.car.x=worldLimit-2.1f; g.car.z=15; g.car.y=driveHeight(g.car.x,g.car.z);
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

int main() {
    verifyTotalledRecovery();
    verifyTrafficTotalLoss();
    using namespace fz;
    verifyCourse(asphaltGates(), Surface::Asphalt);
    verifyCourse(gravelGates(), Surface::Gravel);
    Game game;
    require(game.mode == Mode::Roam && !game.target(), "Free drive opens without a race");
    game.start(Mode::Circuit);
    const auto& route = game.gates();
    require(route.size() >= 3, "Circuit has ordered intermediate gates");
    cross(game, route[1]);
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
