#include "roster.hpp"
#include <array>

namespace fz {
namespace {
using enum DriveLayout;
// Original game specifications. The tire, drag, gearing and yaw columns are
// relative to the Cinder, so the first entry reproduces its original setup.
constexpr std::array<CarSpec,carCount> cars{{
    // Name, class, engine, cylinders, kilograms, kW, rev limit, driven axle(s),
    // road/loose grip, drag, final drive, yaw inertia, centre-of-gravity height.
    {"CINDER R4",         "Group A hatch",      "2.0 TURBO I4", 4,1200,250,7050,AWD, 1.00f,1.00f,1.00f,1.00f,1.00f,.49f},
    {"VELA S2",           "Sports coupe",       "2.0 TURBO I4", 4,1245,264,7050,AWD, 1.04f, .93f, .87f, .95f, .95f,.44f},
    {"LARCH ESTATE",      "Station wagon",      "2.3 TURBO I5", 5,1490,181,6500,AWD,  .94f,1.02f,1.11f,1.01f,1.17f,.54f},
    {"MERIDIAN 1600",     "Classic saloon",     "1.6 TWIN CAM", 4, 945,101,6900,RWD,  .92f, .96f,1.02f,1.08f, .91f,.52f},
    {"PIKA SPRINT",       "Hot hatch",          "1.6 SPORT I4", 4, 880,143,7700,FWD, 1.01f, .91f, .89f,1.15f, .76f,.47f},
    {"KESTREL TOURER",    "Minivan",            "2.4 TOURING I4",4,1670,128,6100,FWD, .87f, .89f,1.33f,1.03f,1.35f,.67f},
    {"UNION INTERCEPTOR", "Pursuit sedan",      "5.7 V8",       8,1785,305,6350,RWD, 1.03f, .85f,1.07f, .91f,1.25f,.53f},
    {"BRASS EIGHT",       "Vintage tourer",     "STRAIGHT EIGHT",8,1340, 76,4200,RWD, .72f, .82f,1.54f,1.02f,1.30f,.65f},
    {"PARCEL EXPRESS",    "Step van",           "3.0 DIESEL I4",4,2340,108,4300,RWD,  .82f, .88f,1.82f,1.14f,1.67f,.79f},
    {"NOMAD 452",         "Cabover 4x4",        "2.7 UTILITY I4",4,1920,114,5350,AWD, .86f,1.19f,1.56f,1.22f,1.26f,.74f},
    {"TUNDRA SCOUT",      "Open 4x4",           "3.8 FIELD V6", 6,1385,169,5950,AWD,  .89f,1.23f,1.32f,1.16f,1.07f,.67f},
    {"SOLSTICE GT",       "Grand tourer",       "4.2 V8",       8,1485,324,7500,RWD, 1.13f, .82f, .76f, .90f,1.02f,.41f},
    {"BREAKWATER UTE",    "Sport pickup",       "5.0 V8",       8,1530,241,6300,RWD,  .94f,1.05f,1.22f,1.04f,1.21f,.60f},
    {"SWITCHBACK RS",     "Hillclimb hatch",    "2.1 TURBO I4", 4,1050,317,7750,AWD, 1.12f,1.05f,1.23f,1.13f, .84f,.43f},
    {"OUTRIDER BAJA",     "Raid pickup",        "5.6 RACE V8",  8,1700,290,6750,AWD,  .94f,1.34f,1.50f,1.12f,1.32f,.71f},
    {"VECTOR PX",         "Closed prototype",   "3.0 RACE V6",  6, 955,371,8650,RWD, 1.24f, .74f, .70f, .88f, .80f,.36f}
}};
}
const CarSpec& carSpec(int modelIndex) {
    return cars[modelIndex >= 0 && modelIndex < carCount ? modelIndex : 0];
}
const char* driveName(DriveLayout layout) {
    switch (layout) {
    case DriveLayout::FWD: return "FWD";
    case DriveLayout::RWD: return "RWD";
    default: return "AWD";
    }
}
} // namespace fz
