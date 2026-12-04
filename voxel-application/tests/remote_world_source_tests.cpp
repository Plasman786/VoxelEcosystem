#include "voxel_application/RemoteWorldSource.hpp"
#include "voxel_application/ChunkManager.hpp"

#include "voxel_network/NetworkServer.hpp"
#include "voxel_network/WorldService.hpp"
#include "voxel_world/WorldConfig.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;
using voxel_application::ChunkRequestResult;
using voxel_application::RemoteWorldSource;
using voxel_network::ClientId;
using voxel_network::Message;
using voxel_network::MessageType;
using voxel_network::NetworkServer;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class TemporaryDirectory {
public:
    explicit TemporaryDirectory(const std::string& label) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
                ("voxel-remote-source-" + label + "-" + std::to_string(stamp));
        std::filesystem::create_directories(path_);
    }
    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    const std::filesystem::path& path() const noexcept { return path_; }
private:
    std::filesystem::path path_;
};

class ServerFixture {
public:
    using Handler = std::function<void(NetworkServer&, ClientId, const Message&)>;

    explicit ServerFixture(Handler handler) {
        voxel_network::ServerConfig config;
        config.bindAddress = "127.0.0.1";
        config.port = 0;
        config.workerThreads = 2;

        auto weakServer = std::make_shared<std::weak_ptr<NetworkServer>>();
        server_ = std::make_shared<NetworkServer>(
            config,
            [weakServer, handler = std::move(handler)](ClientId clientId,
                                                       const Message& message) {
                if (auto active = weakServer->lock()) {
                    handler(*active, clientId, message);
                }
            });
        *weakServer = server_;
        server_->start();
        require(server_->boundPort() != 0, "test server did not bind an ephemeral port");
    }

    ~ServerFixture() {
        if (server_) server_->stop();
    }

    std::uint16_t port() const noexcept { return server_->boundPort(); }
    void stop() noexcept { if (server_) server_->stop(); }

private:
    std::shared_ptr<NetworkServer> server_;
};

std::vector<ChunkRequestResult> collectUntil(RemoteWorldSource& source,
                                             std::size_t expected,
                                             std::chrono::milliseconds timeout = 5s) {
    std::vector<ChunkRequestResult> collected;
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline && collected.size() < expected) {
        auto batch = source.collectCompletedRequests();
        for (auto& result : batch) collected.push_back(std::move(result));
        if (collected.size() >= expected) break;
        std::this_thread::sleep_for(2ms);
    }
    return collected;
}

std::string coordinateKey(voxel_world::ChunkCoord coordinate) {
    return std::to_string(coordinate.x) + "," + std::to_string(coordinate.y) + "," +
           std::to_string(coordinate.z);
}

void testConcurrentTransfersDeduplicationAndValidation() {
    TemporaryDirectory temporary("transfers");
    voxel_world::WorldConfig config;
    config.seed = 778899;
    auto world = std::make_shared<voxel_network::WorldService>(temporary.path(), config, 16);

    const voxel_world::ChunkCoord errorCoordinate{90, 90, 90};
    const voxel_world::ChunkCoord invalidIdCoordinate{91, 91, 91};
    const voxel_world::ChunkCoord wrongCoordinate{92, 92, 92};
    std::mutex countsMutex;
    std::map<std::string, std::size_t> requestCounts;

    ServerFixture server([world, errorCoordinate, invalidIdCoordinate, wrongCoordinate,
                          &countsMutex, &requestCounts](NetworkServer& active,
                                                        ClientId clientId,
                                                        const Message& message) {
        if (message.type != MessageType::ChunkRequest) return;
        const auto raw = voxel_network::decodeChunkRequest(message.payload);
        const voxel_world::ChunkCoord requested{raw[0], raw[1], raw[2]};
        {
            std::lock_guard<std::mutex> lock(countsMutex);
            ++requestCounts[coordinateKey(requested)];
        }

        // Leave a small window in which a second duplicate submission must be
        // recognised as already in flight by RemoteWorldSource.
        std::this_thread::sleep_for(30ms);

        if (requested == errorCoordinate) {
            const std::string error = "test server rejected this chunk";
            active.sendTo(clientId, {MessageType::Error, message.requestId,
                std::vector<std::uint8_t>(error.begin(), error.end())});
            return;
        }

        if (requested == invalidIdCoordinate) {
            voxel_network::ChunkDataPayload invalid;
            invalid.coordinate = {{requested.x, requested.y, requested.z}};
            invalid.blockIds[0] = 65000U;
            active.sendTo(clientId, {MessageType::ChunkData, message.requestId,
                voxel_network::encodeChunkData(invalid)});
            return;
        }

        if (requested == wrongCoordinate) {
            voxel_network::ChunkDataPayload mismatched;
            mismatched.coordinate = {{requested.x + 1, requested.y, requested.z}};
            active.sendTo(clientId, {MessageType::ChunkData, message.requestId,
                voxel_network::encodeChunkData(mismatched)});
            return;
        }

        const auto chunk = world->getOrGenerate(requested);
        const auto payload = voxel_network::encodeChunkData(
            voxel_network::WorldService::toNetworkPayload(chunk));
        active.sendTo(clientId, {MessageType::ChunkData, message.requestId, payload});
    });

    RemoteWorldSource source("127.0.0.1", server.port(), "remote-source-test", 3s);
    require(source.connected(), "remote source did not connect");
    require(source.clientId() != 0, "server did not assign a nonzero client ID");

    const voxel_world::ChunkCoord first{-1, 2, -3};
    const voxel_world::ChunkCoord second{4, -2, 1};
    source.requestChunk(first);
    source.requestChunk(first); // Must not put a second request on the wire.
    source.requestChunk(second);

    auto completed = collectUntil(source, 2);
    require(completed.size() == 2, "remote source did not complete both concurrent chunk requests");
    for (const auto& result : completed) {
        require(result.succeeded(), "valid remote chunk request unexpectedly failed");
        const auto expected = world->getOrGenerate(result.coordinate);
        require(*result.chunk == expected,
                "decoded remote chunk differs from authoritative WorldService data");
    }
    {
        std::lock_guard<std::mutex> lock(countsMutex);
        require(requestCounts[coordinateKey(first)] == 1,
                "duplicate coordinate was sent to the server more than once");
        require(requestCounts[coordinateKey(second)] == 1,
                "second coordinate was not requested exactly once");
    }

    source.requestChunk(errorCoordinate);
    auto errorResult = collectUntil(source, 1);
    require(errorResult.size() == 1 && !errorResult.front().succeeded(),
            "server Error response was not converted into a failed chunk result");
    require(errorResult.front().error.find("test server rejected") != std::string::npos,
            "server Error text was not preserved");

    source.requestChunk(invalidIdCoordinate);
    auto invalidResult = collectUntil(source, 1);
    require(invalidResult.size() == 1 && !invalidResult.front().succeeded(),
            "chunk containing an unknown block ID was not rejected");
    require(invalidResult.front().error.find("unknown block ID") != std::string::npos,
            "invalid block ID failure did not explain the problem");

    source.requestChunk(wrongCoordinate);
    auto coordinateResult = collectUntil(source, 1);
    require(coordinateResult.size() == 1 && !coordinateResult.front().succeeded(),
            "chunk with a mismatched coordinate was not rejected");
    require(coordinateResult.front().error.find("different coordinate") != std::string::npos,
            "coordinate mismatch failure did not explain the problem");

    const auto statistics = source.stats();
    require(statistics.chunksReceived == 2, "remote source receive statistic is incorrect");
    require(statistics.serverErrors == 1, "remote source server-error statistic is incorrect");
    require(statistics.invalidResponses == 2,
            "remote source invalid-response statistic is incorrect");
    source.shutdown();
}


void testRemoteSourceFeedsChunkManager() {
    TemporaryDirectory temporary("chunk-manager");
    voxel_world::WorldConfig config;
    config.seed = 445566;
    auto world = std::make_shared<voxel_network::WorldService>(temporary.path(), config, 64);

    ServerFixture server([world](NetworkServer& active, ClientId clientId,
                                 const Message& message) {
        if (message.type != MessageType::ChunkRequest) return;
        const auto raw = voxel_network::decodeChunkRequest(message.payload);
        const voxel_world::ChunkCoord coordinate{raw[0], raw[1], raw[2]};
        const auto chunk = world->getOrGenerate(coordinate);
        active.sendTo(clientId, {MessageType::ChunkData, message.requestId,
            voxel_network::encodeChunkData(
                voxel_network::WorldService::toNetworkPayload(chunk))});
    });

    RemoteWorldSource source("127.0.0.1", server.port(), "remote-manager-test", 10s);
    voxel_application::ChunkManager manager(source, 32, 1);
    const voxel_world::ChunkCoord centre{-1, 0, 2};
    const auto deadline = std::chrono::steady_clock::now() + 20s;
    while (std::chrono::steady_clock::now() < deadline && manager.loadedCount() < 27) {
        manager.update(centre);
        std::this_thread::sleep_for(3ms);
    }
    manager.update(centre);
    require(manager.requiredCount() == 27, "remote ChunkManager should require the 3x3x3 region");
    require(manager.loadedCount() == 27, "remote chunks did not all reach ChunkManager");
    require(manager.failedCount() == 0, "valid remote region unexpectedly contains failed chunks");
    require(manager.regionComplete(), "remote ChunkManager region should be complete");
    source.shutdown();
}

void testTwoClientBlockEditsAndRequestIdIsolation() {
    TemporaryDirectory temporary("two-client-edits");
    voxel_world::WorldConfig config;
    config.seed = 998877;
    auto world = std::make_shared<voxel_network::WorldService>(temporary.path(), config, 32);

    ServerFixture server([world](NetworkServer& active, ClientId clientId,
                                 const Message& message) {
        if (message.type != MessageType::BlockEditRequest) return;
        const auto edit = voxel_network::decodeBlockEdit(message.payload);
        std::string error;
        const bool applied = world->applyBlockEdit(
            edit.x, edit.y, edit.z,
            static_cast<voxel_world::BlockId>(edit.expectedBlockId),
            static_cast<voxel_world::BlockId>(edit.replacementBlockId), error);
        if (!applied) {
            active.sendTo(clientId, {MessageType::Error, message.requestId,
                std::vector<std::uint8_t>(error.begin(), error.end())});
            return;
        }
        const voxel_network::BlockUpdate update{
            clientId, edit.x, edit.y, edit.z, edit.replacementBlockId};
        active.broadcast({MessageType::BlockUpdate, message.requestId,
                          voxel_network::encodeBlockUpdate(update)});
    });

    RemoteWorldSource first("127.0.0.1", server.port(), "block-edit-client-a", 3s);
    RemoteWorldSource second("127.0.0.1", server.port(), "block-edit-client-b", 3s);
    require(first.clientId() != second.clientId(),
            "test clients must receive distinct server-assigned identities");

    const std::array<std::int64_t, 3> firstPosition{{-1, 0, 0}};
    const std::array<std::int64_t, 3> secondPosition{{32, 32, 32}};
    const auto initialFirstChunk = world->getOrGenerate({-1, 0, 0});
    const auto initialSecondChunk = world->getOrGenerate({2, 2, 2});
    const auto firstExpected = initialFirstChunk.get(15, 0, 0);
    const auto secondExpected = initialSecondChunk.get(0, 0, 0);
    const auto firstReplacement = firstExpected == voxel_world::BlockId::Stone
        ? voxel_world::BlockId::Air : voxel_world::BlockId::Stone;
    const auto secondReplacement = secondExpected == voxel_world::BlockId::Crystal
        ? voxel_world::BlockId::Air : voxel_world::BlockId::Crystal;

    // Both connections begin at request ID 2. Their broadcasts must be
    // distinguished by sourceClientId, not by the per-connection request ID.
    first.requestBlockEdit({firstPosition[0], firstPosition[1], firstPosition[2],
                            firstExpected, firstReplacement});
    second.requestBlockEdit({secondPosition[0], secondPosition[1], secondPosition[2],
                             secondExpected, secondReplacement});

    std::vector<voxel_application::BlockEditResult> firstResults;
    std::vector<voxel_application::BlockEditResult> secondResults;
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < deadline &&
           (firstResults.size() < 2 || secondResults.size() < 2)) {
        auto firstBatch = first.collectCompletedBlockEdits();
        auto secondBatch = second.collectCompletedBlockEdits();
        firstResults.insert(firstResults.end(), firstBatch.begin(), firstBatch.end());
        secondResults.insert(secondResults.end(), secondBatch.begin(), secondBatch.end());
        if (firstResults.size() < 2 || secondResults.size() < 2) {
            std::this_thread::sleep_for(2ms);
        }
    }
    require(firstResults.size() == 2 && secondResults.size() == 2,
            "both clients must receive both authoritative block updates");

    const auto containsUpdate = [](const auto& results, ClientId source,
                                   const std::array<std::int64_t, 3>& position,
                                   voxel_world::BlockId replacement) {
        for (const auto& result : results) {
            if (result.succeeded && result.sourceClientId == source &&
                result.edit.x == position[0] && result.edit.y == position[1] &&
                result.edit.z == position[2] && result.edit.replacementBlock == replacement) {
                return true;
            }
        }
        return false;
    };
    require(containsUpdate(firstResults, first.clientId(), firstPosition, firstReplacement),
            "first client did not receive its own authoritative acknowledgement");
    require(containsUpdate(firstResults, second.clientId(), secondPosition, secondReplacement),
            "first client did not receive the other client's edit");
    require(containsUpdate(secondResults, first.clientId(), firstPosition, firstReplacement),
            "second client did not receive the first client's edit");
    require(containsUpdate(secondResults, second.clientId(), secondPosition, secondReplacement),
            "second client did not receive its own authoritative acknowledgement");

    first.requestBlockEdit({firstPosition[0], firstPosition[1], firstPosition[2],
                            firstExpected, voxel_world::BlockId::Basalt});
    std::vector<voxel_application::BlockEditResult> conflictResults;
    const auto conflictDeadline = std::chrono::steady_clock::now() + 3s;
    while (std::chrono::steady_clock::now() < conflictDeadline && conflictResults.empty()) {
        conflictResults = first.collectCompletedBlockEdits();
        if (conflictResults.empty()) std::this_thread::sleep_for(2ms);
    }
    require(conflictResults.size() == 1 && !conflictResults.front().succeeded &&
            conflictResults.front().error.find("conflict") != std::string::npos,
            "server must reject stale edits instead of overwriting a newer block value");

    const auto savedFirstChunk = world->getOrGenerate({-1, 0, 0});
    require(savedFirstChunk.get(15, 0, 0) == firstReplacement,
            "authoritative world cache did not retain the first client's edit");
    voxel_network::WorldService reopened(temporary.path(), config, 32);
    const auto persistedFirstChunk = reopened.getOrGenerate({-1, 0, 0});
    require(persistedFirstChunk.get(15, 0, 0) == firstReplacement,
            "multiplayer block edit was not persisted across a server-world reopen");
    first.shutdown();
    second.shutdown();
}

void testRequestTimeout() {
    ServerFixture server([](NetworkServer&, ClientId, const Message&) {
        // Deliberately do not answer; RemoteWorldSource must expire the request.
    });

    RemoteWorldSource source("127.0.0.1", server.port(), "remote-timeout-test", 120ms);
    source.requestChunk({7, 8, 9});
    source.requestBlockEdit({112, 128, 144, voxel_world::BlockId::Air,
                             voxel_world::BlockId::Stone});
    auto completed = collectUntil(source, 1, 3s);
    require(completed.size() == 1 && !completed.front().succeeded(),
            "unanswered remote chunk request did not time out");
    require(completed.front().error.find("timed out") != std::string::npos,
            "timeout result did not contain a timeout explanation");
    require(source.stats().timedOutRequests == 1,
            "remote source chunk-timeout statistic was not incremented");
    auto editTimeouts = source.collectCompletedBlockEdits();
    require(editTimeouts.size() == 1 && !editTimeouts.front().succeeded &&
            editTimeouts.front().error.find("timed out") != std::string::npos,
            "unanswered remote block edit did not time out");
    require(source.stats().timedOutEdits == 1,
            "remote source block-edit timeout statistic was not incremented");
    source.shutdown();
}

void testDisconnectFailsOutstandingRequests() {
    ServerFixture server([](NetworkServer&, ClientId, const Message&) {
        // Keep the request pending until the test stops the server.
    });

    RemoteWorldSource source("127.0.0.1", server.port(), "remote-disconnect-test", 5s);
    source.requestChunk({-20, 3, 11});
    source.requestBlockEdit({-320, 48, 176, voxel_world::BlockId::Air,
                             voxel_world::BlockId::Stone});
    server.stop();

    auto completed = collectUntil(source, 1, 5s);
    require(completed.size() == 1 && !completed.front().succeeded(),
            "server disconnect did not fail the outstanding chunk request");
    require(completed.front().error.find("connection closed") != std::string::npos,
            "disconnect result did not explain the closed connection");
    auto editFailures = source.collectCompletedBlockEdits();
    require(editFailures.size() == 1 && !editFailures.front().succeeded &&
            editFailures.front().error.find("connection closed") != std::string::npos,
            "disconnect did not fail the outstanding remote block edit");
    source.shutdown();
}

} // namespace

int main() {
    try {
        testConcurrentTransfersDeduplicationAndValidation();
        testRemoteSourceFeedsChunkManager();
        testTwoClientBlockEditsAndRequestIdIsolation();
        testRequestTimeout();
        testDisconnectFailsOutstandingRequests();
    } catch (const std::exception& error) {
        std::cerr << "Remote world source test failure: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Remote world source tests passed.\n";
    return 0;
}
