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
    std::optional<float> steer(const std::array<TrackedGrip,2>& hands,float seatRightX,float seatRightZ,bool enabled,
                               std::optional<std::array<float,2>> seatHub={}) {
        if(!enabled) {
            reset();
            return {};
        }
        if(!hands[0].held && !hands[1].held) {
            reset();
            return {};
        }

        std::array<Point,2> points{};
        unsigned visible=0;
        for(unsigned i=0;i<2;++i) {
            const auto& h=hands[i];
            points[i]={h.x*seatRightX+h.z*seatRightZ,h.y};
            if(h.held && h.tracked && std::isfinite(points[i].x) && std::isfinite(points[i].y))
                visible|=1u<<i;
        }
        if(!active && visible) {
            // With one hand, use its normal nine or three o'clock grip to locate
            // the hub. A two-handed first grab establishes the actual hand span.
            const unsigned first=(visible&1u)?0u:1u;
            center=points[first];
            center.x+=first==0?.20f:-.20f;
            if(visible==3 && length(points[1]-points[0])>.08f)
                center=(points[0]+points[1])*.5f;
            if(seatHub) {
                const Point hub{(*seatHub)[0],(*seatHub)[1]};
                const float distance=length(points[first]-hub);
                // Use the rendered hub for grips near the cabin rim, including
                // twelve o'clock. A driver can also hold a wheel in free space.
                if(distance>.04f && distance<.36f) center=hub;
            }
            active=true;
        }

        // Only a hand observed on consecutive frames can turn the wheel.
        // Releasing, regripping or reacquiring the other hand introduces no delta.
        const unsigned continuous=previousVisible&visible;
        if(continuous) {
            const Point oldSpan=previous[1]-previous[0],newSpan=points[1]-points[0];
            if(continuous==3 && length(oldSpan)>.08f && length(newSpan)>.08f) {
                const float delta=angleChange(oldSpan,newSpan);
                const Point oldMid=(previous[0]+previous[1])*.5f;
                const Point newMid=(points[0]+points[1])*.5f;
                // Translate the hub with the hands. After a hand-over-hand grip
                // the hub can be off the midpoint of the two contact positions.
                const Point offset=center-oldMid;
                const float c=std::cos(delta),s=std::sin(delta);
                center=newMid+Point{c*offset.x-s*offset.y,s*offset.x+c*offset.y};
                turn(delta);
            } else {
                const unsigned hand=(continuous&1u)?0u:1u;
                const Point before=previous[hand]-center,after=points[hand]-center;
                if(length(before)>.04f && length(after)>.04f) turn(angleChange(before,after));
            }
        }
        previous=points;
        previousVisible=visible;
        if(!active) return {};
        constexpr float deadzone=std::numbers::pi_v<float>/60.f;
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
        previousVisible=0;
        rotation=0.f;
    }

private:
    bool active{}, shiftReady{};
    struct Point {
        float x{},y{};
        Point operator+(Point b) const { return {x+b.x,y+b.y}; }
        Point operator-(Point b) const { return {x-b.x,y-b.y}; }
        Point operator*(float f) const { return {x*f,y*f}; }
    };
    static float length(Point p) { return std::hypot(p.x,p.y); }
    static float angleChange(Point a,Point b) {
        return std::atan2(a.x*b.y-a.y*b.x,a.x*b.x+a.y*b.y);
    }
    static constexpr float fullLock=std::numbers::pi_v<float>*65.f/180.f;
    void turn(float delta) {
        // A tracking discontinuity re-baselines the grip at its present angle.
        if(std::abs(delta)<=std::numbers::pi_v<float>*.5f)
            rotation=std::clamp(rotation+delta,-fullLock,fullLock);
    }
    unsigned previousVisible{};
    std::array<Point,2> previous{};
    Point center{};
    float rotation{};
};
}
