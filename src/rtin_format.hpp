#pragma once

#include <cstdint>
#include <span>

namespace fz::rtin {
inline constexpr char magic[8]={'F','Z','R','T','I','N','1','\0'};
inline constexpr int headerBytes=24,recordBytes=12,grid=65,maxVertices=65*65,maxTriangles=64*64*2;
inline constexpr std::size_t maxFileBytes=32*1024*1024;
// Non-cryptographic integrity checks for a versioned, local rendering asset.
inline std::uint32_t checksum(std::span<const std::uint8_t> bytes) {
    std::uint32_t result=2166136261u;
    for(auto byte:bytes) result=(result^byte)*16777619u;
    return result;
}
}
