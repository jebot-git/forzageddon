#pragma once

#include "driving.hpp"
#include "mesh.hpp"
#include "matrix.hpp"

#include <array>
#include <filesystem>
#include <vector>

namespace fz {
inline constexpr float worldLimit = 245.f;
struct Actor;
struct Gib;
class Mayhem;
void populateRoadside(Mayhem&);
void appendRoadside(iron::WorldMesh&,const Actor&);
struct WorldBox { float minX, minZ, maxX, maxZ; };
struct Gate { float x, z, yaw; };

struct RoadPoint { float x,z; };
struct Road { std::vector<RoadPoint> points; Surface surface; float halfWidth; };
const std::vector<Road>& roads();

float groundHeight(float x, float z);
// Northbound launch decks with their low end at z. Dimensions are in metres.
struct Ramp { float x,z,halfWidth,length,rise; };
const std::array<Ramp,3>& ramps();
const Ramp& stuntRamp();
float driveHeight(float x,float z);
Surface driveSurface(float x,float z);
Surface surfaceAt(float x, float z);
iron::WorldMesh staticWorld();
const std::vector<WorldBox>& colliders();
const std::vector<Gate>& asphaltGates();
const std::vector<Gate>& gravelGates();

enum class ModelKind { Car, Pedestrian, Crate, Coupe, GibHead, GibTorso, GibArm, GibLeg, Spectator,
                       Larch, Meridian, Pika, Kestrel, Union, Brass, Parcel, Nomad,
                       Tundra, Solstice, Breakwater, Switchback, Outrider, Vector, GibRightArm, GibRightLeg,
                       SpectatorHead, SpectatorTorso, SpectatorArm, SpectatorRightArm,
                       SpectatorLeg, SpectatorRightLeg, RallyDog, Count };
ModelKind modelForCar(int rosterIndex);
const char* modelAssetName(ModelKind);

float bodyLift(RallySetup, const VehicleTune&);
inline constexpr float modelHalfTrack=.895f,modelHalfWheelbase=1.30f;
struct TrafficGroundPose {float y,pitch,roll;};
TrafficGroundPose trafficGroundPose(float x,float z,float yaw,float (*height)(float,float)=groundHeight);
avp::Matrix actorModelMatrix(iron::Vec3 origin,float yaw,float pitch,float roll);
class ActorModels {
public:
    explicit ActorModels(const std::filesystem::path& assetsDirectory);
    // Angles in radians. Cars face +Z at rest. Pedestrian pose ranges from 0 to 1.
    void append(iron::WorldMesh&, ModelKind, iron::Vec3 pos, float yaw,
                float pitch = 0, float roll = 0, iron::Vec3 tint = {1,1,1},
                float pose = 0) const;
    void appendGib(iron::WorldMesh&, const Gib&) const;
    void appendCar(iron::WorldMesh&, ModelKind body, iron::Vec3 pos, float yaw,
                   float pitch, float roll, iron::Vec3 livery, RallySetup, const Damage&,
                   float wheelSteer = 0, float wheelSpin = 0) const;
    void appendCar(iron::WorldMesh&, ModelKind body, iron::Vec3 pos, float yaw,
                   float pitch, float roll, iron::Vec3 livery, RallySetup, const Damage&,
                   float wheelSteer, const std::array<float,4>& wheelAngles,
                   const VehicleTune& tune = {}, int bodyKit = 0) const;
private:
    struct Part {
        iron::WorldMesh base;
        // Deltas retain the exact vertex order of the MD3 surface. Cars store
        // three progressive shapes per panel and pedestrians store a walk pose.
        std::vector<std::vector<iron::Vec3>> deltas;
        int setup{-1}, bodyKit{-1};
        bool paint{}, wheel{};
    };
    const std::vector<Part>& partsFor(ModelKind) const;
    std::filesystem::path directory_;
    mutable std::array<std::vector<Part>,size_t(ModelKind::Count)> models_;
    mutable std::array<uint64_t,size_t(ModelKind::Count)> lastUse_{};
    mutable uint64_t useCounter_{};
};
}
