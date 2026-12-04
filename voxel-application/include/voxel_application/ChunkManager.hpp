#pragma once

#include "voxel_application/IWorldSource.hpp"
#include "voxel_world/Block.hpp"
#include "voxel_world/Chunk.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace voxel_application {

using ChunkMap = std::unordered_map<voxel_world::ChunkCoord, voxel_world::Chunk,
                                    voxel_world::ChunkCoordHash>;
using ChunkFailureMap = std::unordered_map<voxel_world::ChunkCoord, std::string,
                                           voxel_world::ChunkCoordHash>;

class ChunkManager {
public:
    static constexpr int kMaximumViewDistance = 4;

    explicit ChunkManager(IWorldSource& source,
                          std::size_t maximumOutstandingRequests = 32,
                          int viewDistance = 1);

    // Maintains a (2 * viewDistance + 1)^3 region around centre. At the int64
    // world-coordinate limits, invalid neighbouring chunk positions are omitted.
    void update(voxel_world::ChunkCoord centre);

    const ChunkMap& loadedChunks() const noexcept { return loaded_; }
    const ChunkFailureMap& failures() const noexcept { return failures_; }

    // Applies a persisted/authoritative voxel update to the loaded chunk, if
    // that chunk is currently resident. Unloaded chunks will receive it on load.
    bool applyBlockUpdate(const std::array<std::int64_t, 3>& worldVoxel,
                          voxel_world::BlockId replacement);

    std::size_t requiredCount() const noexcept { return required_.size(); }
    std::size_t loadedCount() const noexcept { return loaded_.size(); }
    std::size_t pendingCount() const noexcept { return requested_.size(); }
    std::size_t failedCount() const noexcept { return failures_.size(); }
    int viewDistance() const noexcept { return viewDistance_; }
    bool regionComplete() const noexcept;

private:
    struct Candidate {
        voxel_world::ChunkCoord coordinate;
        int distance{};
    };

    static std::vector<Candidate> makeRegion(voxel_world::ChunkCoord centre,
                                             int viewDistance);
    void processCompletions();
    void requestMissingChunks();

    IWorldSource& source_;
    const std::size_t maximumOutstandingRequests_;
    const int viewDistance_;
    std::vector<Candidate> requiredOrder_;
    std::unordered_set<voxel_world::ChunkCoord, voxel_world::ChunkCoordHash> required_;
    std::unordered_set<voxel_world::ChunkCoord, voxel_world::ChunkCoordHash> requested_;
    ChunkMap loaded_;
    ChunkFailureMap failures_;
    bool hasRegion_{false};
};

} // namespace voxel_application
