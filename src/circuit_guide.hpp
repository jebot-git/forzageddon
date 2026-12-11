#pragma once
#include "world.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <span>
#include <optional>
#include <numbers>

namespace fz {
struct CircuitGuidance {
    float bearing{}, metres{}; // Relative to the car. Positive bearing points right.
    std::array<Gate,5> arrows{};
    size_t count{};
};

class CircuitGuide {
    std::vector<RoadPoint> path;
    std::vector<float> metres, gates;

    float closest(RoadPoint p,float start,float end) const {
        float best=std::numeric_limits<float>::max(),progress=start;
        auto first=std::upper_bound(metres.begin(),metres.end(),start);
        for(size_t i=first-metres.begin();i<path.size() && metres[i-1]<end;++i) {
            const auto a=path[i-1],b=path[i];
            const float length=metres[i]-metres[i-1];
            const float dx=(b.x-a.x)/length,dz=(b.z-a.z)/length;
            const float t=std::clamp((p.x-a.x)*dx+(p.z-a.z)*dz,
                                     std::max(0.f,start-metres[i-1]),std::min(length,end-metres[i-1]));
            const float x=a.x+t*dx-p.x,z=a.z+t*dz-p.z;
            if(x*x+z*z<best) { best=x*x+z*z; progress=metres[i-1]+t; }
        }
        return progress;
    }

    Gate at(float m) const {
        auto after=std::upper_bound(metres.begin()+1,metres.end()-1,m);
        const size_t i=after-metres.begin();
        const auto a=path[i-1],b=path[i];
        const float t=(m-metres[i-1])/(metres[i]-metres[i-1]);
        return {std::lerp(a.x,b.x,t),std::lerp(a.z,b.z,t),std::atan2(b.x-a.x,b.z-a.z)};
    }

public:
    void prepare(std::span<const RoadPoint> line,std::span<const Gate> checkpoints) {
        path.clear(); metres.clear(); gates.clear();
        for(auto p:line) {
            const float step=path.empty()?0.f:std::hypot(p.x-path.back().x,p.z-path.back().z);
            if(!path.empty() && step<.01f) continue;
            metres.push_back(path.empty()?0.f:metres.back()+step);
            path.push_back(p);
        }
        if(path.size()<2) return;
        for(const auto& gate:checkpoints) {
            const float start=gates.empty()?0.f:gates.back();
            gates.push_back(closest({gate.x,gate.z},start,metres.back()));
        }
        // A loop may finish at its own grid.
        if(!gates.empty()) gates.back()=metres.back();
    }

    std::optional<CircuitGuidance> sample(int checkpoint,const Car& car,const Gate& gate) const {
        if(checkpoint<0 || size_t(checkpoint)>=gates.size()) return {};
        const float start=checkpoint?gates[checkpoint-1]:0.f,end=gates[checkpoint];
        const float here=closest({car.x,car.z},start,end);
        const auto onRoad=at(here);
        const float offset=std::hypot(car.x-onRoad.x,car.z-onRoad.z);
        const float along=(car.x-gate.x)*std::sin(gate.yaw)+(car.z-gate.z)*std::cos(gate.yaw);
        const bool missed=end-here<2.f && along>=0;
        const float aim=missed?std::max(start,end-13.f):std::min(end,here+(offset>12.f?2.f:14.f));
        const auto target=at(aim);
        const float yaw=std::hypot(target.x-car.x,target.z-car.z)<.1f?gate.yaw:
                        std::atan2(target.x-car.x,target.z-car.z);
        CircuitGuidance result;
        result.bearing=std::remainder(yaw-car.yaw,2.f*std::numbers::pi_v<float>);
        result.metres=std::hypot(target.x-car.x,target.z-car.z)+end-aim;
        // Anchor chevrons at fixed road stations so they stay still as the car moves.
        const float first=std::max(start+6.f,start+6.f+12.f*std::ceil((here-start-6.f)/12.f));
        for(float m=first;m<end-2.f && result.count<result.arrows.size();m+=12.f)
            result.arrows[result.count++]=at(m);
        return result;
    }
};
}
