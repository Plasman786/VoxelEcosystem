#include "voxel_network/NetworkClient.hpp"
#include "voxel_network/NetworkServer.hpp"
#include "voxel_network/WorldService.hpp"

#include <array>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = std::filesystem::temp_directory_path() /
                      ("voxel-world-transfer-test-" + std::to_string(stamp));
    try {
        voxel_world::WorldConfig worldConfig;
        worldConfig.seed = 778899;
        auto world = std::make_shared<voxel_network::WorldService>(root, worldConfig, 8);

        voxel_network::ServerConfig serverConfig;
        serverConfig.bindAddress = "127.0.0.1";
        serverConfig.port = 0; // ask the OS for an available ephemeral port
        serverConfig.workerThreads = 2;

        std::weak_ptr<voxel_network::NetworkServer> weakServer;
        auto server = std::make_shared<voxel_network::NetworkServer>(
            serverConfig,
            [world, &weakServer](voxel_network::ClientId clientId,
                                const voxel_network::Message& message) {
                if (message.type != voxel_network::MessageType::ChunkRequest) return;
                const auto coordinates = voxel_network::decodeChunkRequest(message.payload);
                const voxel_world::ChunkCoord coordinate{
                    coordinates[0], coordinates[1], coordinates[2]};
                const auto chunk = world->getOrGenerate(coordinate);
                const auto payload = voxel_network::encodeChunkData(
                    voxel_network::WorldService::toNetworkPayload(chunk));
                if (auto active = weakServer.lock()) {
                    active->sendTo(clientId, {voxel_network::MessageType::ChunkData,
                                              message.requestId, payload});
                }
            });
        weakServer = server;
        server->start();
        require(server->boundPort() != 0, "OS did not assign an ephemeral TCP port");

        std::mutex mutex;
        std::condition_variable condition;
        std::map<std::uint64_t, voxel_network::ChunkDataPayload> responses;
        std::string callbackError;
        voxel_network::NetworkClient client([&](const voxel_network::Message& message) {
            if (message.type == voxel_network::MessageType::ChunkData) {
                try {
                    auto data = voxel_network::decodeChunkData(message.payload);
                    {
                        std::lock_guard<std::mutex> lock(mutex);
                        responses.emplace(message.requestId, std::move(data));
                    }
                    condition.notify_one();
                } catch (const std::exception& error) {
                    std::lock_guard<std::mutex> lock(mutex);
                    callbackError = error.what();
                    condition.notify_one();
                }
            } else if (message.type == voxel_network::MessageType::Error) {
                std::lock_guard<std::mutex> lock(mutex);
                callbackError.assign(message.payload.begin(), message.payload.end());
                condition.notify_one();
            }
        });
        client.connect("127.0.0.1", server->boundPort(), "world-transfer-test");
        const std::array<voxel_world::ChunkCoord, 2> coordinates{{{-1, 2, -3}, {4, -2, 1}}};
        for (std::size_t i = 0; i < coordinates.size(); ++i) {
            const auto& coordinate = coordinates[i];
            client.send({voxel_network::MessageType::ChunkRequest,
                         500U + static_cast<std::uint64_t>(i),
                         voxel_network::encodeChunkRequest(coordinate.x, coordinate.y, coordinate.z)});
        }

        bool gotBoth = false;
        {
            std::unique_lock<std::mutex> lock(mutex);
            gotBoth = condition.wait_for(lock, std::chrono::seconds(20), [&] {
                return responses.size() == 2 || !callbackError.empty();
            }) && responses.size() == 2;
        }
        client.disconnect();
        require(callbackError.empty(), "client failed to decode server ChunkData");
        require(gotBoth, "client did not receive both requested chunks");

        for (std::size_t i = 0; i < coordinates.size(); ++i) {
            const auto requestId = 500U + static_cast<std::uint64_t>(i);
            const auto found = responses.find(requestId);
            require(found != responses.end(), "missing ChunkData response request ID");
            const auto& c = coordinates[i];
            require(found->second.coordinate[0] == c.x && found->second.coordinate[1] == c.y &&
                    found->second.coordinate[2] == c.z,
                    "server returned data for the wrong chunk coordinate");
            const auto stored = world->getOrGenerate(c);
            const auto expected = voxel_network::WorldService::toNetworkPayload(stored);
            require(found->second.blockIds == expected.blockIds,
                    "networked chunk block data differs from authoritative world service data");
        }
        server->stop();
    } catch (const std::exception& error) {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        std::cerr << "World transfer test failure: " << error.what() << '\n';
        return 1;
    }
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    std::cout << "World chunk transfer tests passed.\n";
    return 0;
}
