#pragma once
#include "mesh_renderer.hpp"

namespace fz {
// Add the local headlamp contribution to the already visible material surfaces.
class Headlights {
public:
    Headlights();
    ~Headlights();
    void draw(const iron::MeshFrame&,float strength,const iron::MeshRenderer::GpuMesh& terrain,const iron::MeshRenderer::GpuMesh& actors);
private:
    GLuint program{};
    GLint projection{},origin{},axis{},intensity{},ambient{},fog{};
};
}
