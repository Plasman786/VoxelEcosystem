#include "voxel_application/BlockSelectionRenderer.hpp"

#include "voxel_renderer/GL.hpp"
#include "voxel_world/ChunkCoord.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace voxel_application {
namespace {

constexpr std::array<float, 72> kOutlineVertices{{
    // Bottom face
    -0.003f, -0.003f, -0.003f,  1.003f, -0.003f, -0.003f,
     1.003f, -0.003f, -0.003f,  1.003f, -0.003f,  1.003f,
     1.003f, -0.003f,  1.003f, -0.003f, -0.003f,  1.003f,
    -0.003f, -0.003f,  1.003f, -0.003f, -0.003f, -0.003f,
    // Top face
    -0.003f,  1.003f, -0.003f,  1.003f,  1.003f, -0.003f,
     1.003f,  1.003f, -0.003f,  1.003f,  1.003f,  1.003f,
     1.003f,  1.003f,  1.003f, -0.003f,  1.003f,  1.003f,
    -0.003f,  1.003f,  1.003f, -0.003f,  1.003f, -0.003f,
    // Vertical edges
    -0.003f, -0.003f, -0.003f, -0.003f,  1.003f, -0.003f,
     1.003f, -0.003f, -0.003f,  1.003f,  1.003f, -0.003f,
     1.003f, -0.003f,  1.003f,  1.003f,  1.003f,  1.003f,
    -0.003f, -0.003f,  1.003f, -0.003f,  1.003f,  1.003f
}};

bool subtractCoordinates(std::int64_t value, std::int64_t origin,
                         std::int64_t& difference) noexcept {
    if ((origin > 0 && value < std::numeric_limits<std::int64_t>::min() + origin) ||
        (origin < 0 && value > std::numeric_limits<std::int64_t>::max() + origin)) {
        return false;
    }
    difference = value - origin;
    return true;
}

} // namespace

BlockSelectionRenderer::BlockSelectionRenderer(const std::string& shaderPath)
    : shader_(shaderPath) {
    glGenVertexArrays(1, &vertexArray_);
    glGenBuffers(1, &vertexBuffer_);
    if (vertexArray_ == 0 || vertexBuffer_ == 0) {
        if (vertexBuffer_ != 0) glDeleteBuffers(1, &vertexBuffer_);
        if (vertexArray_ != 0) glDeleteVertexArrays(1, &vertexArray_);
        vertexBuffer_ = 0;
        vertexArray_ = 0;
        throw std::runtime_error("OpenGL could not allocate block-selection geometry");
    }

    glBindVertexArray(vertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(kOutlineVertices.size() * sizeof(float)),
                 kOutlineVertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
                          static_cast<GLsizei>(3U * sizeof(float)), nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
}

BlockSelectionRenderer::~BlockSelectionRenderer() {
    if (vertexBuffer_ != 0) glDeleteBuffers(1, &vertexBuffer_);
    if (vertexArray_ != 0) glDeleteVertexArrays(1, &vertexArray_);
}

void BlockSelectionRenderer::render(const std::optional<BlockHit>& hit,
                                    const WorldCamera& camera,
                                    float aspectRatio) const {
    if (!hit.has_value()) return;

    const auto x = voxel_world::splitWorldCoordinate(hit->voxel[0]);
    const auto y = voxel_world::splitWorldCoordinate(hit->voxel[1]);
    const auto z = voxel_world::splitWorldCoordinate(hit->voxel[2]);
    const auto origin = camera.chunkCoordinate();
    std::int64_t chunkDeltaX{};
    std::int64_t chunkDeltaY{};
    std::int64_t chunkDeltaZ{};
    if (!subtractCoordinates(x.chunk, origin.x, chunkDeltaX) ||
        !subtractCoordinates(y.chunk, origin.y, chunkDeltaY) ||
        !subtractCoordinates(z.chunk, origin.z, chunkDeltaZ)) {
        return;
    }
    // A six-block ray should be close to the camera. Refuse unreasonable
    // deltas rather than converting a huge integer into an imprecise float.
    constexpr std::int64_t kMaximumRelativeChunkDelta = 2;
    if (chunkDeltaX < -kMaximumRelativeChunkDelta || chunkDeltaX > kMaximumRelativeChunkDelta ||
        chunkDeltaY < -kMaximumRelativeChunkDelta || chunkDeltaY > kMaximumRelativeChunkDelta ||
        chunkDeltaZ < -kMaximumRelativeChunkDelta || chunkDeltaZ > kMaximumRelativeChunkDelta) {
        return;
    }

    const glm::vec3 translation(
        static_cast<float>(chunkDeltaX * voxel_world::kChunkSize) + static_cast<float>(x.local),
        static_cast<float>(chunkDeltaY * voxel_world::kChunkSize) + static_cast<float>(y.local),
        static_cast<float>(chunkDeltaZ * voxel_world::kChunkSize) + static_cast<float>(z.local));
    const glm::mat4 model = glm::translate(glm::mat4(1.0f), translation);
    const glm::mat4 mvp = camera.rendererCamera().projectionMatrix(aspectRatio, 0.1f, 512.0f) *
                          camera.rendererCamera().viewMatrix() * model;

    shader_.bind();
    shader_.setMat4("u_Mvp", mvp);
    shader_.setVec4("u_Color", 0.98f, 0.95f, 0.62f, 1.0f);
    glBindVertexArray(vertexArray_);
    glLineWidth(2.0f);
    glDrawArrays(GL_LINES, 0, 24);
    glLineWidth(1.0f);
    glBindVertexArray(0);
    voxel_renderer::Shader::unbind();
}

} // namespace voxel_application
