#pragma once

#include "mesh_renderer.hpp"
#include "headlights.hpp"
#include "render.hpp"
#include <future>
#include <map>

namespace fz {
struct StreamStats {
    int cells{}, gpuVertices{}, uploaded{}, batches{}, frustumCulled{}, occluded{}, drawn{}, drawCalls{};
};
class WorldRenderer {
public:
    explicit WorldRenderer(const iron::WorldMesh& scenery);
    ~WorldRenderer();
    void update(Scene&,const Camera&,const Game&,HudOptions);
    void draw(const avp::Matrix& projection,int width,int height);
    const StreamStats& stats() const { return totals; }
private:
    struct StaticMesh {
        iron::MeshRenderer::GpuMesh gpu;
        GLuint normalBuffer{};
        std::vector<StaticRange> ranges;
    };
    struct Cell {StaticMesh legacy,regional; bool detailed{};};
    struct Pending {ChunkKey key{}; std::future<ChunkGeometry> result;};
    void stream(iron::MeshRenderer::GpuMesh&,const iron::WorldMesh&);
    void updateAtlas(RoadCondition);
    void release(StaticMesh&);
    void upload(StaticMesh&,const ChunkGeometry&);
    void residentAt(const Camera&);
    void visible(const avp::Matrix&,std::vector<Headlights::Slice>& terrain,std::vector<Headlights::Slice>& moving);
    void casters(std::vector<Headlights::Slice>& terrain,std::vector<Headlights::Slice>& moving) const;
    std::map<ChunkKey,ChunkGeometry> legacySource;
    std::map<ChunkKey,Cell> resident;
    StaticMesh backdrop;
    Pending pending;
    std::optional<ChunkKey> center;
    iron::Vec3 cameraEye;
    std::vector<DrawRange> movingRanges;
    StreamStats totals;
    iron::MeshRenderer renderer;
    Headlights headlights;
    float headlightStrength{};
    iron::MeshRenderer::GpuMesh actors,sky,overlay;
    iron::MeshFrame worldFrame;
    GLuint atlas{};
    int wetStep{-1},snowStep{-1};
};
}
