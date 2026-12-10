#include "atmosphere.hpp"
#include "materials.hpp"
#include <algorithm>
#include <cmath>

namespace fz {
namespace {
using iron::Vec3;
using iron::WorldMesh;
Vec3 blend(Vec3 a,Vec3 b,float t) { return a+(b-a)*t; }
float fraction(float x) {return x-std::floor(x);}
float random(unsigned i) {
    i=(i^(i>>16))*0x45d9f3bu; i=(i^(i>>16))*0x45d9f3bu;
    return float((i^(i>>16))>>8)/16777216.f;
}
void triangle(WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 color) {m.insert(m.end(),{{a,color},{b,color},{c,color}});}
}
void buildSky(WorldMesh& m,const Camera& cam,const Environment& e) {
    m.clear();
    auto horizon=horizonColor(e);
    auto zenith=blend({.018f,.030f,.080f},{.32f,.54f,.75f},e.daylight);
    zenith=blend(zenith,blend({.065f,.081f,.12f},{.43f,.50f,.56f},e.daylight),e.cloud*.85f);
    constexpr int arcs=32;
    constexpr float altitudes[]{-.54f,0,.12f,.38f,.76f,1.18f,1.571f};
    const Vec3 sun{e.sunX,e.sunY,e.sunZ};
    auto vertex=[&](int side,float elev) -> iron::WorldVertex {
        float a=side*2*iron::pi/arcs;
        Vec3 dir{std::cos(elev)*std::sin(a),std::sin(elev),std::cos(elev)*std::cos(a)};
        auto col=blend(horizon,zenith,std::sqrt(std::max(0.f,dir.y)));
        float toward=std::max(0.f,dir.x*sun.x+dir.y*sun.y+dir.z*sun.z);
        col=blend(col,{1,.85f,.63f},.33f*std::pow(toward,12.f)*(1-e.cloud)*std::clamp((e.sunY+.18f)*6.f,0.f,1.f));
        return {cam.eye+dir*885.f,col};
    };
    for(int side=0;side<arcs;++side) for(size_t j=1;j<std::size(altitudes);++j) {
        auto a=vertex(side,altitudes[j-1]),b=vertex(side+1,altitudes[j-1]);
        auto c=vertex(side+1,altitudes[j]),d=vertex(side,altitudes[j]);
        m.insert(m.end(),{a,b,c,a,c,d});
    }
    // Both eyes see the same distant disc in world space.
    const bool moon=e.sunY<-.04f;
    Vec3 axis=moon?sun*-1.f:sun;
    Vec3 right{axis.z,0,-axis.x};
    right=right*(1.f/std::max(.001f,iron::length(right)));
    Vec3 up{axis.y*right.z,axis.z*right.x-axis.x*right.z,-axis.y*right.x};
    const float radius=moon?11.f:19.f;
    auto center=cam.eye+axis*820.f;
    auto limb=[&](int n){float a=n*2.f*iron::pi/28;return center+(right*std::cos(a)+up*std::sin(a))*radius;};
    auto disc=blend(moon?Vec3{.81f,.86f,.86f}:Vec3{1,.94f,.74f},blend(horizon,zenith,std::sqrt(std::max(0.f,axis.y))),e.cloud*.96f);
    for(int i=0;i<28;++i) triangle(m,center,limb(i),limb(i+1),disc);
}
void addPrecipitation(WorldMesh& m,const Camera& cam,const Game& g) {
    const auto& e=g.environment;
    for(bool snow:{false,true}) {
        const int count=int((snow?e.snow:e.rain)*(snow?145:185));
        constexpr float across=28.f,height=13.f;
        for(int i=0;i<count;++i) {
            float seed=random(unsigned(i)*13+37),t=g.worldTime;
            // Periodic world coordinates remain stable as the stereo camera turns or moves.
            auto wrap=[](float coordinate,float centre,float span) {
                return centre+span*(fraction((coordinate-centre)/span+.5f)-.5f);
            };
            float px=seed*across+t*(snow?.52f:2.1f);
            if(snow) px+=.37f*std::sin(t*1.6f+seed*22);
            float py=random(i*13+1)*height-t*(snow?1.5f+seed:15.f+seed*3.f);
            Vec3 p{wrap(px,cam.eye.x,across),wrap(py,cam.eye.y+3.f,height),
                   wrap(random(i*13+3)*across,cam.eye.z,across)};
            if(p.y<groundHeight(p.x,p.z)+.09f || iron::length(p-cam.eye)<1.15f) continue;
            const auto side=cam.right*(snow?.031f+seed*.018f:.014f);
            const auto tip=snow?Vec3{0,.06f,0}:Vec3{-.081f,.60f,0};
            const auto color=snow?Vec3{.90f,.94f,.96f}:Vec3{.54f,.64f,.69f};
            triangle(m,p-side,p+side,p+tip,color);
            if(snow) triangle(m,p+side,p-side,p-tip*.75f,color);
        }
    }
}
}
