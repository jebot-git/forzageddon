#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fz {
struct Car;

enum class ActorKind { Traffic, Pedestrian, Breakable };
struct Actor {
    ActorKind kind{};
    float x{}, z{}, yaw{}, vx{}, vz{}, spin{};
    bool active{true}, wrecked{};
    float startX{}, startZ{}, endX{}, endZ{}, speed{}, patrolDistance{};
    float previousX{}, previousZ{};
};

enum class EffectKind { Spark, Shard, Smoke, Gore, Splat };
struct Effect {
    EffectKind kind{};
    float x{}, y{}, z{}, r{}, g{}, b{}, size{};
    float vx{}, vy{}, vz{}, life{};
};

struct Score {
    int kills{}, crashes{}, burnouts{}, chain{};
    int killPoints{}, crashPoints{}, burnoutPoints{}, gorePoints{};
    int total() const { return killPoints + crashPoints + burnoutPoints + gorePoints; }
};

class Mayhem {
public:
    std::vector<Actor> actors;
    std::vector<Effect> effects;
    Score score;
    std::string latest;
    float noticeTime{};

    void add(ActorKind kind, float x, float z, float endX, float endZ, float speed);
    void step(Car& car, float previousX, float previousZ, float dt);
    bool wall(Car& car, float previousX, float previousZ,
              float minX, float minZ, float maxX, float maxZ);

private:
    std::uint32_t randomState{0x9efULL};
    float chainTime{}, wallCooldown{}, burnoutClock{}, smokeClock{};
    bool burning{};
    float random();
    void burst(EffectKind kind, float x, float z, float vx, float vz, int count);
    void announce(const char* label, int points);
    void crash(float x, float z, float severity, const char* label);
    bool hit(Actor& target, float vx, float vz, bool secondary);
    void updateEffects(float dt);
    void burnout(const Car& car, float dt);
};
}
