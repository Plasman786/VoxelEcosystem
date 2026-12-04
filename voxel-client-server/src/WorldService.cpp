#include "voxel_network/WorldService.hpp"

#include <stdexcept>
#include <utility>

namespace voxel_network {
static_assert(voxel_world::kChunkSize == static_cast<std::int32_t>(kProtocolChunkSize),
              "network chunk payload dimensions must match the world generator");
namespace {

bool sameConfig(const voxel_world::WorldConfig& a,
                const voxel_world::WorldConfig& b) noexcept {
    return a.seed == b.seed &&
           a.densityCellSizes == b.densityCellSizes &&
           a.densityWeights == b.densityWeights &&
           a.solidThreshold == b.solidThreshold &&
           a.materialCellSize == b.materialCellSize &&
           a.detailCellSize == b.detailCellSize &&
           a.detailWeight == b.detailWeight;
}

} // namespace

WorldService::WorldService(std::filesystem::path worldDirectory,
                           voxel_world::WorldConfig config,
                           std::size_t maximumCachedChunks)
    : worldDirectory_(std::move(worldDirectory)),
      config_(std::move(config)),
      generator_(config_),
      metadata_(worldDirectory_),
      storage_(worldDirectory_, config_.seed, voxel_world::WorldConfig::kGeneratorVersion),
      maximumCachedChunks_(maximumCachedChunks) {
    config_.validate();
    if (worldDirectory_.empty()) throw std::invalid_argument("world directory cannot be empty");
    if (maximumCachedChunks_ == 0) throw std::invalid_argument("world cache capacity must be positive");

    const auto savedConfig = metadata_.load();
    if (savedConfig.has_value()) {
        if (!sameConfig(*savedConfig, config_)) {
            throw std::runtime_error(
                "saved world generation settings do not match the requested settings; "
                "use the saved configuration or choose a new world directory");
        }
    } else {
        metadata_.save(config_);
    }
}

voxel_world::Chunk WorldService::getOrGenerate(voxel_world::ChunkCoord coordinate) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = cache_.find(coordinate);
    if (found != cache_.end()) {
        lru_.splice(lru_.begin(), lru_, found->second.recency);
        ++stats_.cacheHits;
        return found->second.chunk;
    }

    std::optional<voxel_world::Chunk> loaded = storage_.load(coordinate);
    voxel_world::Chunk chunk;
    if (loaded.has_value()) {
        chunk = std::move(*loaded);
        ++stats_.loadedFromDisk;
    } else {
        chunk = generator_.generateChunk(coordinate);
        storage_.save(chunk);
        ++stats_.generatedChunks;
    }
    insertCache(chunk);
    return chunk;
}

void WorldService::insertCache(const voxel_world::Chunk& chunk) {
    lru_.push_front(chunk.coordinate());
    cache_.emplace(chunk.coordinate(), CacheEntry{chunk, lru_.begin()});
    while (cache_.size() > maximumCachedChunks_) {
        const auto oldest = lru_.back();
        cache_.erase(oldest);
        lru_.pop_back();
    }
}

bool WorldService::applyBlockEdit(std::int64_t worldX, std::int64_t worldY,
                                  std::int64_t worldZ,
                                  voxel_world::BlockId expectedBlock,
                                  voxel_world::BlockId replacementBlock,
                                  std::string& error) {
    if (!voxel_world::isKnownBlockId(expectedBlock) ||
        !voxel_world::isKnownBlockId(replacementBlock)) {
        error = "block edit contains an unknown block ID";
        return false;
    }

    const auto localX = voxel_world::splitWorldCoordinate(worldX);
    const auto localY = voxel_world::splitWorldCoordinate(worldY);
    const auto localZ = voxel_world::splitWorldCoordinate(worldZ);
    const voxel_world::ChunkCoord coordinate{
        localX.chunk, localY.chunk, localZ.chunk};

    std::lock_guard<std::mutex> lock(mutex_);
    auto cached = cache_.find(coordinate);
    voxel_world::Chunk changed;
    if (cached != cache_.end()) {
        changed = cached->second.chunk;
        lru_.splice(lru_.begin(), lru_, cached->second.recency);
    } else {
        auto saved = storage_.load(coordinate);
        if (saved.has_value()) {
            changed = std::move(*saved);
            ++stats_.loadedFromDisk;
        } else {
            changed = generator_.generateChunk(coordinate);
            ++stats_.generatedChunks;
        }
    }

    const auto current = changed.get(static_cast<std::int32_t>(localX.local),
                                     static_cast<std::int32_t>(localY.local),
                                     static_cast<std::int32_t>(localZ.local));
    if (current != expectedBlock) {
        error = "block edit conflict: the target block no longer has the expected value";
        return false;
    }

    changed.set(static_cast<std::int32_t>(localX.local),
                static_cast<std::int32_t>(localY.local),
                static_cast<std::int32_t>(localZ.local), replacementBlock);

    // Save the complete modified chunk first. If persistence fails, the old
    // cache entry remains authoritative and no update is broadcast by server.
    storage_.save(changed);
    if (cached != cache_.end()) {
        cached->second.chunk = changed;
    } else {
        insertCache(changed);
    }
    error.clear();
    return true;
}

WorldServiceStats WorldService::stats() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return stats_;
}

ChunkDataPayload WorldService::toNetworkPayload(const voxel_world::Chunk& chunk) {
    ChunkDataPayload payload;
    payload.coordinate = {{chunk.coordinate().x, chunk.coordinate().y, chunk.coordinate().z}};
    const auto& blocks = chunk.blocks();
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (!voxel_world::isKnownBlockId(blocks[i])) {
            throw std::runtime_error("cannot transmit chunk containing an unknown block ID");
        }
        payload.blockIds[i] = static_cast<std::uint16_t>(blocks[i]);
    }
    return payload;
}

} // namespace voxel_network
