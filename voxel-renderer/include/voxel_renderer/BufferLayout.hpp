#pragma once

#include "voxel_renderer/GL.hpp"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <vector>

namespace voxel_renderer {

struct BufferElement {
    GLuint componentCount{};
    GLenum type{GL_FLOAT};
    GLboolean normalized{GL_FALSE};
    std::size_t sizeBytes{};
};

class BufferLayout {
public:
    BufferLayout() = default;
    BufferLayout(std::initializer_list<BufferElement> elements) {
        for (const auto& element : elements) add(element);
    }

    void addFloat(GLuint componentCount, GLboolean normalized = GL_FALSE) {
        add({componentCount, GL_FLOAT, normalized, sizeof(float) * componentCount});
    }

    void addUnsignedInt(GLuint componentCount) {
        add({componentCount, GL_UNSIGNED_INT, GL_FALSE, sizeof(std::uint32_t) * componentCount});
    }

    const std::vector<BufferElement>& elements() const noexcept { return elements_; }
    std::size_t stride() const noexcept { return stride_; }

private:
    void add(BufferElement element) {
        if (element.componentCount == 0 || element.componentCount > 4) {
            throw std::invalid_argument("vertex attributes must contain between one and four components");
        }
        if (element.type != GL_FLOAT && element.type != GL_UNSIGNED_INT) {
            throw std::invalid_argument("unsupported vertex attribute type");
        }
        elements_.push_back(element);
        stride_ += element.sizeBytes;
    }

    std::vector<BufferElement> elements_;
    std::size_t stride_{0};
};

} // namespace voxel_renderer
