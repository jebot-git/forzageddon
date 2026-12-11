#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace fz {
struct WorldBox {
    float minX,minZ,maxX,maxZ;
    // Unspecified tops are used by map bounds and legacy horizontal blockers.
    float topY=std::numeric_limits<float>::infinity(),roofSlope{};
    bool contains(float x,float z) const {return x>=minX && x<=maxX && z>=minZ && z<=maxZ;}
    float heightAt(float x,float z) const {
        if(roofSlope==0.f) return topY;
        const bool alongX=maxX-minX>=maxZ-minZ;
        const float across=alongX?std::clamp(z,minZ,maxZ)-(minZ+maxZ)*.5f:
                                  std::clamp(x,minX,maxX)-(minX+maxX)*.5f;
        return topY-roofSlope*std::abs(across);
    }
};
}
