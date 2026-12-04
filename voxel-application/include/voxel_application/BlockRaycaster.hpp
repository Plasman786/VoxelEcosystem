#pragma once

#include "voxel_application/ChunkManager.hpp"

#include <array>
#include <optional>

#include <glm/vec3.hpp>

namespace voxel_application {

struct BlockHit {
    std::array<std::int64_t, 3> voxel{};
    std::array<std::int64_t, 3> adjacentVoxel{};
    voxel_world::BlockId block{voxel_world::BlockId::Air};
    glm::ivec3 faceNormal{0};
    float distance{};
};

// Integer-grid DDA ray traversal. The origin remains expressed as a 64-bit
// chunk coordinate plus a small local float position to avoid large-world
// floating-point precision loss.
class BlockRaycaster {
public:
    static std::optional<BlockHit> cast(
        voxel_world::ChunkCoord originChunk,
        const glm::vec3& localOrigin,
        const glm::vec3& direction,
        const ChunkMap& loadedChunks,
        float maximumDistance = 6.0f);

    // A missing value means that the target chunk is not currently loaded.
    static std::optional<voxel_world::BlockId> blockAt(
        const std::array<std::int64_t, 3>& worldVoxel,
        const ChunkMap& loadedChunks);
};

} // namespace voxel_application
