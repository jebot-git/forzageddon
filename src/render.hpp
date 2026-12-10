#pragma once
#include "game.hpp"
#include "matrix.hpp"
#include "xr64.hpp"
#include <filesystem>

namespace fz {
struct Camera {
    iron::Vec3 eye, right, up, forward;
    float aspect{}, slope{};
    avp::Matrix projection() const;
};
Camera chaseCamera(const Game&, float yaw, float aspect);
Camera seatCamera(const Game&);
struct HudOptions { bool help{}; bool showScores{}; bool vr{}; };
class Dashboard {
    struct Glyph { float advance{}; std::vector<std::array<float,2>> points; };
    using Face = std::array<Glyph,95>;
    Face normal, display;
    static Face load(const std::filesystem::path&);
public:
    explicit Dashboard(const std::filesystem::path&);
    void append(iron::WorldMesh&,const Camera&,const Game&,HudOptions) const;
};
class Scene {
    iron::WorldMesh scenery, vertices;
    ActorModels models;
    Dashboard hud;
    unsigned submitted{};
    iron::WorldMesh combined;
public:
    explicit Scene(const std::filesystem::path&);
    const iron::WorldMesh& environment() const { return scenery; }
    const iron::WorldMesh& build(const Camera&, const Game&, HudOptions);
    void draw(xr64::Engine&, const Camera&, const Game&, HudOptions);
};
}
