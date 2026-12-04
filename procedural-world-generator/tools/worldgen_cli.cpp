#include "voxel_world/TerrainGenerator.hpp"

#include <charconv>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
std::uint64_t parseSeed(const char* text) {
    const std::string value(text);
    std::uint64_t result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result, 10);
    if (value.empty() || parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
        throw std::invalid_argument(std::string("invalid seed: ") + text);
    return result;
}

std::int64_t parseInt64(const char* text, const char* label) {
    try {
        std::size_t consumed = 0;
        const std::string value(text);
        const auto result = std::stoll(value, &consumed, 10);
        if (consumed != value.size()) throw std::invalid_argument("trailing characters");
        return result;
    } catch (const std::exception&) {
        throw std::invalid_argument(std::string("invalid ") + label + ": " + text);
    }
}

char symbol(voxel_world::BlockId id) {
    using voxel_world::BlockId;
    switch (id) {
    case BlockId::Air: return '.';
    case BlockId::Stone: return '#';
    case BlockId::Basalt: return 'B';
    case BlockId::Crystal: return 'C';
    case BlockId::Soil: return ':';
    case BlockId::Grass: return 'g';
    case BlockId::Sand: return 's';
    case BlockId::Water: return '~';
    }
    return '?';
}

char parseAxis(const char* text) {
    const std::string axis(text);
    if (axis == "x" || axis == "X") return 'x';
    if (axis == "y" || axis == "Y") return 'y';
    if (axis == "z" || axis == "Z") return 'z';
    throw std::invalid_argument("axis must be x, y or z");
}
}

int main(int argc, char** argv) {
    if (argc < 5 || argc > 7) {
        std::cerr << "Usage: worldgen_cli <seed> <chunk-x> <chunk-y> <chunk-z> [axis x|y|z] [slice 0..15]\n"
                     "Compatibility: the fifth argument may be a numeric Y slice.\n";
        return 2;
    }

    try {
        voxel_world::WorldConfig config;
        config.seed = parseSeed(argv[1]);
        const voxel_world::ChunkCoord coordinate{
            parseInt64(argv[2], "chunk-x"),
            parseInt64(argv[3], "chunk-y"),
            parseInt64(argv[4], "chunk-z")
        };
        char axis = 'y';
        std::int64_t slice = 8;
        if (argc == 6) {
            const std::string fifth(argv[5]);
            if (fifth == "x" || fifth == "X" || fifth == "y" || fifth == "Y" || fifth == "z" || fifth == "Z") {
                axis = parseAxis(argv[5]);
            } else {
                slice = parseInt64(argv[5], "slice");
            }
        } else if (argc == 7) {
            axis = parseAxis(argv[5]);
            slice = parseInt64(argv[6], "slice");
        }
        if (slice < 0 || slice >= voxel_world::kChunkSize)
            throw std::invalid_argument("slice must be between 0 and 15");

        voxel_world::TerrainGenerator generator(config);
        const auto chunk = generator.generateChunk(coordinate);
        std::cout << "Seed: " << config.seed << " | Chunk: (" << coordinate.x << ", "
                  << coordinate.y << ", " << coordinate.z << ") | Axis: " << axis
                  << " | Slice: " << slice << '\n';

        for (std::int32_t row = 15; row >= 0; --row) {
            for (std::int32_t column = 0; column < 16; ++column) {
                voxel_world::BlockId block = voxel_world::BlockId::Air;
                if (axis == 'y') block = chunk.get(column, static_cast<std::int32_t>(slice), row);
                else if (axis == 'x') block = chunk.get(static_cast<std::int32_t>(slice), column, row);
                else block = chunk.get(column, row, static_cast<std::int32_t>(slice));
                std::cout << symbol(block);
            }
            std::cout << '\n';
        }
        const auto nonAir = chunk.nonAirBlockCount();
        const double percentage = 100.0 * static_cast<double>(nonAir) /
                                  static_cast<double>(voxel_world::kChunkVolume);
        std::cout << "Non-air voxels: " << nonAir << '/' << voxel_world::kChunkVolume
                  << " (" << percentage << "%)\n";
    } catch (const std::exception& error) {
        std::cerr << "worldgen_cli: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
