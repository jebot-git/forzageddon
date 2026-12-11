#include "region_props.hpp"
#include "materials.hpp"
#include "arms.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace fz {
namespace {
struct PropVertex { float x,y,z,u,v; int material; };
#include "racing_props.inc"
#include "scenery_meshes.inc"

using iron::Vec3;
using iron::WorldMesh;

void sceneryFace(WorldMesh& mesh,Vec3 a,Vec3 b,Vec3 c,Vec3 tint,Material mat,float repeat) {
    const auto normal=iron::cross(b-a,c-a);
    const bool horizontal=std::abs(normal.y)>=std::max(std::abs(normal.x),std::abs(normal.z));
    const bool alongX=horizontal || std::abs(normal.z)>=std::abs(normal.x);
    auto vertex=[&](Vec3 p) {
        return iron::WorldVertex{p,tint,(alongX?p.x:p.z)*repeat,(horizontal?p.z:p.y)*repeat,3,float(mat)};
    };
    mesh.insert(mesh.end(),{vertex(a),vertex(b),vertex(c)});
}

template<size_t Points,size_t Faces>
void appendScenery(WorldMesh& mesh,const Vec3 (&points)[Points],const unsigned char (&faces)[Faces][3],
                   Vec3 root,Vec3 scale,float yaw,float variation,Vec3 tint,Material material,float repeat) {
    const float sn=std::sin(yaw),cs=std::cos(yaw);
    std::array<Vec3,Points> world;
    for(size_t i=0;i<Points;++i) {
        const auto p=points[i];
        const float irregular=1.f+(.10f+.10f*variation)*(p.x*p.x-p.z*p.z+p.x*p.z);
        const float x=p.x*irregular+p.y*.19f*(variation-.26f),z=p.z*irregular+p.y*.16f*(variation-.57f);
        const float height=p.y+p.x*.065f*(.65f+variation)+p.z*.05f*(1.f-variation);
        world[i]=root+Vec3{x*scale.x*cs+z*scale.z*sn,height*scale.y,z*scale.z*cs-x*scale.x*sn};
    }
    for(const auto& face:faces) {
        const auto a=world[face[0]],b=world[face[1]],c=world[face[2]];
        const float y=(points[face[0]].y+points[face[1]].y+points[face[2]].y)/3.f;
        const auto n=iron::cross(b-a,c-a);
        const float light=(.67f+.25f*y)+.19f*(n.y+.6f*n.x-.4f*n.z)/iron::length(n);
        sceneryFace(mesh,a,b,c,tint*light,material,repeat);
    }
}

void appendProp(iron::WorldMesh& mesh,const PropVertex* vertices,
                std::span<const unsigned char[3]> triangles,float x,float y,float z,float yaw) {
    const float s=std::sin(yaw),c=std::cos(yaw);
    for(const auto& face:triangles){
        const auto& a=vertices[face[0]],&b=vertices[face[1]],&d=vertices[face[2]];
        const auto normal=iron::cross({b.x-a.x,b.y-a.y,b.z-a.z},{d.x-a.x,d.y-a.y,d.z-a.z});
        bool roof=a.material==1 && normal.y>.001f;
        const Material tile=a.material==2?Material::Checkers:a.material==1?Material::Canvas:Material::Steel;
        const iron::Vec3 tint=a.material==2?iron::Vec3{.96f,.96f,.92f}:
            a.material==1?(roof?iron::Vec3{.78f,.24f,.16f}:iron::Vec3{.60f,.13f,.095f}):iron::Vec3{.76f,.79f,.77f};
        auto vertex=[&](const PropVertex& v,bool lining){
            iron::Vec3 p{x+v.x*c+v.z*s,y+v.y-(lining?.025f:0.f),z+v.z*c-v.x*s};
            float u=v.u,w=v.v;
            if(v.material!=2){
                u=(roof||std::abs(normal.z)>std::abs(normal.x)?v.x:v.z)*1.3f;
                w=(roof?v.z:v.y)*1.3f;
            }
            return iron::WorldVertex{p,lining?iron::Vec3{.46f,.40f,.32f}:tint,u,w,3,float(tile)};
        };
        mesh.insert(mesh.end(),{vertex(a,false),vertex(b,false),vertex(d,false)});
        // The source canopy has an exterior roof only. Give it a fabric lining
        // with downward normals so its underside catches light independently.
        if(roof)mesh.insert(mesh.end(),{vertex(d,true),vertex(b,true),vertex(a,true)});
    }
}
}
void appendServiceTent(iron::WorldMesh& mesh,float x,float y,float z,float yaw) {
    appendProp(mesh,tentVertices,tentTriangles,x,y,z,yaw);
}
void appendRaceFlag(iron::WorldMesh& mesh,float x,float y,float z,float yaw) {
    appendProp(mesh,flagCheckersVertices,flagCheckersTriangles,x,y,z,yaw);
}
void appendTree(WorldMesh& mesh,Vec3 root,float height,float radius,float yaw,float variation,bool broadleaf) {
    const float trunk=std::clamp(radius*.085f,.14f,.38f),top=height*(broadleaf?.59f:.36f);
    const Vec3 bark=broadleaf?Vec3{.60f,.53f,.43f}:Vec3{.49f,.42f,.34f};
    auto trunkPoint=[&](int side,bool upper) {
        const float a=yaw+side*iron::pi/2;
        const float r=trunk*(upper?.53f:1.f);
        return root+Vec3{std::cos(a)*r+(upper?.08f*radius*(variation-.5f):0.f),
                         upper?top:0.f,std::sin(a)*r};
    };
    for(int i=0;i<4;++i) {
        const auto a=trunkPoint(i,false),b=trunkPoint(i+1,false),c=trunkPoint(i+1,true),d=trunkPoint(i,true);
        sceneryFace(mesh,a,d,c,bark,Material::Bark,1.05f);
        sceneryFace(mesh,a,c,b,bark,Material::Bark,1.05f);
    }
    if(broadleaf) {
        const Vec3 leaf{.41f+.16f*variation,.53f+.13f*variation,.25f+.10f*(1.f-variation)};
        appendScenery(mesh,oakPoints,oakTriangles,root,{radius*1.12f,height,radius},yaw,variation,leaf,Material::Leaves,.77f);
    } else {
        const Vec3 leaf{.29f+.12f*variation,.46f+.10f*variation,.36f+.09f*variation};
        appendScenery(mesh,sprucePoints,spruceTriangles,root,{radius,height,radius*.87f},yaw,variation,leaf,Material::Needles,.82f);
    }
}
void appendShale(WorldMesh& mesh,Vec3 root,float size,float yaw,float variation) {
    const Vec3 color{.69f+.12f*variation,.65f-.09f*variation,.60f-.12f*variation};
    appendScenery(mesh,shalePoints,shaleTriangles,root,{size,size*(.58f+.40f*variation),size*.69f},
                  yaw,variation,color,Material::Stone,.78f);
}
}
