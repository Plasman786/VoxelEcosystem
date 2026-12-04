#include "voxel_world/NoiseGenerator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace voxel_world {
namespace {

std::uint64_t splitMix64(std::uint64_t value) noexcept {
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}

std::uint64_t latticeHash(std::uint64_t seed, std::int64_t x,
                          std::int64_t y, std::int64_t z) noexcept {
    std::uint64_t h = splitMix64(seed ^ 0x243f6a8885a308d3ULL);
    h = splitMix64(h ^ static_cast<std::uint64_t>(x));
    h = splitMix64(h ^ (static_cast<std::uint64_t>(y) + 0x9e3779b97f4a7c15ULL));
    h = splitMix64(h ^ (static_cast<std::uint64_t>(z) + 0x6a09e667f3bcc909ULL));
    return h;
}

// The twelve edge directions used by classic 3D gradient noise. Components
// are in {-1, 0, 1}; the final noise is scaled into a useful [-1, 1] range.
double gradientDot(std::uint64_t hash, double x, double y, double z) noexcept {
    static constexpr std::array<std::array<int, 3>, 12> gradients{{
        {{ 1, 1, 0}}, {{-1, 1, 0}}, {{ 1,-1, 0}}, {{-1,-1, 0}},
        {{ 1, 0, 1}}, {{-1, 0, 1}}, {{ 1, 0,-1}}, {{-1, 0,-1}},
        {{ 0, 1, 1}}, {{ 0,-1, 1}}, {{ 0, 1,-1}}, {{ 0,-1,-1}}
    }};
    const auto& g = gradients[static_cast<std::size_t>(hash % gradients.size())];
    return static_cast<double>(g[0]) * x +
           static_cast<double>(g[1]) * y +
           static_cast<double>(g[2]) * z;
}

double fade(double t) noexcept {
    // Quintic interpolation has zero first and second derivatives at endpoints.
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

double lerp(double a, double b, double t) noexcept {
    return a + (b - a) * t;
}

std::uint64_t deriveSeed(std::uint64_t seed, std::uint64_t domain) noexcept {
    return splitMix64(seed ^ domain);
}

} // namespace

NoiseGenerator::NoiseGenerator(const WorldConfig& config) : config_(config) {
    config_.validate();
}

std::int64_t NoiseGenerator::floorDiv(std::int64_t value, std::int64_t divisor) noexcept {
    const std::int64_t q = value / divisor;
    const std::int64_t r = value % divisor;
    return r < 0 ? q - 1 : q;
}

std::int64_t NoiseGenerator::floorMod(std::int64_t value, std::int64_t divisor) noexcept {
    const std::int64_t r = value % divisor;
    return r < 0 ? r + divisor : r;
}

double NoiseGenerator::sample3D(std::uint64_t seed, std::int64_t x,
                                std::int64_t y, std::int64_t z,
                                std::int64_t cellSize) noexcept {
    const auto ix = floorDiv(x, cellSize);
    const auto iy = floorDiv(y, cellSize);
    const auto iz = floorDiv(z, cellSize);

    const double fx = fade(static_cast<double>(floorMod(x, cellSize)) / static_cast<double>(cellSize));
    const double fy = fade(static_cast<double>(floorMod(y, cellSize)) / static_cast<double>(cellSize));
    const double fz = fade(static_cast<double>(floorMod(z, cellSize)) / static_cast<double>(cellSize));

    double corner[2][2][2]{};

    for (int ox = 0; ox <= 1; ++ox) {
        for (int oy = 0; oy <= 1; ++oy) {
            for (int oz = 0; oz <= 1; ++oz) {
                const auto hash = latticeHash(seed, ix + ox, iy + oy, iz + oz);
                // Offset from the selected lattice point to the sample point.
                const double px = (static_cast<double>(floorMod(x, cellSize)) /
                                   static_cast<double>(cellSize)) - static_cast<double>(ox);
                const double py = (static_cast<double>(floorMod(y, cellSize)) /
                                   static_cast<double>(cellSize)) - static_cast<double>(oy);
                const double pz = (static_cast<double>(floorMod(z, cellSize)) /
                                   static_cast<double>(cellSize)) - static_cast<double>(oz);
                corner[ox][oy][oz] = gradientDot(hash, px, py, pz);
            }
        }
    }
    const double x00 = lerp(corner[0][0][0], corner[1][0][0], fx);
    const double x10 = lerp(corner[0][1][0], corner[1][1][0], fx);
    const double x01 = lerp(corner[0][0][1], corner[1][0][1], fx);
    const double x11 = lerp(corner[0][1][1], corner[1][1][1], fx);
    const double y0 = lerp(x00, x10, fy);
    const double y1 = lerp(x01, x11, fy);

    // Gradient dot products have a bounded magnitude below sqrt(3); this scale
    // keeps typical output near [-1, 1] without changing continuity.
    return std::clamp(lerp(y0, y1, fz) * 1.1547005383792517, -1.0, 1.0);
}

double NoiseGenerator::density(std::int64_t worldX, std::int64_t worldY,
                               std::int64_t worldZ) const {
    const auto seed = deriveSeed(config_.seed, 0x44454e53495459ULL); // "DENSITY"
    double total = 0.0;
    double weightSum = 0.0;
    for (std::size_t i = 0; i < config_.densityCellSizes.size(); ++i) {
        const double weight = config_.densityWeights[i];
        total += sample3D(seed, worldX, worldY, worldZ, config_.densityCellSizes[i]) * weight;
        weightSum += weight;
    }
    const double broadStructure = weightSum > 0.0 ? total / weightSum : 0.0;
    const auto detailSeed = deriveSeed(config_.seed, 0x44455441494cULL); // "DETAIL"
    const double fineDetail = sample3D(detailSeed, worldX, worldY, worldZ, config_.detailCellSize);
    return std::clamp((1.0 - config_.detailWeight) * broadStructure +
                      config_.detailWeight * fineDetail, -1.0, 1.0);
}

double NoiseGenerator::material(std::int64_t worldX, std::int64_t worldY,
                                std::int64_t worldZ) const {
    const auto seed = deriveSeed(config_.seed, 0x4d4154455249414cULL); // "MATERIAL"
    return sample3D(seed, worldX, worldY, worldZ, config_.materialCellSize);
}

double NoiseGenerator::temperature(std::int64_t worldX, std::int64_t worldY,
                                   std::int64_t worldZ) const {
    const auto seed = deriveSeed(config_.seed, 0x54454d5045524154ULL); // "TEMPERAT"
    return sample3D(seed, worldX, worldY, worldZ, config_.densityCellSizes[0]);
}

double NoiseGenerator::moisture(std::int64_t worldX, std::int64_t worldY,
                                std::int64_t worldZ) const {
    const auto seed = deriveSeed(config_.seed, 0x4d4f495354555245ULL); // "MOISTURE"
    return sample3D(seed, worldX, worldY, worldZ, config_.materialCellSize);
}

double NoiseGenerator::aquifer(std::int64_t worldX, std::int64_t worldY,
                               std::int64_t worldZ) const {
    const auto seed = deriveSeed(config_.seed, 0x41515549464552ULL); // "AQUIFER"
    return sample3D(seed, worldX, worldY, worldZ, config_.densityCellSizes[2]);
}

} // namespace voxel_world
