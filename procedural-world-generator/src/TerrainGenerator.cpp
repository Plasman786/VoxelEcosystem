#include "voxel_world/TerrainGenerator.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>

namespace voxel_world {
namespace {

bool tryOffset(std::int64_t value, int offset, std::int64_t& result) noexcept {
    if (offset < 0 && value == std::numeric_limits<std::int64_t>::min()) return false;
    if (offset > 0 && value == std::numeric_limits<std::int64_t>::max()) return false;
    result = value + static_cast<std::int64_t>(offset);
    return true;
}

struct Neighbourhood {
    double values[6]{};
    bool valid[6]{};
};

// Direction order: -X, +X, -Y, +Y, -Z, +Z.
Neighbourhood sampleNeighbours(const NoiseGenerator& noise, std::int64_t x,
                               std::int64_t y, std::int64_t z) {
    static constexpr int offsets[6][3]{{-1,0,0}, {1,0,0}, {0,-1,0},
                                        {0,1,0}, {0,0,-1}, {0,0,1}};
    Neighbourhood result;
    for (std::size_t i = 0; i < 6; ++i) {
        std::int64_t nx = 0;
        std::int64_t ny = 0;
        std::int64_t nz = 0;
        if (!tryOffset(x, offsets[i][0], nx) ||
            !tryOffset(y, offsets[i][1], ny) ||
            !tryOffset(z, offsets[i][2], nz)) {
            // At the edge of the signed 64-bit world-coordinate domain, treat
            // the unrepresentable side as open space. The generator never wraps.
            result.valid[i] = false;
            result.values[i] = -1.0;
            continue;
        }
        result.valid[i] = true;
        result.values[i] = noise.density(nx, ny, nz);
    }
    return result;
}

} // namespace

TerrainGenerator::TerrainGenerator(WorldConfig config)
    : config_(std::move(config)), noise_(config_) {
    config_.validate();
}

BlockId TerrainGenerator::sampleBlock(std::int64_t worldX, std::int64_t worldY,
                                      std::int64_t worldZ) const {
    const double density = noise_.density(worldX, worldY, worldZ);
    const auto neighbours = sampleNeighbours(noise_, worldX, worldY, worldZ);

    if (density <= config_.solidThreshold) {
        // Water is reserved for deterministic, enclosed aquifer pockets. It
        // is not based on a global sea-level Y in this unbounded 3D world.
        int solidNeighbours = 0;
        for (const double neighbourDensity : neighbours.values) {
            if (neighbourDensity > config_.solidThreshold) ++solidNeighbours;
        }
        if (solidNeighbours >= 5 && noise_.aquifer(worldX, worldY, worldZ) > 0.42) {
            return BlockId::Water;
        }
        return BlockId::Air;
    }

    const bool exposedNegativeX = !neighbours.valid[0] ||
        neighbours.values[0] <= config_.solidThreshold;
    const bool exposedPositiveX = !neighbours.valid[1] ||
        neighbours.values[1] <= config_.solidThreshold;
    const bool exposedNegativeY = !neighbours.valid[2] ||
        neighbours.values[2] <= config_.solidThreshold;
    const bool exposedPositiveY = !neighbours.valid[3] ||
        neighbours.values[3] <= config_.solidThreshold;
    const bool exposedNegativeZ = !neighbours.valid[4] ||
        neighbours.values[4] <= config_.solidThreshold;
    const bool exposedPositiveZ = !neighbours.valid[5] ||
        neighbours.values[5] <= config_.solidThreshold;
    const bool exposed = exposedNegativeX || exposedPositiveX ||
                         exposedNegativeY || exposedPositiveY ||
                         exposedNegativeZ || exposedPositiveZ;

    if (exposedPositiveY) {
        // Grass/sand selection is a surface rule based on local 3D climate.
        const double temperature = noise_.temperature(worldX, worldY, worldZ);
        const double moisture = noise_.moisture(worldX, worldY, worldZ);
        if (temperature > 0.02 && moisture < 0.16) return BlockId::Sand;
        return BlockId::Grass;
    }
    if (exposed) return BlockId::Soil;

    const double material = noise_.material(worldX, worldY, worldZ);
    if (material < -0.52) return BlockId::Basalt;
    if (material > 0.76) return BlockId::Crystal;
    return BlockId::Stone;
}

Chunk TerrainGenerator::generateChunk(ChunkCoord coordinate) const {
    // Validate the complete 16-voxel extent on each axis before entering the
    // generation loop. This avoids signed overflow at the int64 world limits.
    const auto originX = worldCoordinate(coordinate.x, 0);
    const auto originY = worldCoordinate(coordinate.y, 0);
    const auto originZ = worldCoordinate(coordinate.z, 0);
    (void)worldCoordinate(coordinate.x, kChunkSize - 1);
    (void)worldCoordinate(coordinate.y, kChunkSize - 1);
    (void)worldCoordinate(coordinate.z, kChunkSize - 1);

    Chunk chunk(coordinate);
    for (std::int32_t x = 0; x < kChunkSize; ++x) {
        for (std::int32_t y = 0; y < kChunkSize; ++y) {
            for (std::int32_t z = 0; z < kChunkSize; ++z) {
                chunk.set(x, y, z, sampleBlock(originX + x, originY + y, originZ + z));
            }
        }
    }
    return chunk;
}

} // namespace voxel_world
