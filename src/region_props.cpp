#include "region_props.hpp"
#include "materials.hpp"
#include <cmath>
#include <span>

namespace fz {
namespace {
struct PropVertex { float x,y,z,u,v; int material; };
#include "racing_props.inc"

void appendProp(iron::WorldMesh& mesh,const PropVertex* vertices,
                std::span<const unsigned char[3]> triangles,float x,float y,float z,float yaw) {
    const float s=std::sin(yaw),c=std::cos(yaw);
    constexpr iron::Vec3 colors[]={{.81f,.82f,.83f},{.91f,.33f,.32f},{.96f,.96f,.92f}};
    for (const auto& face:triangles) for (auto index:face) {
        const auto& v=vertices[index];
        const iron::Vec3 p{x+v.x*c+v.z*s,y+v.y,z+v.z*c-v.x*s};
        mesh.push_back({p,colors[v.material],v.u,v.v,v.material==2?3.f:0.f,float(Material::Checkers)});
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
