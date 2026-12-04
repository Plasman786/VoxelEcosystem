#include "voxel_world/ChunkStorage.hpp"
#include "voxel_world/NoiseGenerator.hpp"
#include "voxel_world/TerrainGenerator.hpp"
#include "voxel_world/WorldMetadataStorage.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void testNegativeCoordinateMapping() {
    using namespace voxel_world;
    const auto a = splitWorldCoordinate(-1);
    require(a.chunk == -1 && a.local == 15, "-1 must map to chunk -1/local 15");
    const auto b = splitWorldCoordinate(-16);
    require(b.chunk == -1 && b.local == 0, "-16 must map to chunk -1/local 0");
    const auto c = splitWorldCoordinate(-17);
    require(c.chunk == -2 && c.local == 15, "-17 must map to chunk -2/local 15");
    const auto d = splitWorldCoordinate(16);
    require(d.chunk == 1 && d.local == 0, "16 must map to chunk 1/local 0");
    require(worldCoordinate(-1, 15) == -1, "chunk/local to world conversion failed");
    const auto minChunk = std::numeric_limits<std::int64_t>::min() / kChunkSize;
    const auto maxChunk = std::numeric_limits<std::int64_t>::max() / kChunkSize;
    require(worldCoordinate(minChunk, 0) == std::numeric_limits<std::int64_t>::min(),
            "minimum int64 world coordinate conversion failed");
    require(worldCoordinate(maxChunk, 15) == std::numeric_limits<std::int64_t>::max(),
            "maximum int64 world coordinate conversion failed");
    bool overflowRejected = false;
    try { (void)worldCoordinate(maxChunk + 1, 0); }
    catch (const std::overflow_error&) { overflowRejected = true; }
    require(overflowRejected, "unrepresentable chunk origin must be rejected");
}

void testChunkAccess() {
    using namespace voxel_world;
    Chunk chunk({-2, 4, -7});
    require(chunk.get(0, 0, 0) == BlockId::Air, "new chunks must be air-filled");
    chunk.set(15, 8, 2, BlockId::Crystal);
    require(chunk.get(15, 8, 2) == BlockId::Crystal, "chunk set/get failed");
    require(chunk.nonAirBlockCount() == 1, "non-air count is incorrect");
    bool threw = false;
    try { chunk.get(16, 0, 0); } catch (const std::out_of_range&) { threw = true; }
    require(threw, "out-of-range chunk access must throw");
    threw = false;
    try { chunk.get(256, 0, 0); } catch (const std::out_of_range&) { threw = true; }
    require(threw, "large out-of-range coordinates must not wrap into a valid voxel");
    threw = false;
    try { chunk.set(-1, 0, 0, BlockId::Stone); } catch (const std::out_of_range&) { threw = true; }
    require(threw, "negative local coordinates must be rejected");
}

void testDeterministicVolumetricGeneration() {
    using namespace voxel_world;
    WorldConfig config;
    config.seed = 0x123456789abcdef0ULL;
    TerrainGenerator first(config);
    TerrainGenerator second(config);
    const ChunkCoord coordinate{-3, 2, -5};
    const auto a = first.generateChunk(coordinate);
    const auto b = second.generateChunk(coordinate);
    require(a == b, "same seed and coordinate must produce identical chunks");
    require(a.nonAirBlockCount() <= kChunkVolume, "solid voxel count cannot exceed chunk volume");

    // A single chunk may legitimately be all solid or all air because the
    // density field has large-scale structure. Verify that the density field
    // changes along each independent world axis over a representative range.
    NoiseGenerator noise(config);
    // Generate the chunks on both sides of each axis boundary and verify
    // that their boundary voxels use the same global coordinate mapping.
    // Adjacent voxel samples are allowed to differ by more than a fixed
    // threshold: that depends on the configured noise scale, not on seams.
    const auto xLeft = first.generateChunk({0, 0, 0});
    const auto xRight = first.generateChunk({1, 0, 0});
    const auto yBelow = first.generateChunk({0, 0, 0});
    const auto yAbove = first.generateChunk({0, 1, 0});
    const auto zNear = first.generateChunk({0, 0, 0});
    const auto zFar = first.generateChunk({0, 0, 1});
    require(worldCoordinate(0, 15) + 1 == worldCoordinate(1, 0),
            "X neighbouring chunks do not map to adjacent global coordinates");
    require(worldCoordinate(0, 15) + 1 == worldCoordinate(1, 0),
            "Y neighbouring chunks do not map to adjacent global coordinates");
    require(worldCoordinate(0, 15) + 1 == worldCoordinate(1, 0),
            "Z neighbouring chunks do not map to adjacent global coordinates");
    for (std::int32_t a = 0; a < kChunkSize; ++a) {
        for (std::int32_t b = 0; b < kChunkSize; ++b) {
            require(xLeft.get(15, a, b) == first.sampleBlock(15, a, b),
                    "left X-boundary voxel was not generated from global coordinates");
            require(xRight.get(0, a, b) == first.sampleBlock(16, a, b),
                    "right X-boundary voxel was not generated from global coordinates");
            require(yBelow.get(a, 15, b) == first.sampleBlock(a, 15, b),
                    "lower Y-boundary voxel was not generated from global coordinates");
            require(yAbove.get(a, 0, b) == first.sampleBlock(a, 16, b),
                    "upper Y-boundary voxel was not generated from global coordinates");
            require(zNear.get(a, b, 15) == first.sampleBlock(a, b, 15),
                    "near Z-boundary voxel was not generated from global coordinates");
            require(zFar.get(a, b, 0) == first.sampleBlock(a, b, 16),
                    "far Z-boundary voxel was not generated from global coordinates");
        }
    }

    const auto extreme = noise.density(std::numeric_limits<std::int64_t>::min() + 1000,
                                       std::numeric_limits<std::int64_t>::max() - 1000,
                                       std::numeric_limits<std::int64_t>::min() + 2000);
    require(std::isfinite(extreme), "noise sampling should remain finite at very large coordinates");

    for (int axis = 0; axis < 3; ++axis) {
        bool sawSolidSide = false;
        bool sawAirSide = false;
        for (std::int64_t value = -4096; value <= 4096; value += 32) {
            const auto x = axis == 0 ? value : 13;
            const auto y = axis == 1 ? value : 17;
            const auto z = axis == 2 ? value : -29;
            const double sample = noise.density(x, y, z);
            sawSolidSide = sawSolidSide || sample > config.solidThreshold;
            sawAirSide = sawAirSide || sample <= config.solidThreshold;
        }
        require(sawSolidSide && sawAirSide,
                "3D density field should vary along X, Y and Z independently");
    }

    config.seed += 1;
    NoiseGenerator differentSeedNoise(config);
    bool seedChangesField = false;
    for (std::int64_t x = -256; x <= 256 && !seedChangesField; x += 37) {
        for (std::int64_t y = -256; y <= 256 && !seedChangesField; y += 41) {
            for (std::int64_t z = -256; z <= 256; z += 43) {
                if (noise.density(x, y, z) != differentSeedNoise.density(x, y, z)) {
                    seedChangesField = true;
                    break;
                }
            }
        }
    }
    require(seedChangesField, "different seeds should produce different density fields");
}



void testDefaultRegionalOccupancyCalibration() {
    using namespace voxel_world;
    WorldConfig config;
    TerrainGenerator generator(config);
    std::uint64_t solidTotal = 0;
    std::uint64_t total = 0;
    std::size_t completelyEmpty = 0;
    std::size_t completelySolid = 0;
    std::array<std::uint64_t, 8> blockCounts{};
    double minOccupancy = 1.0;
    double maxOccupancy = 0.0;

    // A fixed 3x3x3 region is a regression fixture for the default density
    // settings. It deliberately examines actual generated voxels, not only
    // isolated noise samples.
    for (std::int64_t x = -1; x <= 1; ++x) {
        for (std::int64_t y = -1; y <= 1; ++y) {
            for (std::int64_t z = -1; z <= 1; ++z) {
                const auto chunk = generator.generateChunk({x, y, z});
                const auto count = chunk.nonAirBlockCount();
                const double occupancy = static_cast<double>(count) /
                                         static_cast<double>(kChunkVolume);
                minOccupancy = std::min(minOccupancy, occupancy);
                maxOccupancy = std::max(maxOccupancy, occupancy);
                solidTotal += static_cast<std::uint64_t>(count);
                total += static_cast<std::uint64_t>(kChunkVolume);
                if (count == 0) ++completelyEmpty;
                if (count == kChunkVolume) ++completelySolid;
                for (const auto id : chunk.blocks()) {
                    const auto index = static_cast<std::uint16_t>(id);
                    if (index < blockCounts.size()) ++blockCounts[index];
                }
            }
        }
    }
    const double regionalOccupancy = static_cast<double>(solidTotal) / static_cast<double>(total);
    require(regionalOccupancy > 0.35 && regionalOccupancy < 0.65,
            "default 3D region should have a balanced solid/air distribution");
    require(minOccupancy > 0.20 && maxOccupancy < 0.80,
            "default calibration should avoid pathological all-air/all-solid local chunks");
    require(completelyEmpty == 0 && completelySolid == 0,
            "default calibration fixture unexpectedly contains an entirely empty/full chunk");
    require(blockCounts[static_cast<std::size_t>(BlockId::Grass)] > 0,
            "3D surface classification should generate grass");
    require(blockCounts[static_cast<std::size_t>(BlockId::Sand)] > 0,
            "3D climate classification should generate sand");
    require(blockCounts[static_cast<std::size_t>(BlockId::Water)] > 0,
            "enclosed aquifer classification should generate some water in the regression region");
}


void testWorldConfigRejectsInvalidDetailWeight() {
    using namespace voxel_world;
    WorldConfig config;
    config.detailWeight = -0.01;
    bool rejected = false;
    try { config.validate(); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "negative detail weight must be rejected");

    config.detailWeight = 1.01;
    rejected = false;
    try { config.validate(); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "detail weight above one must be rejected");

    config.detailWeight = std::numeric_limits<double>::quiet_NaN();
    rejected = false;
    try { config.validate(); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "non-finite detail weight must be rejected");
}

void testWorldMetadataRoundTrip() {
    using namespace voxel_world;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = std::filesystem::temp_directory_path() /
                      ("voxel-world-meta-test-" + std::to_string(stamp));
    WorldConfig expected;
    expected.seed = 0xfedcba9876543210ULL;
    expected.densityCellSizes = {{384, 192, 96, 48}};
    expected.densityWeights = {{0.4, 0.3, 0.2, 0.1}};
    expected.solidThreshold = 0.125;
    expected.materialCellSize = 72;
    expected.detailCellSize = 18;
    expected.detailWeight = 0.23;
    try {
        WorldMetadataStorage metadata(root);
        require(!metadata.load().has_value(), "missing world metadata should return nullopt");
        metadata.save(expected);
        metadata.save(expected); // existing metadata is replaced atomically
        const auto loaded = metadata.load();
        require(loaded.has_value(), "saved world metadata should load");
        require(loaded->seed == expected.seed, "world seed did not round-trip");
        require(loaded->densityCellSizes == expected.densityCellSizes, "noise scales did not round-trip");
        require(loaded->densityWeights == expected.densityWeights, "noise weights did not round-trip");
        require(loaded->solidThreshold == expected.solidThreshold, "density threshold did not round-trip");
        require(loaded->materialCellSize == expected.materialCellSize &&
                loaded->detailCellSize == expected.detailCellSize,
                "material/detail scales did not round-trip");
        require(loaded->detailWeight == expected.detailWeight,
                "detail weight did not round-trip");
        {
            std::fstream file(metadata.metadataPath(), std::ios::binary | std::ios::in | std::ios::out);
            require(static_cast<bool>(file), "test could not reopen world metadata");
            file.seekg(-1, std::ios::end);
            char byte = 0;
            file.read(&byte, 1);
            byte = static_cast<char>(static_cast<unsigned char>(byte) ^ 0x5aU);
            file.seekp(-1, std::ios::end);
            file.write(&byte, 1);
        }
        bool corruptionRejected = false;
        try { (void)metadata.load(); }
        catch (const std::runtime_error&) { corruptionRejected = true; }
        require(corruptionRejected, "corrupted world metadata must be rejected");
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        throw;
    }
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
}

void testChunkStorageRoundTripAndCorruption() {
    using namespace voxel_world;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = std::filesystem::temp_directory_path() /
                      ("voxel-worldgen-test-" + std::to_string(stamp));
    const std::uint64_t seed = 987654321ULL;
    Chunk original({-1, 2, -3});
    original.set(0, 0, 0, BlockId::Stone);
    original.set(15, 15, 15, BlockId::Crystal);
    original.set(7, 3, 12, BlockId::Water);

    try {
        ChunkStorage storage(root, seed);
        require(!storage.load(original.coordinate()).has_value(), "missing chunk should return nullopt");
        storage.save(original);
        // Saving a replacement at the same coordinate must leave one valid final file.
        storage.save(original);
        const auto loaded = storage.load(original.coordinate());
        require(loaded.has_value(), "saved chunk should load");
        require(*loaded == original, "saved and loaded chunk data should match exactly");
        bool wrongSeedRejected = false;
        try { (void)ChunkStorage(root, seed + 1).load(original.coordinate()); }
        catch (const std::runtime_error&) { wrongSeedRejected = true; }
        require(wrongSeedRejected, "chunk from a different world seed must be rejected");
        Chunk invalid({1, 2, 3});
        invalid.blocksForStorage()[0] = static_cast<BlockId>(65535);
        bool invalidBlockRejected = false;
        try { storage.save(invalid); }
        catch (const std::invalid_argument&) { invalidBlockRejected = true; }
        require(invalidBlockRejected, "chunk with an unknown block ID must not be saved");

        const auto path = storage.chunkPath(original.coordinate());
        {
            std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
            require(static_cast<bool>(file), "test could not reopen saved chunk");
            file.seekg(-1, std::ios::end);
            char byte = 0;
            file.read(&byte, 1);
            byte = static_cast<char>(static_cast<unsigned char>(byte) ^ 0xffU);
            file.seekp(-1, std::ios::end);
            file.write(&byte, 1);
        }
        bool rejected = false;
        try { (void)storage.load(original.coordinate()); }
        catch (const std::runtime_error&) { rejected = true; }
        require(rejected, "corrupted chunk must be rejected");
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        throw;
    }
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
}

} // namespace

int main() {
    try {
        testNegativeCoordinateMapping();
        testChunkAccess();
        testDeterministicVolumetricGeneration();
        testDefaultRegionalOccupancyCalibration();
        testWorldConfigRejectsInvalidDetailWeight();
        testWorldMetadataRoundTrip();
        testChunkStorageRoundTripAndCorruption();
        std::cout << "All world generator tests passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "World generator test failure: " << e.what() << '\n';
        return 1;
    }
}
