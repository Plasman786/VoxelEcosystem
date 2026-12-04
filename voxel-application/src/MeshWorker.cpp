#include "voxel_application/MeshWorker.hpp"

#include <stdexcept>
#include <utility>

namespace voxel_application {

MeshWorker::MeshWorker(std::size_t workerCount) {
    if (workerCount == 0) {
        throw std::invalid_argument("mesh worker count must be positive");
    }

    try {
        workers_.reserve(workerCount);
        for (std::size_t i = 0; i < workerCount; ++i) {
            workers_.emplace_back([this] { workerLoop(); });
        }
    } catch (...) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
        }
        workAvailable_.notify_all();
        for (auto& worker : workers_) {
            if (worker.joinable()) worker.join();
        }
        workers_.clear();
        throw;
    }
}

MeshWorker::~MeshWorker() { shutdown(); }

void MeshWorker::submit(MeshJob job) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) {
            throw std::runtime_error("cannot submit a mesh job after worker shutdown");
        }
        jobs_.push_back(std::move(job));
    }
    workAvailable_.notify_one();
}

std::vector<MeshResult> MeshWorker::collectCompleted() {
    std::vector<MeshResult> results;
    std::lock_guard<std::mutex> lock(mutex_);
    results.swap(completed_);
    return results;
}

void MeshWorker::shutdown() noexcept {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (workers_.empty()) return;
        stopping_ = true;
        // Jobs not yet started are obsolete when the application is closing.
        jobs_.clear();
    }
    workAvailable_.notify_all();
    for (auto& worker : workers_) {
        if (worker.joinable()) worker.join();
    }
    workers_.clear();
}

std::size_t MeshWorker::queuedCount() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return jobs_.size();
}

void MeshWorker::workerLoop() noexcept {
    const voxel_meshing::GreedyMesher mesher;

    for (;;) {
        MeshJob job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            workAvailable_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
            if (stopping_) return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }

        MeshResult result;
        result.coordinate = job.chunk.coordinate();
        result.revision = job.revision;

        try {
            voxel_meshing::ChunkNeighbours neighbours;
            neighbours.negativeX = job.neighbours[0] ? &*job.neighbours[0] : nullptr;
            neighbours.positiveX = job.neighbours[1] ? &*job.neighbours[1] : nullptr;
            neighbours.negativeY = job.neighbours[2] ? &*job.neighbours[2] : nullptr;
            neighbours.positiveY = job.neighbours[3] ? &*job.neighbours[3] : nullptr;
            neighbours.negativeZ = job.neighbours[4] ? &*job.neighbours[4] : nullptr;
            neighbours.positiveZ = job.neighbours[5] ? &*job.neighbours[5] : nullptr;
            result.mesh = mesher.build(job.chunk, neighbours);
        } catch (const std::exception& error) {
            result.error = error.what();
        } catch (...) {
            result.error = "unknown error while building chunk mesh";
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            completed_.push_back(std::move(result));
        }
    }
}

} // namespace voxel_application
