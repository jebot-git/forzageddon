#pragma once
#include "mesh_renderer.hpp"
#include <array>
#include <span>

namespace fz {
class Headlights {
public:
    Headlights();
    ~Headlights();
    Headlights(const Headlights&)=delete;
    Headlights& operator=(const Headlights&)=delete;
    using Mesh=iron::MeshRenderer::GpuMesh;
    // Both eyes sample the same light-space depth, generated once per display time.
    struct Contact {
        std::array<float,4> center;
        std::array<float,2> facing;
        std::array<float,2> extent{1.12f,2.30f}; // shadow half-width and half-length in metres
    };
    static constexpr int maxContacts=16;
    struct Slice {GLuint vao{}; int first{},count{}; const avp::Matrix* model{};};
    void setSun(iron::Vec3 direction,float direct,float ambient);
    void prepare(const iron::MeshFrame&,std::span<const Slice> terrain,std::span<const Slice> actors);
    void draw(const iron::MeshFrame&,float,std::span<const Slice> terrain,std::span<const Slice> actors);
    void setContacts(const std::array<Contact,maxContacts>&,int count);
    void prepare(const iron::MeshFrame&,const Mesh& terrain,const Mesh& actors);
    void draw(const iron::MeshFrame&,float strength,const Mesh& terrain,const Mesh& actors);
private:
    GLuint colorProgram{},depthProgram{},shadowTexture{},shadowFbo{};
    GLint projection{},lightProjection{},depthProjection{},origin{},axis{},intensity{},ambient{},tint{},fog{},hasAtlas{};
    GLint litTerrain{},sun{},solarAmbient{};
    GLint drawModel{},drawHasModel{},shadowModel{},shadowHasModel{};
    GLint contactCount{},centers{},facings{},receivesContacts{};
    avp::Matrix lampMatrix{};
};
}
