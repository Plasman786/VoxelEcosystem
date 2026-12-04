#include "voxel_application/ChunkManager.hpp"
#include "voxel_application/LocalWorldSource.hpp"
#include "voxel_world/WorldMetadataStorage.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class TemporaryDirectory {
public:
    explicit TemporaryDirectory(std::string label) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
                ("voxel-stage4a-" + std::move(label) + "-" + std::to_string(stamp));
        std::filesystem::create_directories(path_);
    }
    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    const std::filesystem::path& path() const noexcept { return path_; }
private:
    std::filesystem::path path_;
};

class ImmediateWorldSource final : public voxel_application::IWorldSource {
public:
    void requestChunk(voxel_world::ChunkCoord coordinate) override {
        requested.push_back(coordinate);
        completed.push_back({coordinate, voxel_world::Chunk{coordinate}, {}});
    }

    std::vector<voxel_application::ChunkRequestResult> collectCompletedRequests() override {
        std::vector<voxel_application::ChunkRequestResult> result;
        result.swap(completed);
        return result;
    }

    void shutdown() noexcept override {}

    std::vector<voxel_world::ChunkCoord> requested;
    std::vector<voxel_application::ChunkRequestResult> completed;
};

bool containsCoordinate(const std::vector<voxel_world::ChunkCoord>& values,
                        voxel_world::ChunkCoord target) {
    for (const auto value : values) {
        if (value == target) return true;
    }
    return false;
}

std::vector<voxel_application::ChunkRequestResult> waitForOne(
    voxel_application::LocalWorldSource& source) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    for (;;) {
        auto results = source.collectCompletedRequests();
        if (!results.empty()) return results;
        if (std::chrono::steady_clock::now() >= deadline) {
            throw std::runtime_error("timed out waiting for asynchronous chunk request");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

void testRandomSeedAndMetadataPersistence() {
    TemporaryDirectory temporary("random-seed");
    std::uint64_t originalSeed{};
    {
        voxel_application::LocalWorldSource source(temporary.path(), std::nullopt, 1);
        originalSeed = source.config().seed;
        voxel_world::WorldMetadataStorage metadata(temporary.path());
        const auto saved = metadata.load();
        require(saved.has_value(), "new world must save world metadata");
        require(saved->seed == originalSeed, "saved metadata must contain selected random seed");
        source.shutdown();
    }
    {
        voxel_application::LocalWorldSource reopened(temporary.path(), std::nullopt, 1);
        require(reopened.config().seed == originalSeed,
                "reopening a world must preserve its original seed");
        reopened.shutdown();
    }
}

void testExplicitSeedAndMismatchProtection() {
    TemporaryDirectory temporary("explicit-seed");
    {
        voxel_application::LocalWorldSource source(temporary.path(), 987654321ULL, 1);
        require(source.config().seed == 987654321ULL,
                "new world must use the explicitly requested seed");
        source.shutdown();
    }

    bool mismatchRejected = false;
    try {
        voxel_application::LocalWorldSource mismatched(temporary.path(), 123456789ULL, 1);
    } catch (const std::runtime_error&) {
        mismatchRejected = true;
    }
    require(mismatchRejected, "opening an existing world with another seed must fail");
}

void testChunkGenerationAndDiskReload() {
    TemporaryDirectory temporary("chunk-persistence");
    voxel_world::Chunk original({0, 0, 0});
    {
        voxel_application::LocalWorldSource source(temporary.path(), 24680ULL, 1);
        source.requestChunk({0, 0, 0});
        auto results = waitForOne(source);
        require(results.size() == 1 && results.front().succeeded(),
                "first chunk request must generate a chunk successfully");
        original = std::move(*results.front().chunk);
        require(source.stats().generatedChunks == 1,
                "first request should be counted as generated");
        source.shutdown();
    }
    {
        voxel_application::LocalWorldSource source(temporary.path(), std::nullopt, 1);
        source.requestChunk({0, 0, 0});
        auto results = waitForOne(source);
        require(results.size() == 1 && results.front().succeeded(),
                "reopened chunk request must load successfully");
        require(*results.front().chunk == original,
                "chunk loaded from disk must match the originally generated chunk");
        require(source.stats().loadedFromDisk == 1,
                "reopened chunk should be counted as loaded from disk");
        source.shutdown();
    }
}

void testLocalBlockEditPersistenceAndConflict() {
    TemporaryDirectory temporary("block-edit-persistence");
    const std::int64_t worldX = -1;
    const std::int64_t worldY = -1;
    const std::int64_t worldZ = -1;
    voxel_world::BlockId replacement = voxel_world::BlockId::Air;
    {
        voxel_application::LocalWorldSource source(temporary.path(), 1357911ULL, 2);
        source.requestChunk({-1, -1, -1});
        const auto loaded = waitForOne(source);
        require(loaded.size() == 1 && loaded.front().succeeded(),
                "negative-coordinate chunk must load before edit test");
        const auto originalBlock = loaded.front().chunk->get(15, 15, 15);
        replacement = originalBlock == voxel_world::BlockId::Air
            ? voxel_world::BlockId::Stone : voxel_world::BlockId::Air;

        source.requestBlockEdit({worldX, worldY, worldZ, originalBlock, replacement});
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        std::vector<voxel_application::BlockEditResult> editResults;
        while (editResults.empty() && std::chrono::steady_clock::now() < deadline) {
            editResults = source.collectCompletedBlockEdits();
            if (editResults.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(editResults.size() == 1 && editResults.front().succeeded,
                "valid local block edit did not complete successfully");

        source.requestBlockEdit({worldX, worldY, worldZ, originalBlock,
                                 voxel_world::BlockId::Crystal});
        editResults.clear();
        while (editResults.empty() && std::chrono::steady_clock::now() < deadline) {
            editResults = source.collectCompletedBlockEdits();
            if (editResults.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(editResults.size() == 1 && !editResults.front().succeeded &&
                editResults.front().error.find("conflict") != std::string::npos,
                "local source must reject an edit with a stale expected block ID");
        source.shutdown();
    }
    {
        voxel_application::LocalWorldSource reopened(temporary.path(), std::nullopt, 1);
        reopened.requestChunk({-1, -1, -1});
        const auto loaded = waitForOne(reopened);
        require(loaded.size() == 1 && loaded.front().succeeded(),
                "edited chunk did not load after reopening the world");
        require(loaded.front().chunk->get(15, 15, 15) == replacement,
                "local block edit was not persisted to the chunk file");
        reopened.shutdown();
    }
}

void testConcurrentChunkGenerationAndEditsDoNotLoseChanges() {
    TemporaryDirectory temporary("concurrent-edit-generation");
    constexpr std::size_t operationCount = 8;
    std::vector<std::array<std::int64_t, 3>> positions;
    std::vector<voxel_world::BlockId> replacements;
    {
        voxel_application::LocalWorldSource source(temporary.path(), 424242ULL, 3);
        const voxel_world::TerrainGenerator generator(source.config());
        for (std::size_t index = 0; index < operationCount; ++index) {
            const auto chunkX = static_cast<std::int64_t>(index) - 4;
            const voxel_world::ChunkCoord coordinate{chunkX, 0, 0};
            const auto worldX = voxel_world::worldCoordinate(chunkX, 0);
            const auto expected = generator.generateChunk(coordinate).get(0, 0, 0);
            const auto replacement = expected == voxel_world::BlockId::Air
                ? voxel_world::BlockId::Stone : voxel_world::BlockId::Air;
            positions.push_back({{worldX, 0, 0}});
            replacements.push_back(replacement);

            // Both jobs are submitted together. Either worker may acquire the
            // shared world-data lock first; neither ordering may lose the edit.
            source.requestChunk(coordinate);
            source.requestBlockEdit({worldX, 0, 0, expected, replacement});
        }

        std::vector<voxel_application::ChunkRequestResult> chunkResults;
        std::vector<voxel_application::BlockEditResult> editResults;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while ((chunkResults.size() < operationCount || editResults.size() < operationCount) &&
               std::chrono::steady_clock::now() < deadline) {
            auto chunks = source.collectCompletedRequests();
            auto edits = source.collectCompletedBlockEdits();
            chunkResults.insert(chunkResults.end(), chunks.begin(), chunks.end());
            editResults.insert(editResults.end(), edits.begin(), edits.end());
            if (chunkResults.size() < operationCount || editResults.size() < operationCount) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
        require(chunkResults.size() == operationCount,
                "concurrent chunk-generation requests did not all complete");
        require(editResults.size() == operationCount,
                "concurrent block edits did not all complete");
        for (const auto& edit : editResults) {
            require(edit.succeeded, "an edit racing with chunk generation was rejected unexpectedly");
        }
        source.shutdown();
    }

    voxel_application::LocalWorldSource reopened(temporary.path(), std::nullopt, 2);
    for (std::size_t index = 0; index < operationCount; ++index) {
        const auto x = voxel_world::splitWorldCoordinate(positions[index][0]);
        reopened.requestChunk({x.chunk, 0, 0});
        const auto loaded = waitForOne(reopened);
        require(loaded.size() == 1 && loaded.front().succeeded(),
                "chunk edited during generation could not be reloaded");
        require(loaded.front().chunk->get(static_cast<std::int32_t>(x.local), 0, 0) ==
                    replacements[index],
                "a chunk-generation worker overwrote a concurrently completed edit");
    }
    reopened.shutdown();
}

void testChunkManagerInitialRegionAndDeduplication() {
    ImmediateWorldSource source;
    voxel_application::ChunkManager manager(source);
    manager.update({0, 0, 0});
    require(source.requested.size() == 27,
            "initial chunk manager update must request exactly 27 chunks");
    require(manager.loadedCount() == 0 && manager.pendingCount() == 27,
            "initial requests should be pending until completions are collected");

    manager.update({0, 0, 0});
    require(manager.loadedCount() == 27 && manager.regionComplete(),
            "second update must collect all 27 completed chunks");
    manager.update({0, 0, 0});
    require(source.requested.size() == 27,
            "repeated updates must not submit duplicate chunk requests");
}

void testChunkManagerMovementAndUnloading() {
    ImmediateWorldSource source;
    voxel_application::ChunkManager manager(source);
    manager.update({0, 0, 0});
    manager.update({0, 0, 0});
    require(manager.loadedCount() == 27, "test setup must load initial region");

    manager.update({1, 0, 0});
    require(manager.loadedCount() == 18,
            "moving one chunk along X must retain the 18 overlapping chunks");
    require(source.requested.size() == 36,
            "moving one chunk along X must request nine new chunks");
    manager.update({1, 0, 0});
    require(manager.loadedCount() == 27 && manager.regionComplete(),
            "new region must complete after new chunk results arrive");
    require(manager.loadedChunks().find({-1, 0, 0}) == manager.loadedChunks().end(),
            "chunk outside the new region must be unloaded");
    require(manager.loadedChunks().find({2, 0, 0}) != manager.loadedChunks().end(),
            "new leading chunk layer must be loaded");
}


void testConfigurableViewDistance() {
    ImmediateWorldSource source;
    voxel_application::ChunkManager manager(source, 256, 2);
    require(manager.viewDistance() == 2, "chunk manager should retain configured view distance");
    manager.update({0, 0, 0});
    require(manager.requiredCount() == 125,
            "view distance two must require a 5 x 5 x 5 region");
    require(source.requested.size() == 125,
            "view distance two should request all 125 chunks when capacity allows");

    manager.update({0, 0, 0});
    require(manager.loadedCount() == 125 && manager.regionComplete(),
            "view distance two region should complete");
}

void testViewDistanceValidation() {
    ImmediateWorldSource source;
    bool rejected = false;
    try {
        voxel_application::ChunkManager invalid(source, 32,
            voxel_application::ChunkManager::kMaximumViewDistance + 1);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected, "view distance above the configured maximum must be rejected");
}

void testNegativeCoordinateRegion() {
    ImmediateWorldSource source;
    voxel_application::ChunkManager manager(source);
    manager.update({-1, -2, -3});
    require(source.requested.size() == 27,
            "negative centre should still request 27 surrounding chunks");
    require(containsCoordinate(source.requested, {-2, -3, -4}) &&
            containsCoordinate(source.requested, {0, -1, -2}) &&
            containsCoordinate(source.requested, {-1, -2, -3}),
            "negative region coordinates must be offset correctly");
}

} // namespace

int main() {
    try {
        testRandomSeedAndMetadataPersistence();
        testExplicitSeedAndMismatchProtection();
        testChunkGenerationAndDiskReload();
        testLocalBlockEditPersistenceAndConflict();
        testConcurrentChunkGenerationAndEditsDoNotLoseChanges();
        testChunkManagerInitialRegionAndDeduplication();
        testChunkManagerMovementAndUnloading();
        testConfigurableViewDistance();
        testViewDistanceValidation();
        testNegativeCoordinateRegion();
        std::cout << "All Stage 4A/4B application-core tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Application-core test failure: " << error.what() << '\n';
        return 1;
    }
}
