#include "mayhem.hpp"
#include "driving.hpp"
#include "collision.hpp"

#include <algorithm>
#include <cmath>

namespace fz {
namespace {
constexpr float carWidth = .92f, carLength = 1.94f; // Half extents in metres
constexpr int particleLimit = 384;

struct Contact {
    float fraction, nx, nz;
    float penetration{};
    bool hit() const { return fraction <= 1.f; }
};

// Relative motion through a rectangle centered at the origin. A spawn inside
// the rectangle is pushed out through its nearest face.
Contact contact(float x0, float z0, float x1, float z1, float hw, float hl) {
    float t = iron::sweepAabb({x0, 0, z0}, {x1, 0, z1}, {{}, {hw, 1, hl}});
    if (t > 1.f) return {t, 0, 0};
    float x = x0 + (x1 - x0) * t;
    float z = z0 + (z1 - z0) * t;
    float dx = hw - std::abs(x), dz = hl - std::abs(z);
    if (dx < dz) return {t, std::copysign(1.f, x), 0.f, std::max(0.f, dx)};
    return {t, 0.f, std::copysign(1.f, z), std::max(0.f, dz)};
}

Contact actorContact(float oldX, float oldZ, float x, float z, float yaw, const Actor& actor) {
    float s = std::sin(yaw), c = std::cos(yaw);
    float dw = .32f, dl = .32f;
    if (actor.kind == ActorKind::Traffic) {
        float a = yaw - actor.yaw;
        dw = std::abs(std::cos(a)) * carWidth + std::abs(std::sin(a)) * carLength;
        dl = std::abs(std::sin(a)) * carWidth + std::abs(std::cos(a)) * carLength;
    } else if (actor.kind == ActorKind::Breakable) {
        dw = dl = .60f;
    }
    float dx = x - actor.x, dz = z - actor.z;
    float ox = oldX - actor.previousX, oz = oldZ - actor.previousZ;
    Contact hit = contact(ox*c - oz*s, ox*s + oz*c, dx*c - dz*s, dx*s + dz*c,
                          carWidth + dw, carLength + dl);
    float nx = hit.nx*c + hit.nz*s;
    hit.nz = -hit.nx*s + hit.nz*c;
    hit.nx = nx;
    return hit;
}

void patrol(Actor& a, float dt) {
    float dx = a.endX - a.startX, dz = a.endZ - a.startZ;
    float length = std::hypot(dx, dz);
    if (a.speed <= 0.f || length <= .001f) return;
    a.patrolDistance = std::fmod(a.patrolDistance + a.speed * dt, length * 2);
    bool returning = a.patrolDistance >= length;
    float t = (returning ? length*2 - a.patrolDistance : a.patrolDistance) / length;
    a.x = a.startX + dx * t;
    a.z = a.startZ + dz * t;
    float k = (returning ? -a.speed : a.speed) / length;
    a.vx = dx * k;
    a.vz = dz * k;
    a.yaw = std::atan2(a.vx, a.vz);
}

void resolve(Car& car, const Contact& hit, float oldX, float oldZ,
             float targetVX, float targetVZ) {
    car.x = oldX + (car.x - oldX)*hit.fraction + hit.nx*(hit.penetration + .012f);
    car.z = oldZ + (car.z - oldZ)*hit.fraction + hit.nz*(hit.penetration + .012f);
    float inward = (car.vx-targetVX)*hit.nx + (car.vz-targetVZ)*hit.nz;
    if (inward < 0.f) {
        car.vx -= hit.nx * inward * 1.24f;
        car.vz -= hit.nz * inward * 1.24f;
    }
}
}

void Mayhem::add(ActorKind kind, float x, float z, float endX, float endZ, float speed) {
    Actor actor{};
    actor.kind = kind;
    actor.x = actor.previousX = actor.startX = x;
    actor.z = actor.previousZ = actor.startZ = z;
    actor.endX = endX;
    actor.endZ = endZ;
    actor.speed = std::max(speed, 0.f);
    patrol(actor, 0.f);
    actors.push_back(actor);
}

float Mayhem::random() {
    randomState = 1664525u * randomState + 1013904223u;
    return float(randomState >> 8) / 16777216.f;
}

void Mayhem::burst(EffectKind kind, float x, float z, float vx, float vz, int count) {
    for (int i = 0; i < count && effects.size() < particleLimit; ++i) {
        Effect p{};
        p.kind = kind;
        float angle = random() * 6.2831853f;
        float strength = 1.2f + 4.8f * random();
        p.x = x + .2f * std::sin(angle);
        p.z = z + .2f * std::cos(angle);
        p.y = .3f + .5f * random();
        p.vx = .15f * vx + strength * std::sin(angle);
        p.vz = .15f * vz + strength * std::cos(angle);
        p.vy = 1.f + 4.f * random();
        p.life = .45f + random();
        p.size = .06f + .12f * random();
        switch (kind) {
        case EffectKind::Spark:
            p.r = 1; p.g = .48f + .4f * random(); p.b = .1f;
            break;
        case EffectKind::Shard:
            p.r = .72f; p.g = .39f + .3f*random(); p.b = .22f;
            p.size *= 1.8f;
            break;
        case EffectKind::Smoke:
            p.r = p.g = p.b = .38f + .15f * random();
            p.y = .16f;
            p.vx *= .20f; p.vz *= .20f; p.vy *= .42f;
            p.life = .65f; p.size = .23f;
            break;
        case EffectKind::Gore:
            p.r = .58f + random()*.37f; p.g = .018f; p.b = .065f;
            p.size *= 1.55f;
            break;
        case EffectKind::Splat:
            p.r = .44f; p.g = .012f; p.b = .049f;
            p.y = .045f; p.vx = p.vy = p.vz = 0;
            p.size = .32f + random() * .28f; p.life = 11.f;
            break;
        }
        effects.push_back(p);
    }
}

void Mayhem::updateEffects(float dt) {
    for (Effect& p : effects) {
        p.life -= dt;
        p.x += p.vx * dt;
        p.z += p.vz * dt;
        p.y += p.vy * dt;
        if (p.kind == EffectKind::Smoke) {
            p.size += .45f*dt;
        } else if (p.kind != EffectKind::Splat) {
            p.vy -= 11.f*dt;
            if (p.y <= .045f) {
                if (p.kind == EffectKind::Gore) {
                    p.kind = EffectKind::Splat;
                    p.y = .045f; p.vx = p.vy = p.vz = 0;
                    p.size *= 1.25f; p.life = 5.f;
                } else {
                    p.life = 0.f;
                }
            }
        }
    }
    std::erase_if(effects, [](const Effect& p) { return p.life <= 0.f; });
}

void Mayhem::announce(const char* label, int points) {
    latest = std::string(label) + " +" + std::to_string(points);
    noticeTime = 2.2f;
}

void Mayhem::crash(float x, float z, float severity, const char* label) {
    score.chain = (chainTime > 0) ? std::min(score.chain + 1, 8) : 1;
    chainTime = 3.f;
    ++score.crashes;
    int points = (40 + int(severity * 7.f)) * score.chain;
    score.crashPoints += points;
    announce(label, points);
    burst(EffectKind::Spark, x,z, 0,0, 12);
    burst(EffectKind::Shard, x,z, 0,0, 7);
}

bool Mayhem::hit(Actor& target, float vx, float vz, bool secondary) {
    if (!target.active || target.wrecked) return false;
    float relative = std::hypot(vx-target.vx, vz-target.vz);
    switch (target.kind) {
    case ActorKind::Pedestrian: {
        if (relative < 4.f) return false;
        target.active = false;
        int bonus = 20 + int(std::min(40.f, relative) * 2.f);
        ++score.kills;
        score.killPoints += 100;
        score.gorePoints += bonus;
        announce("RUNOVER", 100 + bonus);
        burst(EffectKind::Splat, target.x,target.z, 0,0, 1);
        burst(EffectKind::Gore, target.x,target.z, vx,vz, 14);
        return true;
    }
    case ActorKind::Breakable:
        if (relative < 2.4f) return false;
        target.active = false;
        crash(target.x,target.z, relative, secondary ? "CHAIN SMASH" : "SMASH");
        return true;
    case ActorKind::Traffic:
        if (relative < 6.f) return false;
        target.wrecked = true;
        target.vx = vx*.80f + target.vx*.12f;
        target.vz = vz*.80f + target.vz*.12f;
        target.spin = (random() < .5f ? -1.f : 1.f) * std::min(4.5f, .14f*relative);
        crash(target.x,target.z, relative, secondary ? "PILEUP" : "TAKEDOWN");
        return true;
    }
    return false;
}

bool Mayhem::wall(Car& car, float oldX, float oldZ, float minX, float minZ, float maxX, float maxZ) {
    float cx = (minX + maxX) * .5f, cz = (minZ + maxZ) * .5f;
    float c = std::abs(std::cos(car.yaw)), s = std::abs(std::sin(car.yaw));
    Contact h = contact(oldX-cx,oldZ-cz,car.x-cx,car.z-cz,
                        (maxX-minX)*.5f + c*carWidth + s*carLength,
                        (maxZ-minZ)*.5f + s*carWidth + c*carLength);
    if (!h.hit()) return false;
    float impact = -(car.vx*h.nx + car.vz*h.nz);
    resolve(car, h, oldX,oldZ, 0,0);
    if (impact >= 6.f && wallCooldown <= 0.f) {
        float side = h.nx*std::cos(car.yaw) - h.nz*std::sin(car.yaw);
        car.roll = std::clamp(car.roll - side*impact*.014f, -.34f, .34f);
        car.yawRate += side * std::min(1.4f, impact*.05f);
        crash(car.x-h.nx, car.z-h.nz, impact, "WALL CRASH");
        wallCooldown = .7f;
    }
    return true;
}

void Mayhem::burnout(const Car& car, float dt) {
    if (car.wheelspin < .65f || std::hypot(car.vx, car.vz) > 8.f) {
        burning = false;
        burnoutClock = smokeClock = 0.f;
        return;
    }
    smokeClock -= dt;
    if (smokeClock <= 0.f) {
        float s = std::sin(car.yaw), c = std::cos(car.yaw);
        for (float side : {-.76f, .76f})
            burst(EffectKind::Smoke, car.x - s*1.35f + c*side, car.z - c*1.35f - s*side, 0,0, 1);
        smokeClock += .10f;
    }
    burnoutClock += dt;
    if (burnoutClock >= .5f) {
        burnoutClock -= .5f;
        if (!burning) ++score.burnouts;
        burning = true;
        score.burnoutPoints += 25;
        announce("BURNOUT", 25);
    }
}

void Mayhem::step(Car& car, float previousX, float previousZ, float dt) {
    if (dt <= 0.f) return;
    noticeTime = std::max(0.f, noticeTime-dt);
    wallCooldown = std::max(0.f, wallCooldown-dt);
    chainTime = std::max(0.f, chainTime-dt);
    if (chainTime == 0.f) score.chain = 0;
    updateEffects(dt);
    burnout(car, dt);
    for (Actor& a : actors) {
        a.previousX = a.x;
        a.previousZ = a.z;
        if (!a.active) continue;
        if (a.wrecked) {
            a.x += a.vx*dt; a.z += a.vz*dt;
            a.yaw += a.spin*dt;
            float drag = std::exp(-1.5f * dt);
            a.vx *= drag; a.vz *= drag; a.spin *= drag;
        } else {
            patrol(a, dt);
        }
    }
    for (Actor& a : actors) {
        if (!a.active) continue;
        Contact h = actorContact(previousX,previousZ, car.x,car.z,car.yaw, a);
        if (!h.hit()) continue;
        const float incomingVX = a.vx, incomingVZ = a.vz;
        if (hit(a, car.vx, car.vz, false)) {
            if (a.kind == ActorKind::Traffic) {
                float impact = std::hypot(car.vx - incomingVX, car.vz - incomingVZ);
                float offset = (a.x-car.x)*std::cos(car.yaw) - (a.z-car.z)*std::sin(car.yaw);
                car.yawRate -= std::clamp(offset * impact * .06f, -2.0f, 2.0f);
                car.roll = std::clamp(car.roll + offset*.12f, -.35f, .35f);
                car.vx = .61f*car.vx + .39f*incomingVX;
                car.vz = .61f*car.vz + .39f*incomingVZ;
            } else if (a.kind == ActorKind::Breakable) {
                car.vx *= .88f; car.vz *= .88f;
            }
        } else if (a.kind != ActorKind::Pedestrian) {
            resolve(car, h, previousX,previousZ, a.vx,a.vz);
        }
    }
    // A checked car keeps momentum for a second impact, even after the player
    // has turned away. A settled wreck remains a physical obstacle.
    for (Actor& a : actors) {
        if (!a.wrecked || std::hypot(a.vx,a.vz) < 3.f) continue;
        for (Actor& target : actors) {
            if (&a == &target || !target.active || target.wrecked) continue;
            if (actorContact(a.previousX,a.previousZ, a.x,a.z,a.yaw, target).hit()
                && hit(target, a.vx,a.vz, true)) {
                a.vx *= .72f; a.vz *= .72f;
            }
        }
    }
}
}
