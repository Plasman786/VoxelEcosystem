#pragma once

#include "voxel_renderer/GL.hpp"

#include <cstddef>
#include <cstdint>

namespace voxel_renderer {

class IndexBuffer {
public:
    IndexBuffer(const std::uint32_t* indices, std::size_t count, GLenum usage = GL_STATIC_DRAW);
    ~IndexBuffer();

    IndexBuffer(const IndexBuffer&) = delete;
    IndexBuffer& operator=(const IndexBuffer&) = delete;
    IndexBuffer(IndexBuffer&& other) noexcept;
    IndexBuffer& operator=(IndexBuffer&& other) noexcept;

    void bind() const noexcept;
    static void unbind() noexcept;
    GLsizei count() const noexcept { return count_; }
    GLuint id() const noexcept { return id_; }

private:
    GLuint id_{0};
    GLsizei count_{0};
};

} // namespace voxel_renderer
