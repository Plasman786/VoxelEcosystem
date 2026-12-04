#include "voxel_renderer/Renderer.hpp"

#include <stdexcept>

namespace voxel_renderer {

GraphicsInfo Renderer::graphicsInfo() {
    const auto* vendor = glGetString(GL_VENDOR);
    const auto* renderer = glGetString(GL_RENDERER);
    const auto* version = glGetString(GL_VERSION);
    if (vendor == nullptr || renderer == nullptr || version == nullptr) {
        throw std::runtime_error("OpenGL diagnostics requested without a valid current context");
    }
    GLint major = 0;
    GLint minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    return {
        reinterpret_cast<const char*>(vendor),
        reinterpret_cast<const char*>(renderer),
        reinterpret_cast<const char*>(version),
        major,
        minor
    };
}

void Renderer::setClearColor(float r, float g, float b, float a) const noexcept {
    glClearColor(r, g, b, a);
}

void Renderer::clear(bool color, bool depth) const noexcept {
    GLbitfield mask = 0;
    if (color) mask |= GL_COLOR_BUFFER_BIT;
    if (depth) mask |= GL_DEPTH_BUFFER_BIT;
    if (mask != 0) glClear(mask);
}

void Renderer::drawIndexed(const VertexArray& vertexArray, const IndexBuffer& indexBuffer,
                           const Shader& shader) const noexcept {
    shader.bind();
    vertexArray.bind();
    indexBuffer.bind();
    glDrawElements(GL_TRIANGLES, indexBuffer.count(), GL_UNSIGNED_INT, nullptr);
}

} // namespace voxel_renderer
