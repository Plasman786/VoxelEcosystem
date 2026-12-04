#pragma once

#include "voxel_world/Block.hpp"
#include "voxel_world/ChunkCoord.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace voxel_world {

class Chunk {
public:
    explicit Chunk(ChunkCoord coordinate = {}) noexcept : coordinate_(coordinate) {
        blocks_.fill(BlockId::Air);
    }

    ChunkCoord coordinate() const noexcept { return coordinate_; }

    BlockId get(std::int32_t x, std::int32_t y, std::int32_t z) const {
        return blocks_.at(indexChecked(x, y, z));
    }

    void set(std::int32_t x, std::int32_t y, std::int32_t z, BlockId id) {
        if (!isKnownBlockId(id)) {
            throw std::invalid_argument("unknown block ID");
        }
        blocks_.at(indexChecked(x, y, z)) = id;
    }

    const std::array<BlockId, kChunkVolume>& blocks() const noexcept { return blocks_; }
    std::array<BlockId, kChunkVolume>& blocksForStorage() noexcept { return blocks_; }

    std::size_t nonAirBlockCount() const noexcept {
        std::size_t count = 0;
        for (const auto id : blocks_) {
            if (id != BlockId::Air) {
                ++count;
            }
        }
        return count;
    }

    friend bool operator==(const Chunk& a, const Chunk& b) noexcept {
        return a.coordinate_ == b.coordinate_ && a.blocks_ == b.blocks_;
    }

    friend bool operator!=(const Chunk& a, const Chunk& b) noexcept {
        return !(a == b);
    }

private:
    static std::size_t indexChecked(std::int32_t x, std::int32_t y, std::int32_t z) {
        if (x < 0 || x >= kChunkSize || y < 0 || y >= kChunkSize ||
            z < 0 || z >= kChunkSize) {
            throw std::out_of_range("voxel coordinate is outside the chunk");
        }
        // z is contiguous in memory; this is only an internal storage order.
        return (static_cast<std::size_t>(x) * kChunkSize + static_cast<std::size_t>(y)) *
               kChunkSize + static_cast<std::size_t>(z);
    }

    ChunkCoord coordinate_;
    std::array<BlockId, kChunkVolume> blocks_{};
};

} // namespace voxel_world
