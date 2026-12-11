#pragma once
#include "graphics.hpp"
#include <stdexcept>
#include <string>

namespace fz {
inline void initializeWindowsGL() {
    // opengl32 exports the OpenGL 1.1 entry points. Load newer functions
    // against the WGL context SDL has just made current on this thread.
    glewExperimental = GL_TRUE;
    const auto status = glewInit();
    if (status != GLEW_OK)
        throw std::runtime_error(std::string("Cannot initialize OpenGL: ") +
                                 reinterpret_cast<const char*>(glewGetErrorString(status)));
    if (!GLEW_VERSION_3_3)
        throw std::runtime_error("Forzageddon requires OpenGL 3.3");
}
}
