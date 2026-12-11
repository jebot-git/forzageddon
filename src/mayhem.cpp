#include "mayhem.hpp"
#include "driving.hpp"
#include "collision.hpp"
#include "traffic.hpp"
#include "vehicle_contact.hpp"
#include "pedestrian_contact.hpp"
#include "roster.hpp"
#include "world.hpp"
#include "region.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fz {
struct TrafficPath {
    struct Knot { RoadPoint position; float distance,yaw,speedLimit,sectionLimit; };
    std::vector<Knot> knots;
    float loopDistance{};
    std::vector<float> arrivals;
};

namespace {
constexpr float carWidth = .92f, carLength = 1.94f; // Half extents in metres
constexpr int particleLimit = 384;

struct Contact {
    float fraction, nx, nz;
    float penetration{};
    bool located{};
    RoadPoint point{};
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

struct Footprint {
    V2 old,now,right,front;
    float hw,hl;
    float extent(V2 axis) const { return hw*std::abs(dot(right,axis))+hl*std::abs(dot(front,axis)); }
};

struct Body {
    float &x,&z,&vx,&vz,&spin;
    V2 old,right,front;
    float hw,hl,mass;
    Damage& damage;
    float crushTolerance;
    Footprint footprint() const { return {old,{x,z},right,front,hw,hl}; }
    float extent(V2 axis) const { return footprint().extent(axis); }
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

Contact sweep(const Footprint& a,const Footprint& b) {
    const V2 start=a.old-b.old,travel=(a.now-b.now)-start;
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

Contact sweepWall(const Body& mover,const WorldBox& box,std::span<const RoadPoint> outline={}) {
    const V2 center{(box.minX+box.maxX)*.5f,(box.minZ+box.maxZ)*.5f};
    if(!outline.empty()) {
        float w=(box.maxX-box.minX)*.5f,l=(box.maxZ-box.minZ)*.5f;
        const RoadPoint corners[]{{-w,-l},{w,-l},{w,l},{-w,l}};
        const MovingOutline vehicle{outline,{mover.old.x,mover.old.z},{mover.x,mover.z},mover.right.x,mover.front.x};
        const RoadPoint c{center.x,center.z};
        const auto h=sweepVehicles(vehicle,{corners,c,c,1,0});
        return {h.fraction,h.nx,h.nz,h.penetration,true,h.point};
    }
    return sweep(mover.footprint(),{center,center,{1,0},{0,1},(box.maxX-box.minX)*.5f,(box.maxZ-box.minZ)*.5f});
}

Contact sweepTraffic(const Body& a,const Body& b,const Actor* wreck,const Actor& target,const Car& player) {
    // The full player's furthest stock bumper is under 3.5m from its origin.
    const float radius=(wreck?std::hypot(a.hw,a.hl):3.5f)+std::hypot(b.hw,b.hl)+.01f;
    const V2 start=a.old-b.old,end{a.x-b.x,a.z-b.z};
    if(std::min(start.x,end.x)>radius || std::max(start.x,end.x)<-radius ||
       std::min(start.z,end.z)>radius || std::max(start.z,end.z)<-radius)return {2,0,0};
    auto rectangle=[](const Body& body) {
        return std::array<RoadPoint,4>{{{-body.hw,-body.hl},{body.hw,-body.hl},{body.hw,body.hl},{-body.hw,body.hl}}};
    };
    const auto ra=rectangle(a),rb=rectangle(b);
    TrafficContour sa,sb;
    auto pa=!wreck?playerOutline(player.modelIndex):wreck->kind==ActorKind::Traffic
        ?trafficContactOutline(wreck->trafficVariant,wreck->damage,sa):std::span<const RoadPoint>(ra);
    auto pb=target.kind==ActorKind::Traffic?trafficContactOutline(target.trafficVariant,target.damage,sb):std::span<const RoadPoint>(rb);
    auto motion=[](const Body& body,std::span<const RoadPoint> points) {
        return MovingOutline{points,{body.old.x,body.old.z},{body.x,body.z},body.right.x,body.front.x};
    };
    auto hit=sweepVehicles(motion(a,pa),motion(b,pb));
    return {hit.fraction,hit.nx,hit.nz,hit.penetration,true,hit.point};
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
    const V2 point{h.point.x,h.point.z};
    const V2 ra=h.located?point-ca:t*(middle-ta)-n*a.extent(n);
    const V2 rb=h.located?point-cb:t*(middle-tb)+n*b.extent(n);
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

Contact pedestrianStrike(const Body& mover,const Actor& ped,const Actor* wreck,const Car& player,
                         float dt,GroundSampler ground) {
    const V2 from=mover.old-V2{ped.previousX,ped.previousZ},to={mover.x-ped.x,mover.z-ped.z};
    const auto speed=V2{mover.vx-ped.vx,mover.vz-ped.vz};
    if(dot(speed,speed)<16.f || std::min(from.x,to.x)>5.f || std::max(from.x,to.x)<-5.f ||
       std::min(from.z,to.z)>5.f || std::max(from.z,to.z)<-5.f) return {2,0,0};
    const RoadPoint corners[]={{-mover.hw,-mover.hl},{mover.hw,-mover.hl},{mover.hw,mover.hl},{-mover.hw,mover.hl}};
    TrafficContour scratch;
    std::span<const RoadPoint> hull=corners;
    float startY,finishY,height,pitch=0.f,roll=0.f;
    if(!wreck) {
        hull=playerOutline(player.modelIndex);
        finishY=player.y;startY=finishY-player.verticalSpeed*dt;
        height=playerRoofHeight(player.modelIndex)+bodyLift(player.setup,player.tune);
        pitch=player.pitch;roll=player.roll;
    } else if(wreck->kind==ActorKind::Traffic) {
        hull=trafficContactOutline(wreck->trafficVariant,wreck->damage,scratch);
        const auto start=trafficPoseAt(*wreck,mover.old.x,mover.old.z,ground);
        const auto end=trafficPoseAt(*wreck,mover.x,mover.z,ground);
        startY=start.y;finishY=end.y;pitch=end.pitch;roll=end.roll;height=wreck->height;
    } else {
        startY=floorAt(ground,mover.old.x,mover.old.z);finishY=floorAt(ground,mover.x,mover.z);
        height=wreck->height;
    }
    const MovingOutline vehicle{hull,{mover.old.x,mover.old.z},{mover.x,mover.z},mover.right.x,mover.front.x};
    const auto h=sweepPedestrian(vehicle,startY,finishY,height,pitch,roll,ped,
        floorAt(ground,ped.previousX,ped.previousZ),floorAt(ground,ped.x,ped.z));
    return {h.fraction,h.nx,h.nz,h.penetration,true,h.point};
}

struct HeightRange { float bottom,top; };

// Bound the mesh in world Y at the instant its swept footprint reaches another actor.
// On a bank the high and low ends of a wreck can both be far from its center height.
HeightRange actorHeightRange(const Actor& actor,V2 center,GroundSampler ground) {
    if(actor.kind!=ActorKind::Traffic) {
        const float base=floorAt(ground,center.x,center.z);
        return {base,base+actor.height};
    }
    const auto pose=trafficPoseAt(actor,center.x,center.z,ground);
    const float cosPitch=std::cos(pose.pitch);
    const float rise=std::abs(std::sin(pose.pitch))*actor.halfLength+
                     std::abs(cosPitch*std::sin(pose.roll))*actor.halfWidth;
    return {pose.y-rise,pose.y+rise+cosPitch*std::cos(pose.roll)*actor.height};
}

constexpr float trafficBrake=3.f,trafficAcceleration=2.f;

std::shared_ptr<TrafficPath> prepareTrafficPath(std::span<const RoadPoint> road,size_t loopStart,
                                                      float lane,float speed,float halfLength) {
    auto route=std::make_shared<TrafficPath>();
    const auto node=[&](size_t i) {return V2{road[i].x,road[i].z};};
    auto unit=[](V2 p) {return p*(1.f/std::hypot(p.x,p.z));};
    auto left=[](V2 p) {return V2{-p.z,p.x};};
    auto add=[&](V2 position,V2 direction,float limit) {
        const float yaw=std::atan2(direction.x,direction.z);
        float metres=0;
        if(!route->knots.empty()) {
            auto& prev=route->knots.back();
            const float length=std::hypot(position.x-prev.position.x,position.z-prev.position.z);
            if(length<.002f) {prev.speedLimit=std::min(prev.speedLimit,limit);return;}
            metres=prev.distance+length;
            const float angle=std::abs(std::remainder(yaw-prev.yaw,2.f*iron::pi));
            // Enforce a steering-rate cap even for very short OSM links.
            if(angle>.001f) prev.sectionLimit=std::min(speed,2.1f*length/angle);
            prev.speedLimit=std::min(prev.speedLimit,prev.sectionLimit);
            limit=std::min(limit,prev.sectionLimit);
        }
        route->knots.push_back({{position.x,position.z},metres,yaw,std::min(speed,limit),speed});
    };
    // Anchors on straight sections preserve the spawn heading and the seam of
    // a closed drive. Corner knots carry the tangent of the lane centreline.
    const V2 first=unit(node(1)-node(0));
    add(node(0)+left(first)*lane,first,speed);
    for(size_t i=1;i+1<road.size();++i) {
        const V2 center=node(i);
        const V2 from=center-node(i-1),to=node(i+1)-center;
        const float incomingLength=std::hypot(from.x,from.z),outgoingLength=std::hypot(to.x,to.z);
        const V2 incoming=from*(1.f/incomingLength),outgoing=to*(1.f/outgoingLength);
        const float alignment=std::clamp(dot(incoming,outgoing),-1.f,1.f);
        if(alignment>.99995f || i==loopStart) {
            add(center+left(outgoing)*lane,outgoing,speed);
            if(i==loopStart) route->loopDistance=route->knots.back().distance;
            continue;
        }
        if(alignment<-.9999f) {
            // A dead end turns into the opposite lane before the road stops.
            const float radius=std::max(.65f,lane);
            const float setback=std::min(radius+halfLength+.25f,.8f*std::min(incomingLength,outgoingLength));
            const V2 hub=center-incoming*setback,side=left(incoming);
            const float limit=std::sqrt(2.5f*radius);
            for(int j=0;j<=16;++j) {
                const float a=iron::pi*j/16.f;
                add(hub+incoming*(radius*std::sin(a))+side*(radius*std::cos(a)),
                    incoming*std::cos(a)-side*std::sin(a),limit);
            }
            continue;
        }
        const float bend=std::acos(alignment),slope=std::tan(bend*.5f);
        const float trim=std::min({5.f,.4f*incomingLength,.4f*outgoingLength});
        const float cornerLane=std::min(lane,.65f*trim/slope);
        const V2 in=center-incoming*trim+left(incoming)*cornerLane;
        const V2 out=center+outgoing*trim+left(outgoing)*cornerLane;
        const V2 intersection=center+(left(incoming)+left(outgoing))*(cornerLane/(1.f+alignment));
        const float arcFactor=(4.f/3.f)*std::tan(bend*.25f)/slope;
        const float entry=dot(intersection-in,incoming),exit=dot(out-intersection,outgoing);
        const V2 firstControl=in+incoming*(arcFactor*entry),secondControl=out-outgoing*(arcFactor*exit);
        const float limit=std::sqrt(2.5f*std::max(.35f,std::min(entry,exit)/slope));
        const int steps=std::max(3,int(std::ceil(bend*5)));
        for(int j=0;j<=steps;++j) {
            const float t=float(j)/steps,u=1.f-t;
            add(in*(u*u*u)+firstControl*(3*u*u*t)+secondControl*(3*u*t*t)+out*(t*t*t),
                unit((firstControl-in)*(u*u)+(secondControl-firstControl)*(2*u*t)+(out-secondControl)*(t*t)),limit);
        }
    }
    const size_t last=road.size()-1;
    const V2 lastDirection=unit(node(last)-node(last-1));
    add(node(last)+left(lastDirection)*lane,lastDirection,speed);
    const auto loop=std::lower_bound(route->knots.begin(),route->knots.end(),route->loopDistance,
                                    [](const auto& knot,float metres){return knot.distance<metres;});
    // Brake before each bend. A second sweep carries its speed limit across
    // the loop seam, including a bend immediately after the repeated anchor.
    for(int pass=0;pass<2;++pass) {
        route->knots.back().speedLimit=std::min(route->knots.back().speedLimit,loop->speedLimit);
        for(size_t i=route->knots.size()-1;i>0;--i) {
            const auto& ahead=route->knots[i];
            auto& here=route->knots[i-1];
            here.speedLimit=std::min(here.speedLimit,std::sqrt(ahead.speedLimit*ahead.speedLimit+
                                                              2.f*trafficBrake*(ahead.distance-here.distance)));
        }
    }
    return route;
}

void driveTraffic(Actor& a,float dt) {
    const auto& path=*a.trafficPath;
    auto segment=[&](float metres) {
        const auto following=std::upper_bound(path.knots.begin(),path.knots.end()-1,metres,
                                              [](float d,const auto& knot){return d<knot.distance;});
        return std::pair{following-1,following};
    };
    auto limit=[&](float metres) {
        auto [from,to]=segment(metres);
        const float depart=from->speedLimit*from->speedLimit+2.f*trafficAcceleration*(metres-from->distance);
        const float arrive=to->speedLimit*to->speedLimit+2.f*trafficBrake*(to->distance-metres);
        return std::min(from->sectionLimit,std::sqrt(std::min(depart,arrive)));
    };
    const float previousSpeed=dt==0?limit(a.patrolDistance):std::hypot(a.vx,a.vz);
    float speed=std::min(previousSpeed+trafficAcceleration*dt,limit(a.patrolDistance));
    a.patrolDistance+=speed*dt;
    const float end=path.knots.back().distance;
    if(a.patrolDistance>=end)
        a.patrolDistance=path.loopDistance+std::fmod(a.patrolDistance-path.loopDistance,end-path.loopDistance);
    auto [from,to]=segment(a.patrolDistance);
    const float t=(a.patrolDistance-from->distance)/(to->distance-from->distance);
    a.x=std::lerp(from->position.x,to->position.x,t);
    a.z=std::lerp(from->position.z,to->position.z,t);
    a.yaw=from->yaw+std::remainder(to->yaw-from->yaw,2.f*iron::pi)*t;
    speed=std::min(speed,limit(a.patrolDistance));
    a.vx=std::sin(a.yaw)*speed; a.vz=std::cos(a.yaw)*speed;
}

void placeClockedRival(Actor& a,float seconds) {
    const auto& path=*a.trafficPath;
    const auto& times=path.arrivals;
    const float t=std::fmod(seconds+a.raceOffsetTime,times.back());
    const size_t j=std::upper_bound(times.begin(),times.end()-1,t)-times.begin();
    const float fraction=(t-times[j-1])/(times[j]-times[j-1]);
    const auto& from=path.knots[j-1];
    const auto& to=path.knots[j];
    a.patrolDistance=std::lerp(from.distance,to.distance,fraction);
    driveTraffic(a,0.f);
    const float speed=(to.distance-from.distance)/(times[j]-times[j-1]);
    a.vx=std::sin(a.yaw)*speed;a.vz=std::cos(a.yaw)*speed;
}
void patrol(Actor& a, float dt) {
    if(a.trafficPath) {driveTraffic(a,dt);return;}
    if(a.speed<=0.f) return;
    float dx = a.endX - a.startX, dz = a.endZ - a.startZ;
    float length = std::hypot(dx, dz);
    if (length <= .001f) return;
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

bool seesThreat(V2 from,V2 to,GroundSampler ground,std::span<const WorldBox> walls) {
    if(!clearPath(from,to,walls,0)) return false;
    if(!ground)return true;
    const V2 gap=to-from;
    const int steps=int(std::ceil(std::hypot(gap.x,gap.z)/5.f));
    if(steps<=1)return true;
    const float eye=ground(from.x,from.z)+1.55f,target=ground(to.x,to.z)+1.f;
    for(int i=1;i<steps;++i) {
        const float t=float(i)/steps;
        if(ground(from.x+gap.x*t,from.z+gap.z*t)>.1f+std::lerp(eye,target,t))return false;
    }
    return true;
}

void approachingCar(Actor& a,const Car& car,GroundSampler ground,std::span<const WorldBox> walls) {
    const V2 pos{a.x,a.z},origin{car.x,car.z},delta=pos-origin,velocity{car.vx,car.vz};
    const float speed2=dot(velocity,velocity),distance2=dot(delta,delta);
    if(speed2<64.f || distance2>38.f*38.f) return;
    const float arrival=dot(delta,velocity)/speed2;
    if(arrival<.10f || arrival>1.55f) return;
    const V2 nearest=origin+velocity*arrival,across=pos-nearest;
    if(dot(across,across)>2.7f*2.7f) return;
    const V2 facing{std::sin(a.yaw),std::cos(a.yaw)};
    if(distance2>100.f && dot(facing,delta)>.20f*std::sqrt(distance2)) return;
    if(car.y>floorAt(ground,car.x,car.z)+3.f || !seesThreat(pos,origin,ground,walls)) return;
    const V2 right{velocity.z/std::sqrt(speed2),-velocity.x/std::sqrt(speed2)};
    const float side=dot(across,right);
    const float sign=std::abs(side)>.18f?std::copysign(1.f,side):(a.outfit%2?1.f:-1.f);
    a.threatX=nearest.x-right.x*sign*2.f;
    a.threatZ=nearest.z-right.z*sign*2.f;
    a.escapeBias=(int(a.outfit%5)-2)*.10f;
    a.reactionTime=.21f+.035f*(a.outfit%5);
    a.panicTime=2.65f+.17f*(a.outfit%5);
}

void flee(Actor& a,float dt,std::span<const WorldBox> walls) {
    const float elapsed=std::min(dt,a.panicTime),reaction=std::min(elapsed,a.reactionTime);
    a.panicTime-=elapsed;a.reactionTime-=reaction;
    const float runningSeconds=elapsed-reaction;
    if(runningSeconds<=0) { a.vx=a.vz=0;return; }
    const V2 pos{a.x,a.z};
    const float away=std::atan2(a.x-a.threatX,a.z-a.threatZ)+a.escapeBias;
    const float speed=std::min(4.5f+.18f*(a.outfit%6),std::hypot(a.vx,a.vz)+11.f*runningSeconds);
    const float stride=runningSeconds*speed;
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
        if(offset==0.f && quality>=1.f) break;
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

unsigned pedestrianOutfit(float x,float z) {
    auto h=std::uint32_t(std::lround(x*4.f))*0x9e3779b9u+std::uint32_t(std::lround(z*4.f))*0x85ebca6bu;
    h^=h>>16;h*=0x7feb352du;h^=h>>15;
    return h%(8*6*5); // Clothing, hair and complexion select independently.
}

float pedestrianFrame(const Actor& a) {
    if(a.reactionTime>0.f || (a.panicTime>0.f && a.vx==0 && a.vz==0))return 3.f;
    if(a.panicTime>0.f)return 4.f+4.f*a.stridePhase;
    if(a.vx==0 && a.vz==0)return 2.f;
    return .5f+.5f*std::cos(a.stridePhase*(2.f*iron::pi));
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
    case ActorKind::Traffic: {
        const auto& spec=trafficSpec(actor.trafficVariant);
        actor.mass=carSpec(trafficLook(actor.trafficVariant).body).massKg;
        actor.halfWidth=.5f*spec.width;actor.halfLength=.5f*spec.length;actor.height=spec.height;
        break;
    }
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
        actor.outfit=pedestrianOutfit(x,z);
        actor.stridePhase=(actor.outfit%8+.5f)/8.f;
        actor.perceptionTime=.015f*(actor.outfit%8);
        actor.pedestrian=actors.size()%2?PedestrianStyle::Spectator:PedestrianStyle::Marshal;
        actor.mass=1; actor.halfWidth=actor.halfLength=.32f;
        actor.height=actor.pedestrian==PedestrianStyle::Marshal?1.78f:1.70f;
        break;
    }
    if(kind==ActorKind::Traffic && speed>0.f && std::hypot(endX-x,endZ-z)>.10f) {
        const float length=std::hypot(endX-x,endZ-z),lane=1.3f;
        const RoadPoint start{x+(endZ-z)*lane/length,z-(endX-x)*lane/length};
        const RoadPoint end{start.x+endX-x,start.z+endZ-z};
        const RoadPoint middle{(start.x+end.x)*.5f,(start.z+end.z)*.5f};
        const std::array road{start,middle,end,start,middle};
        actor.trafficPath=prepareTrafficPath(road,1,lane,speed,actor.halfLength);
    }
    patrol(actor, 0.f);
    return actors.emplace_back(std::move(actor));
}

Actor& Mayhem::addTraffic(std::span<const RoadPoint> road,size_t loopStart,float laneOffset,float speed,int variant,float gridDistance,bool raceRival) {
    const auto& spec=trafficSpec(variant);
    if(road.size()<3 || loopStart>=road.size()-1 || !(laneOffset>=0.f))
        throw std::invalid_argument("Invalid traffic route");
    const auto same=[](RoadPoint a,RoadPoint b) {return a.x==b.x && a.z==b.z;};
    if(!same(road.back(),road[loopStart]) || std::adjacent_find(road.begin(),road.end(),same)!=road.end())
        throw std::invalid_argument("Traffic route needs a continuous loop");
    const auto start=road.front(),end=road[1];
    const float cruise=std::max(speed,0.f);
    auto path=prepareTrafficPath(road,loopStart,laneOffset,cruise,.5f*spec.length);
    auto& a=add(ActorKind::Traffic,start.x,start.z,end.x,end.z,0.f);
    a.trafficVariant=variant;a.mass=carSpec(trafficLook(variant).body).massKg;
    a.halfWidth=spec.width*.5f;a.halfLength=spec.length*.5f;a.height=spec.height;
    a.speed=cruise;
    a.patrolDistance=std::clamp(gridDistance,0.f,path->knots.back().distance);
    a.raceRival=raceRival;
    if(raceRival){
        path->arrivals.resize(path->knots.size());
        for(size_t j=1;j<path->knots.size();++j){
            const auto& from=path->knots[j-1];const auto& to=path->knots[j];
            const float pace=std::max(.5f,std::min(from.sectionLimit,.5f*(from.speedLimit+to.speedLimit)));
            path->arrivals[j]=path->arrivals[j-1]+(to.distance-from.distance)/pace;
            if(from.distance<=a.patrolDistance && a.patrolDistance<=to.distance)
                a.raceOffsetTime=path->arrivals[j-1]+(a.patrolDistance-from.distance)/pace;
        }
    }
    a.trafficPath=std::move(path);
    driveTraffic(a,0.f);
    a.previousX=a.x; a.previousZ=a.z;
    return a;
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

void Mayhem::contactSound(ContactMaterial material,float x,float z,float severity) {
    recentContacts[contactCount++ % recentContacts.size()]={material,x,z,severity};
}

void Mayhem::crash(float x, float z, float severity, const char* label,ContactMaterial material) {
    contactSound(material,x,z,severity);
    ++score.crashes;
    if(awardMayhemPoints) {
        score.chain=(chainTime>0)?std::min(score.chain+1,8):1;
        chainTime=3.f;
        const int points=(40+int(severity*7.f))*score.chain;
        score.crashPoints+=points;
        announce(label,points);
    }
    burst(EffectKind::Spark, x,z, 0,0, 12);
    burst(EffectKind::Shard, x,z, 0,0, 7);
}

void Mayhem::runover(Actor& target,float vx,float vz,float speed,GroundSampler ground) {
    target.active=false;
    ++score.kills;
    if(awardMayhemPoints) {
        const int bonus=20+int(std::min(40.f,speed)*2);
        score.killPoints+=100;
        score.gorePoints+=bonus;
        announce("RUNOVER",100+bonus);
    }
    burst(EffectKind::Splat,target.x,target.z,0,0,1);
    burst(EffectKind::Gore,target.x,target.z,vx,vz,14);
    float floor=floorAt(ground,target.x,target.z);
    const V2 right{std::cos(target.yaw),-std::sin(target.yaw)};
    const V2 forward{-right.z,right.x};
    auto part=[&](GibKind kind,bool rightSide) {
        if (gibs.size()>=96) gibs.erase(gibs.begin());
        Gib p{};
        p.kind=kind; p.pedestrian=target.pedestrian; p.rightSide=rightSide;p.outfit=target.outfit;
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

void Mayhem::alertWitnesses(const Actor& victim,GroundSampler ground,std::span<const WorldBox> walls) {
    for (auto& witness:actors) {
        if (!witness.active || witness.kind!=ActorKind::Pedestrian) continue;
        const float dx=victim.x-witness.x,dz=victim.z-witness.z;
        const float range=std::hypot(dx,dz);
        if (range>46.f) continue;
        const float facing=dx*std::sin(witness.yaw)+dz*std::cos(witness.yaw);
        if (range>9.f && facing<-.20f*range) continue;
        if (!seesThreat({witness.x,witness.z},{victim.x,victim.z},ground,walls)) continue;
        witness.threatX=victim.x; witness.threatZ=victim.z;
        witness.escapeBias=(random()-.5f)*1.45f;
        if(witness.panicTime<=0.f)witness.reactionTime=.20f+.027f*(witness.outfit%6);
        witness.panicTime=3.8f+random()*1.65f;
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

bool Mayhem::raceContact(Car& car,float px,float pz,Car& peer,float dt){
    auto local=body(car,px,pz,playerMass);
    auto remote=body(peer,peer.x-peer.vx*dt,peer.z-peer.vz*dt,vehicleMass(peer.setup,peer.modelIndex));
    auto motion=[](const Body& b,int model){
        return MovingOutline{playerOutline(model),{b.old.x,b.old.z},{b.x,b.z},b.right.x,b.front.x};
    };
    const auto hit=sweepVehicles(motion(local,car.modelIndex),motion(remote,peer.modelIndex));
    if(hit.fraction>1.f)return false;
    const bool incoming=peer.vx*hit.nx+peer.vz*hit.nz>3.f;
    const bool intact=car.damage.integrity>0.f;
    Contact contact{hit.fraction,hit.nx,hit.nz,hit.penetration,true,hit.point};
    const float speed=collide(local,remote,contact,dt);
    if(speed>=5.f)crash(car.x,car.z,speed,"RACE CONTACT");
    return incoming && intact && car.damage.integrity<=0.f;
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
    contactSound(ContactMaterial::Water,car.x,car.z,impactSpeed);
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
    return wall(car,oldX,car.y,oldZ,{minX,minZ,maxX,maxZ});
}

bool Mayhem::wall(Car& car,float oldX,float oldY,float oldZ,const WorldBox& box) {
    const auto player=body(car,oldX,oldZ,playerMass);
    const Contact h=sweepWall(player,box);
    if (!h.hit()) return false;
    if(std::isfinite(box.topY)) {
        // Once the centre is over the roof, suspension and the swept skid
        // plate handle vertical support. A drop must never push a car all
        // the way to an exterior wall. Likewise let an overhanging car leave.
        if(h.fraction==0.f && (box.contains(oldX,oldZ) ||
           ((car.x-oldX)*h.nx+(car.z-oldZ)*h.nz>=0.f && h.penetration>0.f))) return false;
        const auto center=player.center(h.fraction);
        const float x=std::clamp(center.x,box.minX,box.maxX),z=std::clamp(center.z,box.minZ,box.maxZ);
        const V2 offset{x-center.x,z-center.z};
        const float bottom=std::lerp(oldY,car.y,h.fraction)+
            std::sin(car.pitch)*dot(offset,player.front)+std::sin(car.roll)*dot(offset,player.right);
        // The chassis origin follows the wheel contact plane. Allow its bump
        // travel above a supporting face while the wheel springs compress.
        if(bottom+.28f>=box.heightAt(x,z)) return false;
    }
    float impact = -(car.vx*h.nx + car.vz*h.nz);
    resolve(car, h, oldX,oldZ, 0,0);
    if (impact>=4.f)
        dent(player,{-h.nx,-h.nz},impact*.82f);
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
        if(awardMayhemPoints) {
            score.burnoutPoints+=25;
            announce("BURNOUT",25);
        }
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
            if(awardMayhemPoints) {
                const int bonus=300*std::max(1,score.chain);
                score.crashPoints+=bonus;
                trafficBonus+=bonus;
            }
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
        const auto pose=trafficPose(a,ground);
        detonate(a.damage,a.x,pose.y+.75f*std::cos(pose.pitch)*std::cos(pose.roll),a.z,false);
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
            float centerY=a.height*.5f;
            if(a.kind==ActorKind::Traffic) {
                const auto pose=trafficPose(a,ground);
                centerY=pose.y+centerY*std::cos(pose.pitch)*std::cos(pose.roll);
            } else centerY+=floorAt(ground,a.x,a.z);
            const float kick=impulse(body(a),centerY);
            if (kick<=0) continue;
            a.loose=true;
            if (a.kind==ActorKind::Breakable && kick>=2.4f) {
                a.active=false;
                crash(a.x,a.z,kick,"BLAST SMASH",a.courseProp==CourseProp::Cone?ContactMaterial::Plastic:ContactMaterial::Wood);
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
        if(raceClock>=0 && a.raceRival && a.active && !a.wrecked){
            a.loose=false;
            placeClockedRival(a,raceClock);
            continue;
        }
        if (!local(a)) {
            if (a.raceRival && !a.loose && a.active) patrol(a,dt);
            else if(a.cityTraffic && !a.loose && a.active) {
                // Keep city traffic flowing into neighbouring streets while
                // distant. Evaluate the route at most twice a second there.
                a.deferredPatrol+=dt;
                if(a.deferredPatrol>=.5f){patrol(a,a.deferredPatrol);a.deferredPatrol=0;}
            }
            continue;
        }
        if (!a.loose) {
            if(a.kind==ActorKind::Pedestrian) {
                a.perceptionTime=std::max(0.f,a.perceptionTime-dt);
                if(a.panicTime<=0.f && a.perceptionTime==0.f) {
                    approachingCar(a,car,ground,walls);a.perceptionTime=.11f;
                }
                if(a.panicTime>0.f)flee(a,dt,walls);else patrol(a,dt);
                const float stride=a.panicTime>0.f?2.45f:1.55f;
                a.stridePhase=std::fmod(a.stridePhase+std::hypot(a.x-a.previousX,a.z-a.previousZ)/stride,1.f);
            } else {
                patrol(a,dt+a.deferredPatrol);
                a.deferredPatrol=0;
            }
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
        TrafficContour wallScratch;
        for (const auto& w:walls) {
            if (w.maxX<std::min(a.previousX,a.x)-extentX || w.minX>std::max(a.previousX,a.x)+extentX ||
                w.maxZ<std::min(a.previousZ,a.z)-extentZ || w.minZ>std::max(a.previousZ,a.z)+extentZ) continue;
            const auto shape=a.kind==ActorKind::Traffic?trafficContactOutline(a.trafficVariant,a.damage,wallScratch):std::span<const RoadPoint>{};
            const Contact h=sweepWall(moving,w,shape);
            if (!h.hit()) continue;
            float closing=-(a.vx*h.nx+a.vz*h.nz);
            auto center=moving.center(h.fraction);
            if(ground && std::isfinite(w.topY) && ground(center.x,center.z)>w.heightAt(center.x,center.z)+.02f)
                continue;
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

    auto strike=[&](Body mover,Actor& target,const Actor* wreck) {
        const bool direct=!wreck;
        Body receiver=body(target);
        const bool vehicle=target.kind==ActorKind::Traffic || (wreck && wreck->kind==ActorKind::Traffic && target.kind!=ActorKind::Pedestrian);
        Contact h=target.kind==ActorKind::Pedestrian?pedestrianStrike(mover,target,wreck,car,dt,ground):
                  vehicle?sweepTraffic(mover,receiver,wreck,target,car):sweep(mover.footprint(),receiver.footprint());
        if (!h.hit()) return;
        const V2 n{h.nx,h.nz};
        const V2 contactCenter=mover.center(h.fraction),targetCenter=receiver.center(h.fraction);
        if(wreck && ground && target.kind!=ActorKind::Pedestrian) {
            const auto sourceHeight=actorHeightRange(*wreck,contactCenter,ground);
            const auto targetHeight=actorHeightRange(target,targetCenter,ground);
            if(sourceHeight.bottom>targetHeight.top || sourceHeight.top<targetHeight.bottom) return;
        }
        if (direct && target.kind!=ActorKind::Pedestrian) {
            // The car origin is at tire contact height. Include pitch and roll at
            // the bumper or sill that reaches the other actor first.
            const V2 displacement=targetCenter-contactCenter;
            const V2 point{h.point.x,h.point.z};
            float localZ=h.located?dot(point-contactCenter,mover.front):std::clamp(dot(displacement,mover.front),-carLength,carLength);
            float localX=h.located?dot(point-contactCenter,mover.right):std::clamp(dot(displacement,mover.right),-carWidth,carWidth);
            float underside=car.y-(1.f-h.fraction)*car.verticalSpeed*dt
                + std::sin(car.pitch)*localZ + std::sin(car.roll)*localX;
            float base=0.f,targetHeight=target.height;
            if(target.kind==ActorKind::Traffic) {
                const auto pose=trafficPoseAt(target,targetCenter.x,targetCenter.z,ground);
                const float along=dot(point-targetCenter,receiver.front);
                const float across=dot(point-targetCenter,receiver.right);
                const float cosPitch=std::cos(pose.pitch);
                base=pose.y+std::sin(pose.pitch)*along+cosPitch*std::sin(pose.roll)*across;
                targetHeight*=cosPitch*std::cos(pose.roll);
            } else base=floorAt(ground,targetCenter.x,targetCenter.z);
            const float roof=target.kind==ActorKind::Traffic?playerRoofHeight(car.modelIndex)+bodyLift(car.setup,car.tune):1.5f;
            if (underside>base+targetHeight || underside+roof<base) return;
        }
        float closing=-dot(V2{mover.vx-target.vx,mover.vz-target.vz},n);
        if (target.kind==ActorKind::Pedestrian) {
            if (closing<4.f) return;
            runover(target,mover.vx,mover.vz,closing,ground);
            alertWitnesses(target,ground,walls);
            const V2 location=targetCenter-contactCenter;
            const float across=dot(location,mover.right),ahead=dot(location,mover.front);
            if (direct && -dot(n,mover.front)>.68f && ahead>0 && ahead<carLength+.6f
                && std::abs(across)<1.07f && dot(V2{mover.vx,mover.vz},mover.front)>5.f)
                splashGlass(across);
            return;
        }

        if(target.courseProp!=CourseProp::None) {
            const float impact=collide(mover,receiver,h,dt);
            if(target.courseProp==CourseProp::Barrier) {
                if(direct && impact>=4.f && wallCooldown<=0.f) {
                    ++score.wallCrashes;
                    boundaryPenalty+=2;
                    crash(target.x,target.z,impact,"BARRIER HIT");
                    wallCooldown=.7f;
                }
            } else if(impact>=1.6f) {
                target.active=false;
                if(direct) ++boundaryPenalty;
                contactSound(target.courseProp==CourseProp::Cone?ContactMaterial::Plastic:ContactMaterial::Wood,
                             target.x,target.z,impact);
                burst(EffectKind::Shard,target.x,target.z,mover.vx,mover.vz,4);
            } else if(impact>=.35f) {
                target.loose=true;
            }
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
            crash(target.x,target.z,severity,direct?"SMASH":"CHAIN SMASH",ContactMaterial::Wood);
        } else if (severity>=6.f && !target.wrecked) {
            target.wrecked=true;
            if (target.kind==ActorKind::Traffic) ++score.takedowns;
            crash(target.x,target.z,severity,direct?(target.kind==ActorKind::Traffic?"TAKEDOWN":"OBSTACLE HIT"):"PILEUP");
        }
        if (direct && severity>=4.f)
            car.roll=std::clamp(car.roll-dot(n,mover.right)*severity*.013f,-.35f,.35f);
    };

    Body player=body(car,previousX,previousZ,playerMass);
    for (Actor& a:actors) if (local(a)) strike(player,a,nullptr);
    // Only vehicles or objects set in motion by the player start scoring chains.
    // Once two bodies are loose, process the unordered pair once per tick.
    for (size_t i=0;i<actors.size();++i) {
        Actor& a=actors[i];
        if (!a.loose || !local(a)) continue;
        for (size_t j=0;j<actors.size();++j) {
            Actor& other=actors[j];
            if (i==j || (other.loose && j<i) || !local(other)) continue;
            strike(body(a),other,&a);
        }
    }
    resolveExplosions(car,ground,walls);
    tireBlood(car,previousX,previousZ,dt,ground);
}
}
