#pragma once

#include "render.hpp"

namespace fz {
inline constexpr float showroomPlatformHeight=.12f;
iron::WorldMesh showroomInterior();
void addShowroomShadow(iron::WorldMesh&,iron::Vec3 low,iron::Vec3 high);
avp::Matrix showroomPose(const Camera&,iron::Vec3 low,iron::Vec3 high);
}
