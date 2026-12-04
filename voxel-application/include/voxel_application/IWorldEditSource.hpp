#pragma once

#include "voxel_world/Block.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace voxel_application {

struct BlockEditOperation {
    std::int64_t x{};
    std::int64_t y{};
    std::int64_t z{};
    voxel_world::BlockId expectedBlock{voxel_world::BlockId::Air};
    voxel_world::BlockId replacementBlock{voxel_world::BlockId::Air};
};

// A completed local edit or an authoritative multiplayer broadcast. Successful
// results are emitted only after the source has persisted / received the change.
struct BlockEditResult {
    BlockEditOperation edit{};
    bool succeeded{false};
    std::string error;
    std::uint64_t sourceClientId{};
    std::uint64_t requestId{};
};

// Editing is deliberately separate from IWorldSource: chunk acquisition and
// compare-and-set block mutations have different completion and conflict rules.
class IWorldEditSource {
public:
    virtual ~IWorldEditSource() = default;
    virtual void requestBlockEdit(const BlockEditOperation& edit) = 0;
    virtual std::vector<BlockEditResult> collectCompletedBlockEdits() = 0;
};

} // namespace voxel_application
