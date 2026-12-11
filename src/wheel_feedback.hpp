#pragma once

#include "driving.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace fz {
struct WheelFeedbackSample {
    float torque{}, lowRumble{}, highRumble{};
};

class WheelFeedbackModel {
    std::optional<std::uint32_t> lastImpact;

public:
    void reset() { lastImpact.reset(); }

    WheelFeedbackSample sample(const Car& car,std::uint32_t nowMs,bool impact,float forceGain,bool forceInvert) {
        if(impact)lastImpact=nowMs;
        // Unsigned elapsed time also handles SDL's 32-bit millisecond clock wrapping.
        const std::uint32_t age=lastImpact ? nowMs - *lastImpact : 180u;
        if(age>=180)lastImpact.reset();
        const float hit=lastImpact ? .85f : 0.f;
        const float kick=lastImpact ? hit*.45f*std::sin(float(age)*.055f) : 0.f;

        float slip=0.f,roughness=0.f;
        for(const auto& tire:car.wheels)if(tire.grounded) {
            slip=std::max(tire.slip,slip);
            roughness+=std::clamp((tire.rollingResistance-.014f)*8.f,0.f,.5f)*.25f;
        }
        const float motion=std::clamp(std::hypot(car.vx,car.vz)/17.f,0.f,1.f);
        const float texture=roughness*motion*.4f*std::sin(float(nowMs%1000)*.061f);
        const float moment=car.wheels[0].aligningMoment+car.wheels[1].aligningMoment;
        const float force=moment/135.f+texture+kick;
        auto unit=[](float v){return std::isfinite(v)?std::clamp(v,0.f,1.f):0.f;};
        WheelFeedbackSample result;
        if(std::isfinite(force))
            result.torque=std::clamp(force,-1.f,1.f)*(forceInvert?-1.f:1.f)*unit(forceGain);
        result.lowRumble=unit(hit+slip*.5f+roughness*motion);
        result.highRumble=unit(hit*.75f+roughness*motion*.8f+slip*motion*.2f);
        return result;
    }
};
}
