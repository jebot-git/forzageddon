#pragma once
#include "mesh.hpp"

namespace fz {
struct Explosion;
void appendExplosion(iron::WorldMesh&,const Explosion&,iron::Vec3 eye);
}
