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
void appendFacade(WorldMesh& mesh,Vec3 start,Vec3 end,float top,Material mat,Vec3 tint,
                  float repeatU,float repeatV,std::span<const FacadePanel> panels) {
    struct Rect {
        float left,right,bottom,top;
        bool hasArea() const { return left<right && bottom<top; }
    };
    const float run=std::hypot(end.x-start.x,end.z-start.z);
    const Vec3 direction=(end-start)*(1.f/run);
    auto emit=[&](Rect r,Material material,Vec3 color,float x,float y,float u,float v) {
        auto vertex=[&](float t,float h) {
            Vec3 p=Vec3{start.x,h,start.z}+direction*t;
            return iron::WorldVertex{p,color,x+t*u,y+h*v,3,float(material)};
        };
        const auto a=vertex(r.left,r.bottom),b=vertex(r.right,r.bottom);
        const auto c=vertex(r.right,r.top),d=vertex(r.left,r.top);
        mesh.insert(mesh.end(),{a,d,c,a,c,b});
    };
    // Place each trim surface in its wall opening. Only the remaining wall
    // rectangles are drawn, so even a grazing view has one depth per surface.
    std::vector<Rect> wall{{0,run,start.y,top}},remaining;
    for(const auto& panel:panels) {
        remaining.clear();
        for(const auto& r:wall) {
            const Rect opening{std::max(r.left,panel.left),std::min(r.right,panel.right),
                               std::max(r.bottom,panel.bottom),std::min(r.top,panel.top)};
            if(!opening.hasArea()) {
                remaining.push_back(r);
                continue;
            }
            const float u=panel.repeat>0?panel.repeat:.996f/(panel.right-panel.left);
            const float v=panel.repeat>0?panel.repeat:.996f/(panel.top-panel.bottom);
            emit(opening,panel.material,panel.tint,.002f-panel.left*u,.002f-panel.bottom*v,u,v);
            for(const auto piece:{Rect{r.left,r.right,r.bottom,opening.bottom},Rect{r.left,r.right,opening.top,r.top},
                    Rect{r.left,opening.left,opening.bottom,opening.top},
                    Rect{opening.right,r.right,opening.bottom,opening.top}})
                if(piece.hasArea()) remaining.push_back(piece);
        }
        wall.swap(remaining);
    }
    for(const auto& r:wall)
        emit(r,mat,tint,.002f,.002f-start.y*repeatV,repeatU,repeatV);
}
WorldBox villageRoof(const RegionBuilding& house) {
    auto b=house.footprint;
    const float top=std::max({regionHeight(b.minX,b.minZ),regionHeight(b.maxX,b.minZ),
                              regionHeight(b.maxX,b.maxZ),regionHeight(b.minX,b.maxZ)})+house.wallHeight;
    if(house.urban){b.topY=top;return b;}
    const float half=std::min(b.maxX-b.minX,b.maxZ-b.minZ)*.5f;
    const float rise=std::min(half*.64f,4.2f);
    b.topY=top+rise;
    b.roofSlope=(rise+.1f)/(half+.18f);
    return b;
}
void appendVillageBuilding(WorldMesh& mesh,const RegionBuilding& house) {
    const auto box=house.footprint;
    const float x=box.minX,X=box.maxX,z=box.minZ,Z=box.maxZ,cx=(X+x)*.5f,cz=(Z+z)*.5f;
    const float width=X-x,depth=Z-z;
    const auto roofProfile=villageRoof(house);
    if(house.urban){
        const float y=house.baseY,top=roofProfile.topY;
        const unsigned block=unsigned(std::abs(int(cx*17+cz*31)));
        constexpr unsigned colours[]{0xe4cdb0,0xaa816a,0xd1c9b8,0xb6b8b2,0xc39c7c};
        const auto tint=rgb(colours[block%5]);
        const float floors=std::max(1.f,std::round(house.wallHeight/3.2f));
        const std::array<Vec3,4> corners{{{x,y,z},{X,y,z},{X,y,Z},{x,y,Z}}};
        for(size_t i=0;i<4;++i){
            const auto a=corners[i],b=corners[(i+1)%4];
            const float bays=std::max(1.f,std::round(std::hypot(a.x-b.x,a.z-b.z)/3.f));
            quad(mesh,b,a,{a.x,top,a.z},{b.x,top,b.z},Material::CityFacade,tint*(i%2?.94f:1.f),bays,floors);
        }
        quad(mesh,{x,top,z},{x,top,Z},{X,top,Z},{X,top,z},Material::Tar,rgb(0x605b56),width*.2f,depth*.2f);
        return;
    }
    float top=roofProfile.topY-std::min(std::min(width,depth)*.32f,4.2f);
    float y=house.baseY,grade=top-house.wallHeight;
    unsigned seed=unsigned(std::lround((cx+9000)*13))^unsigned(std::lround((cz+9000)*7));
    constexpr unsigned walls[]={0xc1baab,0xe2d6c1,0xb5b0a7,0xb49b88,0xe6decb,0xcac7b7};
    constexpr unsigned frames[]={0x6a8b7e,0x75889b,0x9d6450,0x70747c};
    constexpr unsigned roofs[]={0x6a7584,0x697577,0x817574,0x596573};
    Vec3 tint=rgb(walls[seed%6]),trim=rgb(frames[(seed/6)%4]), roof=rgb(roofs[(seed/24)%4]);
    const auto wallMat=seed%4==0?Material::Plaster:Material::Masonry;
    std::array<Vec3,4> floor{{{x,y,z},{X,y,z},{X,y,Z},{x,y,Z}}};
    const int front=frontWall({cx,cz});
    for (int i=0;i<4;++i) {
        const auto a=floor[i],b=floor[(i+1)%4];
        float run=std::hypot(b.x-a.x,b.z-a.z);
        Vec3 dir{(b.x-a.x)/run,0,(b.z-a.z)/run};
        std::vector<FacadePanel> panels;
        const int bays=std::clamp(int(run/3.1f),1,i==front?8:5);
        for (int bay=0;bay<bays;++bay) {
            const float p=run*(bay+.5f)/bays;
            const auto foot=a+dir*p;
            const float sill=std::max(grade-.55f,regionHeight(foot.x,foot.z))+.06f;
            if (i==front && bay==bays/2)
                panels.push_back({p-.48f,p+.48f,sill,sill+2.05f,Material::Door,trim});
            else
                panels.push_back({p-.57f,p+.57f,sill+.78f,sill+1.93f,Material::Glass,rgb(0xf0e3c9)});
            if (top-sill>=4.2f)
                panels.push_back({p-.50f,p+.50f,top-1.62f,top-.45f,
                                  (bay+seed)%7==0?Material::LitGlass:Material::Glass,rgb(0xd6e0df)});
        }
        // Rough stone at grade is part of the wall tessellation as well.
        panels.push_back({0,run,y,std::min(top-.3f,grade+.24f),Material::Masonry,rgb(0x9c978a),.32f});
        appendFacade(mesh,a,b,top,wallMat,tint*(i%2?.97f:1.03f),1.f/3.5f,1.f/2.8f,panels);
    }
    // The ridge follows the long axis, a common slate-roof profile in the valley.
    const bool longX=width>=depth;
    const float longHalf=std::max(width,depth)*.5f,shortHalf=std::min(width,depth)*.5f;
    const float peak=roofProfile.topY;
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
