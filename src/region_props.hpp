#pragma once
#include "mesh.hpp"

namespace fz {
void appendServiceTent(iron::WorldMesh&, float x, float y, float z, float yaw);
void appendRaceFlag(iron::WorldMesh&, float x, float y, float z, float yaw);
void appendTree(iron::WorldMesh&,iron::Vec3 root,float height,float radius,float yaw,float variation,bool broadleaf);
void appendShale(iron::WorldMesh&,iron::Vec3 root,float size,float yaw,float variation);
}
