#pragma once
#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace fz {
inline constexpr std::array<std::string_view,8> driverIconNames{
    "Wheel","Flag","Bolt","Peak","Star","Arrow","Crown","Paw"
};
inline constexpr std::array<std::array<unsigned char,8>,8> driverIconPixels{{
    {0x3c,0x42,0x81,0xff,0x99,0x5a,0x24,0x18},
    {0x7e,0x54,0x6a,0x54,0x6a,0x40,0x40,0x40},
    {0x0e,0x1c,0x38,0x7e,0x0c,0x18,0x30,0x20},
    {0x00,0x18,0x3c,0x66,0x5a,0xc3,0xff,0x00},
    {0x18,0x18,0x7e,0xff,0x3c,0x3c,0x66,0x42},
    {0x18,0x3c,0x7e,0xff,0x18,0x18,0x18,0x18},
    {0x00,0x81,0xa5,0xff,0x7e,0x7e,0x00,0x00},
    {0x00,0x24,0xa5,0xa5,0x18,0x3c,0x7e,0x66}
}};
struct DriverIdentity {
    std::string name{"Driver"};
    int icon{};
    std::string registration{"XR64"};
    bool operator==(const DriverIdentity&) const = default;
};
inline bool validDriverIdentity(const DriverIdentity& d) {
    return d.icon>=0 && static_cast<unsigned>(d.icon)<driverIconNames.size() &&
        !d.name.empty() && d.name.size()<=20 && d.name.find_first_not_of(' ')!=std::string::npos &&
        std::all_of(d.name.begin(),d.name.end(),[](unsigned char c){return c>=32 && c<=126;}) &&
        !d.registration.empty() && d.registration.size()<=8 &&
        d.registration.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos &&
        std::all_of(d.registration.begin(),d.registration.end(),[](char c){
            return (c>='A'&&c<='Z') || (c>='0'&&c<='9') || c==' ' || c=='-';
        });
}
}
