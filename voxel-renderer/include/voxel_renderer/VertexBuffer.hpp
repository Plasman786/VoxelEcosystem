#pragma once

#include "voxel_renderer/GL.hpp"

#include <cstddef>

namespace voxel_renderer {

class VertexBuffer {
public:
    VertexBuffer(const void* data, std::size_t sizeBytes, GLenum usage = GL_STATIC_DRAW);
    ~VertexBuffer();

    VertexBuffer(const VertexBuffer&) = delete;
    VertexBuffer& operator=(const VertexBuffer&) = delete;
    VertexBuffer(VertexBuffer&& other) noexcept;
    VertexBuffer& operator=(VertexBuffer&& other) noexcept;

    void bind() const noexcept;
    static void unbind() noexcept;
    void update(const void* data, std::size_t sizeBytes, std::size_t offsetBytes = 0) const;
    GLuint id() const noexcept { return id_; }

private:
    GLuint id_{0};
    std::size_t sizeBytes_{0};
};

} // namespace voxel_renderer
