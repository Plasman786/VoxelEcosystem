#pragma once

#include "voxel_application/IWorldSource.hpp"
#include "voxel_application/IWorldEditSource.hpp"
#include "voxel_network/NetworkClient.hpp"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace voxel_application {

struct RemoteWorldSourceStats {
    std::uint64_t chunksReceived{};
    std::uint64_t blockUpdatesReceived{};
    std::uint64_t serverErrors{};
    std::uint64_t timedOutRequests{};
    std::uint64_t timedOutEdits{};
    std::uint64_t invalidResponses{};
};

// Adapts the asynchronous TCP client to both world interfaces. Chunk and edit
// operations share one request-ID allocator so replies cannot collide locally.
class RemoteWorldSource final : public IWorldSource, public IWorldEditSource {
public:
    RemoteWorldSource(std::string host, std::uint16_t port,
                      std::string clientName = "voxel-application",
                      std::chrono::milliseconds requestTimeout = std::chrono::seconds(30));
    ~RemoteWorldSource() override;

    RemoteWorldSource(const RemoteWorldSource&) = delete;
    RemoteWorldSource& operator=(const RemoteWorldSource&) = delete;
    RemoteWorldSource(RemoteWorldSource&&) = delete;
    RemoteWorldSource& operator=(RemoteWorldSource&&) = delete;

    void requestChunk(voxel_world::ChunkCoord coordinate) override;
    std::vector<ChunkRequestResult> collectCompletedRequests() override;
    void requestBlockEdit(const BlockEditOperation& edit) override;
    std::vector<BlockEditResult> collectCompletedBlockEdits() override;
    void shutdown() noexcept override;

    bool connected() const noexcept;
    std::uint64_t clientId() const noexcept;
    const std::string& host() const noexcept { return host_; }
    std::uint16_t port() const noexcept { return port_; }
    RemoteWorldSourceStats stats() const noexcept;

private:
    enum class PendingKind { Chunk, BlockEdit };
    struct PendingRequest {
        PendingKind kind{PendingKind::Chunk};
        voxel_world::ChunkCoord coordinate{};
        BlockEditOperation edit{};
        std::chrono::steady_clock::time_point submittedAt{};
    };

    std::uint64_t allocateRequestIdLocked();
    void handleMessage(const voxel_network::Message& message) noexcept;
    void expireOrFailPendingLocked(bool connectionAlive,
                                   std::chrono::steady_clock::time_point now) noexcept;
    void failAllPendingLocked(const std::string& reason) noexcept;

    std::string host_;
    std::uint16_t port_{};
    std::chrono::milliseconds requestTimeout_;

    mutable std::mutex mutex_;
    std::unordered_map<std::uint64_t, PendingRequest> pendingById_;
    std::unordered_map<voxel_world::ChunkCoord, std::uint64_t,
                       voxel_world::ChunkCoordHash> pendingByCoordinate_;
    std::vector<ChunkRequestResult> completed_;
    std::vector<BlockEditResult> editCompleted_;
    std::uint64_t nextRequestId_{2}; // Request ID 1 is reserved for Hello/Welcome.
    bool stopping_{false};
    RemoteWorldSourceStats stats_{};

    // Declared last so callback state is constructed before connect and outlives
    // the I/O worker until NetworkClient::disconnect() has joined it.
    voxel_network::NetworkClient client_;
};

} // namespace voxel_application
