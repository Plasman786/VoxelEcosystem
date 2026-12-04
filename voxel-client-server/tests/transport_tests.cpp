#include "voxel_network/AsioCompat.hpp"
#include "voxel_network/NetworkClient.hpp"
#include "voxel_network/NetworkServer.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using Tcp = voxel_network::asio::ip::tcp;
using ErrorCode = voxel_network::AsioErrorCode;
using namespace std::chrono_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Predicate>
void waitUntil(Predicate predicate, std::chrono::milliseconds timeout, const char* message) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) return;
        std::this_thread::sleep_for(5ms);
    }
    if (!predicate()) throw std::runtime_error(message);
}

voxel_network::Message readFrame(Tcp::socket& socket) {
    std::array<std::uint8_t, voxel_network::kHeaderSize> bytes{};
    voxel_network::asio::read(socket, voxel_network::asio::buffer(bytes));
    const auto header = voxel_network::decodeHeader(bytes);
    std::vector<std::uint8_t> payload(header.payloadSize);
    if (!payload.empty()) voxel_network::asio::read(socket, voxel_network::asio::buffer(payload));
    return {header.type, header.requestId, std::move(payload)};
}

void testMultipleClientsAndQueuedHeartbeats() {
    using namespace voxel_network;
    std::mutex serverMutex;
    std::condition_variable serverCondition;
    std::vector<std::pair<ClientId, Message>> receivedRequests;

    ServerConfig config;
    config.bindAddress = "127.0.0.1";
    config.port = 0; // Let the OS choose a free ephemeral port.
    config.workerThreads = 3;
    NetworkServer server(config, [&](ClientId id, const Message& message) {
        std::lock_guard<std::mutex> lock(serverMutex);
        receivedRequests.emplace_back(id, message);
        serverCondition.notify_all();
    });
    server.start();
    require(server.boundPort() != 0, "server did not obtain an ephemeral TCP port");

    constexpr std::size_t clientTotal = 4;
    constexpr std::size_t messagesPerClient = 20;
    std::array<std::mutex, clientTotal> receiveMutexes;
    std::array<std::condition_variable, clientTotal> receiveConditions;
    std::array<std::vector<std::uint64_t>, clientTotal> receivedHeartbeats;
    std::vector<std::unique_ptr<NetworkClient>> clients;
    clients.reserve(clientTotal);

    for (std::size_t i = 0; i < clientTotal; ++i) {
        auto client = std::make_unique<NetworkClient>([&, i](const Message& message) {
            if (message.type != MessageType::Heartbeat) return;
            std::lock_guard<std::mutex> lock(receiveMutexes[i]);
            receivedHeartbeats[i].push_back(message.requestId);
            receiveConditions[i].notify_all();
        });
        client->connect("127.0.0.1", server.boundPort(), "test-client-" + std::to_string(i));
        require(client->connected(), "client should be connected after successful handshake");
        require(client->clientId() != 0, "server assigned client ID zero");
        clients.push_back(std::move(client));
    }

    waitUntil([&] { return server.clientCount() == clientTotal; }, 2s,
              "server did not register every connected client");
    for (std::size_t i = 0; i < clientTotal; ++i) {
        for (std::size_t j = 0; j < messagesPerClient; ++j) {
            Message heartbeat;
            heartbeat.type = MessageType::Heartbeat;
            heartbeat.requestId = static_cast<std::uint64_t>(j + 1);
            heartbeat.payload = {static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(j)};
            clients[i]->send(heartbeat);
        }
    }

    for (std::size_t i = 0; i < clientTotal; ++i) {
        waitUntil([&, i] {
            std::lock_guard<std::mutex> lock(receiveMutexes[i]);
            return receivedHeartbeats[i].size() == messagesPerClient;
        }, 3s, "client did not receive all queued heartbeat echoes");
        std::lock_guard<std::mutex> lock(receiveMutexes[i]);
        for (std::size_t j = 0; j < messagesPerClient; ++j) {
            require(receivedHeartbeats[i][j] == j + 1,
                    "outgoing per-client queue did not preserve FIFO order");
        }
    }

    // Exercise the server's outbound paths independently of the heartbeat
    // echo: one broadcast should reach every active session, while sendTo
    // should reach only the selected client.
    Message broadcastMessage{MessageType::Heartbeat, 900, {'B'}};
    server.broadcast(broadcastMessage);
    for (std::size_t i = 0; i < clientTotal; ++i) {
        waitUntil([&, i] {
            std::lock_guard<std::mutex> lock(receiveMutexes[i]);
            return receivedHeartbeats[i].size() == messagesPerClient + 1;
        }, 2s, "server broadcast did not reach every client");
        std::lock_guard<std::mutex> lock(receiveMutexes[i]);
        require(receivedHeartbeats[i].back() == 900,
                "broadcast message arrived out of order or with the wrong request ID");
    }

    Message targetedMessage{MessageType::Heartbeat, 901, {'T'}};
    server.sendTo(clients.front()->clientId(), targetedMessage);
    waitUntil([&] {
        std::lock_guard<std::mutex> lock(receiveMutexes.front());
        return receivedHeartbeats.front().size() == messagesPerClient + 2;
    }, 2s, "sendTo did not reach the selected client");
    {
        std::lock_guard<std::mutex> lock(receiveMutexes.front());
        require(receivedHeartbeats.front().back() == 901,
                "sendTo delivered the wrong message to the selected client");
    }
    for (std::size_t i = 1; i < clientTotal; ++i) {
        std::lock_guard<std::mutex> lock(receiveMutexes[i]);
        require(receivedHeartbeats[i].size() == messagesPerClient + 1,
                "sendTo unexpectedly delivered to a different client");
    }

    Message chunkRequest;
    chunkRequest.type = MessageType::ChunkRequest;
    chunkRequest.requestId = 500;
    chunkRequest.payload = encodeChunkRequest(-9, 4, 123456);
    clients.front()->send(chunkRequest);
    waitUntil([&] {
        std::lock_guard<std::mutex> lock(serverMutex);
        return !receivedRequests.empty();
    }, 2s, "server application handler did not receive ChunkRequest");
    {
        std::lock_guard<std::mutex> lock(serverMutex);
        require(receivedRequests.front().second.type == MessageType::ChunkRequest,
                "server handler received wrong message type");
        require(receivedRequests.front().second.requestId == 500,
                "server handler received wrong request ID");
        const auto coordinates = decodeChunkRequest(receivedRequests.front().second.payload);
        require(coordinates[0] == -9 && coordinates[1] == 4 && coordinates[2] == 123456,
                "server handler received incorrect 3D chunk coordinates");
    }

    for (auto& client : clients) client->disconnect();
    waitUntil([&] { return server.clientCount() == 0; }, 2s,
              "server did not remove disconnected client sessions");
    server.stop();
    require(!server.running(), "server should report stopped after stop()");
}

void testFragmentedAndCoalescedTcpFrames() {
    using namespace voxel_network;
    ServerConfig config;
    config.bindAddress = "127.0.0.1";
    config.port = 0;
    config.workerThreads = 2;
    NetworkServer server(config);
    server.start();

    asio::io_context io;
    Tcp::socket socket(io);
    socket.connect(Tcp::endpoint(asio::ip::make_address("127.0.0.1"), server.boundPort()));

    const auto hello = encodeFrame(Message{MessageType::Hello, 1, encodeHello("fragment-test")});
    // Deliberately split both header and body across several writes.
    asio::write(socket, asio::buffer(hello.data(), 3));
    std::this_thread::sleep_for(2ms);
    asio::write(socket, asio::buffer(hello.data() + 3, 8));
    std::this_thread::sleep_for(2ms);
    asio::write(socket, asio::buffer(hello.data() + 11, hello.size() - 11));

    const auto welcome = readFrame(socket);
    require(welcome.type == MessageType::Welcome, "fragmented Hello did not receive Welcome");
    require(decodeWelcome(welcome.payload) != 0, "fragmented Hello received zero client ID");

    Message first{MessageType::Heartbeat, 100, {1, 2, 3}};
    Message second{MessageType::Heartbeat, 101, {4, 5, 6, 7}};
    const auto firstFrame = encodeFrame(first);
    const auto secondFrame = encodeFrame(second);
    std::vector<std::uint8_t> coalesced;
    coalesced.insert(coalesced.end(), firstFrame.begin(), firstFrame.end());
    coalesced.insert(coalesced.end(), secondFrame.begin(), secondFrame.end());
    asio::write(socket, asio::buffer(coalesced));

    const auto echoOne = readFrame(socket);
    const auto echoTwo = readFrame(socket);
    require(echoOne.type == MessageType::Heartbeat && echoOne.requestId == 100 &&
            echoOne.payload == first.payload, "first coalesced frame was not reconstructed correctly");
    require(echoTwo.type == MessageType::Heartbeat && echoTwo.requestId == 101 &&
            echoTwo.payload == second.payload, "second coalesced frame was not reconstructed correctly");

    ErrorCode ignored;
    socket.close(ignored);
    waitUntil([&] { return server.clientCount() == 0; }, 2s,
              "raw TCP test session was not cleaned up after socket close");
    server.stop();
}

void testMalformedHeaderClosesConnection() {
    using namespace voxel_network;
    ServerConfig config;
    config.bindAddress = "127.0.0.1";
    config.port = 0;
    config.workerThreads = 1;
    NetworkServer server(config);
    server.start();

    asio::io_context io;
    Tcp::socket socket(io);
    socket.connect(Tcp::endpoint(asio::ip::make_address("127.0.0.1"), server.boundPort()));
    std::array<std::uint8_t, kHeaderSize> malformed{}; // Invalid magic and header version.
    asio::write(socket, asio::buffer(malformed));
    socket.non_blocking(true);

    bool closedByServer = false;
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    std::array<std::uint8_t, 1> byte{};
    while (std::chrono::steady_clock::now() < deadline) {
        ErrorCode error;
        (void)socket.read_some(asio::buffer(byte), error);
        if (error == asio::error::eof || error == asio::error::connection_reset ||
            error == asio::error::operation_aborted) {
            closedByServer = true;
            break;
        }
        if (error && error != asio::error::would_block && error != asio::error::try_again) break;
        std::this_thread::sleep_for(5ms);
    }
    require(closedByServer, "server did not close a connection with a malformed header");
    ErrorCode ignored;
    socket.close(ignored);
    server.stop();
}


void testClientCanRetryAfterConnectionFailure() {
    using namespace voxel_network;
    ServerConfig config;
    config.bindAddress = "127.0.0.1";
    config.port = 0;
    config.workerThreads = 2;
    NetworkServer server(config);
    server.start();

    // Reserve and release a local ephemeral port so the first connection
    // attempt has no listener. The same NetworkClient must recover cleanly.
    asio::io_context probeContext;
    Tcp::acceptor probe(probeContext, Tcp::endpoint(asio::ip::make_address("127.0.0.1"), 0));
    const auto unusedPort = probe.local_endpoint().port();
    ErrorCode ignored;
    probe.close(ignored);

    NetworkClient client;
    bool failedAsExpected = false;
    try {
        client.connect("127.0.0.1", unusedPort, "expected-failure");
    } catch (const std::exception&) {
        failedAsExpected = true;
    }
    require(failedAsExpected, "connection to a port without a listener should fail");
    require(!client.connected(), "client must remain disconnected after failed connection");

    client.connect("127.0.0.1", server.boundPort(), "retry-success");
    require(client.connected() && client.clientId() != 0,
            "same client object should connect after a failed attempt");
    client.disconnect();
    waitUntil([&] { return server.clientCount() == 0; }, 2s,
              "server did not clean up client after retry test");
    server.stop();
}

void testServerCanRestart() {
    using namespace voxel_network;
    ServerConfig config;
    config.bindAddress = "127.0.0.1";
    config.port = 0;
    config.workerThreads = 2;
    NetworkServer server(config);

    server.start();
    require(server.running() && server.boundPort() != 0,
            "first server start did not succeed");
    server.stop();
    require(!server.running() && server.boundPort() == 0,
            "server stop did not clear running state and bound port");

    server.start();
    require(server.running() && server.boundPort() != 0,
            "server failed to restart after a clean stop");
    NetworkClient client;
    client.connect("127.0.0.1", server.boundPort(), "restart-test");
    require(client.connected(), "client could not connect to restarted server");
    client.disconnect();
    waitUntil([&] { return server.clientCount() == 0; }, 2s,
              "restarted server did not clean up client session");
    server.stop();
}

void testOversizedDeclaredPayloadClosesConnection() {
    using namespace voxel_network;
    ServerConfig config;
    config.bindAddress = "127.0.0.1";
    config.port = 0;
    config.workerThreads = 1;
    NetworkServer server(config);
    server.start();

    asio::io_context io;
    Tcp::socket socket(io);
    socket.connect(Tcp::endpoint(asio::ip::make_address("127.0.0.1"), server.boundPort()));
    ErrorCode ignored;

    // Construct a syntactically valid header except that the advertised body
    // length exceeds the protocol's 2 MiB hard limit. No body is sent.
    std::array<std::uint8_t, kHeaderSize> header{};
    const auto put16 = [&header](std::size_t offset, std::uint16_t value) {
        header[offset] = static_cast<std::uint8_t>(value & 0xffU);
        header[offset + 1] = static_cast<std::uint8_t>((value >> 8U) & 0xffU);
    };
    const auto put32 = [&header](std::size_t offset, std::uint32_t value) {
        for (unsigned i = 0; i < 4; ++i)
            header[offset + i] = static_cast<std::uint8_t>((value >> (8U * i)) & 0xffU);
    };
    const auto put64 = [&header](std::size_t offset, std::uint64_t value) {
        for (unsigned i = 0; i < 8; ++i)
            header[offset + i] = static_cast<std::uint8_t>((value >> (8U * i)) & 0xffU);
    };
    put32(0, kProtocolMagic);
    put16(4, kProtocolVersion);
    put16(6, static_cast<std::uint16_t>(MessageType::Heartbeat));
    put64(8, 99);
    put32(16, kMaximumPayloadSize + 1U);
    asio::write(socket, asio::buffer(header));
    socket.non_blocking(true);

    bool closedByServer = false;
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    std::array<std::uint8_t, 1> byte{};
    while (std::chrono::steady_clock::now() < deadline) {
        ErrorCode error;
        (void)socket.read_some(asio::buffer(byte), error);
        if (error == asio::error::eof || error == asio::error::connection_reset ||
            error == asio::error::operation_aborted) {
            closedByServer = true;
            break;
        }
        if (error && error != asio::error::would_block && error != asio::error::try_again) break;
        std::this_thread::sleep_for(5ms);
    }
    require(closedByServer, "server did not reject oversized declared payload");
    socket.close(ignored);
    server.stop();
}


void testApplicationCallbackExceptionOnlyClosesItsSession() {
    using namespace voxel_network;
    ServerConfig config;
    config.bindAddress = "127.0.0.1";
    config.port = 0;
    config.workerThreads = 2;
    NetworkServer server(config, [](ClientId, const Message&) {
        throw std::runtime_error("intentional application callback failure");
    });
    server.start();

    NetworkClient failingClient;
    failingClient.connect("127.0.0.1", server.boundPort(), "callback-failure");
    Message request{MessageType::ChunkRequest, 77, encodeChunkRequest(1, 2, 3)};
    failingClient.send(request);
    waitUntil([&] { return !failingClient.connected(); }, 2s,
              "session was not closed after its application callback threw");
    failingClient.disconnect();
    waitUntil([&] { return server.clientCount() == 0; }, 2s,
              "server did not remove callback-failed session");

    // The server's event loop and acceptor must continue serving other clients.
    NetworkClient healthyClient;
    healthyClient.connect("127.0.0.1", server.boundPort(), "after-callback-failure");
    require(healthyClient.connected(), "callback exception stopped the entire server");
    healthyClient.disconnect();
    waitUntil([&] { return server.clientCount() == 0; }, 2s,
              "server did not clean up healthy follow-up client");
    server.stop();
}

} // namespace

int main() {
    try {
        testMultipleClientsAndQueuedHeartbeats();
        testFragmentedAndCoalescedTcpFrames();
        testMalformedHeaderClosesConnection();
        testOversizedDeclaredPayloadClosesConnection();
        testClientCanRetryAfterConnectionFailure();
        testServerCanRestart();
        testApplicationCallbackExceptionOnlyClosesItsSession();
        std::cout << "All TCP transport tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "TCP transport test failure: " << error.what() << '\n';
        return 1;
    }
}
