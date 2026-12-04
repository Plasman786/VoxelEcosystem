#pragma once

#include "voxel_renderer/BufferLayout.hpp"
#include "voxel_renderer/VertexBuffer.hpp"

#include "voxel_renderer/GL.hpp"

namespace voxel_renderer {

class VertexArray {
public:
    VertexArray();
    ~VertexArray();

    VertexArray(const VertexArray&) = delete;
    VertexArray& operator=(const VertexArray&) = delete;
    VertexArray(VertexArray&& other) noexcept;
    VertexArray& operator=(VertexArray&& other) noexcept;

    void bind() const noexcept;
    static void unbind() noexcept;
    void addVertexBuffer(const VertexBuffer& buffer, const BufferLayout& layout);
    GLuint id() const noexcept { return id_; }

private:
    GLuint id_{0};
};

} // namespace voxel_renderer
