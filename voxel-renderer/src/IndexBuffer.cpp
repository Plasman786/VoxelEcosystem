#include "voxel_renderer/IndexBuffer.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

namespace voxel_renderer {

IndexBuffer::IndexBuffer(const std::uint32_t* indices, std::size_t count, GLenum usage) {
    if (indices == nullptr || count == 0) throw std::invalid_argument("index buffer requires non-empty index data");
    if (count > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()))
        throw std::length_error("index count exceeds OpenGL GLsizei range");
    if (count > static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max()) / sizeof(std::uint32_t))
        throw std::length_error("index buffer is too large for OpenGL");
    count_ = static_cast<GLsizei>(count);
    glGenBuffers(1, &id_);
    if (id_ == 0) throw std::runtime_error("OpenGL failed to allocate index buffer");
    // Upload through GL_ARRAY_BUFFER so construction does not require a VAO
    // to be bound. bind() later attaches this buffer as an element buffer to
    // whichever VAO is active at draw time.
    glBindBuffer(GL_ARRAY_BUFFER, id_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(count * sizeof(std::uint32_t)), indices, usage);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

IndexBuffer::~IndexBuffer() { if (id_ != 0) glDeleteBuffers(1, &id_); }

IndexBuffer::IndexBuffer(IndexBuffer&& other) noexcept
    : id_(std::exchange(other.id_, 0)), count_(std::exchange(other.count_, 0)) {}

IndexBuffer& IndexBuffer::operator=(IndexBuffer&& other) noexcept {
    if (this != &other) {
        if (id_ != 0) glDeleteBuffers(1, &id_);
        id_ = std::exchange(other.id_, 0);
        count_ = std::exchange(other.count_, 0);
    }
    return *this;
}

void IndexBuffer::bind() const noexcept { glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, id_); }
void IndexBuffer::unbind() noexcept { glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); }

} // namespace voxel_renderer
