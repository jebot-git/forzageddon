#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>

namespace fz {
struct TrackedGrip {
    float x{},y{},z{};
    bool tracked{},held{};
};

class VirtualWheel {
public:
    // The projected line between hands measures wheel rotation without relying
    // on either controller's orientation or the driver's changing head pose.
    std::optional<float> steer(const std::array<TrackedGrip,2>& hands,float seatRightX,float seatRightZ,bool enabled) {
        const auto& left=hands[0];
        const auto& right=hands[1];
        if(!enabled || !left.tracked || !right.tracked) {
            reset();
            return {};
        }
        if(!left.held || !right.held) {
            active=false;
            if(!left.held && !right.held) releaseRequired=false;
            return {};
        }
        if(releaseRequired) return {};
        const float dx=right.x-left.x,dz=right.z-left.z;
        const float x=dx*seatRightX+dz*seatRightZ,y=right.y-left.y;
        const float depth=dz*seatRightX-dx*seatRightZ;
        const float span=std::hypot(x,y);
        if(!std::isfinite(span) || !std::isfinite(depth) || span<.18f || span>.95f || std::abs(depth)>.5f) {
            reset();
            return {};
        }
        constexpr float pi=std::numbers::pi_v<float>;
        const float angle=std::atan2(y,x);
        if(!active) {
            if(std::abs(angle)>pi/5) {
                reset();
                return {};
            }
            active=true;
            previousAngle=angle;
            rotation=0.f;
        } else {
            const float delta=std::remainder(angle-previousAngle,2.f*pi);
            if(std::abs(delta)>pi*.4f) {
                reset();
                return {};
            }
            rotation+=delta;
            previousAngle=angle;
        }
        constexpr float deadzone=pi/60,fullLock=pi*65/180;
        return -std::copysign(std::clamp((std::abs(rotation)-deadzone)/(fullLock-deadzone),0.f,1.f),rotation);
    }

    // One shift per deliberate thumbstick motion. While tracked steering is
    // selected this leaves both hands free to grip the virtual wheel.
    int shift(float stickY,bool enabled) {
        if(!enabled) {
            shiftReady=false;
            return 0;
        }
        if(std::abs(stickY)<.28f) shiftReady=true;
        if(!shiftReady || std::abs(stickY)<.72f) return 0;
        shiftReady=false;
        return stickY>0.f?1:-1;
    }

    void reset() {
        active=false;
        releaseRequired=true;
    }

private:
    bool active{}, releaseRequired{true}, shiftReady{};
    float previousAngle{}, rotation{};
};
}
