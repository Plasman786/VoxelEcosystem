#pragma once

#include "voxel_world/Chunk.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace voxel_meshing {

enum class FaceDirection : std::uint8_t {
    NegativeX = 0,
    PositiveX = 1,
    NegativeY = 2,
    PositiveY = 3,
    NegativeZ = 4,
    PositiveZ = 5
};

struct MeshVertex {
    float x{};
    float y{};
    float z{};
    float u{};
    float v{};
    voxel_world::BlockId block{voxel_world::BlockId::Air};
    FaceDirection face{FaceDirection::PositiveY};
};

struct MeshData {
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;

    std::size_t quadCount() const noexcept { return indices.size() / 6U; }
    std::size_t triangleCount() const noexcept { return indices.size() / 3U; }
    double coveredFaceArea() const noexcept;
};

// Optional neighbours in the order -X, +X, -Y, +Y, -Z, +Z. A missing
// neighbour is treated as air, so the outer boundary remains visible. The
// caller should provide only chunks immediately adjacent to the source chunk.
struct ChunkNeighbours {
    const voxel_world::Chunk* negativeX{};
    const voxel_world::Chunk* positiveX{};
    const voxel_world::Chunk* negativeY{};
    const voxel_world::Chunk* positiveY{};
    const voxel_world::Chunk* negativeZ{};
    const voxel_world::Chunk* positiveZ{};
};

class GreedyMesher {
public:
    // Greedy-meshes the visible faces of one 16^3 chunk. Adjacent coplanar
    // faces merge only when their block ID and face direction match.
    MeshData build(const voxel_world::Chunk& chunk,
                   const ChunkNeighbours& neighbours = {}) const;
};

} // namespace voxel_meshing
