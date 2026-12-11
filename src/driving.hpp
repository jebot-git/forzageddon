#pragma once

#include "damage.hpp"
#include "environment.hpp"
#include "roster.hpp"
#include <array>
#include <span>
#include <cstddef>
#include <cstdint>

namespace fz {
struct WorldBox;
enum class Surface { Asphalt, Gravel, Grass };
enum class RallySetup { Tarmac, Gravel, Raid };
float vehicleMass(RallySetup,int modelIndex=0); // Kilograms.

enum class TuneItem { Engine, Gearbox, Drive, FinalDrive, Tires, Suspension, Brakes, Steering, Shifting, Differential, AntiRoll, Count };
struct VehicleTune {
    bool operator==(const VehicleTune&) const = default;
    std::array<std::uint8_t,static_cast<std::size_t>(TuneItem::Count)> choices{};
};
const char* tuneName(TuneItem);
const char* tuneValue(const VehicleTune&,TuneItem,int modelIndex=0);
RallySetup tireSetupFor(RallySetup,const VehicleTune&);
float tireRadius(RallySetup fittedTireSetup); // Unloaded MD3 tread radius, metres.
float engineRedlineRpm(const VehicleTune&,int modelIndex=0);
float ratedPowerKw(const VehicleTune&,int modelIndex=0);
DriveLayout driveLayout(const VehicleTune&,int modelIndex=0);
int engineCylinders(const VehicleTune&,int modelIndex=0);
int tuneIndex(const VehicleTune&,TuneItem);
void setTuneIndex(VehicleTune&,TuneItem,int);
void cycleTune(VehicleTune&,TuneItem,int delta=1);
bool isManual(const VehicleTune&);
std::array<float,2> frontSteeringAngles(float centreAngle); // Left and right wheel angles, radians.

struct WheelContact {
    float normalLoad{}, compression{}, slip{}; // Newtons, metres, and normalised combined slip.
    float hubTravel{}; // Displacement from the loaded ride height, positive on compression.
    bool grounded{};
    Surface surface{};
    float gripCoefficient{}, rollingResistance{}; // Conditions at this tire’s contact patch.
    float angle{}; // Rotation about this wheel’s axle, radians.
    float lateralForce{}, aligningMoment{}; // Contact force (N) and pneumatic self-aligning moment (Nm).
    float rimSpeed{}, previousHeight{}; // Circumferential wheel speed in m/s.
};

struct TerrainImpact {
    float speed{}, normalX{}, normalZ{}; // Closing speed normal to the surface, and horizontal normal components.
};

struct Car {
    // Metres, metres per second and radians. Forward is +Z at zero yaw.
    float x{}, z{}, yaw{}, vx{}, vz{}, y{}, pitch{}, roll{};
    float wheelspin{}, yawRate{}, steeringAngle{}, verticalSpeed{};
    int modelIndex{};
    RallySetup setup{RallySetup::Tarmac};
    VehicleTune tune{};
    Damage damage{};
    std::array<WheelContact, 4> wheels{}; // Front left, front right, rear left, rear right.
    std::array<float,4> wheelAngles() const {
        return {wheels[0].angle, wheels[1].angle, wheels[2].angle, wheels[3].angle};
    }
    std::array<float,4> wheelTravel() const {
        return {wheels[0].hubTravel, wheels[1].hubTravel, wheels[2].hubTravel, wheels[3].hubTravel};
    }
    bool airborne{}, initialized{};
    TerrainImpact terrainImpact{};
    int gear{1}; // -1 reverse, 0 neutral, 1..6 forward.
    bool shiftUpHeld{}, shiftDownHeld{};
    float rpm{1000.f}, landingSpeed{}, pitchRate{}, rollRate{}, shiftTime{};
    float previousHeight{}, lastTravel{}; // Used by the uniform-height compatibility overload.
};

struct Controls {
    float throttle{}, brake{}, steer{}; // Pedals 0..1, steer -1..1, +1 turns right.
    bool handbrake{}, boost{}, shiftUp{}, shiftDown{};
    static constexpr int Sequential = -2;
    int selectedGear{Sequential};
    float handbrakePressure{};
};

using HeightSampler = float (*)(float x, float z);
using SurfaceSampler = Surface (*)(float x, float z);
void drive(Car&, const Controls&, HeightSampler, SurfaceSampler, float dt, RoadCondition road={},
           HeightSampler solidTerrain=nullptr,std::span<const WorldBox> roofs={});
void drive(Car&, const Controls&, Surface uniformSurface, float centreHeight, float dt, RoadCondition road={});
} // namespace fz
