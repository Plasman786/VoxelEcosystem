#pragma once

#include "voxel_network/Protocol.hpp"
#include "voxel_world/ChunkStorage.hpp"
#include "voxel_world/TerrainGenerator.hpp"
#include "voxel_world/WorldMetadataStorage.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <list>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace voxel_network {

struct WorldServiceStats {
    std::uint64_t generatedChunks{};
    std::uint64_t loadedFromDisk{};
    std::uint64_t cacheHits{};
};

// Server-side authoritative source of chunk data. It checks the saved world
// metadata, loads persisted chunks when present, otherwise generates and saves
// them, and maintains a bounded in-memory LRU cache.
class WorldService {
public:
    WorldService(std::filesystem::path worldDirectory,
                 voxel_world::WorldConfig config,
                 std::size_t maximumCachedChunks = 128);

    voxel_world::Chunk getOrGenerate(voxel_world::ChunkCoord coordinate);

    // Applies one compare-and-set edit to the authoritative world. The changed
    // chunk is persisted before the method reports success or updates the cache.
    // A conflict returns false and writes a useful reason to error.
    bool applyBlockEdit(std::int64_t worldX, std::int64_t worldY, std::int64_t worldZ,
                        voxel_world::BlockId expectedBlock,
                        voxel_world::BlockId replacementBlock,
                        std::string& error);

    WorldServiceStats stats() const;
    const voxel_world::WorldConfig& config() const noexcept { return config_; }
    const std::filesystem::path& worldDirectory() const noexcept { return worldDirectory_; }

    static ChunkDataPayload toNetworkPayload(const voxel_world::Chunk& chunk);

private:
    struct CacheEntry {
        voxel_world::Chunk chunk;
        std::list<voxel_world::ChunkCoord>::iterator recency;
    };

    void insertCache(const voxel_world::Chunk& chunk);

    std::filesystem::path worldDirectory_;
    voxel_world::WorldConfig config_;
    voxel_world::TerrainGenerator generator_;
    voxel_world::WorldMetadataStorage metadata_;
    voxel_world::ChunkStorage storage_;
    const std::size_t maximumCachedChunks_;

    mutable std::mutex mutex_;
    std::list<voxel_world::ChunkCoord> lru_;
    std::unordered_map<voxel_world::ChunkCoord, CacheEntry,
                       voxel_world::ChunkCoordHash> cache_;
    WorldServiceStats stats_{};
};

} // namespace voxel_network
