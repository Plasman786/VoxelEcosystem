#include "voxel_renderer/VertexBuffer.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

namespace voxel_renderer {

VertexBuffer::VertexBuffer(const void* data, std::size_t sizeBytes, GLenum usage)
    : sizeBytes_(sizeBytes) {
    if (sizeBytes == 0) throw std::invalid_argument("vertex buffer cannot be empty");
    if (sizeBytes > static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max()))
        throw std::length_error("vertex buffer is too large for OpenGL");
    glGenBuffers(1, &id_);
    if (id_ == 0) throw std::runtime_error("OpenGL failed to allocate vertex buffer");
    bind();
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeBytes), data, usage);
    unbind();
}

VertexBuffer::~VertexBuffer() { if (id_ != 0) glDeleteBuffers(1, &id_); }

VertexBuffer::VertexBuffer(VertexBuffer&& other) noexcept
    : id_(std::exchange(other.id_, 0)), sizeBytes_(std::exchange(other.sizeBytes_, 0)) {}

VertexBuffer& VertexBuffer::operator=(VertexBuffer&& other) noexcept {
    if (this != &other) {
        if (id_ != 0) glDeleteBuffers(1, &id_);
        id_ = std::exchange(other.id_, 0);
        sizeBytes_ = std::exchange(other.sizeBytes_, 0);
    }
    return *this;
}

void VertexBuffer::bind() const noexcept { glBindBuffer(GL_ARRAY_BUFFER, id_); }
void VertexBuffer::unbind() noexcept { glBindBuffer(GL_ARRAY_BUFFER, 0); }

void VertexBuffer::update(const void* data, std::size_t sizeBytes, std::size_t offsetBytes) const {
    if (sizeBytes != 0 && data == nullptr)
        throw std::invalid_argument("vertex buffer update data cannot be null");
    if (offsetBytes > sizeBytes_ || sizeBytes > sizeBytes_ - offsetBytes)
        throw std::out_of_range("vertex buffer update exceeds allocated storage");
    bind();
    glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(offsetBytes),
                    static_cast<GLsizeiptr>(sizeBytes), data);
}

} // namespace voxel_renderer
