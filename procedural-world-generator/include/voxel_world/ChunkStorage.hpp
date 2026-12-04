#pragma once

#include "voxel_world/Chunk.hpp"
#include "voxel_world/WorldConfig.hpp"

#include <filesystem>
#include <mutex>
#include <optional>

namespace voxel_world {

class ChunkStorage {
public:
    // root is the world's directory; chunk files are placed beneath chunks/.
    ChunkStorage(std::filesystem::path root, std::uint64_t worldSeed,
                 std::uint32_t generatorVersion = WorldConfig::kGeneratorVersion);

    const std::filesystem::path& root() const noexcept { return root_; }
    std::filesystem::path chunkPath(ChunkCoord coordinate) const;

    // save() throws std::system_error or std::runtime_error on failure.
    // Writes a temporary file and renames it into place after a successful flush.
    void save(const Chunk& chunk) const;

    // Missing chunk -> nullopt. A present but malformed/corrupt chunk -> exception.
    std::optional<Chunk> load(ChunkCoord expectedCoordinate) const;

private:
    std::filesystem::path root_;
    std::uint64_t worldSeed_;
    std::uint32_t generatorVersion_;
    mutable std::mutex mutex_;
};

} // namespace voxel_world
