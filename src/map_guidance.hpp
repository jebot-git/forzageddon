#pragma once
#include "world.hpp"

namespace fz {
struct MapPin;
// Recalculate the local approach as the car moves. The regional road graph is immutable.
class MapGuidance {
public:
    void update(RoadPoint car,const MapPin*);
    const std::vector<RoadPoint>& path() const { return path_; }
    RoadPoint lookAhead(RoadPoint car,float metres) const;
    float distance() const { return metres_; }
private:
    const MapPin* destination_{};
    RoadPoint lastPosition_{};
    std::vector<RoadPoint> path_;
    float metres_{};
};
}
