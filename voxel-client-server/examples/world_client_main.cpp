#include "voxel_network/NetworkClient.hpp"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>

namespace {
std::int64_t parseCoordinate(const char* text) {
    const std::string value(text);
    std::size_t consumed = 0;
    const auto parsed = std::stoll(value, &consumed, 10);
    if (consumed != value.size()) throw std::invalid_argument("invalid signed chunk coordinate");
    return static_cast<std::int64_t>(parsed);
}

std::uint16_t parsePort(const char* text) {
    const std::string value(text);
    std::size_t consumed = 0;
    const auto parsed = std::stoul(value, &consumed, 10);
    if (consumed != value.size() || parsed == 0 || parsed > 65535)
        throw std::invalid_argument("port must be between 1 and 65535");
    return static_cast<std::uint16_t>(parsed);
}
}

int main(int argc, char** argv) {
    if (argc != 6) {
        std::cerr << "Usage: voxel_world_client <host> <port> <chunk-x> <chunk-y> <chunk-z>\n";
        return 2;
    }

    try {
        const std::string host = argv[1];
        const auto port = parsePort(argv[2]);
        const std::array<std::int64_t, 3> requested{{
            parseCoordinate(argv[3]), parseCoordinate(argv[4]), parseCoordinate(argv[5])}};

        constexpr std::uint64_t requestId = 100;
        std::mutex mutex;
        std::condition_variable condition;
        bool received = false;
        bool failed = false;
        std::string errorText;
        voxel_network::ChunkDataPayload receivedChunk;

        voxel_network::NetworkClient client([&](const voxel_network::Message& message) {
            if (message.type == voxel_network::MessageType::ChunkData ||
                message.type == voxel_network::MessageType::Error) {
                if (message.requestId != requestId) {
                    std::lock_guard<std::mutex> lock(mutex);
                    failed = true;
                    errorText = "server response request ID did not match the outstanding request";
                    condition.notify_one();
                    return;
                }
            }
            if (message.type == voxel_network::MessageType::ChunkData) {
                try {
                    auto decoded = voxel_network::decodeChunkData(message.payload);
                    std::lock_guard<std::mutex> lock(mutex);
                    receivedChunk = std::move(decoded);
                    received = true;
                } catch (const std::exception& error) {
                    std::lock_guard<std::mutex> lock(mutex);
                    failed = true;
                    errorText = error.what();
                }
                condition.notify_one();
            } else if (message.type == voxel_network::MessageType::Error) {
                std::lock_guard<std::mutex> lock(mutex);
                failed = true;
                errorText.assign(message.payload.begin(), message.payload.end());
                condition.notify_one();
            }
        });

        client.connect(host, port, "voxel-world-client");
        client.send(voxel_network::Message{
            voxel_network::MessageType::ChunkRequest,
            requestId,
            voxel_network::encodeChunkRequest(requested[0], requested[1], requested[2])});

        bool completed = false;
        {
            std::unique_lock<std::mutex> lock(mutex);
            completed = condition.wait_for(lock, std::chrono::seconds(20),
                                           [&] { return received || failed; });
        }
        client.disconnect();
        if (!completed) throw std::runtime_error("timed out waiting for ChunkData");
        if (failed) throw std::runtime_error("server rejected chunk request: " + errorText);
        if (receivedChunk.coordinate != requested)
            throw std::runtime_error("server returned a different chunk coordinate");

        std::array<std::size_t, 8> counts{};
        for (const auto rawId : receivedChunk.blockIds) {
            if (rawId >= counts.size()) throw std::runtime_error("server returned an unknown block ID");
            ++counts[rawId];
        }
        std::cout << "Received chunk (" << requested[0] << ',' << requested[1]
                  << ',' << requested[2] << ") from " << host << ':' << port << '\n'
                  << "Air=" << counts[0] << " Stone=" << counts[1]
                  << " Basalt=" << counts[2] << " Crystal=" << counts[3]
                  << " Soil=" << counts[4] << " Grass=" << counts[5]
                  << " Sand=" << counts[6] << " Water=" << counts[7] << '\n'
                  << "Client disconnected cleanly.\n";
    } catch (const std::exception& error) {
        std::cerr << "voxel_world_client: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
