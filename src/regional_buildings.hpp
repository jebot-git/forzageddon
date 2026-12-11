#pragma once
#include "region.hpp"
#include "materials.hpp"
#include <span>

namespace fz {
struct FacadePanel {
    float left,right,bottom,top;
    Material material;
    iron::Vec3 tint;
    float repeat{};
};
void appendFacade(iron::WorldMesh&,iron::Vec3 start,iron::Vec3 end,float top,
                  Material,iron::Vec3 tint,float repeatU,float repeatV,std::span<const FacadePanel>);
float buildingFoundation(const WorldBox&);
WorldBox villageRoof(const RegionBuilding&);
void appendVillageBuilding(iron::WorldMesh&,const RegionBuilding&);
}
