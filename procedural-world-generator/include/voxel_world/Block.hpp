#pragma once

#include <cstdint>

namespace voxel_world {

// These numeric values are part of the world-file and network compatibility
// contract. Do not renumber existing values once worlds have been saved.
enum class BlockId : std::uint16_t {
    Air     = 0,
    Stone   = 1,
    Basalt  = 2,
    Crystal = 3,
    Soil    = 4,
    Grass   = 5,
    Sand    = 6,
    Water   = 7
};

constexpr bool isKnownBlockId(BlockId id) noexcept {
    switch (id) {
    case BlockId::Air:
    case BlockId::Stone:
    case BlockId::Basalt:
    case BlockId::Crystal:
    case BlockId::Soil:
    case BlockId::Grass:
    case BlockId::Sand:
    case BlockId::Water:
        return true;
    }
    return false;
}

constexpr bool isSolid(BlockId id) noexcept {
    return isKnownBlockId(id) && id != BlockId::Air && id != BlockId::Water;
}

constexpr bool isOpaque(BlockId id) noexcept {
    return isSolid(id);
}

constexpr bool isRenderable(BlockId id) noexcept {
    return isKnownBlockId(id) && id != BlockId::Air;
}

} // namespace voxel_world
