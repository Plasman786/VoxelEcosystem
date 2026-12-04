#pragma once

#include "voxel_meshing/GreedyMesher.hpp"
#include "voxel_world/Chunk.hpp"

#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace voxel_application {

struct MeshJob {
    voxel_world::Chunk chunk;
    // Neighbours are copied into the job so a worker never observes chunk data
    // being unloaded or replaced by the application thread.
    std::array<std::optional<voxel_world::Chunk>, 6> neighbours;
    std::uint64_t revision{};
};

struct MeshResult {
    voxel_world::ChunkCoord coordinate{};
    std::uint64_t revision{};
    voxel_meshing::MeshData mesh;
    std::string error;

    bool succeeded() const noexcept { return error.empty(); }
};

// CPU-only worker pool. It never creates, updates, or destroys OpenGL objects.
class MeshWorker {
public:
    explicit MeshWorker(std::size_t workerCount = 2);
    ~MeshWorker();

    MeshWorker(const MeshWorker&) = delete;
    MeshWorker& operator=(const MeshWorker&) = delete;
    MeshWorker(MeshWorker&&) = delete;
    MeshWorker& operator=(MeshWorker&&) = delete;

    void submit(MeshJob job);
    std::vector<MeshResult> collectCompleted();
    void shutdown() noexcept;

    std::size_t queuedCount() const noexcept;

private:
    void workerLoop() noexcept;

    mutable std::mutex mutex_;
    std::condition_variable workAvailable_;
    std::deque<MeshJob> jobs_;
    std::vector<MeshResult> completed_;
    std::vector<std::thread> workers_;
    bool stopping_{false};
};

} // namespace voxel_application
