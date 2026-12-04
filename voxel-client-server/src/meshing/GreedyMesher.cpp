#include "voxel_meshing/GreedyMesher.hpp"

#include <array>
#include <limits>
#include <stdexcept>

namespace voxel_meshing {
namespace {

using voxel_world::BlockId;
using voxel_world::Chunk;
using voxel_world::kChunkSize;

struct FaceKey {
    BlockId block{BlockId::Air};
};

bool sameKey(FaceKey a, FaceKey b) noexcept {
    return a.block == b.block;
}

const Chunk* neighbourFor(const ChunkNeighbours& neighbours, int direction) noexcept {
    switch (direction) {
    case 0: return neighbours.negativeX;
    case 1: return neighbours.positiveX;
    case 2: return neighbours.negativeY;
    case 3: return neighbours.positiveY;
    case 4: return neighbours.negativeZ;
    case 5: return neighbours.positiveZ;
    default: return nullptr;
    }
}

BlockId blockAcrossFace(const Chunk& chunk, const ChunkNeighbours& neighbours,
                        std::int32_t x, std::int32_t y, std::int32_t z,
                        int axis, int sign) {
    std::int32_t nx = x;
    std::int32_t ny = y;
    std::int32_t nz = z;
    if (axis == 0) nx += sign;
    else if (axis == 1) ny += sign;
    else nz += sign;

    if (nx >= 0 && nx < kChunkSize && ny >= 0 && ny < kChunkSize &&
        nz >= 0 && nz < kChunkSize) {
        return chunk.get(nx, ny, nz);
    }

    const int direction = axis * 2 + (sign > 0 ? 1 : 0);
    const Chunk* adjacent = neighbourFor(neighbours, direction);
    if (adjacent == nullptr) return BlockId::Air;

    if (axis == 0) {
        return adjacent->get(sign > 0 ? 0 : kChunkSize - 1, y, z);
    }
    if (axis == 1) {
        return adjacent->get(x, sign > 0 ? 0 : kChunkSize - 1, z);
    }
    return adjacent->get(x, y, sign > 0 ? 0 : kChunkSize - 1);
}

bool visibleFace(BlockId current, BlockId adjacent) noexcept {
    if (!voxel_world::isRenderable(current)) return false;
    if (current == BlockId::Water) {
        // Do not emit internal water/water surfaces or faces pressed against
        // opaque blocks. Water has visible faces only against air.
        return adjacent == BlockId::Air;
    }
    // Opaque materials expose faces against air or the non-opaque water
    // material. Opaque-to-opaque interfaces are hidden, even across materials.
    return adjacent == BlockId::Air || adjacent == BlockId::Water;
}

void appendQuad(MeshData& mesh, int axis, int sign, int slice,
                int u0, int v0, int width, int height,
                BlockId block, FaceDirection face) {
    if (mesh.vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()) - 4U) {
        throw std::length_error("greedy mesh exceeds 32-bit index range");
    }

    const float plane = static_cast<float>(slice + (sign > 0 ? 1 : 0));
    const float u = static_cast<float>(u0);
    const float v = static_cast<float>(v0);
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);

    std::array<std::array<float, 3>, 4> positions{};
    if (axis == 0) {
        // u maps to +Z, v maps to +Y.
        if (sign > 0) {
            positions = {{{plane, v, u}, {plane, v + h, u},
                          {plane, v + h, u + w}, {plane, v, u + w}}};
        } else {
            positions = {{{plane, v, u}, {plane, v, u + w},
                          {plane, v + h, u + w}, {plane, v + h, u}}};
        }
    } else if (axis == 1) {
        // u maps to +X, v maps to +Z.
        if (sign > 0) {
            positions = {{{u, plane, v}, {u, plane, v + h},
                          {u + w, plane, v + h}, {u + w, plane, v}}};
        } else {
            positions = {{{u, plane, v}, {u + w, plane, v},
                          {u + w, plane, v + h}, {u, plane, v + h}}};
        }
    } else {
        // u maps to +X, v maps to +Y.
        if (sign > 0) {
            positions = {{{u, v, plane}, {u + w, v, plane},
                          {u + w, v + h, plane}, {u, v + h, plane}}};
        } else {
            positions = {{{u, v, plane}, {u, v + h, plane},
                          {u + w, v + h, plane}, {u + w, v, plane}}};
        }
    }

    const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({positions[0][0], positions[0][1], positions[0][2], 0.0f, 0.0f, block, face});
    mesh.vertices.push_back({positions[1][0], positions[1][1], positions[1][2], 0.0f, h, block, face});
    mesh.vertices.push_back({positions[2][0], positions[2][1], positions[2][2], w, h, block, face});
    mesh.vertices.push_back({positions[3][0], positions[3][1], positions[3][2], w, 0.0f, block, face});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U,
                                             base + 2U, base + 3U, base});
}

FaceDirection faceDirection(int axis, int sign) noexcept {
    return static_cast<FaceDirection>(axis * 2 + (sign > 0 ? 1 : 0));
}

bool offsetChunkCoordinate(std::int64_t value, int offset, std::int64_t& result) noexcept {
    if (offset < 0 && value == std::numeric_limits<std::int64_t>::min()) return false;
    if (offset > 0 && value == std::numeric_limits<std::int64_t>::max()) return false;
    result = value + static_cast<std::int64_t>(offset);
    return true;
}

void validateNeighbourCoordinates(const Chunk& chunk, const ChunkNeighbours& neighbours) {
    const auto source = chunk.coordinate();
    const std::array<const Chunk*, 6> supplied{{
        neighbours.negativeX, neighbours.positiveX,
        neighbours.negativeY, neighbours.positiveY,
        neighbours.negativeZ, neighbours.positiveZ
    }};
    const std::array<std::array<int, 3>, 6> offsets{{
        {{-1,0,0}}, {{1,0,0}}, {{0,-1,0}},
        {{0,1,0}}, {{0,0,-1}}, {{0,0,1}}
    }};
    for (std::size_t i = 0; i < supplied.size(); ++i) {
        if (supplied[i] == nullptr) continue;
        voxel_world::ChunkCoord expected = source;
        const bool valid = offsetChunkCoordinate(source.x, offsets[i][0], expected.x) &&
                           offsetChunkCoordinate(source.y, offsets[i][1], expected.y) &&
                           offsetChunkCoordinate(source.z, offsets[i][2], expected.z);
        if (!valid || supplied[i]->coordinate() != expected) {
            throw std::invalid_argument("greedy mesher neighbour pointer does not identify the adjacent chunk");
        }
    }
}

} // namespace

double MeshData::coveredFaceArea() const noexcept {
    double total = 0.0;
    for (std::size_t i = 0; i + 3 < vertices.size(); i += 4) {
        const double width = static_cast<double>(vertices[i + 2].u);
        const double height = static_cast<double>(vertices[i + 2].v);
        total += width * height;
    }
    return total;
}

MeshData GreedyMesher::build(const Chunk& chunk, const ChunkNeighbours& neighbours) const {
    validateNeighbourCoordinates(chunk, neighbours);
    MeshData result;
    constexpr std::size_t maskSize = static_cast<std::size_t>(kChunkSize) * kChunkSize;
    std::array<FaceKey, maskSize> mask{};

    for (int axis = 0; axis < 3; ++axis) {
        // Each slice contains a 16x16 mask for each face orientation.
        for (int sign : {-1, 1}) {
            for (int slice = 0; slice < kChunkSize; ++slice) {
                mask.fill({});

                for (int v = 0; v < kChunkSize; ++v) {
                    for (int u = 0; u < kChunkSize; ++u) {
                        std::int32_t x = 0;
                        std::int32_t y = 0;
                        std::int32_t z = 0;
                        if (axis == 0) {
                            x = slice; y = v; z = u;
                        } else if (axis == 1) {
                            x = u; y = slice; z = v;
                        } else {
                            x = u; y = v; z = slice;
                        }

                        const BlockId current = chunk.get(x, y, z);
                        const BlockId adjacent = blockAcrossFace(chunk, neighbours,
                                                                 x, y, z, axis, sign);
                        if (visibleFace(current, adjacent)) {
                            mask[static_cast<std::size_t>(v * kChunkSize + u)] = {current};
                        }
                    }
                }

                // Greedy rectangle extraction: expand width first, then extend
                // the rectangle over subsequent rows while every key matches.
                for (int v = 0; v < kChunkSize; ++v) {
                    for (int u = 0; u < kChunkSize;) {
                        const auto index = static_cast<std::size_t>(v * kChunkSize + u);
                        const FaceKey key = mask[index];
                        if (key.block == BlockId::Air) {
                            ++u;
                            continue;
                        }

                        int width = 1;
                        while (u + width < kChunkSize &&
                               sameKey(mask[static_cast<std::size_t>(v * kChunkSize + u + width)], key)) {
                            ++width;
                        }

                        int height = 1;
                        bool canExtend = true;
                        while (v + height < kChunkSize && canExtend) {
                            for (int offset = 0; offset < width; ++offset) {
                                const auto next = static_cast<std::size_t>((v + height) * kChunkSize + u + offset);
                                if (!sameKey(mask[next], key)) {
                                    canExtend = false;
                                    break;
                                }
                            }
                            if (canExtend) ++height;
                        }

                        appendQuad(result, axis, sign, slice, u, v, width, height,
                                   key.block, faceDirection(axis, sign));

                        for (int row = 0; row < height; ++row) {
                            for (int column = 0; column < width; ++column) {
                                mask[static_cast<std::size_t>((v + row) * kChunkSize + u + column)] = {};
                            }
                        }
                        u += width;
                    }
                }
            }
        }
    }
    return result;
}

} // namespace voxel_meshing
