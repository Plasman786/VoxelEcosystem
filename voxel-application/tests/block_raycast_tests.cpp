#include "voxel_application/BlockRaycaster.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void testDirectHitAndRange() {
    voxel_application::ChunkMap chunks;
    voxel_world::Chunk chunk({0, 0, 0});
    chunk.set(5, 8, 8, voxel_world::BlockId::Stone);
    chunks.emplace(chunk.coordinate(), chunk);

    const auto hit = voxel_application::BlockRaycaster::cast(
        {0, 0, 0}, {1.5f, 8.5f, 8.5f}, {1.0f, 0.0f, 0.0f}, chunks, 6.0f);
    require(hit.has_value(), "raycaster failed to hit a directly targeted block");
    require(hit->voxel == std::array<std::int64_t, 3>{{5, 8, 8}},
            "raycaster returned the wrong voxel coordinates");
    require(hit->block == voxel_world::BlockId::Stone,
            "raycaster returned the wrong block ID");
    require(hit->faceNormal == glm::ivec3(-1, 0, 0),
            "raycaster returned the wrong face normal");
    require(hit->adjacentVoxel == std::array<std::int64_t, 3>{{4, 8, 8}},
            "raycaster returned the wrong adjacent placement voxel");
    require(std::abs(hit->distance - 3.5f) < 0.001f,
            "raycaster returned an incorrect hit distance");

    const auto tooShort = voxel_application::BlockRaycaster::cast(
        {0, 0, 0}, {1.5f, 8.5f, 8.5f}, {1.0f, 0.0f, 0.0f}, chunks, 3.0f);
    require(!tooShort.has_value(), "raycaster ignored the maximum reach");
}

void testNegativeCoordinatesAndWater() {
    voxel_application::ChunkMap chunks;
    voxel_world::Chunk chunk({-1, 0, 0});
    chunk.set(13, 8, 8, voxel_world::BlockId::Water);
    chunks.emplace(chunk.coordinate(), chunk);
    const auto hit = voxel_application::BlockRaycaster::cast(
        {-1, 0, 0}, {10.5f, 8.5f, 8.5f}, {1.0f, 0.0f, 0.0f}, chunks, 6.0f);
    require(hit.has_value(), "raycaster should select renderable water blocks");
    require(hit->voxel[0] == -3 && hit->block == voxel_world::BlockId::Water,
            "raycaster mishandled negative world coordinates or water selection");
}

void testCrossChunkBoundaryAndUnloadedStop() {
    voxel_application::ChunkMap chunks;
    voxel_world::Chunk origin({0, 0, 0});
    voxel_world::Chunk adjacent({1, 0, 0});
    adjacent.set(0, 8, 8, voxel_world::BlockId::Crystal);
    chunks.emplace(origin.coordinate(), origin);
    chunks.emplace(adjacent.coordinate(), adjacent);

    const auto hit = voxel_application::BlockRaycaster::cast(
        {0, 0, 0}, {15.5f, 8.5f, 8.5f}, {1.0f, 0.0f, 0.0f}, chunks, 2.0f);
    require(hit.has_value() && hit->voxel[0] == 16,
            "raycaster failed to cross into a loaded neighbour chunk");
    require(hit->faceNormal == glm::ivec3(-1, 0, 0),
            "cross-chunk hit has the wrong face normal");

    chunks.erase({1, 0, 0});
    const auto unloaded = voxel_application::BlockRaycaster::cast(
        {0, 0, 0}, {15.5f, 8.5f, 8.5f}, {1.0f, 0.0f, 0.0f}, chunks, 2.0f);
    require(!unloaded.has_value(),
            "raycaster must stop rather than treating an unloaded chunk as air");
}

void testInvalidRayInputs() {
    voxel_application::ChunkMap chunks;
    chunks.emplace(voxel_world::ChunkCoord{0, 0, 0}, voxel_world::Chunk({0, 0, 0}));
    require(!voxel_application::BlockRaycaster::cast(
                {0, 0, 0}, {8.0f, 8.0f, 8.0f}, {0.0f, 0.0f, 0.0f}, chunks).has_value(),
            "zero-length ray direction must be rejected");
    require(!voxel_application::BlockRaycaster::cast(
                {0, 0, 0}, {16.0f, 8.0f, 8.0f}, {1.0f, 0.0f, 0.0f}, chunks).has_value(),
            "local origins outside the current chunk must be rejected");
}

} // namespace

int main() {
    try {
        testDirectHitAndRange();
        testNegativeCoordinatesAndWater();
        testCrossChunkBoundaryAndUnloadedStop();
        testInvalidRayInputs();
    } catch (const std::exception& error) {
        std::cerr << "Block raycast test failure: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Block raycast tests passed.\n";
    return 0;
}
