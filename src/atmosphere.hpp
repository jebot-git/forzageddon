#pragma once
#include "render.hpp"

namespace fz {
void buildSky(iron::WorldMesh&,const Camera&,const Environment&);
void addPrecipitation(iron::WorldMesh&,const Camera&,const Game&);
}
