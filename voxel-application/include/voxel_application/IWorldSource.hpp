#pragma once

#include "voxel_world/Chunk.hpp"

#include <optional>
#include <string>
#include <vector>

namespace voxel_application {

// A completed asynchronous chunk request. Exactly one of chunk or error should
// describe the outcome; coordinate always identifies the original request.
struct ChunkRequestResult {
    voxel_world::ChunkCoord coordinate{};
    std::optional<voxel_world::Chunk> chunk;
    std::string error;

    bool succeeded() const noexcept { return chunk.has_value() && error.empty(); }
};

// Abstract source of chunk data. Implementations must not block the caller while
// doing disk I/O, generation, or network I/O. Completed work is collected by the
// application thread through collectCompletedRequests().
class IWorldSource {
public:
    virtual ~IWorldSource() = default;

    virtual void requestChunk(voxel_world::ChunkCoord coordinate) = 0;
    virtual std::vector<ChunkRequestResult> collectCompletedRequests() = 0;
    virtual void shutdown() noexcept = 0;
};

} // namespace voxel_application
