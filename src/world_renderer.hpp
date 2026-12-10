#pragma once

#include "mesh_renderer.hpp"
#include "headlights.hpp"
#include "render.hpp"

namespace fz {
class WorldRenderer {
public:
    explicit WorldRenderer(const iron::WorldMesh& scenery);
    ~WorldRenderer();
    // Update once per display time. Both eyes use the same material and actor state.
    void update(Scene&,const Camera&,const Game&,HudOptions);
    void draw(const avp::Matrix& projection,int width,int height);
private:
    void stream(iron::MeshRenderer::GpuMesh&,const iron::WorldMesh&);
    void updateAtlas(RoadCondition);
    void updateSun(const iron::WorldMesh&,const Environment&);
    iron::WorldMesh litScenery;
    std::vector<iron::Vec3> normals;
    int sunStep{-1},cloudStep{-1};
    iron::MeshRenderer renderer;
    Headlights headlights;
    float headlightStrength{};
    iron::MeshRenderer::GpuMesh terrain,actors,sky,overlay;
    iron::MeshFrame worldFrame;
    GLuint atlas{};
    int wetStep{-1},snowStep{-1};
};
}
