#pragma once

#include "voxel_application/IWorldSource.hpp"
#include "voxel_application/IWorldEditSource.hpp"
#include "voxel_world/ChunkStorage.hpp"
#include "voxel_world/TerrainGenerator.hpp"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_set>
#include <vector>

namespace voxel_application {

struct LocalWorldSourceStats {
    std::uint64_t generatedChunks{};
    std::uint64_t loadedFromDisk{};
};

class LocalWorldSource final : public IWorldSource, public IWorldEditSource {
public:
    // If requestedSeed is omitted, an existing world's saved seed is reused;
    // a new world receives a randomly generated 64-bit seed.
    LocalWorldSource(std::filesystem::path worldDirectory,
                     std::optional<std::uint64_t> requestedSeed = std::nullopt,
                     std::size_t workerCount = 2);
    ~LocalWorldSource() override;

    LocalWorldSource(const LocalWorldSource&) = delete;
    LocalWorldSource& operator=(const LocalWorldSource&) = delete;
    LocalWorldSource(LocalWorldSource&&) = delete;
    LocalWorldSource& operator=(LocalWorldSource&&) = delete;

    void requestChunk(voxel_world::ChunkCoord coordinate) override;
    std::vector<ChunkRequestResult> collectCompletedRequests() override;
    void requestBlockEdit(const BlockEditOperation& edit) override;
    std::vector<BlockEditResult> collectCompletedBlockEdits() override;
    void shutdown() noexcept override;

    const voxel_world::WorldConfig& config() const noexcept { return config_; }
    const std::filesystem::path& worldDirectory() const noexcept { return worldDirectory_; }
    LocalWorldSourceStats stats() const noexcept;

private:
    static voxel_world::WorldConfig loadOrCreateConfig(
        const std::filesystem::path& worldDirectory,
        std::optional<std::uint64_t> requestedSeed);
    void workerLoop() noexcept;
    void editWorkerLoop() noexcept;

    std::filesystem::path worldDirectory_;
    voxel_world::WorldConfig config_;
    voxel_world::TerrainGenerator generator_;
    voxel_world::ChunkStorage storage_;

    mutable std::mutex mutex_;
    // Serialises disk load/generate/modify/save operations across chunk workers
    // and the edit worker so an old generated chunk cannot overwrite an edit.
    std::mutex worldDataMutex_;
    std::condition_variable workAvailable_;
    std::condition_variable editWorkAvailable_;
    std::deque<voxel_world::ChunkCoord> requests_;
    std::deque<BlockEditOperation> editRequests_;
    std::vector<ChunkRequestResult> completed_;
    std::vector<BlockEditResult> editCompleted_;
    std::unordered_set<voxel_world::ChunkCoord, voxel_world::ChunkCoordHash> queuedOrActive_;
    std::vector<std::thread> workers_;
    std::thread editWorker_;
    bool stopping_{false};

    std::atomic<std::uint64_t> generatedChunks_{0};
    std::atomic<std::uint64_t> loadedFromDisk_{0};
};

} // namespace voxel_application
