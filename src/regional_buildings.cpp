#include "regional_buildings.hpp"
#include "map_navigation.hpp"
#include "materials.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace fz {
namespace {
using iron::Vec3;
using iron::WorldMesh;
Vec3 rgb(unsigned color) { return {float(color>>16)/255.f,float((color>>8)&255)/255.f,float(color&255)/255.f}; }

void quad(WorldMesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Material material,Vec3 tint,float u=1,float v=1) {
    auto vert=[&](Vec3 p,float x,float y){return iron::WorldVertex{p,tint,x,y,3,float(material)};};
    auto A=vert(a,.002f,.002f),B=vert(b,u-.002f,.002f),C=vert(c,u-.002f,v-.002f),D=vert(d,.002f,v-.002f);
    m.insert(m.end(),{A,B,C,A,C,D});
}
int frontWall(RoadPoint center) {
    float best=std::numeric_limits<float>::max();
    RoadPoint direction{0,-1};
    for (const auto& road:localRoads(center.x,center.z)) {
        const float dx=road.b.x-road.a.x,dz=road.b.z-road.a.z;
        const float t=std::clamp(((center.x-road.a.x)*dx+(center.z-road.a.z)*dz)/std::max(.01f,dx*dx+dz*dz),0.f,1.f);
        RoadPoint delta{road.a.x+t*dx-center.x,road.a.z+t*dz-center.z};
        float d2=delta.x*delta.x+delta.z*delta.z;
        if (d2<best) { best=d2; direction=delta; }
    }
    if (std::abs(direction.x)>std::abs(direction.z)) return direction.x>0?1:3;
    return direction.z>0?2:0;
}
void chimney(WorldMesh& m,Vec3 foot,float height,Vec3 tint) {
    const float top=foot.y+height,w=.37f;
    std::array<Vec3,4> lower{{{foot.x-w,foot.y,foot.z-w},{foot.x+w,foot.y,foot.z-w},
                              {foot.x+w,foot.y,foot.z+w},{foot.x-w,foot.y,foot.z+w}}};
    for(int i=0;i<4;++i) {
        auto a=lower[i],b=lower[(i+1)%4];
        quad(m,a,b,{b.x,top,b.z},{a.x,top,a.z},Material::Brick,tint,.55f,.9f);
    }
    quad(m,{foot.x-w,top,foot.z-w},{foot.x-w,top,foot.z+w},{foot.x+w,top,foot.z+w},{foot.x+w,top,foot.z-w},
         Material::Tar,rgb(0x484145));
}
}
void appendVillageBuilding(WorldMesh& mesh,const RegionBuilding& house) {
    const auto box=house.footprint;
    const float x=box.minX,X=box.maxX,z=box.minZ,Z=box.maxZ,cx=(X+x)*.5f,cz=(Z+z)*.5f;
    const float width=X-x,depth=Z-z;
    float grade=std::max({regionHeight(x,z),regionHeight(X,z),regionHeight(X,Z),regionHeight(x,Z)});
    float y=house.baseY,top=grade+house.wallHeight;
    unsigned seed=unsigned(std::lround((cx+9000)*13))^unsigned(std::lround((cz+9000)*7));
    constexpr unsigned walls[]={0xc1baab,0xe2d6c1,0xb5b0a7,0xb49b88,0xe6decb,0xcac7b7};
    constexpr unsigned frames[]={0x6a8b7e,0x75889b,0x9d6450,0x70747c};
    Vec3 tint=rgb(walls[seed%6]),trim=rgb(frames[(seed/6)%4]), roof=rgb(0x727d89);
    const auto wallMat=seed%4==0?Material::Plaster:Material::Masonry;
    std::array<Vec3,4> floor{{{x,y,z},{X,y,z},{X,y,Z},{x,y,Z}}};
    const int front=frontWall({cx,cz});
    for (int i=0;i<4;++i) {
        const auto a=floor[i],b=floor[(i+1)%4];
        float run=std::hypot(b.x-a.x,b.z-a.z);
        Vec3 dir{(b.x-a.x)/run,0,(b.z-a.z)/run};
        const Vec3 out{dir.z,0,-dir.x};
        auto at=[&](float t,float h,float offset) { return Vec3{a.x,h,a.z}+dir*t+out*offset; };
        auto panel=[&](float lo,float hi,float base,float head,float offset,Material mat,Vec3 col) {
            quad(mesh,at(lo,base,offset),at(hi,base,offset),at(hi,head,offset),at(lo,head,offset),mat,col);
        };
        quad(mesh,a,b,at(run,top,0),at(0,top,0),wallMat,tint,run/3.5f,(top-y)/2.8f);
        const int bays=std::clamp(int(run/3.1f),1,i==front?8:5);
        for (int bay=0;bay<bays;++bay) {
            const float p=run*(bay+.5f)/bays;
            const auto foot=at(p,0,0);
            float sill=std::max(grade-.55f,regionHeight(foot.x,foot.z))+.06f;
            if (i==front && bay==bays/2) panel(p-.48f,p+.48f,sill,sill+2.05f,.045f,Material::Door,trim);
            else panel(p-.57f,p+.57f,sill+.78f,sill+1.93f,.045f,Material::Glass,rgb(0xf0e3c9));
            if (top-sill>=4.2f)
                panel(p-.50f,p+.50f,top-1.62f,top-.45f,.045f,(bay+seed)%7==0?Material::LitGlass:Material::Glass,rgb(0xd6e0df));
        }
    }
    // The ridge follows the long axis, a common slate-roof profile in the valley.
    const bool longX=width>=depth;
    const float longHalf=std::max(width,depth)*.5f,shortHalf=std::min(width,depth)*.5f;
    const float peak=top+std::min(shortHalf*.64f,4.2f);
    auto roofAt=[&](float along,float across,float h) {
        return longX?Vec3{cx+along,h,cz+across}:Vec3{cx+across,h,cz+along};
    };
    for(float side:{-1.f,1.f}) {
        auto a=roofAt(side*longHalf,-shortHalf,top),b=roofAt(side*longHalf,shortHalf,top),r=roofAt(side*longHalf,0,peak);
        mesh.insert(mesh.end(),{{a,tint,0,0,3,float(wallMat)},{b,tint,shortHalf/1.75f,0,3,float(wallMat)},
                                {r,tint,shortHalf/3.5f,(peak-top)/2.8f,3,float(wallMat)}});
        float eave=side*(shortHalf+.18f);
        quad(mesh,roofAt(-longHalf-.13f,eave,top-.1f),roofAt(longHalf+.13f,eave,top-.1f),
             roofAt(longHalf+.13f,0,peak),roofAt(-longHalf-.13f,0,peak),Material::Slate,roof,longHalf*.8f,shortHalf*.65f);
    }
    if (width>4.5f && depth>4.5f)
        chimney(mesh,roofAt(longHalf*.64f,.35f,peak-.55f),1.46f,seed%2?tint:rgb(0xad806d));
}
}
