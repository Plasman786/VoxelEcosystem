#pragma once

#include "voxel_renderer/IndexBuffer.hpp"

#include <string>
#include "voxel_renderer/Shader.hpp"
#include "voxel_renderer/VertexArray.hpp"

#include "voxel_renderer/GL.hpp"

namespace voxel_renderer {

// Renderer assumes an OpenGL context is already current. Window/context
// creation and destruction belong to the application, not this library.
struct GraphicsInfo {
    std::string vendor;
    std::string renderer;
    std::string version;
    int majorVersion{};
    int minorVersion{};
};

class Renderer {
public:
    // Requires a current OpenGL context and a successfully initialised GL loader.
    static GraphicsInfo graphicsInfo();
    void setClearColor(float r, float g, float b, float a = 1.0f) const noexcept;
    void clear(bool color = true, bool depth = true) const noexcept;
    void drawIndexed(const VertexArray& vertexArray, const IndexBuffer& indexBuffer,
                     const Shader& shader) const noexcept;
};

} // namespace voxel_renderer
