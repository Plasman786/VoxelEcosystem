#pragma once

#include "voxel_renderer/Camera.hpp"
#include "voxel_world/ChunkCoord.hpp"

#include <glm/vec3.hpp>

namespace voxel_application {

// Keeps the logical world position in integer chunk coordinates plus a small
// local float position. The renderer camera is always kept within one chunk.
class WorldCamera {
public:
    explicit WorldCamera(voxel_world::ChunkCoord initialChunk = {0, 1, 2},
                         glm::vec3 initialLocalPosition = {8.0f, 8.0f, 8.0f});

    void processKeyboard(voxel_renderer::CameraMovement direction, float deltaSeconds);
    void processMouseMovement(float xOffset, float yOffset);
    void processScroll(float yOffset);

    voxel_world::ChunkCoord chunkCoordinate() const noexcept { return chunkCoordinate_; }
    const glm::vec3& localPosition() const noexcept { return camera_.position(); }
    voxel_renderer::Camera& rendererCamera() noexcept { return camera_; }
    const voxel_renderer::Camera& rendererCamera() const noexcept { return camera_; }

private:
    void rebaseAfterMovement();
    static void rebaseAxis(float& localPosition, std::int64_t& chunkCoordinate);

    voxel_world::ChunkCoord chunkCoordinate_;
    voxel_renderer::Camera camera_;
};

} // namespace voxel_application
