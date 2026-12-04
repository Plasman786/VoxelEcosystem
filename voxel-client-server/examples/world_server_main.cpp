#include "voxel_network/NetworkServer.hpp"
#include "voxel_network/WorldService.hpp"

#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
volatile std::sig_atomic_t keepRunning = 1;
void handleSignal(int) { keepRunning = 0; }

std::uint16_t parsePort(const char* text) {
    const std::string value(text);
    std::size_t consumed = 0;
    const auto parsed = std::stoul(value, &consumed, 10);
    if (consumed != value.size() || parsed == 0 || parsed > 65535) {
        throw std::invalid_argument("port must be between 1 and 65535");
    }
    return static_cast<std::uint16_t>(parsed);
}

std::uint64_t parseSeed(const char* text) {
    const std::string value(text);
    if (value.empty() || value.front() == '-') {
        throw std::invalid_argument("seed must be an unsigned 64-bit integer");
    }
    std::size_t consumed = 0;
    const auto parsed = std::stoull(value, &consumed, 10);
    if (consumed != value.size()) throw std::invalid_argument("invalid world seed");
    return static_cast<std::uint64_t>(parsed);
}
}

int main(int argc, char** argv) {
    if (argc > 4) {
        std::cerr << "Usage: voxel_world_server [port] [world-directory] [seed]\n";
        return 2;
    }

    try {
        const std::uint16_t port = argc >= 2 ? parsePort(argv[1]) : 43126;
        const std::string worldDirectory = argc >= 3 ? argv[2] : "./worlds/voxel-demo-v3";
        voxel_world::WorldConfig worldConfig;
        if (argc >= 4) worldConfig.seed = parseSeed(argv[3]);

        auto world = std::make_shared<voxel_network::WorldService>(
            worldDirectory, worldConfig, 128);
        voxel_network::ServerConfig serverConfig;
        serverConfig.bindAddress = "127.0.0.1"; // local-only until deployment hardening
        serverConfig.port = port;
        serverConfig.workerThreads = 2;

        std::weak_ptr<voxel_network::NetworkServer> weakServer;
        // Keep chunk snapshots and authoritative edits in one serial section.
        // This preserves the order between a fetched chunk snapshot and later
        // broadcasts, even when different client callbacks run on worker threads.
        auto worldEventMutex = std::make_shared<std::mutex>();
        auto server = std::make_shared<voxel_network::NetworkServer>(
            serverConfig,
            [world, &weakServer, worldEventMutex](voxel_network::ClientId clientId,
                                const voxel_network::Message& message) {
                try {
                    if (message.type == voxel_network::MessageType::ChunkRequest) {
                        std::lock_guard<std::mutex> worldEventLock(*worldEventMutex);
                        const auto coordinates = voxel_network::decodeChunkRequest(message.payload);
                        const voxel_world::ChunkCoord coordinate{
                            coordinates[0], coordinates[1], coordinates[2]};
                        const auto chunk = world->getOrGenerate(coordinate);
                        const auto payload = voxel_network::encodeChunkData(
                            voxel_network::WorldService::toNetworkPayload(chunk));
                        if (auto activeServer = weakServer.lock()) {
                            activeServer->sendTo(clientId, voxel_network::Message{
                                voxel_network::MessageType::ChunkData, message.requestId, payload});
                        }
                        std::cout << "Served chunk (" << coordinate.x << ',' << coordinate.y
                                  << ',' << coordinate.z << ") to client " << clientId
                                  << " — " << chunk.nonAirBlockCount() << " non-air voxels\n";
                        return;
                    }

                    if (message.type == voxel_network::MessageType::BlockEditRequest) {
                        std::lock_guard<std::mutex> worldEventLock(*worldEventMutex);
                        const auto edit = voxel_network::decodeBlockEdit(message.payload);
                        const auto expected = static_cast<voxel_world::BlockId>(edit.expectedBlockId);
                        const auto replacement =
                            static_cast<voxel_world::BlockId>(edit.replacementBlockId);
                        std::string error;
                        if (!world->applyBlockEdit(edit.x, edit.y, edit.z,
                                                   expected, replacement, error)) {
                            if (auto activeServer = weakServer.lock()) {
                                activeServer->sendTo(clientId, voxel_network::Message{
                                    voxel_network::MessageType::Error, message.requestId,
                                    std::vector<std::uint8_t>(error.begin(), error.end())});
                            }
                            return;
                        }

                        // WorldService has already persisted the updated chunk.
                        // Only now is the authoritative change broadcast to all clients.
                        const voxel_network::BlockUpdate update{
                            clientId, edit.x, edit.y, edit.z, edit.replacementBlockId};
                        if (auto activeServer = weakServer.lock()) {
                            activeServer->broadcast(voxel_network::Message{
                                voxel_network::MessageType::BlockUpdate, message.requestId,
                                voxel_network::encodeBlockUpdate(update)});
                        }
                        std::cout << "Client " << clientId << " edited block at ("
                                  << edit.x << ',' << edit.y << ',' << edit.z << ") to ID "
                                  << edit.replacementBlockId << '\n';
                    }
                } catch (const std::exception& error) {
                    if (auto activeServer = weakServer.lock()) {
                        const std::string text = error.what();
                        activeServer->sendTo(clientId, voxel_network::Message{
                            voxel_network::MessageType::Error, message.requestId,
                            std::vector<std::uint8_t>(text.begin(), text.end())});
                    }
                }
            });
        weakServer = server;
        server->start();

        std::cout << "Voxel world server listening on 127.0.0.1:" << server->boundPort()
                  << "\nWorld directory: " << worldDirectory
                  << "\nWorld seed: " << worldConfig.seed
                  << "\nCtrl+C to stop.\n";

        std::signal(SIGINT, handleSignal);
        std::signal(SIGTERM, handleSignal);
        while (keepRunning != 0) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        server->stop();
        const auto stats = world->stats();
        std::cout << "Server stopped. Generated=" << stats.generatedChunks
                  << ", loaded=" << stats.loadedFromDisk
                  << ", cache hits=" << stats.cacheHits << '\n';
    } catch (const std::exception& error) {
        std::cerr << "voxel_world_server: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
