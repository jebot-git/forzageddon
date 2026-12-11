#pragma once

#include "matrix.hpp"
#include "mesh.hpp"
#include <array>
#include <compare>
#include <span>
#include <vector>

namespace fz {
struct ChunkKey {int x{},z{}; auto operator<=>(const ChunkKey&) const=default;};
constexpr int chunkSize=256,chunkRadius=2,residentLimit=25;
constexpr int distantRadius=4;
constexpr int distantLimit=(2*distantRadius+1)*(2*distantRadius+1)-residentLimit;
ChunkKey chunkAt(float x,float z);
std::array<ChunkKey,residentLimit> chunkWindow(float x,float z);
std::array<ChunkKey,distantLimit> distantWindow(ChunkKey center);
struct DrawBounds {iron::Vec3 low{},high{};};
DrawBounds drawBounds(std::span<const iron::WorldVertex> vertices);
struct DrawRange {int first{},count{}; DrawBounds bounds{};};
struct Triangle {iron::Vec3 a,b,c;};
struct StaticRange {DrawRange draw; std::vector<Triangle> occluders;};
struct ChunkGeometry {
    iron::WorldMesh triangles;
    std::vector<iron::Vec3> normals;
    std::vector<StaticRange> ranges;
};
ChunkGeometry streamedLandscape(ChunkKey key,bool distant=false);
ChunkGeometry prepareChunk(iron::WorldMesh source);

// Conservative screen-space coverage. Only fully covered cells receive depth.
// The near test for an occludee is against the farthest depth of each occluder.
class Visibility {
public:
    class ProjectedBounds {
        friend class Visibility;
        int x0{},y0{},x1{},y1{};
        float nearDepth{};
        bool crossesNear{};
    };
private:
    struct Point {float x,y,z,w;};
    static constexpr int cols=40,rows=24;
    avp::Matrix matrix;
    std::array<float,cols*rows> depth;
    Point project(iron::Vec3) const;
    void cover(std::span<const Point> polygon,float farDepth);
public:
    explicit Visibility(const avp::Matrix&);
    bool projectBounds(DrawBounds,ProjectedBounds&) const;
    bool inFrustum(DrawBounds) const;
    bool hidden(const ProjectedBounds&) const;
    bool hidden(DrawBounds) const;
    void add(const Triangle&);
    void addSolid(DrawBounds);
};
}
