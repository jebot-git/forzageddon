#pragma once

#include <array>
#include <string_view>

namespace fz {
enum class RadioRegion { CinderVale, Dyfi, GreatOrme, Mydroilyn, NantYMoch, YDiafol, Count };

RadioRegion radioRegionAt(float x,float z);

inline constexpr std::string_view radioStationName(RadioRegion region) {
    constexpr std::array<std::string_view,static_cast<unsigned>(RadioRegion::Count)> names{
        "Cinder FM", "Dyfi Forest Radio", "Great Orme Coast", "Mydroilyn Jazz",
        "Nant Night Drive", "Y Diafol Underground"
    };
    return names[static_cast<unsigned>(region)];
}
}
