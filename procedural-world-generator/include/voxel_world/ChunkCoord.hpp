#pragma once

#include <cstdint>
#include <cstddef>
#include <functional>
#include <limits>
#include <stdexcept>

namespace voxel_world {

inline constexpr std::int32_t kChunkSize = 16;
inline constexpr std::size_t kChunkVolume =
    static_cast<std::size_t>(kChunkSize) * kChunkSize * kChunkSize;

struct ChunkCoord {
    std::int64_t x{};
    std::int64_t y{};
    std::int64_t z{};

    friend constexpr bool operator==(const ChunkCoord& a, const ChunkCoord& b) noexcept {
        return a.x == b.x && a.y == b.y && a.z == b.z;
    }

    friend constexpr bool operator!=(const ChunkCoord& a, const ChunkCoord& b) noexcept {
        return !(a == b);
    }
};

// Mathematical floor division. C++ integer division truncates toward zero,
// which is not the coordinate mapping wanted for negative world positions.
constexpr std::int64_t floorDiv(std::int64_t value, std::int64_t divisor) {
    if (divisor <= 0) {
        throw std::invalid_argument("floorDiv divisor must be positive");
    }
    const std::int64_t quotient = value / divisor;
    const std::int64_t remainder = value % divisor;
    return remainder < 0 ? quotient - 1 : quotient;
}

constexpr std::int64_t floorMod(std::int64_t value, std::int64_t divisor) {
    if (divisor <= 0) {
        throw std::invalid_argument("floorMod divisor must be positive");
    }
    const std::int64_t remainder = value % divisor;
    return remainder < 0 ? remainder + divisor : remainder;
}

struct LocalCoordinate {
    std::int64_t chunk{};
    std::uint8_t local{};
};

constexpr LocalCoordinate splitWorldCoordinate(std::int64_t world) {
    return {
        floorDiv(world, kChunkSize),
        static_cast<std::uint8_t>(floorMod(world, kChunkSize))
    };
}

// Converts a chunk coordinate and an in-chunk coordinate to a world position.
// Throws rather than overflowing at the extremes of int64_t.
inline std::int64_t worldCoordinate(std::int64_t chunk, std::int32_t local) {
    if (local < 0 || local >= kChunkSize) {
        throw std::out_of_range("local coordinate is outside the chunk");
    }
    constexpr auto minChunk = std::numeric_limits<std::int64_t>::min() / kChunkSize;
    constexpr auto maxChunk = std::numeric_limits<std::int64_t>::max() / kChunkSize;
    if (chunk < minChunk || chunk > maxChunk) {
        throw std::overflow_error("chunk coordinate cannot be represented as a world coordinate");
    }
    const std::int64_t base = chunk * kChunkSize;
    if (base > std::numeric_limits<std::int64_t>::max() - local) {
        throw std::overflow_error("world coordinate overflow");
    }
    return base + local;
}

struct ChunkCoordHash {
    std::size_t operator()(const ChunkCoord& c) const noexcept {
        // SplitMix64-style mixing. Signed coordinates are intentionally
        // reinterpreted modulo 2^64, giving stable hashes for negative values.
        auto mix = [](std::uint64_t x) noexcept {
            x += 0x9e3779b97f4a7c15ULL;
            x = (x ^ (x >> 30U)) * 0xbf58476d1ce4e5b9ULL;
            x = (x ^ (x >> 27U)) * 0x94d049bb133111ebULL;
            return x ^ (x >> 31U);
        };
        std::uint64_t h = mix(static_cast<std::uint64_t>(c.x));
        h ^= mix(static_cast<std::uint64_t>(c.y) + 0x517cc1b727220a95ULL);
        h ^= mix(static_cast<std::uint64_t>(c.z) + 0x6eed0e9da4d94a4fULL);
        return static_cast<std::size_t>(h);
    }
};

} // namespace voxel_world
