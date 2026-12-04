#include "voxel_application/LocalWorldSource.hpp"

#include "voxel_world/ChunkCoord.hpp"
#include "voxel_world/WorldMetadataStorage.hpp"

#include <exception>
#include <random>
#include <stdexcept>
#include <utility>

namespace voxel_application {
namespace {

std::uint64_t makeRandomSeed() {
    // Seed a 64-bit generator from several random_device samples. The actual
    // world seed is then recorded in world.vxworld by WorldMetadataStorage.
    std::random_device randomDevice;
    std::seed_seq seedSequence{
        randomDevice(), randomDevice(), randomDevice(), randomDevice(),
        randomDevice(), randomDevice(), randomDevice(), randomDevice()
    };
    std::mt19937_64 engine(seedSequence);
    return engine();
}

void validateChunkCoordinate(voxel_world::ChunkCoord coordinate) {
    // ChunkStorage and the generator operate on signed 64-bit voxel positions.
    // Reject chunk origins that cannot be represented before queueing work.
    (void)voxel_world::worldCoordinate(coordinate.x, 0);
    (void)voxel_world::worldCoordinate(coordinate.y, 0);
    (void)voxel_world::worldCoordinate(coordinate.z, 0);
}

} // namespace

voxel_world::WorldConfig LocalWorldSource::loadOrCreateConfig(
    const std::filesystem::path& worldDirectory,
    std::optional<std::uint64_t> requestedSeed) {
    voxel_world::WorldMetadataStorage metadata(worldDirectory);
    const auto savedConfig = metadata.load();

    if (savedConfig.has_value()) {
        if (requestedSeed.has_value() && *requestedSeed != savedConfig->seed) {
            throw std::runtime_error(
                "the requested seed does not match this saved world; "
                "use a new world directory to create a different world");
        }
        return *savedConfig;
    }

    voxel_world::WorldConfig config;
    config.seed = requestedSeed.has_value() ? *requestedSeed : makeRandomSeed();
    config.validate();
    metadata.save(config);
    return config;
}

LocalWorldSource::LocalWorldSource(std::filesystem::path worldDirectory,
                                   std::optional<std::uint64_t> requestedSeed,
                                   std::size_t workerCount)
    : worldDirectory_(std::move(worldDirectory)),
      config_(loadOrCreateConfig(worldDirectory_, requestedSeed)),
      generator_(config_),
      storage_(worldDirectory_, config_.seed) {
    if (workerCount == 0) {
        throw std::invalid_argument("LocalWorldSource requires at least one worker thread");
    }

    try {
        workers_.reserve(workerCount);
        for (std::size_t i = 0; i < workerCount; ++i) {
            workers_.emplace_back(&LocalWorldSource::workerLoop, this);
        }
        editWorker_ = std::thread(&LocalWorldSource::editWorkerLoop, this);
    } catch (...) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
        }
        workAvailable_.notify_all();
        editWorkAvailable_.notify_all();
        for (auto& worker : workers_) {
            if (worker.joinable()) worker.join();
        }
        if (editWorker_.joinable()) editWorker_.join();
        throw;
    }
}

LocalWorldSource::~LocalWorldSource() {
    shutdown();
}

void LocalWorldSource::requestChunk(voxel_world::ChunkCoord coordinate) {
    validateChunkCoordinate(coordinate);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) {
            throw std::runtime_error("cannot request a chunk after LocalWorldSource shutdown");
        }
        const auto insertion = queuedOrActive_.insert(coordinate);
        if (!insertion.second) return;
        try {
            requests_.push_back(coordinate);
        } catch (...) {
            queuedOrActive_.erase(insertion.first);
            throw;
        }
    }
    workAvailable_.notify_one();
}

std::vector<ChunkRequestResult> LocalWorldSource::collectCompletedRequests() {
    std::vector<ChunkRequestResult> results;
    std::lock_guard<std::mutex> lock(mutex_);
    results.reserve(completed_.size());
    for (auto& result : completed_) {
        queuedOrActive_.erase(result.coordinate);
        results.push_back(std::move(result));
    }
    completed_.clear();
    return results;
}

void LocalWorldSource::requestBlockEdit(const BlockEditOperation& edit) {
    if (!voxel_world::isKnownBlockId(edit.expectedBlock) ||
        !voxel_world::isKnownBlockId(edit.replacementBlock)) {
        throw std::invalid_argument("block edit contains an unknown block ID");
    }
    // splitWorldCoordinate is defined for every signed 64-bit voxel coordinate.
    (void)voxel_world::splitWorldCoordinate(edit.x);
    (void)voxel_world::splitWorldCoordinate(edit.y);
    (void)voxel_world::splitWorldCoordinate(edit.z);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) {
            throw std::runtime_error("cannot edit a block after LocalWorldSource shutdown");
        }
        editRequests_.push_back(edit);
    }
    editWorkAvailable_.notify_one();
}

std::vector<BlockEditResult> LocalWorldSource::collectCompletedBlockEdits() {
    std::vector<BlockEditResult> results;
    std::lock_guard<std::mutex> lock(mutex_);
    results.swap(editCompleted_);
    return results;
}

void LocalWorldSource::shutdown() noexcept {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (workers_.empty() && !editWorker_.joinable()) return;
        stopping_ = true;
    }
    workAvailable_.notify_all();
    editWorkAvailable_.notify_all();
    for (auto& worker : workers_) {
        if (worker.joinable()) worker.join();
    }
    workers_.clear();
    if (editWorker_.joinable()) editWorker_.join();
}

LocalWorldSourceStats LocalWorldSource::stats() const noexcept {
    return {
        generatedChunks_.load(std::memory_order_relaxed),
        loadedFromDisk_.load(std::memory_order_relaxed)
    };
}

void LocalWorldSource::workerLoop() noexcept {
    for (;;) {
        voxel_world::ChunkCoord coordinate;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            workAvailable_.wait(lock, [this] {
                return stopping_ || !requests_.empty();
            });
            if (stopping_ && requests_.empty()) return;
            coordinate = requests_.front();
            requests_.pop_front();
        }

        ChunkRequestResult result;
        result.coordinate = coordinate;
        // Keep the data lock until the completion has been queued. This gives
        // chunk completions and edit completions a consistent persistence order.
        std::lock_guard<std::mutex> dataLock(worldDataMutex_);
        try {
            auto savedChunk = storage_.load(coordinate);
            if (savedChunk.has_value()) {
                result.chunk = std::move(*savedChunk);
                loadedFromDisk_.fetch_add(1, std::memory_order_relaxed);
            } else {
                auto generated = generator_.generateChunk(coordinate);
                storage_.save(generated);
                result.chunk = std::move(generated);
                generatedChunks_.fetch_add(1, std::memory_order_relaxed);
            }
        } catch (const std::exception& error) {
            result.error = error.what();
        } catch (...) {
            result.error = "unknown error while loading or generating chunk";
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            completed_.push_back(std::move(result));
        }
    }
}

void LocalWorldSource::editWorkerLoop() noexcept {
    for (;;) {
        BlockEditOperation edit;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            editWorkAvailable_.wait(lock, [this] {
                return stopping_ || !editRequests_.empty();
            });
            if (stopping_ && editRequests_.empty()) return;
            edit = editRequests_.front();
            editRequests_.pop_front();
        }

        BlockEditResult result;
        result.edit = edit;
        // The same lock is used by chunk workers for their complete read /
        // generate / save path, preventing a generation race from undoing edits.
        std::lock_guard<std::mutex> dataLock(worldDataMutex_);
        try {
            const auto x = voxel_world::splitWorldCoordinate(edit.x);
            const auto y = voxel_world::splitWorldCoordinate(edit.y);
            const auto z = voxel_world::splitWorldCoordinate(edit.z);
            const voxel_world::ChunkCoord coordinate{x.chunk, y.chunk, z.chunk};

            voxel_world::Chunk chunk;
            auto savedChunk = storage_.load(coordinate);
            if (savedChunk.has_value()) {
                chunk = std::move(*savedChunk);
            } else {
                chunk = generator_.generateChunk(coordinate);
                generatedChunks_.fetch_add(1, std::memory_order_relaxed);
            }

            const auto localX = static_cast<std::int32_t>(x.local);
            const auto localY = static_cast<std::int32_t>(y.local);
            const auto localZ = static_cast<std::int32_t>(z.local);
            const auto current = chunk.get(localX, localY, localZ);
            if (current != edit.expectedBlock) {
                result.error = "block edit conflict: the target block no longer has the expected value";
            } else {
                chunk.set(localX, localY, localZ, edit.replacementBlock);
                storage_.save(chunk);
                result.succeeded = true;
            }
        } catch (const std::exception& error) {
            result.error = error.what();
        } catch (...) {
            result.error = "unknown error while applying local block edit";
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            editCompleted_.push_back(std::move(result));
        }
    }
}

} // namespace voxel_application
