#pragma once

#include "voxel_world/WorldConfig.hpp"

#include <filesystem>
#include <optional>

namespace voxel_world {

// Stores the immutable generation settings associated with a world. This is
// separate from individual chunk files so a saved world can be reopened with
// its original seed and noise configuration.
class WorldMetadataStorage {
public:
    explicit WorldMetadataStorage(std::filesystem::path worldDirectory);

    std::filesystem::path metadataPath() const;
    void save(const WorldConfig& config) const;
    std::optional<WorldConfig> load() const;

private:
    std::filesystem::path worldDirectory_;
};

} // namespace voxel_world
