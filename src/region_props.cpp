#include "region_props.hpp"
#include "materials.hpp"
#include "arms.hpp"
#include <cmath>
#include <span>

namespace fz {
namespace {
struct PropVertex { float x,y,z,u,v; int material; };
#include "racing_props.inc"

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
}
