#pragma once
#include "render.hpp"

namespace fz {
struct Mirror {
    iron::Vec3 center,right,up,normal;
    float halfWidth,halfHeight,magnification;
    int x,y,width,height;
    iron::Vec3 point(float horizontal,float vertical) const {
        return center+right*(horizontal*halfWidth)+up*(vertical*halfHeight);
    }
};
constexpr int mirrorAtlasWidth=640,mirrorAtlasHeight=256;
std::array<Mirror,3> cockpitMirrors(const Camera&);
iron::Vec3 projectionEye(const avp::Matrix& viewProjection,iron::Vec3 fallback);
avp::Matrix mirrorProjection(const Mirror&,iron::Vec3 eye);
void appendMirrorGeometry(iron::WorldMesh& frames,iron::WorldMesh& glass,const std::array<Mirror,3>&);
struct Instruments {int speedKmh,rpm; std::string gear;};
Instruments cockpitReadings(const Car&);
}
