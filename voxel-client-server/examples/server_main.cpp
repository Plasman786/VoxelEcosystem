#include "voxel_network/NetworkServer.hpp"

#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <thread>

namespace {
volatile std::sig_atomic_t keepRunning = 1;
void handleSignal(int) { keepRunning = 0; }
}

int main(int argc, char** argv) {
    std::uint16_t port = 43125;
    if (argc > 2) {
        std::cerr << "Usage: voxel_server [port]\n";
        return 2;
    }
    if (argc == 2) {
        try {
            const auto parsed = std::stoul(argv[1]);
            if (parsed == 0 || parsed > 65535) throw std::out_of_range("port");
            port = static_cast<std::uint16_t>(parsed);
        } catch (...) {
            std::cerr << "Invalid TCP port\n";
            return 2;
        }
    }

    try {
        voxel_network::ServerConfig config;
        config.bindAddress = "127.0.0.1"; // Safe local-only default for this test server.
        config.port = port;
        config.workerThreads = 2;
        voxel_network::NetworkServer server(config,
            [](voxel_network::ClientId id, const voxel_network::Message& message) {
                std::cout << "Client " << id << " sent message type "
                          << static_cast<unsigned>(message.type)
                          << " (request " << message.requestId << ")\n";
            });
        server.start();
        std::cout << "Voxel test server listening on 127.0.0.1:" << server.boundPort()
                  << " (Ctrl+C to stop)\n";
        std::signal(SIGINT, handleSignal);
        std::signal(SIGTERM, handleSignal);
        while (keepRunning != 0) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        server.stop();
        std::cout << "Server stopped cleanly.\n";
    } catch (const std::exception& error) {
        std::cerr << "voxel_server: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
