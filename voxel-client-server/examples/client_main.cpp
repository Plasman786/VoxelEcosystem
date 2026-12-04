#include "voxel_network/NetworkClient.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <string>

int main(int argc, char** argv) {
    if (argc > 4) {
        std::cerr << "Usage: voxel_client [host] [port] [message]\n";
        return 2;
    }
    const std::string host = argc >= 2 ? argv[1] : "127.0.0.1";
    std::uint16_t port = 43125;
    if (argc >= 3) {
        try {
            const auto parsed = std::stoul(argv[2]);
            if (parsed == 0 || parsed > 65535) throw std::out_of_range("port");
            port = static_cast<std::uint16_t>(parsed);
        } catch (...) {
            std::cerr << "Invalid TCP port\n";
            return 2;
        }
    }
    const std::string text = argc == 4 ? argv[3] : "hello from voxel client";

    try {
        std::mutex responseMutex;
        std::condition_variable responseCondition;
        bool receivedEcho = false;
        std::string echoedText;

        voxel_network::NetworkClient client([&](const voxel_network::Message& message) {
            if (message.type == voxel_network::MessageType::Heartbeat && message.requestId == 2) {
                {
                    std::lock_guard<std::mutex> lock(responseMutex);
                    echoedText.assign(message.payload.begin(), message.payload.end());
                    receivedEcho = true;
                }
                responseCondition.notify_one();
            } else {
                std::cout << "Received message type " << static_cast<unsigned>(message.type)
                          << " [request " << message.requestId << "]\n";
            }
        });
        client.connect(host, port, "voxel-cli");
        std::cout << "Connected to " << host << ':' << port << " as client "
                  << client.clientId() << '\n';
        voxel_network::Message heartbeat;
        heartbeat.type = voxel_network::MessageType::Heartbeat;
        heartbeat.requestId = 2;
        heartbeat.payload.assign(text.begin(), text.end());
        client.send(heartbeat);

        bool gotEcho = false;
        {
            std::unique_lock<std::mutex> lock(responseMutex);
            gotEcho = responseCondition.wait_for(lock, std::chrono::seconds(3),
                                                  [&] { return receivedEcho; });
        }
        client.disconnect();
        if (!gotEcho) {
            std::cerr << "Timed out waiting for heartbeat echo\n";
            return 1;
        }
        std::cout << "Heartbeat echo [request 2]: " << echoedText << '\n';
        std::cout << "Client disconnected cleanly.\n";
    } catch (const std::exception& error) {
        std::cerr << "voxel_client: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
