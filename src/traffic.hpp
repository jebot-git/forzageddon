#pragma once
#include "world.hpp"
#include <cstdint>
#include <span>

namespace fz {
inline constexpr int trafficBodies=13,trafficVariants=24,trafficTriangleLimit=1400;
struct TrafficSpec {
    float width,height,length;
    RallySetup setup;
    constexpr float halfTrack() const { return width*.405f; }
    constexpr float halfWheelbase() const { return length*.307f; }
};
struct TrafficLook {int body;unsigned paint;};
const TrafficSpec& trafficSpec(int variant);
const TrafficLook& trafficLook(int variant);
std::span<const RoadPoint> trafficOutline(int variant);
RoadPoint trafficDentPoint(int variant,const Damage&,RoadPoint local);
TrafficGroundPose trafficPoseAt(const Actor&,float x,float z,float (*height)(float,float));
TrafficGroundPose trafficPose(const Actor&,float (*height)(float,float)=groundHeight);

// Compact, colour-preserving exterior meshes. Wrecks use the same vertices as
// the intact GPU instances, with independent front/rear/left/right offsets.
class TrafficFleet {
    struct Point {std::array<std::int16_t,3> mm;std::array<std::array<std::int16_t,3>,4> dents;};
    struct Face {std::array<std::uint16_t,3> vertices;std::uint32_t color;};
    struct Wheel {iron::Vec3 center;float radius,halfWidth;};
    struct Body {
        std::vector<Point> points;
        std::vector<Face> faces;
        void wheels(const std::array<Wheel,4>&,int bodyIndex);
        void coachwork(int body);
        void damageFields(const TrafficSpec& spec);
    };
    std::array<Body,trafficBodies> bodies;
    bool read(const std::filesystem::path&);
    void build();
public:
    explicit TrafficFleet(const std::filesystem::path& directory);
    static void bake(const std::filesystem::path& directory,const std::filesystem::path& output);
    void append(iron::WorldMesh&,int variant,iron::Vec3 origin={},float yaw=0,float pitch=0,float roll=0,
                const Damage& damage={}) const;
private:
    TrafficFleet()=default;
    void write(const std::filesystem::path&) const;
};
}
