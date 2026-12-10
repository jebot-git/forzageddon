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
ChunkKey chunkAt(float x,float z);
std::array<ChunkKey,residentLimit> chunkWindow(float x,float z);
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
ChunkGeometry prepareChunk(iron::WorldMesh source);

// Conservative screen-space coverage. Only fully covered cells receive depth.
// The near test for an occludee is against the farthest depth of each occluder.
class Visibility {
    struct Point {float x,y,z,w;};
    struct Rect {int x0,y0,x1,y1;float nearDepth;bool crossesNear;};
    static constexpr int cols=40,rows=24;
    avp::Matrix matrix;
    std::array<float,cols*rows> depth;
    Point project(iron::Vec3) const;
    bool rectangle(DrawBounds,Rect&) const;
    void cover(std::span<const Point> polygon,float farDepth);
public:
    explicit Visibility(const avp::Matrix&);
    bool inFrustum(DrawBounds) const;
    bool hidden(DrawBounds) const;
    void add(const Triangle&);
    void addSolid(DrawBounds);
};
}
