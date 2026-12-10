#pragma once

#include "driving.hpp"
#include "mesh.hpp"

#include <array>
#include <filesystem>
#include <vector>

namespace fz {
inline constexpr float worldLimit = 245.f;
struct WorldBox { float minX, minZ, maxX, maxZ; };
struct Gate { float x, z, yaw; };

struct RoadPoint { float x,z; };
struct Road { std::vector<RoadPoint> points; Surface surface; float halfWidth; };
const std::vector<Road>& roads();

float groundHeight(float x, float z);
Surface surfaceAt(float x, float z);
iron::WorldMesh staticWorld();
const std::vector<WorldBox>& colliders();
const std::vector<Gate>& asphaltGates();
const std::vector<Gate>& gravelGates();

enum class ModelKind { Car, Pedestrian, Crate };

class ActorModels {
public:
    explicit ActorModels(const std::filesystem::path& assetsDirectory);
    // Angles in radians. Cars face +Z at rest. Pedestrian pose ranges from 0 to 1.
    void append(iron::WorldMesh&, ModelKind, iron::Vec3 pos, float yaw,
                float pitch = 0, float roll = 0, iron::Vec3 tint = {1,1,1},
                float pose = 0) const;
private:
    struct Frames { iron::WorldMesh first, last; };
    std::array<Frames,3> models_;
};
}
