#pragma once

#include "voxel_network/Protocol.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace voxel_network {

using ClientId = std::uint64_t;

struct ServerConfig {
    std::string bindAddress{"127.0.0.1"};
    std::uint16_t port{43125};
    std::size_t workerThreads{2};
    std::size_t maximumQueuedBytesPerClient{8U * 1024U * 1024U};
};

class NetworkServer {
public:
    using MessageHandler = std::function<void(ClientId, const Message&)>;

    explicit NetworkServer(ServerConfig config = {}, MessageHandler handler = {});
    ~NetworkServer();

    NetworkServer(const NetworkServer&) = delete;
    NetworkServer& operator=(const NetworkServer&) = delete;
    NetworkServer(NetworkServer&&) = delete;
    NetworkServer& operator=(NetworkServer&&) = delete;

    // A stopped server can be started again. stop() waits for I/O workers and
    // must be called from an application thread, not from MessageHandler.
    void start();
    void stop() noexcept;
    bool running() const noexcept;
    std::uint16_t boundPort() const noexcept;
    std::size_t clientCount() const noexcept;

    void sendTo(ClientId clientId, const Message& message);
    void broadcast(const Message& message);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace voxel_network
