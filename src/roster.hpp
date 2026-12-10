#pragma once

namespace fz {
inline constexpr int carCount = 16;
enum class DriveLayout { AWD, FWD, RWD };

struct CarSpec {
    const char* name;
    const char* category;
    const char* engineName;
    int cylinders;
    float massKg, powerKw, redlineRpm; // Factory mass, rated engine output and rev limit.
    DriveLayout defaultDrive;
    float asphaltGrip, looseGrip; // Tire multipliers on top of the selected stage setup.
    float drag, finalDrive, yawInertia; // Ratios to the Cinder R4 factory chassis.
    float cgHeight; // Centre of gravity above the contact plane, metres.
};

// Garage/save order is stable. An unknown ID resolves to the starter car.
const CarSpec& carSpec(int modelIndex);
const char* driveName(DriveLayout layout);
} // namespace fz
