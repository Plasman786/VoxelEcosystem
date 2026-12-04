#include "voxel_application/ChunkManager.hpp"

#include "voxel_world/ChunkCoord.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace voxel_application {
namespace {

bool isInSet(const std::unordered_set<voxel_world::ChunkCoord,
                                      voxel_world::ChunkCoordHash>& values,
             voxel_world::ChunkCoord coordinate) {
    return values.find(coordinate) != values.end();
}

} // namespace

ChunkManager::ChunkManager(IWorldSource& source,
                           std::size_t maximumOutstandingRequests,
                           int viewDistance)
    : source_(source),
      maximumOutstandingRequests_(maximumOutstandingRequests),
      viewDistance_(viewDistance) {
    if (maximumOutstandingRequests_ == 0) {
        throw std::invalid_argument("maximum outstanding chunk requests must be positive");
    }
    if (viewDistance_ < 0 || viewDistance_ > kMaximumViewDistance) {
        throw std::invalid_argument("view distance must be between 0 and " +
                                    std::to_string(kMaximumViewDistance));
    }
}

std::vector<ChunkManager::Candidate> ChunkManager::makeRegion(
    voxel_world::ChunkCoord centre, int viewDistance) {
    constexpr auto minWorld = std::numeric_limits<std::int64_t>::min();
    constexpr auto maxWorld = std::numeric_limits<std::int64_t>::max();
    constexpr auto minChunk = minWorld / voxel_world::kChunkSize;
    constexpr auto maxChunk = maxWorld / voxel_world::kChunkSize;

    if (centre.x < minChunk || centre.x > maxChunk ||
        centre.y < minChunk || centre.y > maxChunk ||
        centre.z < minChunk || centre.z > maxChunk) {
        throw std::out_of_range("centre chunk is outside the signed 64-bit voxel world");
    }

    const int side = viewDistance * 2 + 1;
    const auto capacity = static_cast<std::size_t>(side) *
                          static_cast<std::size_t>(side) *
                          static_cast<std::size_t>(side);
    std::vector<Candidate> candidates;
    candidates.reserve(capacity);
    for (int dx = -viewDistance; dx <= viewDistance; ++dx) {
        for (int dy = -viewDistance; dy <= viewDistance; ++dy) {
            for (int dz = -viewDistance; dz <= viewDistance; ++dz) {
                // centre is constrained to the valid voxel-origin range, so
                // adding offsets no larger than four cannot overflow int64_t.
                const auto x = centre.x + dx;
                const auto y = centre.y + dy;
                const auto z = centre.z + dz;
                if (x < minChunk || x > maxChunk ||
                    y < minChunk || y > maxChunk ||
                    z < minChunk || z > maxChunk) {
                    continue;
                }
                candidates.push_back({{x, y, z},
                    (dx < 0 ? -dx : dx) +
                    (dy < 0 ? -dy : dy) +
                    (dz < 0 ? -dz : dz)});
            }
        }
    }

    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) {
                  if (a.distance != b.distance) return a.distance < b.distance;
                  if (a.coordinate.x != b.coordinate.x)
                      return a.coordinate.x < b.coordinate.x;
                  if (a.coordinate.y != b.coordinate.y)
                      return a.coordinate.y < b.coordinate.y;
                  return a.coordinate.z < b.coordinate.z;
              });
    return candidates;
}

void ChunkManager::update(voxel_world::ChunkCoord centre) {
    requiredOrder_ = makeRegion(centre, viewDistance_);
    hasRegion_ = true;
    required_.clear();
    required_.reserve(requiredOrder_.size());
    for (const auto& candidate : requiredOrder_) {
        required_.insert(candidate.coordinate);
    }

    for (auto it = loaded_.begin(); it != loaded_.end();) {
        if (!isInSet(required_, it->first)) it = loaded_.erase(it);
        else ++it;
    }
    for (auto it = failures_.begin(); it != failures_.end();) {
        if (!isInSet(required_, it->first)) it = failures_.erase(it);
        else ++it;
    }

    processCompletions();
    requestMissingChunks();
}

bool ChunkManager::applyBlockUpdate(
    const std::array<std::int64_t, 3>& worldVoxel,
    voxel_world::BlockId replacement) {
    if (!voxel_world::isKnownBlockId(replacement)) return false;
    const auto x = voxel_world::splitWorldCoordinate(worldVoxel[0]);
    const auto y = voxel_world::splitWorldCoordinate(worldVoxel[1]);
    const auto z = voxel_world::splitWorldCoordinate(worldVoxel[2]);
    const voxel_world::ChunkCoord coordinate{x.chunk, y.chunk, z.chunk};
    const auto found = loaded_.find(coordinate);
    if (found == loaded_.end()) return false;
    found->second.set(static_cast<std::int32_t>(x.local),
                      static_cast<std::int32_t>(y.local),
                      static_cast<std::int32_t>(z.local), replacement);
    return true;
}

void ChunkManager::processCompletions() {
    auto completed = source_.collectCompletedRequests();
    for (auto& result : completed) {
        requested_.erase(result.coordinate);
        if (!isInSet(required_, result.coordinate)) continue;

        if (result.succeeded()) {
            if (result.chunk->coordinate() != result.coordinate) {
                failures_[result.coordinate] =
                    "world source returned chunk data for a different coordinate";
                continue;
            }
            loaded_.insert_or_assign(result.coordinate, std::move(*result.chunk));
            failures_.erase(result.coordinate);
        } else {
            failures_[result.coordinate] = result.error.empty()
                ? "world source returned an empty chunk result"
                : std::move(result.error);
        }
    }
}

void ChunkManager::requestMissingChunks() {
    for (const auto& candidate : requiredOrder_) {
        const auto coordinate = candidate.coordinate;
        if (loaded_.find(coordinate) != loaded_.end() ||
            requested_.find(coordinate) != requested_.end() ||
            failures_.find(coordinate) != failures_.end()) {
            continue;
        }
        if (requested_.size() >= maximumOutstandingRequests_) break;

        requested_.insert(coordinate);
        try {
            source_.requestChunk(coordinate);
        } catch (const std::exception& error) {
            requested_.erase(coordinate);
            failures_[coordinate] = error.what();
        } catch (...) {
            requested_.erase(coordinate);
            failures_[coordinate] = "unknown error while submitting chunk request";
        }
    }
}

bool ChunkManager::regionComplete() const noexcept {
    if (!hasRegion_) return false;
    for (const auto coordinate : required_) {
        if (loaded_.find(coordinate) == loaded_.end() &&
            failures_.find(coordinate) == failures_.end()) {
            return false;
        }
    }
    return true;
}

} // namespace voxel_application
