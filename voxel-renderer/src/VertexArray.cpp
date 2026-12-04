#include "voxel_renderer/VertexArray.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>

namespace voxel_renderer {

VertexArray::VertexArray() {
    glGenVertexArrays(1, &id_);
    if (id_ == 0) throw std::runtime_error("OpenGL failed to allocate vertex array");
}

VertexArray::~VertexArray() { if (id_ != 0) glDeleteVertexArrays(1, &id_); }

VertexArray::VertexArray(VertexArray&& other) noexcept : id_(std::exchange(other.id_, 0)) {}

VertexArray& VertexArray::operator=(VertexArray&& other) noexcept {
    if (this != &other) {
        if (id_ != 0) glDeleteVertexArrays(1, &id_);
        id_ = std::exchange(other.id_, 0);
    }
    return *this;
}

void VertexArray::bind() const noexcept { glBindVertexArray(id_); }
void VertexArray::unbind() noexcept { glBindVertexArray(0); }

void VertexArray::addVertexBuffer(const VertexBuffer& buffer, const BufferLayout& layout) {
    if (id_ == 0) throw std::logic_error("cannot configure a moved-from vertex array");
    if (buffer.id() == 0) throw std::invalid_argument("vertex buffer is not a valid OpenGL object");
    if (layout.elements().empty() || layout.stride() == 0)
        throw std::invalid_argument("vertex buffer layout cannot be empty");

    GLint maximumAttributes = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maximumAttributes);
    if (maximumAttributes <= 0 || layout.elements().size() > static_cast<std::size_t>(maximumAttributes))
        throw std::length_error("vertex layout uses more attributes than the current OpenGL context supports");

    if (layout.stride() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()))
        throw std::length_error("vertex layout stride exceeds OpenGL GLsizei range");

    bind();
    buffer.bind();
    std::size_t offset = 0;
    GLuint attributeIndex = 0;
    for (const auto& element : layout.elements()) {
        glEnableVertexAttribArray(attributeIndex);
        const auto* pointer = reinterpret_cast<const void*>(static_cast<std::uintptr_t>(offset));
        if (element.type == GL_FLOAT) {
            glVertexAttribPointer(attributeIndex, static_cast<GLint>(element.componentCount),
                                  element.type, element.normalized,
                                  static_cast<GLsizei>(layout.stride()), pointer);
        } else {
            glVertexAttribIPointer(attributeIndex, static_cast<GLint>(element.componentCount),
                                   element.type, static_cast<GLsizei>(layout.stride()), pointer);
        }
        offset += element.sizeBytes;
        ++attributeIndex;
    }
    VertexBuffer::unbind();
    unbind();
}

} // namespace voxel_renderer
