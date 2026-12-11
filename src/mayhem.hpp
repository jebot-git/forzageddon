#pragma once

#include "damage.hpp"
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace fz {
struct Car;
struct WorldBox;
struct RoadPoint;
struct TrafficPath;

enum class ActorKind { Traffic, Pedestrian, Breakable, Obstacle, Lamp, Sign };
enum class CourseProp { None, Cone, Tape, Barrier };
enum class PedestrianStyle { Marshal, Spectator };
enum class SignStyle { Chevron, Cinder, Quarry, Marker };
constexpr bool isRoadside(ActorKind k) { return k==ActorKind::Lamp || k==ActorKind::Sign; }
struct Actor {
    ActorKind kind{};
    float x{}, z{}, yaw{}, vx{}, vz{}, spin{};
    bool active{true}, wrecked{}, loose{};
    float startX{}, startZ{}, endX{}, endZ{}, speed{}, patrolDistance{};
    float previousX{}, previousZ{}, wallTime{};
    float mass{}, halfWidth{}, halfLength{}, height{};
    Damage damage{};
    PedestrianStyle pedestrian{};
    unsigned outfit{};
    float panicTime{}, reactionTime{}, perceptionTime{}, stridePhase{}, threatX{}, threatZ{}, escapeBias{};
    SignStyle sign{};
    CourseProp courseProp{};
    int courseIndex{-1};
    float bend{}, bendYaw{}, poleHeight{}, baseWidth{};
    int trafficVariant{};
    bool raceRival{},cityTraffic{};
    float raceOffsetTime{};
    float deferredPatrol{};
    std::shared_ptr<const TrafficPath> trafficPath;
};

unsigned pedestrianOutfit(float spawnX,float spawnZ);
float pedestrianFrame(const Actor&);

struct Explosion {
    float x{}, y{}, z{}, age{}, radius{}; // World metres, seconds since impact, final shock radius.
    bool player{};
    static constexpr float duration=1.3f;
};

enum class EffectKind { Spark, Shard, Smoke, Gore, Splat, Spray };
struct Effect {
    EffectKind kind{};
    float x{}, y{}, z{}, r{}, g{}, b{}, size{};
    float vx{}, vy{}, vz{}, life{};
};

enum class GibKind { Head, Torso, Arm, Leg };
struct Gib {
    GibKind kind{};
    PedestrianStyle pedestrian{};
    bool rightSide{};
    unsigned outfit{};
    float x{}, y{}, z{}, yaw{}, pitch{}, roll{}; // World coordinates, metres and radians.
    float vx{}, vy{}, vz{}, spin{}, tumble{}, life{};
};
struct TireTrack {
    float x0{}, z0{}, x1{}, z1{}, width{}, strength{}, life{};
};
struct GlassSplash {
    float x{}, y{}, size{}, strength{}; // Centered windshield, +x right / +y up.
};

enum class ContactMaterial { Bodywork, Wood, Plastic, Water, Count };
struct ContactSound {
    ContactMaterial material{};
    float x{}, z{}, severity{};
};

struct Score {
    int kills{}, crashes{}, burnouts{}, chain{}, takedowns{}, wallCrashes{};
    int explosions{}, trafficTotalled{}, terrainCrashes{}, riverWrecks{};
    int killPoints{}, crashPoints{}, burnoutPoints{}, gorePoints{};
    int total() const { return killPoints + crashPoints + burnoutPoints + gorePoints; }
};

using GroundSampler = float (*)(float,float);
class Mayhem {
public:
    std::vector<Actor> actors;
    std::vector<Effect> effects;
    std::vector<Explosion> explosions;
    std::vector<Gib> gibs;
    std::vector<TireTrack> tracks;
    std::vector<GlassSplash> windshield;
    Score score;
    // Keep contacts from intervening physics steps until the audio update.
    std::array<ContactSound,32> recentContacts{};
    unsigned contactCount{};
    std::string latest;
    float noticeTime{};
    float playerMass = 1200.f;
    bool awardMayhemPoints{true};
    int boundaryPenalty{};
    float simulationRadius{}; // Zero advances every actor; regional play uses nearby collision cells.

    Actor& add(ActorKind kind, float x, float z, float endX, float endZ, float speed);
    // The final road point repeats loopStart. A prefix can lead into that loop.
    float raceClock{-1.f};
    Actor& addTraffic(std::span<const RoadPoint> road,size_t loopStart,float laneOffset,float speed,int variant=0,float gridDistance=0.f,bool raceRival=false);
    void step(Car& car, float previousX, float previousZ, float dt,
              GroundSampler ground=nullptr, std::span<const WorldBox> walls={});
    bool raceContact(Car&,float previousX,float previousZ,Car& peer,float dt);
    bool wall(Car&,float previousX,float previousY,float previousZ,const WorldBox&);
    bool wall(Car& car, float previousX, float previousZ,
              float minX, float minZ, float maxX, float maxZ);
    void terrainCrash(Car&,float normalSpeed,float normalX,float normalZ);
    void waterSplash(const Car&,float depth,float impactSpeed);
    void flood(Car&);
    void resetVehicleEffects();

private:
    struct WheelMark { float x{},z{}, ink{}; bool connected{}; };
    std::array<WheelMark,4> tires{};
    std::uint32_t randomState{0x9efu};
    float chainTime{}, wallCooldown{}, burnoutClock{}, smokeClock{};
    bool burning{}, terrainLoss{};
    float random();
    void burst(EffectKind kind, float x, float z, float vx, float vz, int count);
    void announce(const char* label, int points);
    void contactSound(ContactMaterial,float x,float z,float severity);
    void crash(float x, float z, float severity, const char* label, ContactMaterial=ContactMaterial::Bodywork);
    void runover(Actor&, float vx, float vz, float closing, GroundSampler);
    void alertWitnesses(const Actor&,GroundSampler,std::span<const WorldBox>);
    void splashGlass(float across);
    void tireBlood(const Car&, float previousX, float previousZ, float dt, GroundSampler);
    void updateEffects(float dt, GroundSampler);
    void resolveExplosions(Car&,GroundSampler,std::span<const WorldBox>);
    void burnout(const Car& car, float dt);
};
}
