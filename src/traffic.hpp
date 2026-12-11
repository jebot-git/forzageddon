#pragma once
#include "world.hpp"
#include <cstdint>

namespace fz {
inline constexpr int trafficBodies=13,trafficVariants=24,trafficTriangleLimit=1400;
struct TrafficSpec {float width,height,length;RallySetup setup;};
struct TrafficLook {int body;unsigned paint;};
const TrafficSpec& trafficSpec(int variant);
const TrafficLook& trafficLook(int variant);
TrafficGroundPose trafficPoseAt(const Actor&,float x,float z,float (*height)(float,float));
TrafficGroundPose trafficPose(const Actor&,float (*height)(float,float)=groundHeight);

// Compact, colour-preserving exterior meshes. Wrecks use the same vertices as
// the intact GPU instances, with independent front/rear/left/right offsets.
class TrafficFleet {
    struct Point {std::array<std::int16_t,3> mm;std::array<std::array<std::int8_t,3>,4> dents;};
    struct Face {std::array<std::uint16_t,3> vertices;std::uint32_t color;};
    struct Wheel {iron::Vec3 center;float radius,halfWidth;Point hub;};
    struct Body {
        std::vector<Point> points;
        std::vector<Face> faces;
        void wheels(const std::array<Wheel,4>&,int donor);
        void lamps(const TrafficSpec&,int donor);
        void fit(const TrafficSpec&);
    };
    std::array<Body,trafficBodies> bodies;
    bool read(const std::filesystem::path&);
    void build(const ActorModels&);
public:
    TrafficFleet(const std::filesystem::path& directory,const ActorModels& donors);
    static void bake(const std::filesystem::path& directory,const std::filesystem::path& output);
    void append(iron::WorldMesh&,int variant,iron::Vec3 origin={},float yaw=0,float pitch=0,float roll=0,
                const Damage& damage={}) const;
private:
    TrafficFleet()=default;
    void write(const std::filesystem::path&) const;
};
}
