#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace voxel_world {

struct WorldConfig {
    static constexpr std::uint32_t kGeneratorVersion = 3;

    std::uint64_t seed{12345};

    // Integer lattice spacing, in world voxels. Integer scales let the noise
    // sampler retain exact chunk/world coordinates at very large distances.
    std::array<std::int64_t, 4> densityCellSizes{{32, 16, 8, 4}};
    std::array<double, 4> densityWeights{{0.10, 0.20, 0.30, 0.40}};
    double solidThreshold{0.0};

    std::int64_t materialCellSize{24};
    // A high-frequency 3D detail field is mixed into the broad density field.
    std::int64_t detailCellSize{2};
    double detailWeight{0.08};

    void validate() const {
        double weightSum = 0.0;
        for (std::size_t i = 0; i < densityCellSizes.size(); ++i) {
            if (densityCellSizes[i] < 2) {
                throw std::invalid_argument("density cell sizes must be at least 2 world units");
            }
            if (i > 0 && densityCellSizes[i] >= densityCellSizes[i - 1]) {
                throw std::invalid_argument("density cell sizes must be strictly decreasing");
            }
            if (!std::isfinite(densityWeights[i]) || densityWeights[i] < 0.0) {
                throw std::invalid_argument("density weights must be finite and non-negative");
            }
            weightSum += densityWeights[i];
        }
        if (!std::isfinite(weightSum) || weightSum <= 0.0) {
            throw std::invalid_argument("density weights must have a finite positive sum");
        }
        if (!std::isfinite(solidThreshold) || solidThreshold < -1.0 || solidThreshold > 1.0) {
            throw std::invalid_argument("solid threshold must be finite and between -1 and 1");
        }
        if (materialCellSize < 2 || detailCellSize < 2) {
            throw std::invalid_argument("material/detail cell sizes must be at least 2");
        }
        if (!std::isfinite(detailWeight) || detailWeight < 0.0 || detailWeight > 1.0) {
            throw std::invalid_argument("detail weight must be finite and between 0 and 1");
        }
    }
};

} // namespace voxel_world
