#include "pedestrian_contact.hpp"
#include "arms.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace fz {
namespace {
using iron::Vec3;
struct Block {uint16_t first,count; int16_t bounds[8][6];};
#include "pedestrian_contact.inc"
struct Geometry {
    std::span<const int16_t[8][3]> vertices;
    std::span<const uint16_t[3]> faces;
    std::span<const Block> blocks;
};
struct Interval {
    float enter{},exit{1.f};
    Vec3 normal{};
    // Triangle interval translated towards a stationary vehicle interval.
    bool axis(Vec3 n,float lo,float hi,float vehicleLo,float vehicleHi,float speed) {
        if(std::abs(speed)<1e-8f) return hi>=vehicleLo && lo<=vehicleHi;
        float first=(vehicleLo-hi)/speed,last=(vehicleHi-lo)/speed;
        if(first>last) std::swap(first,last);
        if(first>enter) {
            enter=first;
            normal=speed>0.f?n:n*(-1.f);
        }
        exit=std::min(exit,last);
        return enter<=exit;
    }
};
struct Range {float lo=1e20f,hi=-1e20f;};
struct Plane {Vec3 axis;Range extent;float speed;};
Range support(std::span<const RoadPoint> hull,float height,Vec3 axis) {
    Range span;
    for(const auto p:hull) {
        const float d=axis.x*p.x+axis.z*p.z;
        span.lo=std::min(span.lo,d);span.hi=std::max(span.hi,d);
    }
    const float roof=axis.y*height;
    span.lo+=std::min(0.f,roof);span.hi+=std::max(0.f,roof);
    return span;
}
bool triangleAxis(Interval& t,const std::array<Vec3,3>& tri,const Plane& plane) {
    const float a=iron::dot(tri[0],plane.axis),b=iron::dot(tri[1],plane.axis),c=iron::dot(tri[2],plane.axis);
    return t.axis(plane.axis,std::min({a,b,c}),std::max({a,b,c}),plane.extent.lo,plane.extent.hi,plane.speed);
}
}

VehicleContact sweepPedestrian(const MovingOutline& mover,float startY,float finishY,float height,
                               float pitch,float roll,const Actor& ped,float oldGround,float newGround) {
    VehicleContact hit;
    const Vec3 origin{ped.previousX-mover.start.x,oldGround-startY,ped.previousZ-mover.start.z};
    const Vec3 end{ped.x-mover.finish.x,newGround-finishY,ped.z-mover.finish.z};
    // All supported cars and loose props are under four metres from center to
    // corner; either pedestrian is less than one metre from their root in X/Z.
    if(std::min(origin.x,end.x)>5 || std::max(origin.x,end.x)<-5 ||
       std::min(origin.z,end.z)>5 || std::max(origin.z,end.z)<-5 || mover.points.empty()) return hit;
    const Geometry body=ped.pedestrian==PedestrianStyle::Marshal?
        Geometry{marshalVertices,marshalFaces,marshalBlocks}:Geometry{spectatorVertices,spectatorFaces,spectatorBlocks};
    const float frame=pedestrianFrame(ped);
    const int first=std::clamp(int(frame),0,7),next=first==7?4:first+1;
    const float fraction=frame-first;
    const float cp=std::cos(pitch),sp=std::sin(pitch),cr=std::cos(roll),sr=std::sin(roll);
    const float cy=mover.cosYaw,sy=mover.sinYaw;
    // Inverse of actorModelMatrix's yaw/pitch/roll. All SAT work is done in
    // the car's frame, where its footprint and roof planes are constant.
    auto local=[&](Vec3 v) {
        const float x=cy*v.x-sy*v.z,z=sy*v.x+cy*v.z,y=cp*v.y-sp*z;
        return Vec3{cr*x+sr*y,cr*y-sr*x,sp*v.y+cp*z};
    };
    const auto offset=local(origin),travel=local(end-origin);
    const float c=std::cos(ped.yaw),s=std::sin(ped.yaw);
    const std::array<Vec3,3> basis{local({c,0,-s}),local({0,1,0}),local({s,0,c})};
    auto vertex=[&](Vec3 p) {return offset+basis[0]*p.x+basis[1]*p.y+basis[2]*p.z;};
    auto decode=[&](int i) {
        const auto& row=body.vertices[i];
        return vertex({std::lerp(float(row[first][0]),float(row[next][0]),fraction)/2048.f,
                       std::lerp(float(row[first][1]),float(row[next][1]),fraction)/2048.f,
                       std::lerp(float(row[first][2]),float(row[next][2]),fraction)/2048.f});
    };
    auto plane=[&](Vec3 axis){return Plane{axis,support(mover.points,height,axis),iron::dot(axis,travel)};};
    const auto px=plane({1,0,0}),py=plane({0,1,0}),pz=plane({0,0,1});
    std::vector<Plane> sides;
    std::vector<Vec3> edges;
    for(const auto& block:body.blocks) {
        const auto& a=block.bounds[first];const auto& b=block.bounds[next];
        std::array<float,6> bounds;
        for(int i=0;i<6;++i) bounds[i]=std::lerp(float(a[i]),float(b[i]),fraction)/2048.f;
        const Vec3 center=vertex({.5f*(bounds[0]+bounds[3]),.5f*(bounds[1]+bounds[4]),.5f*(bounds[2]+bounds[5])});
        const float rx=.5f*(bounds[3]-bounds[0]),ry=.5f*(bounds[4]-bounds[1]),rz=.5f*(bounds[5]-bounds[2]);
        Interval blockTime;blockTime.exit=std::min(1.f,hit.fraction);
        bool visible=true;
        for(const auto& axis:{px,py,pz}) {
            const float r=rx*std::abs(iron::dot(axis.axis,basis[0]))+ry*std::abs(iron::dot(axis.axis,basis[1]))+
                          rz*std::abs(iron::dot(axis.axis,basis[2]));
            const float d=iron::dot(axis.axis,center);
            if(!blockTime.axis(axis.axis,d-r,d+r,axis.extent.lo,axis.extent.hi,axis.speed)){visible=false;break;}
        }
        if(!visible) continue;
        if(sides.empty()) {
            sides.reserve(mover.points.size()+1);edges.reserve(mover.points.size()+1);
            sides.push_back(py);edges.push_back({0,1,0});
            for(size_t i=0;i<mover.points.size();++i) {
                const auto p=mover.points[i],q=mover.points[(i+1)%mover.points.size()];
                const Vec3 e{q.x-p.x,0,q.z-p.z};
                sides.push_back(plane({-e.z,0,e.x}));edges.push_back(e);
            }
        }
        for(const auto& f:body.faces.subspan(block.first,block.count)) {
            const std::array<Vec3,3> tri{decode(f[0]),decode(f[1]),decode(f[2])};
            Interval t;t.exit=std::min(1.f,hit.fraction);t.normal=travel;
            if(!std::all_of(sides.begin(),sides.end(),[&](const Plane& axis){return triangleAxis(t,tri,axis);})) continue;
            const auto e0=tri[1]-tri[0],e1=tri[2]-tri[1];
            if(!triangleAxis(t,tri,plane(iron::cross(e0,e1)))) continue;
            bool intersects=true;
            for(const auto e:{e0,e1,tri[0]-tri[2]}) {
                for(const auto v:edges) {
                    const auto n=iron::cross(e,v);
                    if(iron::dot(n,n)>1e-14f && !triangleAxis(t,tri,plane(n))) {intersects=false;break;}
                }
                if(!intersects) break;
            }
            if(!intersects || t.enter>=hit.fraction) continue;
            hit.fraction=t.enter;
            // Put the contact normal back in world X/Z for impact scoring.
            const float x=cr*t.normal.x-sr*t.normal.y,y=sr*t.normal.x+cr*t.normal.y;
            const float z=cp*t.normal.z-sp*y;
            hit.nx=cy*x+sy*z;hit.nz=-sy*x+cy*z;
            float length=std::hypot(hit.nx,hit.nz);
            if(length<1.e-6f){hit.nx=end.x-origin.x;hit.nz=end.z-origin.z;length=std::hypot(hit.nx,hit.nz);}
            if(length>1.e-8f){hit.nx/=length;hit.nz/=length;}
            hit.point={std::lerp(ped.previousX,ped.x,t.enter),std::lerp(ped.previousZ,ped.z,t.enter)};
            if(t.enter==0.f) return hit;
        }
    }
    return hit;
}
}
