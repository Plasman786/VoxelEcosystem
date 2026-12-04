#pragma once

#include "voxel_network/Protocol.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace voxel_network {

class NetworkClient {
public:
    using MessageHandler = std::function<void(const Message&)>;

    explicit NetworkClient(MessageHandler handler = {});
    ~NetworkClient();

    NetworkClient(const NetworkClient&) = delete;
    NetworkClient& operator=(const NetworkClient&) = delete;
    NetworkClient(NetworkClient&&) = delete;
    NetworkClient& operator=(NetworkClient&&) = delete;

    // Performs TCP connection and Hello/Welcome handshake synchronously.
    // Throws std::exception on resolution, connection, protocol or handshake failure.
    // A failed attempt cleans up its socket/work guard and can be retried.
    // Lifecycle methods (connect/disconnect) must not be called from MessageHandler;
    // callbacks run on the client's I/O worker thread.
    void connect(const std::string& host, std::uint16_t port,
                 const std::string& clientName = "voxel-client");

    // Thread-safe: messages are framed and written in FIFO order on the socket strand.
    void send(const Message& message);
    void disconnect() noexcept;

    bool connected() const noexcept;
    std::uint64_t clientId() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace voxel_network
