#pragma once

#include "streaming.hpp"
#include <cstdint>
#include <filesystem>

namespace fz {
enum class DistantTileKind { Empty,RTIN,Exact,Fallback };

class DistantTerrain {
public:
    explicit DistantTerrain(const std::filesystem::path& file);
    bool available() const { return !records.empty(); }
    DistantTileKind kind(ChunkKey key) const;
    ChunkGeometry tile(ChunkKey key) const;
private:
    struct Record {std::uint32_t offset{},bytes{};DistantTileKind kind=DistantTileKind::Fallback;};
    std::vector<std::uint8_t> data;
    std::vector<Record> records;
    const Record* get(ChunkKey key) const;
};
}
