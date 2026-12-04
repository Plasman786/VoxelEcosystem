#include "voxel_application/RemoteWorldSource.hpp"

#include "voxel_world/ChunkCoord.hpp"

#include <chrono>
#include <exception>
#include <limits>
#include <stdexcept>
#include <utility>

namespace voxel_application {
namespace {

void validateChunkCoordinate(voxel_world::ChunkCoord coordinate) {
    // Reject chunk origins which cannot be represented by the int64 voxel space.
    (void)voxel_world::worldCoordinate(coordinate.x, 0);
    (void)voxel_world::worldCoordinate(coordinate.y, 0);
    (void)voxel_world::worldCoordinate(coordinate.z, 0);
}

void validateEdit(const BlockEditOperation& edit) {
    if (!voxel_world::isKnownBlockId(edit.expectedBlock) ||
        !voxel_world::isKnownBlockId(edit.replacementBlock)) {
        throw std::invalid_argument("block edit contains an unknown block ID");
    }
    (void)voxel_world::splitWorldCoordinate(edit.x);
    (void)voxel_world::splitWorldCoordinate(edit.y);
    (void)voxel_world::splitWorldCoordinate(edit.z);
}

std::string errorPayloadText(const std::vector<std::uint8_t>& payload) {
    if (payload.empty()) return "server rejected the request without an error message";
    return std::string(payload.begin(), payload.end());
}

} // namespace

RemoteWorldSource::RemoteWorldSource(std::string host, std::uint16_t port,
                                     std::string clientName,
                                     std::chrono::milliseconds requestTimeout)
    : host_(std::move(host)),
      port_(port),
      requestTimeout_(requestTimeout),
      client_([this](const voxel_network::Message& message) { handleMessage(message); }) {
    if (host_.empty()) throw std::invalid_argument("remote server host cannot be empty");
    if (port_ == 0) throw std::invalid_argument("remote server port must be between 1 and 65535");
    if (requestTimeout_ <= std::chrono::milliseconds::zero()) {
        throw std::invalid_argument("remote request timeout must be positive");
    }
    // NetworkClient validates the v2 header in its Hello/Welcome handshake.
    client_.connect(host_, port_, clientName);
}

RemoteWorldSource::~RemoteWorldSource() { shutdown(); }

std::uint64_t RemoteWorldSource::allocateRequestIdLocked() {
    for (std::size_t attempt = 0; attempt <= pendingById_.size() + 1U; ++attempt) {
        const std::uint64_t candidate = nextRequestId_;
        nextRequestId_ = nextRequestId_ == std::numeric_limits<std::uint64_t>::max()
            ? 2U : nextRequestId_ + 1U;
        if (candidate > 1U && pendingById_.find(candidate) == pendingById_.end()) {
            return candidate;
        }
    }
    throw std::runtime_error("no free network request IDs are available");
}

void RemoteWorldSource::requestChunk(voxel_world::ChunkCoord coordinate) {
    validateChunkCoordinate(coordinate);

    std::uint64_t requestId{};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) throw std::runtime_error("cannot request a chunk after remote source shutdown");
        if (!client_.connected()) throw std::runtime_error("cannot request a chunk: remote server is disconnected");
        if (pendingByCoordinate_.find(coordinate) != pendingByCoordinate_.end()) return;
        constexpr std::size_t kMaximumPendingRequests = 256;
        if (pendingById_.size() >= kMaximumPendingRequests) {
            throw std::runtime_error("remote request limit reached");
        }

        requestId = allocateRequestIdLocked();
        const auto submittedAt = std::chrono::steady_clock::now();
        pendingById_.emplace(requestId,
            PendingRequest{PendingKind::Chunk, coordinate, {}, submittedAt});
        try {
            pendingByCoordinate_.emplace(coordinate, requestId);
        } catch (...) {
            pendingById_.erase(requestId);
            throw;
        }
    }

    try {
        client_.send({voxel_network::MessageType::ChunkRequest, requestId,
                      voxel_network::encodeChunkRequest(coordinate.x, coordinate.y, coordinate.z)});
    } catch (...) {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = pendingById_.find(requestId);
        if (found != pendingById_.end()) {
            pendingByCoordinate_.erase(found->second.coordinate);
            pendingById_.erase(found);
        }
        throw;
    }
}

void RemoteWorldSource::requestBlockEdit(const BlockEditOperation& edit) {
    validateEdit(edit);

    std::uint64_t requestId{};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) throw std::runtime_error("cannot edit a block after remote source shutdown");
        if (!client_.connected()) throw std::runtime_error("cannot edit a block: remote server is disconnected");
        constexpr std::size_t kMaximumPendingRequests = 256;
        if (pendingById_.size() >= kMaximumPendingRequests) {
            throw std::runtime_error("remote request limit reached");
        }
        requestId = allocateRequestIdLocked();
        pendingById_.emplace(requestId, PendingRequest{
            PendingKind::BlockEdit, {}, edit, std::chrono::steady_clock::now()});
    }

    try {
        const auto payload = voxel_network::encodeBlockEdit(
            edit.x, edit.y, edit.z,
            static_cast<std::uint16_t>(edit.expectedBlock),
            static_cast<std::uint16_t>(edit.replacementBlock));
        client_.send({voxel_network::MessageType::BlockEditRequest, requestId, payload});
    } catch (...) {
        std::lock_guard<std::mutex> lock(mutex_);
        pendingById_.erase(requestId);
        throw;
    }
}

void RemoteWorldSource::handleMessage(const voxel_network::Message& message) noexcept {
    try {
        if (message.type == voxel_network::MessageType::ChunkData) {
            PendingRequest pending;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (stopping_) return;
                const auto found = pendingById_.find(message.requestId);
                if (found == pendingById_.end() || found->second.kind != PendingKind::Chunk) return;
                pending = found->second;
            }

            ChunkRequestResult result;
            result.coordinate = pending.coordinate;
            try {
                const auto payload = voxel_network::decodeChunkData(message.payload);
                const voxel_world::ChunkCoord returned{
                    payload.coordinate[0], payload.coordinate[1], payload.coordinate[2]};
                if (returned != pending.coordinate) {
                    throw voxel_network::ProtocolError(
                        "server returned chunk data for a different coordinate than requested");
                }
                voxel_world::Chunk chunk(returned);
                auto& destination = chunk.blocksForStorage();
                for (std::size_t index = 0; index < payload.blockIds.size(); ++index) {
                    const auto block = static_cast<voxel_world::BlockId>(payload.blockIds[index]);
                    if (!voxel_world::isKnownBlockId(block)) {
                        throw voxel_network::ProtocolError(
                            "server returned a chunk containing an unknown block ID");
                    }
                    destination[index] = block;
                }
                result.chunk = std::move(chunk);
                std::lock_guard<std::mutex> lock(mutex_);
                ++stats_.chunksReceived;
            } catch (const std::exception& error) {
                result.error = error.what();
                std::lock_guard<std::mutex> lock(mutex_);
                ++stats_.invalidResponses;
            }

            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = pendingById_.find(message.requestId);
            if (found != pendingById_.end() && found->second.kind == PendingKind::Chunk) {
                pendingByCoordinate_.erase(found->second.coordinate);
                pendingById_.erase(found);
                completed_.push_back(std::move(result));
            }
            return;
        }

        if (message.type == voxel_network::MessageType::Error) {
            const std::string error = errorPayloadText(message.payload);
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return;
            const auto found = pendingById_.find(message.requestId);
            if (found == pendingById_.end()) return;
            ++stats_.serverErrors;
            if (found->second.kind == PendingKind::Chunk) {
                const auto coordinate = found->second.coordinate;
                pendingByCoordinate_.erase(coordinate);
                completed_.push_back({coordinate, std::nullopt, error});
            } else {
                editCompleted_.push_back({found->second.edit, false, error, 0, message.requestId});
            }
            pendingById_.erase(found);
            return;
        }

        if (message.type == voxel_network::MessageType::BlockUpdate) {
            const auto update = voxel_network::decodeBlockUpdate(message.payload);
            const auto replacement = static_cast<voxel_world::BlockId>(update.blockId);
            if (!voxel_world::isKnownBlockId(replacement)) {
                throw voxel_network::ProtocolError("server broadcast an unknown replacement block ID");
            }

            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return;
            BlockEditOperation edit;
            edit.x = update.x;
            edit.y = update.y;
            edit.z = update.z;
            edit.replacementBlock = replacement;
            const auto found = pendingById_.find(message.requestId);
            if (found != pendingById_.end() &&
                found->second.kind == PendingKind::BlockEdit &&
                update.sourceClientId == client_.clientId()) {
                edit = found->second.edit;
                if (edit.x != update.x || edit.y != update.y || edit.z != update.z ||
                    edit.replacementBlock != replacement) {
                    editCompleted_.push_back({edit, false,
                        "server acknowledgement did not match the requested block edit",
                        update.sourceClientId, message.requestId});
                    pendingById_.erase(found);
                    ++stats_.invalidResponses;
                    return;
                }
                pendingById_.erase(found);
            }
            editCompleted_.push_back({edit, true, {}, update.sourceClientId, message.requestId});
            ++stats_.blockUpdatesReceived;
            return;
        }

        // Heartbeat, player-state, disconnect and future message types are not
        // part of the current world-source adapter.
    } catch (const std::exception&) {
        std::lock_guard<std::mutex> lock(mutex_);
        ++stats_.invalidResponses;
        const auto found = pendingById_.find(message.requestId);
        if (found != pendingById_.end() && found->second.kind == PendingKind::BlockEdit) {
            editCompleted_.push_back({found->second.edit, false,
                "invalid block-update response from server", 0, message.requestId});
            pendingById_.erase(found);
        }
    } catch (...) {
        std::lock_guard<std::mutex> lock(mutex_);
        ++stats_.invalidResponses;
    }
}

void RemoteWorldSource::expireOrFailPendingLocked(
    bool connectionAlive, std::chrono::steady_clock::time_point now) noexcept {
    try {
        if (!connectionAlive) {
            failAllPendingLocked("remote server connection closed before the response arrived");
            return;
        }
        for (auto it = pendingById_.begin(); it != pendingById_.end();) {
            if (now - it->second.submittedAt < requestTimeout_) {
                ++it;
                continue;
            }
            if (it->second.kind == PendingKind::Chunk) {
                pendingByCoordinate_.erase(it->second.coordinate);
                completed_.push_back({it->second.coordinate, std::nullopt,
                                       "remote chunk request timed out"});
                ++stats_.timedOutRequests;
            } else {
                editCompleted_.push_back({it->second.edit, false,
                    "remote block edit timed out", 0, it->first});
                ++stats_.timedOutEdits;
            }
            it = pendingById_.erase(it);
        }
    } catch (...) {
        // Completion delivery is best-effort at this noexcept polling boundary.
    }
}

void RemoteWorldSource::failAllPendingLocked(const std::string& reason) noexcept {
    try {
        for (const auto& entry : pendingById_) {
            if (entry.second.kind == PendingKind::Chunk) {
                completed_.push_back({entry.second.coordinate, std::nullopt, reason});
            } else {
                editCompleted_.push_back({entry.second.edit, false, reason, 0, entry.first});
            }
        }
    } catch (...) {
        // Best effort during shutdown; state is still cleared below.
    }
    pendingById_.clear();
    pendingByCoordinate_.clear();
}

std::vector<ChunkRequestResult> RemoteWorldSource::collectCompletedRequests() {
    const bool alive = client_.connected();
    std::vector<ChunkRequestResult> results;
    std::lock_guard<std::mutex> lock(mutex_);
    expireOrFailPendingLocked(alive, std::chrono::steady_clock::now());
    results.swap(completed_);
    return results;
}

std::vector<BlockEditResult> RemoteWorldSource::collectCompletedBlockEdits() {
    const bool alive = client_.connected();
    std::vector<BlockEditResult> results;
    std::lock_guard<std::mutex> lock(mutex_);
    expireOrFailPendingLocked(alive, std::chrono::steady_clock::now());
    results.swap(editCompleted_);
    return results;
}

void RemoteWorldSource::shutdown() noexcept {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_) return;
        stopping_ = true;
    }
    // No callback can access this source after disconnect returns.
    client_.disconnect();
    std::lock_guard<std::mutex> lock(mutex_);
    failAllPendingLocked("remote world source shut down before the response arrived");
}

bool RemoteWorldSource::connected() const noexcept { return client_.connected(); }
std::uint64_t RemoteWorldSource::clientId() const noexcept { return client_.clientId(); }

RemoteWorldSourceStats RemoteWorldSource::stats() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return stats_;
}

} // namespace voxel_application
