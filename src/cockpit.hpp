#pragma once
#include "render.hpp"

namespace fz {
struct Mirror {
    iron::Vec3 center,right,up,normal,mount;
    float halfWidth,halfHeight,magnification;
    int x,y,width,height;
    iron::Vec3 point(float horizontal,float vertical) const {
        return center+right*(horizontal*halfWidth)+up*(vertical*halfHeight);
    }
};
constexpr int mirrorAtlasWidth=640,mirrorAtlasHeight=256;
// Chassis-space dimensions in metres. The three mirrors share the same
// attachment points as the header and the front corners of the door cards.
struct Cabin {
    float halfWidth, roofHalfWidth, belt, roof, scuttle, header, rear, seatX, seatY, seatZ;
    bool openTop{};
    float bonnetStart{},bonnetJoint{};
    float bonnetCut() const {return std::max(scuttle,bonnetStart);}
    iron::Vec3 local(float x,float y,float z) const { return {x-seatX,y-seatY,z-seatZ}; }
};
const Cabin& cabinForCar(int modelIndex);
struct InstrumentSocket {
    float x,y,radius;
    int segments() const { return radius>.06f?32:24; }
};
constexpr float dashTop=-.32f;
constexpr float instrumentDepth(float y) { return .63f+.19f*(y-dashTop); }
std::array<InstrumentSocket,4> instrumentSockets(const Cabin&);
void appendInstrumentDeck(iron::WorldMesh&,const Camera&,const Cabin&);
std::array<Mirror,3> cockpitMirrors(const Camera&,int modelIndex=0);
iron::Vec3 projectionEye(const avp::Matrix& viewProjection,iron::Vec3 fallback);
avp::Matrix mirrorProjection(const Mirror&,iron::Vec3 eye);
void appendMirrorGeometry(iron::WorldMesh& frames,iron::WorldMesh& glass,const std::array<Mirror,3>&);
struct Instruments {int speedKmh,rpm; std::string gear;};
Instruments cockpitReadings(const Car&);
}
