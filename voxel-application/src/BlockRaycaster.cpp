#include "voxel_application/BlockRaycaster.hpp"

#include "voxel_world/ChunkCoord.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <cstdint>
#include <limits>

namespace voxel_application {
namespace {

bool finiteVector(const glm::vec3& value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool checkedAdd(std::int64_t value, int offset, std::int64_t& result) noexcept {
    if ((offset > 0 && value > std::numeric_limits<std::int64_t>::max() - offset) ||
        (offset < 0 && value < std::numeric_limits<std::int64_t>::min() - offset)) {
        return false;
    }
    result = value + offset;
    return true;
}

int directionStep(float value) noexcept {
    return value > 0.0f ? 1 : (value < 0.0f ? -1 : 0);
}

} // namespace

std::optional<voxel_world::BlockId> BlockRaycaster::blockAt(
    const std::array<std::int64_t, 3>& worldVoxel,
    const ChunkMap& loadedChunks) {
    const auto x = voxel_world::splitWorldCoordinate(worldVoxel[0]);
    const auto y = voxel_world::splitWorldCoordinate(worldVoxel[1]);
    const auto z = voxel_world::splitWorldCoordinate(worldVoxel[2]);
    const voxel_world::ChunkCoord coordinate{x.chunk, y.chunk, z.chunk};
    const auto chunk = loadedChunks.find(coordinate);
    if (chunk == loadedChunks.end()) return std::nullopt;
    const auto block = chunk->second.get(static_cast<std::int32_t>(x.local),
                                         static_cast<std::int32_t>(y.local),
                                         static_cast<std::int32_t>(z.local));
    if (!voxel_world::isKnownBlockId(block)) return std::nullopt;
    return block;
}

std::optional<BlockHit> BlockRaycaster::cast(
    voxel_world::ChunkCoord originChunk,
    const glm::vec3& localOrigin,
    const glm::vec3& direction,
    const ChunkMap& loadedChunks,
    float maximumDistance) {
    if (!finiteVector(localOrigin) || !finiteVector(direction) ||
        !std::isfinite(maximumDistance) || maximumDistance < 0.0f ||
        localOrigin.x < 0.0f || localOrigin.x >= static_cast<float>(voxel_world::kChunkSize) ||
        localOrigin.y < 0.0f || localOrigin.y >= static_cast<float>(voxel_world::kChunkSize) ||
        localOrigin.z < 0.0f || localOrigin.z >= static_cast<float>(voxel_world::kChunkSize)) {
        return std::nullopt;
    }

    const float directionLength = glm::length(direction);
    if (!std::isfinite(directionLength) || directionLength <= 1.0e-7f) return std::nullopt;
    const glm::vec3 ray = direction / directionLength;

    int cellX = static_cast<int>(std::floor(localOrigin.x));
    int cellY = static_cast<int>(std::floor(localOrigin.y));
    int cellZ = static_cast<int>(std::floor(localOrigin.z));
    const int stepX = directionStep(ray.x);
    const int stepY = directionStep(ray.y);
    const int stepZ = directionStep(ray.z);

    // At an exact grid boundary, a ray travelling in the negative direction
    // starts in the voxel on the negative side, not the voxel it is leaving.
    if (stepX < 0 && localOrigin.x == static_cast<float>(cellX)) --cellX;
    if (stepY < 0 && localOrigin.y == static_cast<float>(cellY)) --cellY;
    if (stepZ < 0 && localOrigin.z == static_cast<float>(cellZ)) --cellZ;

    std::array<std::int64_t, 3> worldVoxel{};
    try {
        worldVoxel[0] = voxel_world::worldCoordinate(originChunk.x, 0);
        worldVoxel[1] = voxel_world::worldCoordinate(originChunk.y, 0);
        worldVoxel[2] = voxel_world::worldCoordinate(originChunk.z, 0);
    } catch (...) {
        return std::nullopt;
    }
    if (!checkedAdd(worldVoxel[0], cellX, worldVoxel[0]) ||
        !checkedAdd(worldVoxel[1], cellY, worldVoxel[1]) ||
        !checkedAdd(worldVoxel[2], cellZ, worldVoxel[2])) {
        return std::nullopt;
    }

    const auto makeHit = [&](const voxel_world::BlockId block, float distance,
                             const glm::ivec3& normal) -> std::optional<BlockHit> {
        BlockHit hit;
        hit.voxel = worldVoxel;
        hit.block = block;
        hit.distance = distance;
        hit.faceNormal = normal;
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const int offset = axis == 0U ? normal.x : (axis == 1U ? normal.y : normal.z);
            if (!checkedAdd(worldVoxel[axis], offset, hit.adjacentVoxel[axis])) {
                return std::nullopt;
            }
        }
        return hit;
    };

    auto initialBlock = blockAt(worldVoxel, loadedChunks);
    if (!initialBlock.has_value()) return std::nullopt; // unloaded chunks are not empty space
    if (voxel_world::isRenderable(*initialBlock)) {
        return makeHit(*initialBlock, 0.0f, glm::ivec3(0));
    }

    const float infinity = std::numeric_limits<float>::infinity();
    const float deltaX = stepX == 0 ? infinity : 1.0f / std::abs(ray.x);
    const float deltaY = stepY == 0 ? infinity : 1.0f / std::abs(ray.y);
    const float deltaZ = stepZ == 0 ? infinity : 1.0f / std::abs(ray.z);
    float maximumX = stepX > 0
        ? (static_cast<float>(cellX + 1) - localOrigin.x) / ray.x
        : (stepX < 0 ? (localOrigin.x - static_cast<float>(cellX)) / -ray.x : infinity);
    float maximumY = stepY > 0
        ? (static_cast<float>(cellY + 1) - localOrigin.y) / ray.y
        : (stepY < 0 ? (localOrigin.y - static_cast<float>(cellY)) / -ray.y : infinity);
    float maximumZ = stepZ > 0
        ? (static_cast<float>(cellZ + 1) - localOrigin.z) / ray.z
        : (stepZ < 0 ? (localOrigin.z - static_cast<float>(cellZ)) / -ray.z : infinity);

    for (;;) {
        const float distance = std::min({maximumX, maximumY, maximumZ});
        if (!std::isfinite(distance) || distance > maximumDistance) return std::nullopt;
        const float tieTolerance = 1.0e-6f * std::max(1.0f, std::abs(distance));
        const bool crossX = std::abs(maximumX - distance) <= tieTolerance;
        const bool crossY = std::abs(maximumY - distance) <= tieTolerance;
        const bool crossZ = std::abs(maximumZ - distance) <= tieTolerance;

        glm::ivec3 normal(0);
        int normalAxis = -1;
        float largestComponent = -1.0f;
        if (crossX) {
            if (!checkedAdd(worldVoxel[0], stepX, worldVoxel[0])) return std::nullopt;
            cellX += stepX;
            maximumX += deltaX;
            if (std::abs(ray.x) > largestComponent) {
                largestComponent = std::abs(ray.x);
                normalAxis = 0;
            }
        }
        if (crossY) {
            if (!checkedAdd(worldVoxel[1], stepY, worldVoxel[1])) return std::nullopt;
            cellY += stepY;
            maximumY += deltaY;
            if (std::abs(ray.y) > largestComponent) {
                largestComponent = std::abs(ray.y);
                normalAxis = 1;
            }
        }
        if (crossZ) {
            if (!checkedAdd(worldVoxel[2], stepZ, worldVoxel[2])) return std::nullopt;
            cellZ += stepZ;
            maximumZ += deltaZ;
            if (std::abs(ray.z) > largestComponent) normalAxis = 2;
        }
        if (normalAxis == 0) normal.x = -stepX;
        else if (normalAxis == 1) normal.y = -stepY;
        else if (normalAxis == 2) normal.z = -stepZ;

        const auto block = blockAt(worldVoxel, loadedChunks);
        if (!block.has_value()) return std::nullopt;
        if (voxel_world::isRenderable(*block)) return makeHit(*block, distance, normal);
    }
}

} // namespace voxel_application
