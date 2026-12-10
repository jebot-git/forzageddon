#include "mayhem.hpp"
#include "driving.hpp"
#include "collision.hpp"
#include "world.hpp"
#include "region.hpp"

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

// A swept separating-axis test with both orientations retains the open gaps
// between oblique cars. The contact normal points from the second body to the first.
struct V2 { float x,z; };
V2 operator+(V2 a,V2 b) { return {a.x+b.x,a.z+b.z}; }
V2 operator-(V2 a,V2 b) { return {a.x-b.x,a.z-b.z}; }
V2 operator*(V2 a,float s) { return {a.x*s,a.z*s}; }
float dot(V2 a,V2 b) { return a.x*b.x+a.z*b.z; }
float torque(V2 r,V2 j) { return r.z*j.x-r.x*j.z; }

struct Body {
    float &x,&z,&vx,&vz,&spin;
    V2 old,right,front;
    float hw,hl,mass;
    Damage& damage;
    float crushTolerance;
    float extent(V2 a) const { return hw*std::abs(dot(right,a))+hl*std::abs(dot(front,a)); }
    V2 center(float t) const { return old+(V2{x,z}-old)*t; }
    float invMass() const { return mass>0 ? 1.f/mass : 0.f; }
    float invInertia() const { return 3.f*invMass()/std::max(.01f,hw*hw+hl*hl); }
    V2 velocityAt(V2 offset) const { return {vx+spin*offset.z,vz-spin*offset.x}; }
};
Body body(Actor& a) {
    const float yaw=a.yaw+(isRoadside(a.kind) && a.loose?a.bendYaw:0.f);
    float s=std::sin(yaw), c=std::cos(yaw);
    return {a.x,a.z,a.vx,a.vz,a.spin,{a.previousX,a.previousZ},{c,-s},{s,c},
            a.halfWidth,a.halfLength,a.mass,a.damage,a.kind==ActorKind::Traffic?20.f:25.f};
}
Body body(Car& car,float px,float pz,float mass) {
    float s=std::sin(car.yaw),c=std::cos(car.yaw);
    return {car.x,car.z,car.vx,car.vz,car.yawRate,{px,pz},{c,-s},{s,c},carWidth,carLength,mass,car.damage,25.f};
}

Contact sweep(const Body& a,const Body& b) {
    const V2 start=a.old-b.old, travel=(V2{a.x-b.x,a.z-b.z}-start);
    float entry=-1.e20f, exit=1.f, overlap=1.e20f;
    V2 enterNormal{}, overlapNormal{};
    for (V2 axis : {a.right,a.front,b.right,b.front}) {
        float range=a.extent(axis)+b.extent(axis), x=dot(start,axis), dx=dot(travel,axis);
        if (range-std::abs(x)<overlap) {
            overlap=range-std::abs(x);
            overlapNormal=axis*std::copysign(1.f,x);
        }
        if (std::abs(dx)<.000001f) {
            if (std::abs(x)>range) return {2,0,0};
            continue;
        }
        float first=(-range-x)/dx,last=(range-x)/dx;
        if (first>last) std::swap(first,last);
        if (first>entry) {
            entry=first;
            enterNormal=axis*-std::copysign(1.f,dx);
        }
        exit=std::min(exit,last);
        if (entry>exit) return {2,0,0};
    }
    if (exit<0 || entry>1.f) return {2,0,0};
    if (overlap>=0) return {0,overlapNormal.x,overlapNormal.z,overlap};
    return {std::max(0.f,entry),enterNormal.x,enterNormal.z};
}

void dent(Body b,V2 towardImpact,float deltaV) {
    if (deltaV<2.8f) return;
    float front=dot(b.front,towardImpact),side=dot(b.right,towardImpact);
    int* region=std::abs(front)>std::abs(side)
        ? (front>0 ? &b.damage.front : &b.damage.rear)
        : (side>0 ? &b.damage.right : &b.damage.left);
    int increment=deltaV>15 ? 3 : (deltaV>8 ? 2 : 1);
    *region=std::min(3,*region+increment);
    // Loss follows the impulse delivered to this body, including off-centre
    // rotation and mass ratio. Repeated hits still weaken a fully folded panel.
    const float load=(deltaV-2.8f)/b.crushTolerance;
    b.damage.integrity=std::max(0.f,b.damage.integrity-load*load);
    if (b.damage.front+b.damage.rear+b.damage.left+b.damage.right>=10) b.damage.integrity=0;
}

float collide(Body a,Body b,Contact h,float dt) {
    const V2 n{h.nx,h.nz}, t{n.z,-n.x};
    const V2 ca=a.center(h.fraction),cb=b.center(h.fraction);
    const float ta=dot(ca,t),tb=dot(cb,t);
    const float low=std::max(ta-a.extent(t),tb-b.extent(t));
    const float high=std::min(ta+a.extent(t),tb+b.extent(t));
    const float middle=(low+high)*.5f;
    const V2 ra=t*(middle-ta)-n*a.extent(n), rb=t*(middle-tb)+n*b.extent(n);
    const V2 relative=a.velocityAt(ra)-b.velocityAt(rb);
    const float ma=a.invMass(),mb=b.invMass(),ia=a.invInertia(),ib=b.invInertia();
    float sum=ma+mb;
    if (sum<=0) return 0;
    float speed=std::max(0.f,-dot(relative,n));
    auto inverseMass=[&](V2 axis) {
        float aa=torque(ra,axis),bb=torque(rb,axis);
        return sum+aa*aa*ia+bb*bb*ib;
    };
    float normalImpulse=1.28f*speed/inverseMass(n);
    float friction=std::clamp(-dot(relative,t)/inverseMass(t),-.31f*normalImpulse,.31f*normalImpulse);
    V2 impulse=n*normalImpulse+t*friction;
    a.vx+=impulse.x*ma; a.vz+=impulse.z*ma;
    b.vx-=impulse.x*mb; b.vz-=impulse.z*mb;
    a.spin=std::clamp(a.spin+torque(ra,impulse)*ia,-7.f,7.f);
    b.spin=std::clamp(b.spin-torque(rb,impulse)*ib,-7.f,7.f);
    dent(a,n*-1,normalImpulse*ma);
    dent(b,n,normalImpulse*mb);
    float left=(1-h.fraction)*dt;
    float push=(h.penetration+.015f)/sum;
    a.x=ca.x+a.vx*left+n.x*push*ma;
    a.z=ca.z+a.vz*left+n.z*push*ma;
    b.x=cb.x+b.vx*left-n.x*push*mb;
    b.z=cb.z+b.vz*left-n.z*push*mb;
    return speed;
}

float floorAt(GroundSampler ground,float x,float z) { return ground ? ground(x,z) : 0.f; }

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

bool clearPath(V2 from,V2 to,std::span<const WorldBox> walls,float radius) {
    const auto& bounds=regionBounds();
    if (to.x<bounds.minX+radius || to.x>bounds.maxX-radius || to.z<bounds.minZ+radius || to.z>bounds.maxZ-radius) return false;
    for (const auto& w:walls) {
        if (std::max(from.x,to.x)<w.minX-radius || std::min(from.x,to.x)>w.maxX+radius ||
            std::max(from.z,to.z)<w.minZ-radius || std::min(from.z,to.z)>w.maxZ+radius) continue;
        const float cx=(w.minX+w.maxX)*.5f,cz=(w.minZ+w.maxZ)*.5f;
        if (contact(from.x-cx,from.z-cz,to.x-cx,to.z-cz,(w.maxX-w.minX)*.5f+radius,
                    (w.maxZ-w.minZ)*.5f+radius).hit()) return false;
    }
    return true;
}

void flee(Actor& a,float dt,std::span<const WorldBox> walls) {
    const float runningSeconds=std::min(dt,a.panicTime);
    a.panicTime-=runningSeconds;
    const V2 pos{a.x,a.z};
    const float away=std::atan2(a.x-a.threatX,a.z-a.threatZ)+a.escapeBias;
    const float stride=runningSeconds*(3.7f+std::abs(a.escapeBias));
    a.vx=a.vz=0;
    float best=-4;
    for (float offset:{0.f,.55f,-.55f,1.05f,-1.05f,1.56f,-1.56f,2.1f,-2.1f}) {
        const float candidate=away+offset;
        const V2 heading{std::sin(candidate),std::cos(candidate)};
        if (!clearPath(pos,pos+heading*std::max(stride,.95f),walls,a.halfWidth)) continue;
        const float quality=std::cos(offset)+.28f*std::cos(candidate-a.yaw);
        if (quality<=best) continue;
        best=quality;
        a.vx=heading.x*stride/dt;
        a.vz=heading.z*stride/dt;
    }
    if (a.vx || a.vz) a.yaw=std::atan2(a.vx,a.vz);
    a.x+=a.vx*dt; a.z+=a.vz*dt;
    if (!a.panicTime) {
        // Resume walking from the cover actually reached, without snapping back.
        a.startX=a.x; a.startZ=a.z; a.patrolDistance=0;
        if (!clearPath({a.x,a.z},{a.endX,a.endZ},walls,a.halfWidth)) {
            a.endX=a.x; a.endZ=a.z;
        }
        a.vx=a.vz=0;
    }
}

struct PieceShape { float x,y,z,halfX,halfY,halfZ; };
constexpr PieceShape shapes[2][6]{
#include "pedestrian_shapes.inc"
};
const PieceShape& shape(const Gib& g) {
    int index=0;
    switch (g.kind) {
    case GibKind::Head: break;
    case GibKind::Torso: index=1; break;
    case GibKind::Arm: index=2+int(g.rightSide); break;
    case GibKind::Leg: index=4+int(g.rightSide); break;
    }
    return shapes[int(g.pedestrian)][index];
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

Actor& Mayhem::add(ActorKind kind, float x, float z, float endX, float endZ, float speed) {
    Actor actor{};
    actor.kind = kind;
    actor.x = actor.previousX = actor.startX = x;
    actor.z = actor.previousZ = actor.startZ = z;
    actor.endX = endX;
    actor.endZ = endZ;
    actor.speed = std::max(speed, 0.f);
    switch (kind) {
    case ActorKind::Traffic:
        actor.mass=1180; actor.halfWidth=carWidth; actor.halfLength=carLength; actor.height=1.45f;
        break;
    case ActorKind::Breakable:
        actor.mass=95; actor.halfWidth=actor.halfLength=.60f; actor.height=1.1f;
        break;
    case ActorKind::Obstacle:
        actor.mass=510; actor.halfWidth=.85f; actor.halfLength=1.15f; actor.height=1.f;
        break;
    case ActorKind::Lamp:
    case ActorKind::Sign:
        actor.mass=kind==ActorKind::Lamp?72.f:18.f;
        actor.baseWidth=actor.halfWidth=actor.halfLength=kind==ActorKind::Lamp?.14f:.11f;
        actor.poleHeight=actor.height=kind==ActorKind::Lamp?6.48f:1.34f;
        break;
    case ActorKind::Pedestrian:
        actor.pedestrian=actors.size()%2?PedestrianStyle::Spectator:PedestrianStyle::Marshal;
        actor.mass=1; actor.halfWidth=actor.halfLength=.32f;
        actor.height=actor.pedestrian==PedestrianStyle::Marshal?1.78f:1.70f;
        break;
    }
    patrol(actor, 0.f);
    return actors.emplace_back(actor);
}

float Mayhem::random() {
    randomState = 1664525u * randomState + 1013904223u;
    return float(randomState >> 8) / 16777216.f;
}

void Mayhem::burst(EffectKind kind, float x, float z, float vx, float vz, int count) {
    if (kind==EffectKind::Splat && effects.size()>=particleLimit)
        effects.erase(effects.begin());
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
        case EffectKind::Spray:
            p.r=.53f;p.g=.83f;p.b=.90f;p.size*=1.6f;
            break;
        case EffectKind::Splat:
            p.r = .44f; p.g = .012f; p.b = .049f;
            p.y = .045f; p.vx = p.vy = p.vz = 0;
            p.size = .85f + random() * .24f; p.life = 11.f;
            break;
        }
        effects.push_back(p);
    }
}

void Mayhem::updateEffects(float dt,GroundSampler ground) {
    for (Explosion& e:explosions) e.age+=dt;
    std::erase_if(explosions,[](const Explosion& e){return e.age>=Explosion::duration;});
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
    for (auto& g:gibs) {
        g.life-=dt;
        g.x+=g.vx*dt; g.y+=g.vy*dt; g.z+=g.vz*dt;
        g.vy-=10.8f*dt;
        g.yaw+=g.spin*dt; g.pitch+=g.tumble*dt; g.roll+=.65f*g.spin*dt;
        const auto& bounds=shape(g);
        const float cp=std::cos(g.pitch);
        float contactHeight=floorAt(ground,g.x,g.z)+std::abs(cp*std::sin(g.roll))*bounds.halfX
            +std::abs(cp*std::cos(g.roll))*bounds.halfY+std::abs(std::sin(g.pitch))*bounds.halfZ;
        if (g.y<=contactHeight) {
            g.y=contactHeight;
            g.vy=g.vy<-.8f ? -g.vy*.24f : 0.f;
            const float drag=std::exp(-8.f*dt);
            g.vx*=drag; g.vz*=drag; g.spin*=drag; g.tumble*=drag;
        }
    }
    std::erase_if(gibs,[](const Gib& g){return g.life<=0;});
    for (auto& p:windshield) { p.strength-=dt*.15f; p.y-=dt*.012f; }
    std::erase_if(windshield,[](const GlassSplash& p){return p.strength<=0;});
    for (auto& p:tracks) p.life-=dt;
    std::erase_if(tracks,[](const TireTrack& p){return p.life<=0;});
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

void Mayhem::runover(Actor& target,float vx,float vz,float speed,GroundSampler ground) {
    target.active=false;
    int bonus=20+int(std::min(40.f,speed)*2);
    ++score.kills;
    score.killPoints+=100;
    score.gorePoints+=bonus;
    announce("RUNOVER",100+bonus);
    burst(EffectKind::Splat,target.x,target.z,0,0,1);
    burst(EffectKind::Gore,target.x,target.z,vx,vz,14);
    float floor=floorAt(ground,target.x,target.z);
    const V2 right{std::cos(target.yaw),-std::sin(target.yaw)};
    const V2 forward{-right.z,right.x};
    auto part=[&](GibKind kind,bool rightSide) {
        if (gibs.size()>=96) gibs.erase(gibs.begin());
        Gib p{};
        p.kind=kind; p.pedestrian=target.pedestrian; p.rightSide=rightSide;
        const auto& bounds=shape(p);
        p.x=target.x+right.x*bounds.x+forward.x*bounds.z;
        p.y=floor+bounds.y;
        p.z=target.z+right.z*bounds.x+forward.z*bounds.z;
        float scatter=kind==GibKind::Torso?2.4f:4.5f;
        p.vx=vx*.23f+(random()-.5f)*scatter; p.vz=vz*.23f+(random()-.5f)*scatter;
        p.vy=2.f+random()*3.f; p.yaw=target.yaw; p.spin=(random()-.5f)*11.f;
        p.tumble=(random()-.5f)*11.f; p.life=7.f+random()*2;
        gibs.push_back(p);
    };
    part(GibKind::Head,false); part(GibKind::Torso,false);
    for (bool rightSide:{false,true}) {
        part(GibKind::Arm,rightSide); part(GibKind::Leg,rightSide);
    }
}

void Mayhem::alertWitnesses(const Actor& victim,std::span<const WorldBox> walls) {
    for (auto& witness:actors) {
        if (!witness.active || witness.kind!=ActorKind::Pedestrian) continue;
        const float dx=victim.x-witness.x,dz=victim.z-witness.z;
        const float range=std::hypot(dx,dz);
        if (range>24.f) continue;
        const float facing=dx*std::sin(witness.yaw)+dz*std::cos(witness.yaw);
        if (range>7.f && facing<-.20f*range) continue;
        if (!clearPath({witness.x,witness.z},{victim.x,victim.z},walls,0)) continue;
        witness.threatX=victim.x; witness.threatZ=victim.z;
        witness.escapeBias=(random()-.5f)*1.45f;
        witness.panicTime=2.8f+random()*1.7f;
    }
}

void Mayhem::splashGlass(float across) {
    for (int i=0;i<5;++i) {
        if (windshield.size()>=20) windshield.erase(windshield.begin());
        windshield.push_back({std::clamp(across*.48f+(random()-.5f)*.7f,-.89f,.89f),
                              -.22f+random()*.44f,.035f+random()*.09f,.62f+random()*.38f});
    }
}

void Mayhem::tireBlood(const Car& car,float oldX,float oldZ,float dt,GroundSampler ground) {
    const V2 front{std::sin(car.yaw),std::cos(car.yaw)}, right{front.z,-front.x};
    const bool teleported=std::hypot(car.x-oldX,car.z-oldZ)>5.f;
    for (size_t i=0;i<tires.size();++i) {
        auto& wheel=tires[i];
        const V2 offset=right*(i%2?.78f:-.78f)+front*(i<2?1.32f:-1.32f);
        const V2 p=V2{car.x,car.z}+offset;
        const float gap=std::hypot(p.x-wheel.x,p.z-wheel.z);
        wheel.ink=std::max(0.f,wheel.ink-dt*.017f);
        const bool onRoad=!car.airborne && car.wheels[i].grounded;
        if (teleported || gap>4.5f || !onRoad) wheel.connected=false;
        if (!onRoad) continue;
        // A wheel on a launch deck can leave an existing mark on the deck,
        // but cannot pick up a pool on the street below.
        if (car.wheels[i].previousHeight<=floorAt(ground,p.x,p.z)+.24f) {
            for (const auto& blood:effects) {
                if (blood.kind!=EffectKind::Splat) continue;
                const float dx=p.x-blood.x,dz=p.z-blood.z;
                float radius=blood.size+.14f;
                if (dx*dx+dz*dz<radius*radius) wheel.ink=1.f;
            }
        }
        if (!wheel.connected || wheel.ink<=0) {
            wheel.x=p.x; wheel.z=p.z; wheel.connected=wheel.ink>0;
        } else if (gap>=.38f) {
            if (tracks.size()>=640) tracks.erase(tracks.begin());
            tracks.push_back({wheel.x,wheel.z,p.x,p.z,.19f,wheel.ink,14.f});
            wheel.ink=std::max(0.f,wheel.ink-gap*.075f);
            wheel.x=p.x; wheel.z=p.z;
        }
    }
}

void Mayhem::terrainCrash(Car& car,float closing,float nx,float nz) {
    if (car.damage.totalled || wallCooldown>0.f || closing<11.f) return;
    const bool cliff=std::hypot(nx,nz)>.8f;
    const Body chassis=body(car,car.x,car.z,playerMass);
    V2 toward{-nx,-nz};
    if (std::hypot(nx,nz)<.12f) {
        toward=std::abs(car.pitch)>=std::abs(car.roll)
            ? chassis.front*(car.pitch>0?-1.f:1.f) : chassis.right*(car.roll>0?-1.f:1.f);
    }
    dent(chassis,toward,(closing-6.f)*1.65f);
    terrainLoss=car.damage.integrity<=0.f;
    ++score.terrainCrashes;
    crash(car.x,car.z,closing,cliff?"CLIFF IMPACT":"HARD LANDING");
    wallCooldown=.8f;
}

void Mayhem::waterSplash(const Car& car,float depth,float impactSpeed) {
    const size_t count=std::clamp(int(7.f+impactSpeed*.6f),7,36);
    if (effects.size()+count>particleLimit) effects.erase(effects.begin(),effects.begin()+(effects.size()+count-particleLimit));
    const auto first=effects.size();
    burst(EffectKind::Spray,car.x,car.z,car.vx,car.vz,int(count));
    for (size_t i=first;i<effects.size();++i) {
        auto& p=effects[i];
        p.y=depth+.04f;
        p.vy+=std::min(5.f,impactSpeed*.17f);
        p.vx*=1.6f; p.vz*=1.6f;
    }
}

void Mayhem::flood(Car& car) {
    if (car.damage.totalled) return;
    car.damage.integrity=0; car.damage.totalled=car.damage.flooded=true;
    ++score.riverWrecks; ++score.crashes;
    latest="RIVER WRECK"; noticeTime=2.2f;
}

void Mayhem::resetVehicleEffects() {
    tires={};
    burnoutClock=smokeClock=wallCooldown=0.f;
    burning=terrainLoss=false;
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
    if (impact>=4.f)
        dent(body(car,oldX,oldZ,playerMass),{-h.nx,-h.nz},impact*.82f);
    if (impact >= 6.f && wallCooldown <= 0.f) {
        float side = h.nx*std::cos(car.yaw) - h.nz*std::sin(car.yaw);
        car.roll = std::clamp(car.roll - side*impact*.014f, -.34f, .34f);
        car.yawRate += side * std::min(1.4f, impact*.05f);
        ++score.wallCrashes;
        crash(car.x-h.nx, car.z-h.nz, impact, "WALL CRASH");
        wallCooldown = .7f;
    }
    return true;
}

void Mayhem::burnout(const Car& car, float dt) {
    if (car.damage.integrity<=0 || car.airborne || car.wheelspin < .65f || std::hypot(car.vx, car.vz) > 8.f) {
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

void Mayhem::resolveExplosions(Car& car,GroundSampler ground,std::span<const WorldBox> walls) {
    // Process only newly emitted blasts. A neighbouring weakened car can append
    // another blast this tick. Each chassis latches once, bounding the cascade.
    const size_t firstNew=explosions.size();
    int trafficBonus=0;
    bool playerLost=false;
    auto detonate=[&](Damage& damage,float x,float y,float z,bool player) {
        if (damage.totalled || damage.integrity>0.f) return;
        damage.totalled=true;
        explosions.push_back({x,y,z,0,8.f,player});
        ++score.explosions;
        if (!player) {
            ++score.trafficTotalled;
            const int bonus=300*std::max(1,score.chain);
            score.crashPoints+=bonus;
            trafficBonus+=bonus;
        } else {
            playerLost=true;
        }
    };
    auto trafficLoss=[&](Actor& a) {
        if (a.damage.integrity>0 || a.damage.totalled) return;
        if (!a.wrecked) {
            ++score.takedowns;
            crash(a.x,a.z,8.f,"TAKEDOWN");
        }
        a.loose=a.wrecked=true;
        detonate(a.damage,a.x,floorAt(ground,a.x,a.z)+.75f,a.z,false);
    };
    detonate(car.damage,car.x,car.y+.75f,car.z,true);
    for (Actor& a:actors)
        if (a.active && a.kind==ActorKind::Traffic) trafficLoss(a);

    for (size_t i=firstNew;i<explosions.size();++i) {
        const Explosion e=explosions[i];
        auto impulse=[&](Body b,float y) {
            const float dx=b.x-e.x,dz=b.z-e.z,dy=y-e.y;
            const float horizontal=std::hypot(dx,dz),distance=std::hypot(horizontal,dy);
            if (distance>=e.radius || !clearPath({e.x,e.z},{b.x,b.z},walls,0)) return 0.f;
            const V2 away=horizontal>.01f?V2{dx/horizontal,dz/horizontal}:V2{0,1};
            const float kick=12.f*(1-distance/e.radius)*std::clamp(1200.f/b.mass,.65f,1.8f);
            b.vx+=away.x*kick; b.vz+=away.z*kick;
            b.spin=std::clamp(b.spin+dot(b.right,away)*kick*.16f,-7.f,7.f);
            dent(b,away*-1.f,kick);
            return kick;
        };
        if (!car.damage.totalled) {
            impulse(body(car,car.x,car.z,playerMass),car.y+.75f);
            detonate(car.damage,car.x,car.y+.75f,car.z,true);
        }
        for (Actor& a:actors) {
            if (!a.active || a.damage.totalled ||
                (a.kind!=ActorKind::Traffic && a.kind!=ActorKind::Breakable && a.kind!=ActorKind::Obstacle)) continue;
            const float kick=impulse(body(a),floorAt(ground,a.x,a.z)+a.height*.5f);
            if (kick<=0) continue;
            a.loose=true;
            if (a.kind==ActorKind::Breakable && kick>=2.4f) {
                a.active=false;
                crash(a.x,a.z,kick,"BLAST SMASH");
            } else if (kick>=6.f && !a.wrecked) {
                a.wrecked=true;
                if (a.kind==ActorKind::Traffic) ++score.takedowns;
                crash(a.x,a.z,kick,"BLAST PILEUP");
            }
            if (a.kind==ActorKind::Traffic) trafficLoss(a);
        }
    }
    // A secondary smashed crate must not hide the total-loss result this tick.
    if(playerLost) { latest=terrainLoss?"CLIFF WRECK":"CAR TOTALLED"; noticeTime=2.2f; }
    else if(trafficBonus) announce("TRAFFIC TOTALLED",trafficBonus);
    terrainLoss=false;
    // Preserve all physical impulses even if a custom district detonates many
    // vehicles together. Rendering needs at most the most recent 32 fireballs.
    if (explosions.size()>32) explosions.erase(explosions.begin(),explosions.end()-32);
}

void Mayhem::step(Car& car,float previousX,float previousZ,float dt,
                  GroundSampler ground,std::span<const WorldBox> walls) {
    if (dt<=0) return;
    noticeTime=std::max(0.f,noticeTime-dt);
    wallCooldown=std::max(0.f,wallCooldown-dt);
    chainTime=std::max(0.f,chainTime-dt);
    if (!chainTime) score.chain=0;
    updateEffects(dt,ground);
    burnout(car,dt);
    const auto local=[&](const Actor& a) {
        return a.active && (simulationRadius<=0 ||
            (std::abs(car.x-a.x)<=simulationRadius && std::abs(car.z-a.z)<=simulationRadius));
    };
    for (Actor& a:actors) {
        a.previousX=a.x; a.previousZ=a.z;
        if (!local(a)) continue;
        if (!a.loose) {
            if (a.kind==ActorKind::Pedestrian && a.panicTime>0) flee(a,dt,walls);
            else patrol(a,dt);
            continue;
        }
        if (isRoadside(a.kind)) {
            a.bend=std::min(1.54f,a.bend+dt*(2.5f+2.f*a.bend));
            a.halfLength=a.baseWidth+.5f*a.poleHeight*std::sin(a.bend);
            a.height=std::max(2.f*a.baseWidth,a.poleHeight*std::cos(a.bend));
        }
        a.x+=a.vx*dt; a.z+=a.vz*dt;
        a.yaw+=a.spin*dt;
        float drag=std::exp(-(a.kind==ActorKind::Traffic?.92f:1.55f)*dt);
        a.vx*=drag; a.vz*=drag; a.spin*=drag;
        a.wallTime=std::max(0.f,a.wallTime-dt);
        if (std::hypot(a.vx,a.vz)<.12f) { a.vx=a.vz=0; continue; }

        Body moving=body(a);
        float extentX=moving.extent({1,0}),extentZ=moving.extent({0,1});
        for (const auto& w:walls) {
            if (w.maxX<std::min(a.previousX,a.x)-extentX || w.minX>std::max(a.previousX,a.x)+extentX ||
                w.maxZ<std::min(a.previousZ,a.z)-extentZ || w.minZ>std::max(a.previousZ,a.z)+extentZ) continue;
            const float cx=(w.minX+w.maxX)*.5f,cz=(w.minZ+w.maxZ)*.5f;
            Contact h=contact(a.previousX-cx,a.previousZ-cz,a.x-cx,a.z-cz,
                              (w.maxX-w.minX)*.5f+extentX,(w.maxZ-w.minZ)*.5f+extentZ);
            if (!h.hit()) continue;
            float closing=-(a.vx*h.nx+a.vz*h.nz);
            auto center=moving.center(h.fraction);
            a.x=center.x+h.nx*(h.penetration+.015f);
            a.z=center.z+h.nz*(h.penetration+.015f);
            if (closing<=0) continue;
            a.vx=(a.vx+h.nx*closing*1.35f)*.90f;
            a.vz=(a.vz+h.nz*closing*1.35f)*.90f;
            if (closing>5.f && !a.wallTime) {
                dent(moving,{-h.nx,-h.nz},closing*.9f);
                crash(a.x,a.z,closing,"WRECK IMPACT");
                a.wallTime=.55f;
            }
        }
    }

    auto strike=[&](Body mover,Actor& target,bool direct) {
        Body receiver=body(target);
        Contact h=sweep(mover,receiver);
        if (!h.hit()) return;
        const V2 n{h.nx,h.nz};
        const V2 contactCenter=mover.center(h.fraction),targetCenter=receiver.center(h.fraction);
        const float base=floorAt(ground,targetCenter.x,targetCenter.z);
        if (direct) {
            // The car origin is at tire contact height. Include pitch and roll at
            // the bumper or sill that reaches the other actor first.
            const V2 displacement=targetCenter-contactCenter;
            float localZ=std::clamp(dot(displacement,mover.front),-carLength,carLength);
            float localX=std::clamp(dot(displacement,mover.right),-carWidth,carWidth);
            float underside=car.y-(1.f-h.fraction)*car.verticalSpeed*dt
                + std::sin(car.pitch)*localZ + std::sin(car.roll)*localX;
            if (underside>base+target.height || underside+1.5f<base) return;
        }
        float closing=-dot(V2{mover.vx-target.vx,mover.vz-target.vz},n);
        if (target.kind==ActorKind::Pedestrian) {
            if (closing<4.f) return;
            runover(target,mover.vx,mover.vz,closing,ground);
            alertWitnesses(target,walls);
            const V2 location=targetCenter-contactCenter;
            const float across=dot(location,mover.right),ahead=dot(location,mover.front);
            if (direct && -dot(n,mover.front)>.68f && ahead>0 && ahead<carLength+.6f
                && std::abs(across)<1.07f && dot(V2{mover.vx,mover.vz},mover.front)>5.f)
                splashGlass(across);
            return;
        }

        if (isRoadside(target.kind) && !target.loose) {
            const float energy=.5f*mover.mass*std::max(0.f,closing)*std::max(0.f,closing);
            const float shearEnergy=target.mass*1250.f*(1.f-.35f*target.bend);
            if (energy<shearEnergy) {
                receiver.mass=0; // The footing holds until its fasteners shear.
                const float speed=collide(mover,receiver,h,dt);
                if (speed>1.5f && energy>900.f) {
                    target.bendYaw=std::atan2(-n.x,-n.z)-target.yaw;
                    target.bend=std::min(.82f,target.bend+.05f+.48f*energy/shearEnergy);
                    if (!target.wrecked && speed>3.5f) {
                        target.wrecked=true; crash(target.x,target.z,speed,"POST BENT");
                    }
                }
                return;
            }
            const float speed=collide(mover,receiver,h,dt);
            target.bendYaw=std::atan2(-n.x,-n.z)-target.yaw;
            target.bend=std::max(.18f,target.bend);
            target.loose=target.wrecked=true;
            const float offset=.5f*target.poleHeight*std::sin(target.bend);
            target.x-=n.x*offset; target.z-=n.z*offset;
            target.previousX=target.x; target.previousZ=target.z;
            crash(target.x,target.z,speed,target.kind==ActorKind::Lamp?"LAMP DOWN":"SIGN DOWN");
            return;
        }

        float severity=collide(mover,receiver,h,dt);
        if (severity<.35f) return;
        target.loose=true;
        if (target.kind==ActorKind::Breakable && severity>=2.4f) {
            target.active=false;
            crash(target.x,target.z,severity,direct?"SMASH":"CHAIN SMASH");
        } else if (severity>=6.f && !target.wrecked) {
            target.wrecked=true;
            if (target.kind==ActorKind::Traffic) ++score.takedowns;
            crash(target.x,target.z,severity,direct?(target.kind==ActorKind::Traffic?"TAKEDOWN":"OBSTACLE HIT"):"PILEUP");
        }
        if (direct && severity>=4.f)
            car.roll=std::clamp(car.roll-dot(n,mover.right)*severity*.013f,-.35f,.35f);
    };

    Body player=body(car,previousX,previousZ,playerMass);
    for (Actor& a:actors) if (local(a)) strike(player,a,true);
    // Only vehicles or objects set in motion by the player start scoring chains.
    // Once two bodies are loose, process the unordered pair once per tick.
    for (size_t i=0;i<actors.size();++i) {
        Actor& a=actors[i];
        if (!a.loose || !local(a)) continue;
        for (size_t j=0;j<actors.size();++j) {
            Actor& other=actors[j];
            if (i==j || (other.loose && j<i) || !local(other)) continue;
            strike(body(a),other,false);
        }
    }
    resolveExplosions(car,ground,walls);
    tireBlood(car,previousX,previousZ,dt,ground);
}
}
