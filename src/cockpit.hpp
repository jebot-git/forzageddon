#pragma once
#include "render.hpp"
#include "materials.hpp"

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
// Chassis-space dimensions in metres. Mirrors attach to the inside of the
// windscreen and the forward corners of the door cards.
enum class CabinTrim { Rally, Touring, Utility, Vintage, Prototype };
struct Cabin {
    // All stations are measured from the chassis origin, before suspension lift.
    float halfWidth, roofHalfWidth, belt, roof, scuttle, header, rear, seatX, seatY, seatZ;
    float cowlY;
    CabinTrim trim;
    bool openTop{};
    iron::Vec3 local(float x,float y,float z) const { return {x-seatX,y-seatY,z-seatZ}; }
    // Position on the inside of the windscreen, between the two pillar trims.
    // horizontal -1..1 and height 0..1 span only the visible pane.
    iron::Vec3 windscreen(float horizontal,float height) const;
};
struct CabinFinish {
    iron::Vec3 dash,upholstery,accent;
    float rimRadius, rimThickness, wheelIncline;
    int spokes;
    float wheelHubY() const { return -.247f-rimRadius; }
};
const CabinFinish& cabinFinish(CabinTrim);
Material fasciaMaterial(CabinTrim);
struct GearLever {iron::Vec3 pivot,knob; bool column;};
GearLever gearLever(const Cabin&,int gear,bool manual);
const Cabin& cabinForCar(int modelIndex);
Camera desktopDriverView(const Camera& seat);
iron::Vec3 rearMirrorMount(const Cabin&);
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
