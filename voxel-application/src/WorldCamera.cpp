#include "voxel_application/WorldCamera.hpp"

#include "voxel_world/ChunkCoord.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace voxel_application {
namespace {

bool finiteVector(const glm::vec3& value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

void checkedAdd(std::int64_t& value, std::int64_t delta) {
    constexpr auto minimumChunk = std::numeric_limits<std::int64_t>::min() /
                                  voxel_world::kChunkSize;
    constexpr auto maximumChunk = std::numeric_limits<std::int64_t>::max() /
                                  voxel_world::kChunkSize;
    if ((delta > 0 && value > maximumChunk - delta) ||
        (delta < 0 && value < minimumChunk - delta)) {
        throw std::overflow_error("camera crossed the signed 64-bit voxel-world boundary");
    }
    value += delta;
}

} // namespace

WorldCamera::WorldCamera(voxel_world::ChunkCoord initialChunk,
                         glm::vec3 initialLocalPosition)
    : chunkCoordinate_(initialChunk), camera_(initialLocalPosition) {
    constexpr auto minimumChunk = std::numeric_limits<std::int64_t>::min() /
                                  voxel_world::kChunkSize;
    constexpr auto maximumChunk = std::numeric_limits<std::int64_t>::max() /
                                  voxel_world::kChunkSize;
    if (initialChunk.x < minimumChunk || initialChunk.x > maximumChunk ||
        initialChunk.y < minimumChunk || initialChunk.y > maximumChunk ||
        initialChunk.z < minimumChunk || initialChunk.z > maximumChunk) {
        throw std::out_of_range("initial camera chunk is outside the signed 64-bit voxel world");
    }
    if (!finiteVector(initialLocalPosition) ||
        initialLocalPosition.x < 0.0f || initialLocalPosition.x >= voxel_world::kChunkSize ||
        initialLocalPosition.y < 0.0f || initialLocalPosition.y >= voxel_world::kChunkSize ||
        initialLocalPosition.z < 0.0f || initialLocalPosition.z >= voxel_world::kChunkSize) {
        throw std::invalid_argument("initial camera position must be inside its chunk");
    }
}

void WorldCamera::processKeyboard(voxel_renderer::CameraMovement direction,
                                  float deltaSeconds) {
    camera_.processKeyboard(direction, deltaSeconds);
    rebaseAfterMovement();
}

void WorldCamera::processMouseMovement(float xOffset, float yOffset) {
    camera_.processMouseMovement(xOffset, yOffset);
}

void WorldCamera::processScroll(float yOffset) {
    camera_.processScroll(yOffset);
}

void WorldCamera::rebaseAfterMovement() {
    glm::vec3 local = camera_.position();
    rebaseAxis(local.x, chunkCoordinate_.x);
    rebaseAxis(local.y, chunkCoordinate_.y);
    rebaseAxis(local.z, chunkCoordinate_.z);
    camera_.setPosition(local);
}

void WorldCamera::rebaseAxis(float& localPosition, std::int64_t& chunkCoordinate) {
    if (!std::isfinite(localPosition)) {
        throw std::runtime_error("camera local position became non-finite");
    }

    const double chunkOffsetValue = std::floor(
        static_cast<double>(localPosition) / static_cast<double>(voxel_world::kChunkSize));
    // Camera movement is capped to 1.25 voxels per update, so a valid local
    // position can cross at most one boundary on any axis in one update.
    if (chunkOffsetValue < -1.0 || chunkOffsetValue > 1.0) {
        throw std::logic_error("camera movement exceeded the supported per-frame rebase distance");
    }
    const auto chunkOffset = static_cast<std::int64_t>(chunkOffsetValue);
    if (chunkOffset == 0) return;

    checkedAdd(chunkCoordinate, chunkOffset);
    localPosition -= static_cast<float>(chunkOffset) *
                     static_cast<float>(voxel_world::kChunkSize);

    // Correct a possible float-rounding edge at exactly 0 or 16.
    if (localPosition < 0.0f) {
        checkedAdd(chunkCoordinate, -1);
        localPosition += static_cast<float>(voxel_world::kChunkSize);
    } else if (localPosition >= static_cast<float>(voxel_world::kChunkSize)) {
        checkedAdd(chunkCoordinate, 1);
        localPosition -= static_cast<float>(voxel_world::kChunkSize);
    }
}

} // namespace voxel_application
