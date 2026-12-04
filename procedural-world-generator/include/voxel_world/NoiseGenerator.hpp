#pragma once

#include "voxel_world/WorldConfig.hpp"

#include <cstdint>

namespace voxel_world {

// Integer-coordinate 3D gradient noise. Unlike APIs that accept only float
// world positions, this sampler keeps lattice coordinates as int64_t and only
// converts the small within-cell fraction to double. That avoids loss of
// adjacent-voxel precision at large world coordinates.
class NoiseGenerator {
public:
    explicit NoiseGenerator(const WorldConfig& config);

    double density(std::int64_t worldX, std::int64_t worldY, std::int64_t worldZ) const;
    double material(std::int64_t worldX, std::int64_t worldY, std::int64_t worldZ) const;
    double temperature(std::int64_t worldX, std::int64_t worldY, std::int64_t worldZ) const;
    double moisture(std::int64_t worldX, std::int64_t worldY, std::int64_t worldZ) const;
    double aquifer(std::int64_t worldX, std::int64_t worldY, std::int64_t worldZ) const;

private:
    static std::int64_t floorDiv(std::int64_t value, std::int64_t divisor) noexcept;
    static std::int64_t floorMod(std::int64_t value, std::int64_t divisor) noexcept;
    static double sample3D(std::uint64_t seed, std::int64_t x, std::int64_t y,
                           std::int64_t z, std::int64_t cellSize) noexcept;

    WorldConfig config_;
};

} // namespace voxel_world
