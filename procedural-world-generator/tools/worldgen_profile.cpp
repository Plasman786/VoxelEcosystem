#include "voxel_world/TerrainGenerator.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
std::int64_t parseI64(const char* text, const char* label) {
    const std::string value(text);
    std::int64_t result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result, 10);
    if (value.empty() || parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
        throw std::invalid_argument(std::string("invalid ") + label + ": " + text);
    return result;
}
std::uint64_t parseU64(const char* text, const char* label) {
    const std::string value(text);
    std::uint64_t result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result, 10);
    if (value.empty() || parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
        throw std::invalid_argument(std::string("invalid ") + label + ": " + text);
    return result;
}
}

int main(int argc, char** argv) {
    if (argc != 2 && argc != 5 && argc != 6) {
        std::cerr << "Usage: worldgen_profile <seed> [start-chunk-x start-chunk-y start-chunk-z [count-per-axis 1..16]]\n";
        return 2;
    }
    try {
        voxel_world::WorldConfig config;
        config.seed = parseU64(argv[1], "seed");
        voxel_world::ChunkCoord start{};
        std::int64_t count = 5;
        if (argc >= 5) {
            start = {parseI64(argv[2], "start-x"), parseI64(argv[3], "start-y"),
                     parseI64(argv[4], "start-z")};
        }
        if (argc == 6) count = parseI64(argv[5], "count");
        if (count < 1 || count > 16) throw std::invalid_argument("count must be between 1 and 16");
        if (start.x > INT64_MAX - (count - 1) || start.y > INT64_MAX - (count - 1) ||
            start.z > INT64_MAX - (count - 1)) {
            throw std::overflow_error("requested chunk region exceeds int64 coordinate range");
        }

        voxel_world::TerrainGenerator generator(config);
        std::vector<double> occupancy;
        occupancy.reserve(static_cast<std::size_t>(count * count * count));
        std::uint64_t totalSolid = 0;
        std::uint64_t totalVoxels = 0;
        std::uint64_t allAir = 0;
        std::uint64_t allSolid = 0;
        std::uint64_t blockCounts[8]{};

        for (std::int64_t x = 0; x < count; ++x) {
            for (std::int64_t y = 0; y < count; ++y) {
                for (std::int64_t z = 0; z < count; ++z) {
                    const auto chunk = generator.generateChunk({start.x + x, start.y + y, start.z + z});
                    const auto solid = chunk.nonAirBlockCount();
                    const double ratio = static_cast<double>(solid) /
                                         static_cast<double>(voxel_world::kChunkVolume);
                    occupancy.push_back(ratio);
                    totalSolid += static_cast<std::uint64_t>(solid);
                    totalVoxels += static_cast<std::uint64_t>(voxel_world::kChunkVolume);
                    if (solid == 0) ++allAir;
                    if (solid == voxel_world::kChunkVolume) ++allSolid;
                    for (const auto id : chunk.blocks()) {
                        const auto index = static_cast<std::uint16_t>(id);
                        if (index < 8) ++blockCounts[index];
                    }
                }
            }
        }

        std::sort(occupancy.begin(), occupancy.end());
        const auto percentile = [&occupancy](double p) {
            const auto index = static_cast<std::size_t>(p * static_cast<double>(occupancy.size() - 1));
            return occupancy[index];
        };
        const double minOcc = occupancy.front();
        const double maxOcc = occupancy.back();
        const double meanOcc = static_cast<double>(totalSolid) / static_cast<double>(totalVoxels);
        std::cout << std::fixed << std::setprecision(2)
                  << "Seed: " << config.seed << '\n'
                  << "Chunk region: start (" << start.x << ", " << start.y << ", " << start.z
                  << "), dimensions " << count << " x " << count << " x " << count << '\n'
                  << "Chunks profiled: " << occupancy.size() << '\n'
                  << "Overall non-air: " << 100.0 * meanOcc << "%\n"
                  << "Chunk occupancy min / p10 / median / p90 / max: "
                  << 100.0 * minOcc << "% / " << 100.0 * percentile(0.10) << "% / "
                  << 100.0 * percentile(0.50) << "% / " << 100.0 * percentile(0.90)
                  << "% / " << 100.0 * maxOcc << "%\n"
                  << "Completely empty chunks: " << allAir << '\n'
                  << "Completely solid chunks: " << allSolid << '\n'
                  << "Block totals (including air):\n";
        static constexpr const char* names[] = {"air", "stone", "basalt", "crystal", "soil", "grass", "sand", "water"};
        for (std::size_t i = 0; i < 8; ++i) {
            const double pct = 100.0 * static_cast<double>(blockCounts[i]) / static_cast<double>(totalVoxels);
            std::cout << "  " << std::setw(8) << names[i] << ": " << blockCounts[i]
                      << " (" << pct << "%)\n";
        }
    } catch (const std::exception& error) {
        std::cerr << "worldgen_profile: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
