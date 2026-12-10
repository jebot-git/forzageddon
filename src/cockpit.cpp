#include "cockpit.hpp"
#include "arms.hpp"
#include <algorithm>
#include <cmath>

namespace fz {
using iron::Vec3;
namespace {
void quad(iron::WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Vec3 col) {
    for(auto p:{a,b,c,a,c,d}) m.push_back({p,col});
}
}
std::array<Mirror,3> cockpitMirrors(const Camera& cam) {
    auto make=[&](Vec3 mount,Vec3 aim,float w,float h,float widen,int x,int y,int px,int py) {
        const auto v=[&](Vec3 p){return cam.right*p.x+cam.up*p.y+cam.forward*p.z;};
        const auto center=cam.eye+v(mount);
        // The surface normal bisects the rays to the driver and the rearward subject.
        const auto n=iron::unit(iron::unit(v(aim))-iron::unit(v(mount)));
        const auto right=iron::unit(iron::cross(n,cam.up));
        return Mirror{center,right,iron::unit(iron::cross(right,n)),n,w*.5f,h*.5f,widen,x,y,px,py};
    };
    return {make({.19f,.258f,.82f},{0,-.045f,-1},.335f,.089f,1,1,1,414,122),
            make({-.64f,-.015f,.86f},{-.38f,-.085f,-1},.218f,.116f,1.65f,1,128,235,126),
            make({1.08f,-.04f,1.36f},{.40f,-.085f,-1},.253f,.135f,1.85f,241,128,235,126)};
}
Vec3 projectionEye(const avp::Matrix& m,Vec3 fallback) {
    // At a perspective eye the clip-space x, y and w planes intersect at zero.
    const std::array<double,3> a{m[0],m[4],m[8]},b{m[1],m[5],m[9]},c{m[3],m[7],m[11]};
    auto cross=[](auto u,auto v){return std::array{u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};};
    const auto bc=cross(b,c),ca=cross(c,a),ab=cross(a,b);
    const double det=a[0]*bc[0]+a[1]*bc[1]+a[2]*bc[2];
    if(std::abs(det)<1e-10) return fallback;
    auto component=[&](int i){return float((-m[12]*bc[i]-m[13]*ca[i]-m[15]*ab[i])/det);};
    return {component(0),component(1),component(2)};
}
avp::Matrix mirrorProjection(const Mirror& m,Vec3 eye) {
    const float distance=std::max(.035f,iron::dot(eye-m.center,m.normal));
    const auto reflected=eye-m.normal*(2.f*distance);
    const auto center=m.center-reflected;
    const auto r=m.right,u=m.up,f=m.normal;
    const avp::Matrix view{r.x,u.x,f.x,0,r.y,u.y,f.y,0,r.z,u.z,f.z,0,
                          -iron::dot(r,reflected),-iron::dot(u,reflected),-iron::dot(f,reflected),1};
    // Off-axis frustum through the glass. Its horizontal basis follows the driver's
    // right, giving the handedness of a mirror. Exterior convex glass widens the view.
    const float w=m.halfWidth*m.magnification,h=m.halfHeight*m.magnification;
    const float near=distance+.005f,far=1500.f;
    avp::Matrix p{};
    p[0]=distance/w; p[5]=distance/h; p[8]=-iron::dot(center,r)/w; p[9]=-iron::dot(center,u)/h;
    p[10]=(far+near)/(far-near); p[14]=-2*near*far/(far-near); p[11]=1;
    return avp::multiply(p,view);
}
void appendMirrorGeometry(iron::WorldMesh& frames,iron::WorldMesh& glass,const std::array<Mirror,3>& rig) {
    const Vec3 shell{.075f,.083f,.085f},edge{.18f,.19f,.19f};
    for(size_t i=0;i<rig.size();++i) {
        const auto& m=rig[i];
        const float u0=(m.x+.5f)/mirrorAtlasWidth,u1=(m.x+m.width-.5f)/mirrorAtlasWidth;
        const float v0=(m.y+.5f)/mirrorAtlasHeight,v1=(m.y+m.height-.5f)/mirrorAtlasHeight;
        std::array<iron::WorldVertex,4> panel{{{m.point(-1,-1),{1,1,1},u0,v0,1},{m.point(1,-1),{1,1,1},u1,v0,1},
                                               {m.point(1,1),{1,1,1},u1,v1,1},{m.point(-1,1),{1,1,1},u0,v1,1}}};
        for(int j:{0,1,2,0,2,3}) glass.push_back(panel[j]);
        const float wr=1+.009f/m.halfWidth,hr=1+.009f/m.halfHeight;
        for(int j=0;j<4;++j) {
            auto a=panel[j].position,b=panel[(j+1)%4].position;
            auto out=[&](Vec3 p){auto d=p-m.center;return m.center+m.right*(iron::dot(d,m.right)*wr)+m.up*(iron::dot(d,m.up)*hr);};
            auto c=out(b),d=out(a);
            quad(frames,a,b,c,d,edge); quad(frames,d,c,c-m.normal*.031f,d-m.normal*.031f,shell);
        }
        // Mounts connect the rear mirror to the windscreen and the door mirrors to the car.
        auto anchor=i==0?m.point(0,1):m.point(i==1?1:-1,-.28f);
        Vec3 stem=i==0?m.up*.065f-m.normal*.050f:m.right*(i==1?.075f:-.085f)-m.up*.045f;
        const auto span=(i==0?m.right:m.up)*.010f;
        quad(frames,anchor-span,anchor+span,anchor+span+stem,anchor-span+stem,shell);
    }
}
Instruments cockpitReadings(const Car& car) {
    return {int(std::lround(3.6f*std::hypot(car.vx,car.vz))),int(std::lround(car.rpm)),
            car.gear<0?"R":car.gear==0?"N":std::to_string(car.gear)};
}
}
