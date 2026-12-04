#pragma once

#include "voxel_world/Chunk.hpp"
#include "voxel_world/NoiseGenerator.hpp"
#include "voxel_world/WorldConfig.hpp"

namespace voxel_world {

// Generates a genuinely volumetric 3D world. There is no min/max world Y and
// no heightmap; each voxel is classified from global 3D density/material fields.
class TerrainGenerator {
public:
    explicit TerrainGenerator(WorldConfig config);

    const WorldConfig& config() const noexcept { return config_; }
    Chunk generateChunk(ChunkCoord coordinate) const;

    // Classifies one global voxel coordinate. This is also used by chunk
    // generation and is useful for deterministic point queries and tests.
    BlockId sampleBlock(std::int64_t worldX, std::int64_t worldY,
                        std::int64_t worldZ) const;

private:
    WorldConfig config_;
    NoiseGenerator noise_;
};

} // namespace voxel_world
