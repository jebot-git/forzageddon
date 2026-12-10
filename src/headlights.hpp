#pragma once
#include "mesh_renderer.hpp"
#include <array>

namespace fz {
class Headlights {
public:
    Headlights();
    ~Headlights();
    Headlights(const Headlights&)=delete;
    Headlights& operator=(const Headlights&)=delete;
    using Mesh=iron::MeshRenderer::GpuMesh;
    // Both eyes sample the same light-space depth, generated once per display time.
    struct Contact {std::array<float,4> center; std::array<float,2> facing;};
    static constexpr int maxContacts=16;
    void setContacts(const std::array<Contact,maxContacts>&,int count);
    void prepare(const iron::MeshFrame&,const Mesh& terrain,const Mesh& actors);
    void draw(const iron::MeshFrame&,float strength,const Mesh& terrain,const Mesh& actors);
private:
    GLuint colorProgram{},depthProgram{},shadowTexture{},shadowFbo{};
    GLint projection{},lightProjection{},depthProjection{},origin{},axis{},intensity{},ambient{},tint{},fog{},hasAtlas{};
    GLint contactCount{},centers{},facings{},receivesContacts{};
    avp::Matrix lampMatrix{};
};
}
