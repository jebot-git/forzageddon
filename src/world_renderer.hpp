#pragma once

#include "mesh_renderer.hpp"
#include "headlights.hpp"
#include "distant_terrain.hpp"
#include "cockpit.hpp"
#include "render.hpp"
#include <future>
#include <map>

namespace fz {
struct StreamStats {
    int onlineDrawn{};
    int cells{}, distantTiles{}, bakedDistantTiles{}, gpuVertices{}, uploaded{}, batches{}, frustumCulled{}, occluded{}, drawn{}, drawCalls{};
};
class WorldRenderer {
public:
    WorldRenderer(const Scene&,const std::filesystem::path& assets);
    ~WorldRenderer();
    void update(Scene&,const Camera&,const Game&,HudOptions,const Camera* notificationView=nullptr);
    void draw(const avp::Matrix& projection,int width,int height,const avp::Matrix* seatProjection=nullptr);
    const StreamStats& stats() const { return totals; }
    bool showroomReady() const { return inShowroom && displayCar.count && serviceBay.count && overlay.count; }
private:
    struct StaticMesh {
        iron::MeshRenderer::GpuMesh gpu;
        GLuint normalBuffer{};
        std::vector<StaticRange> ranges;
    };
    struct Cell {StaticMesh legacy,regional; bool detailed{},distant{};};
    struct Pending {ChunkKey key{}; std::future<ChunkGeometry> result;};
    void stream(iron::MeshRenderer::GpuMesh&,const iron::WorldMesh&);
    void updateAtlas(RoadCondition);
    void release(StaticMesh&);
    void upload(StaticMesh&,const ChunkGeometry&);
    void residentAt(const Camera&);
    void openMirrors();
    void drawMirrors(const avp::Matrix& projection);
    void drawWorld(const avp::Matrix& projection,bool rearView);
    void visible(const avp::Matrix&,std::vector<Headlights::Slice>& terrain,std::vector<Headlights::Slice>& moving);
    void casters(std::vector<Headlights::Slice>& terrain,std::vector<Headlights::Slice>& moving) const;
    std::map<ChunkKey,ChunkGeometry> legacySource;
    std::map<ChunkKey,Cell> resident;
    DistantTerrain landscape;
    Pending pending;
    std::optional<ChunkKey> center;
    iron::Vec3 cameraEye;
    std::vector<DrawRange> movingRanges;
    std::vector<DrawBounds> nearbyBuildings;
    struct Candidate {const StaticRange* part; GLuint vao; float distance; Visibility::ProjectedBounds bounds;};
    std::vector<Candidate> candidates;
    std::vector<Headlights::Slice> terrainSlices,movingSlices;
    struct TrafficDraw {
        DrawRange range;
        avp::Matrix model;
    };
    iron::MeshRenderer::GpuMesh trafficMesh;
    std::array<DrawRange,trafficVariants> trafficRanges{};
    std::vector<TrafficDraw> trafficDraws;
    struct OnlineDraw {
        iron::MeshRenderer::GpuMesh mesh{};
        DrawBounds local{};
        DrawRange world{};
        avp::Matrix pose{};
        std::array<int,4> appearance{-1,-1,-1,-1};
        std::string registration;
        bool present{};
    };
    std::map<std::uint32_t,OnlineDraw> onlineDraws;
    void updateOnlineCars(Scene&,const Camera&,const Game&);
    StreamStats totals;
    iron::MeshRenderer renderer;
    Headlights headlights;
    float headlightStrength{};
    iron::MeshRenderer::GpuMesh actors,sky,overlay,mirrorGlass,instruments;
    struct ShowroomBuild {
        int catalog,kit;
        unsigned paint;
        RallySetup setup;
        VehicleTune tune;
        std::string registration;
        bool operator==(const ShowroomBuild&) const = default;
    };
    void updateShowroom(Scene&,const Camera&,const Game&,HudOptions);
    void drawShowroom(const avp::Matrix&);
    bool inShowroom{};
    std::optional<ShowroomBuild> showroomBuild;
    iron::MeshRenderer::GpuMesh serviceBay,displayCar;
    DrawBounds displayBounds{};
    avp::Matrix bayPose{},displayPose{};
    std::optional<avp::Matrix> garageProjection;
    std::array<Mirror,3> mirrorRig{};
    GLuint mirrorFramebuffer{},mirrorTexture{},mirrorDepth{};
    int reflectedVertices{};
    iron::MeshFrame worldFrame;
    GLuint atlas{};
    int wetStep{-1},snowStep{-1};
};
}
