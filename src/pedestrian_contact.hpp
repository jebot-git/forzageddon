#pragma once
#include "vehicle_contact.hpp"
#include "mayhem.hpp"

namespace fz {
// The mover is an oriented prism over its actual X/Z footprint. The target
// uses the interpolated MD3 triangles, including gaps between moving limbs.
VehicleContact sweepPedestrian(const MovingOutline& mover,float startY,float finishY,float height,
                               float pitch,float roll,const Actor& pedestrian,float oldGround,float newGround);
}
