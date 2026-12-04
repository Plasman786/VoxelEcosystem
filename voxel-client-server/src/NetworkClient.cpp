#include "voxel_network/NetworkClient.hpp"
#include "voxel_network/AsioCompat.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <future>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>

namespace voxel_network {
namespace {
using Tcp = asio::ip::tcp;
using ErrorCode = AsioErrorCode;
constexpr std::uint64_t kHandshakeRequestId = 1;
}

class NetworkClient::Impl {
public:
    explicit Impl(MessageHandler handler)
        : socket_(io_), strand_(asio::make_strand(io_)), handler_(std::move(handler)) {}

    ~Impl() { disconnect(); }

    void connect(const std::string& host, std::uint16_t port, const std::string& clientName) {
        if (connected_.load() || worker_.joinable())
            throw std::logic_error("client is already connected or running; call disconnect() before reconnecting");
        if (host.empty()) throw std::invalid_argument("server host cannot be empty");

        // A failed previous connection attempt must not leave an open socket or
        // work guard behind. This also permits retrying with the same object.
        work_.reset();
        ErrorCode ignored;
        socket_.close(ignored);
        io_.restart();
        work_.emplace(asio::make_work_guard(io_));
        try {
            Tcp::resolver resolver(io_);
            const auto endpoints = resolver.resolve(host, std::to_string(port));
            asio::connect(socket_, endpoints);

            const Message hello{MessageType::Hello, kHandshakeRequestId, encodeHello(clientName)};
            const auto helloFrame = encodeFrame(hello);
            asio::write(socket_, asio::buffer(helloFrame));

            std::array<std::uint8_t, kHeaderSize> headerBytes{};
            asio::read(socket_, asio::buffer(headerBytes));
            const auto header = decodeHeader(headerBytes);
            if (header.type != MessageType::Welcome || header.requestId != kHandshakeRequestId) {
                throw ProtocolError("server did not return the expected Welcome message");
            }
            if (header.payloadSize != 8U) {
                throw ProtocolError("Welcome message has an invalid payload size");
            }
            std::vector<std::uint8_t> payload(header.payloadSize);
            asio::read(socket_, asio::buffer(payload));
            const auto assignedId = decodeWelcome(payload);
            if (assignedId == 0) throw ProtocolError("server assigned reserved client ID zero");

            clientId_.store(assignedId);
            connected_.store(true);
            readHeader();
            worker_ = std::thread([this] { runIoContext(); });
        } catch (...) {
            connected_.store(false);
            clientId_.store(0);
            ErrorCode closeError;
            socket_.cancel(closeError);
            socket_.close(closeError);
            outgoing_.clear();
            queuedBytes_ = 0;
            work_.reset();
            io_.stop();
            throw;
        }
    }

    void send(const Message& message) {
        if (!connected_.load()) throw std::logic_error("cannot send: client is not connected");
        auto frame = std::make_shared<std::vector<std::uint8_t>>(encodeFrame(message));
        asio::post(strand_, [this, frame = std::move(frame)] {
            if (!connected_.load()) return;
            constexpr std::size_t kClientQueueLimit = 8U * 1024U * 1024U;
            if (frame->size() > kClientQueueLimit - std::min(queuedBytes_, kClientQueueLimit)) {
                closeOnStrand();
                return;
            }
            const bool writeActive = !outgoing_.empty();
            queuedBytes_ += frame->size();
            outgoing_.push_back(frame);
            if (!writeActive) writeNext();
        });
    }

    void disconnect() noexcept {
        if (worker_.joinable()) {
            try {
                std::promise<void> closedPromise;
                auto closedFuture = closedPromise.get_future();
                asio::post(strand_, [this, &closedPromise] {
                    closeOnStrand();
                    closedPromise.set_value();
                });
                closedFuture.wait();
            } catch (...) {
                ErrorCode ignored;
                socket_.close(ignored);
            }
            io_.stop();
            if (worker_.joinable()) worker_.join();
            work_.reset();
        } else {
            ErrorCode ignored;
            socket_.close(ignored);
            work_.reset();
        }
        connected_.store(false);
        clientId_.store(0);
        outgoing_.clear();
        queuedBytes_ = 0;
    }

    bool connected() const noexcept { return connected_.load(); }
    std::uint64_t clientId() const noexcept { return clientId_.load(); }

private:
    void runIoContext() noexcept {
        for (;;) {
            try {
                io_.run();
                return;
            } catch (const std::exception& error) {
                // A throwing user handler must not silently kill the only
                // client I/O worker. run() may be called again to resume.
                std::cerr << "[voxel-client] handler exception: " << error.what() << '\n';
            } catch (...) {
                std::cerr << "[voxel-client] handler threw a non-standard exception\n";
            }
        }
    }

    void readHeader() {
        if (!connected_.load()) return;
        asio::async_read(socket_, asio::buffer(headerBytes_), asio::bind_executor(
            strand_, [this](const ErrorCode& error, std::size_t) {
                if (error) { closeOnStrand(); return; }
                try {
                    incomingHeader_ = decodeHeader(headerBytes_);
                    incomingPayload_.assign(incomingHeader_.payloadSize, 0);
                    if (incomingPayload_.empty()) processMessage();
                    else readPayload();
                } catch (...) {
                    closeOnStrand();
                }
            }));
    }

    void readPayload() {
        asio::async_read(socket_, asio::buffer(incomingPayload_), asio::bind_executor(
            strand_, [this](const ErrorCode& error, std::size_t) {
                if (error) { closeOnStrand(); return; }
                processMessage();
            }));
    }

    void processMessage() {
        if (!connected_.load()) return;
        Message message;
        message.type = incomingHeader_.type;
        message.requestId = incomingHeader_.requestId;
        message.payload = std::move(incomingPayload_);
        incomingPayload_.clear();
        if (message.type == MessageType::Welcome || message.type == MessageType::Hello) {
            closeOnStrand();
            return;
        }
        if (message.type == MessageType::Disconnect) {
            closeOnStrand();
            return;
        }
        if (handler_) {
            try { handler_(message); }
            catch (...) { closeOnStrand(); return; }
        }
        readHeader();
    }

    void writeNext() {
        if (!connected_.load() || outgoing_.empty()) return;
        asio::async_write(socket_, asio::buffer(*outgoing_.front()), asio::bind_executor(
            strand_, [this](const ErrorCode& error, std::size_t) {
                if (error) { closeOnStrand(); return; }
                queuedBytes_ -= outgoing_.front()->size();
                outgoing_.pop_front();
                if (!outgoing_.empty()) writeNext();
            }));
    }

    void closeOnStrand() noexcept {
        connected_.store(false);
        ErrorCode ignored;
        socket_.cancel(ignored);
        socket_.shutdown(Tcp::socket::shutdown_both, ignored);
        socket_.close(ignored);
        outgoing_.clear();
        queuedBytes_ = 0;
    }

    asio::io_context io_;
    Tcp::socket socket_;
    asio::strand<asio::io_context::executor_type> strand_;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>> work_;
    MessageHandler handler_;
    std::thread worker_;
    std::atomic<bool> connected_{false};
    std::atomic<std::uint64_t> clientId_{0};
    std::array<std::uint8_t, kHeaderSize> headerBytes_{};
    DecodedHeader incomingHeader_{};
    std::vector<std::uint8_t> incomingPayload_;
    std::deque<std::shared_ptr<std::vector<std::uint8_t>>> outgoing_;
    std::size_t queuedBytes_{0}; // Accessed on the strand after the worker starts.
};

NetworkClient::NetworkClient(MessageHandler handler)
    : impl_(std::make_unique<Impl>(std::move(handler))) {}
NetworkClient::~NetworkClient() = default;
void NetworkClient::connect(const std::string& host, std::uint16_t port, const std::string& name) {
    impl_->connect(host, port, name);
}
void NetworkClient::send(const Message& message) { impl_->send(message); }
void NetworkClient::disconnect() noexcept { if (impl_) impl_->disconnect(); }
bool NetworkClient::connected() const noexcept { return impl_ && impl_->connected(); }
std::uint64_t NetworkClient::clientId() const noexcept { return impl_ ? impl_->clientId() : 0; }

} // namespace voxel_network
