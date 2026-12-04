#include "voxel_network/NetworkServer.hpp"
#include "voxel_network/AsioCompat.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <exception>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace voxel_network {
namespace {
using Tcp = asio::ip::tcp;
using ErrorCode = AsioErrorCode;
using WorkGuard = asio::executor_work_guard<asio::io_context::executor_type>;
constexpr std::size_t kMaximumHeartbeatPayload = 64;
}

class NetworkServer::Impl {
private:
    class ClientSession : public std::enable_shared_from_this<ClientSession> {
    public:
        using MessageCallback = std::function<void(ClientId, const Message&)>;
        using CloseCallback = std::function<void(ClientId)>;

        ClientSession(Tcp::socket socket, asio::io_context& io, ClientId id,
                      std::size_t queueLimit, MessageCallback onMessage, CloseCallback onClose)
            : socket_(std::move(socket)), strand_(asio::make_strand(io)), id_(id),
              queueLimit_(queueLimit), onMessage_(std::move(onMessage)),
              onClose_(std::move(onClose)) {}

        ~ClientSession() {
            ErrorCode ignored;
            socket_.close(ignored);
        }

        void start() {
            auto self = shared_from_this();
            asio::dispatch(strand_, [self] { self->readHeader(); });
        }

        void send(const Message& message) {
            auto frame = std::make_shared<std::vector<std::uint8_t>>(encodeFrame(message));
            auto self = shared_from_this();
            asio::post(strand_, [self, frame = std::move(frame)] {
                if (self->closed_) return;
                if (self->queuedBytes_ > self->queueLimit_ ||
                    frame->size() > self->queueLimit_ - self->queuedBytes_) {
                    self->closeOnStrand();
                    return;
                }
                const bool writeAlreadyActive = !self->outgoing_.empty();
                self->queuedBytes_ += frame->size();
                self->outgoing_.push_back(frame);
                if (!writeAlreadyActive) self->writeNext();
            });
        }

        void stop() {
            auto self = shared_from_this();
            asio::dispatch(strand_, [self] { self->closeOnStrand(); });
        }

    private:
        void readHeader() {
            if (closed_) return;
            auto self = shared_from_this();
            asio::async_read(socket_, asio::buffer(headerBytes_), asio::bind_executor(
                strand_, [self](const ErrorCode& error, std::size_t) {
                    if (error) {
                        self->closeOnStrand();
                        return;
                    }
                    try {
                        self->incomingHeader_ = decodeHeader(self->headerBytes_);
                        self->incomingPayload_.assign(self->incomingHeader_.payloadSize, 0);
                        if (self->incomingPayload_.empty()) self->processMessage();
                        else self->readPayload();
                    } catch (...) {
                        self->closeOnStrand();
                    }
                }));
        }

        void readPayload() {
            auto self = shared_from_this();
            asio::async_read(socket_, asio::buffer(incomingPayload_), asio::bind_executor(
                strand_, [self](const ErrorCode& error, std::size_t) {
                    if (error) {
                        self->closeOnStrand();
                        return;
                    }
                    self->processMessage();
                }));
        }

        void processMessage() {
            if (closed_) return;
            Message message;
            message.type = incomingHeader_.type;
            message.requestId = incomingHeader_.requestId;
            message.payload = std::move(incomingPayload_);
            incomingPayload_.clear();

            try {
                if (!welcomed_) {
                    if (message.type != MessageType::Hello) {
                        closeOnStrand();
                        return;
                    }
                    (void)decodeHello(message.payload);
                    welcomed_ = true;
                    send(Message{MessageType::Welcome, message.requestId, encodeWelcome(id_)});
                } else if (message.type == MessageType::Hello ||
                           message.type == MessageType::Welcome ||
                           message.type == MessageType::Error) {
                    // These messages are either handshake-only or server-to-client.
                    closeOnStrand();
                    return;
                } else if (message.type == MessageType::Heartbeat) {
                    if (message.payload.size() > kMaximumHeartbeatPayload) {
                        closeOnStrand();
                        return;
                    }
                    send(message); // Transport diagnostic echo; application can replace this later.
                } else if (message.type == MessageType::Disconnect) {
                    closeOnStrand();
                    return;
                } else if (onMessage_) {
                    onMessage_(id_, message);
                }
            } catch (...) {
                // Do not allow an application callback or malformed payload to
                // unwind through Asio's worker loop and strand processing.
                closeOnStrand();
                return;
            }
            readHeader();
        }

        void writeNext() {
            if (closed_ || outgoing_.empty()) return;
            auto self = shared_from_this();
            asio::async_write(socket_, asio::buffer(*outgoing_.front()), asio::bind_executor(
                strand_, [self](const ErrorCode& error, std::size_t) {
                    if (error) {
                        self->closeOnStrand();
                        return;
                    }
                    self->queuedBytes_ -= self->outgoing_.front()->size();
                    self->outgoing_.pop_front();
                    if (!self->outgoing_.empty()) self->writeNext();
                }));
        }

        void closeOnStrand() noexcept {
            if (closed_) return;
            closed_ = true;
            ErrorCode ignored;
            socket_.cancel(ignored);
            socket_.shutdown(Tcp::socket::shutdown_both, ignored);
            socket_.close(ignored);
            outgoing_.clear();
            queuedBytes_ = 0;
            if (onClose_) {
                auto callback = std::move(onClose_);
                try { callback(id_); } catch (...) {}
            }
        }

        Tcp::socket socket_;
        asio::strand<asio::io_context::executor_type> strand_;
        ClientId id_;
        std::size_t queueLimit_;
        MessageCallback onMessage_;
        CloseCallback onClose_;
        std::array<std::uint8_t, kHeaderSize> headerBytes_{};
        DecodedHeader incomingHeader_{};
        std::vector<std::uint8_t> incomingPayload_;
        std::deque<std::shared_ptr<std::vector<std::uint8_t>>> outgoing_;
        std::size_t queuedBytes_{0};
        bool welcomed_{false};
        bool closed_{false}; // Accessed only on strand_ after construction.
    };

public:
    Impl(ServerConfig config, MessageHandler handler)
        : config_(std::move(config)), handler_(std::move(handler)),
          acceptStrand_(asio::make_strand(io_)), acceptor_(io_) {
        if (config_.workerThreads == 0 || config_.workerThreads > 64)
            throw std::invalid_argument("server worker thread count must be between 1 and 64");
        if (config_.maximumQueuedBytesPerClient < kHeaderSize)
            throw std::invalid_argument("per-client outgoing queue limit is too small");
        if (config_.bindAddress.empty())
            throw std::invalid_argument("server bind address cannot be empty");
    }

    ~Impl() { stop(); }

    void start() {
        std::lock_guard<std::mutex> lifecycleLock(lifecycleMutex_);
        if (running_.load()) throw std::logic_error("server is already running");
        if (!workers_.empty()) throw std::logic_error("server worker threads were not fully stopped");

        io_.restart();
        boundPort_.store(0);
        work_.emplace(asio::make_work_guard(io_));

        ErrorCode error;
        try {
            const auto address = asio::ip::make_address(config_.bindAddress, error);
            if (error) throw std::runtime_error("invalid server bind address: " + error.message());
            const Tcp::endpoint endpoint(address, config_.port);

            acceptor_.open(endpoint.protocol(), error);
            if (error) throw std::runtime_error("opening TCP acceptor failed: " + error.message());
            acceptor_.set_option(Tcp::acceptor::reuse_address(true), error);
            if (error) throw std::runtime_error("setting TCP reuse_address failed: " + error.message());
            acceptor_.bind(endpoint, error);
            if (error) throw std::runtime_error("binding TCP acceptor failed: " + error.message());
            acceptor_.listen(asio::socket_base::max_listen_connections, error);
            if (error) throw std::runtime_error("listening on TCP acceptor failed: " + error.message());
            boundPort_.store(acceptor_.local_endpoint().port());
        } catch (...) {
            ErrorCode ignored;
            acceptor_.close(ignored);
            boundPort_.store(0);
            work_.reset();
            throw;
        }

        try {
            // Start workers while the work guard is active, then submit accept.
            // This makes partial thread-creation failure straightforward to unwind.
            workers_.reserve(config_.workerThreads);
            for (std::size_t i = 0; i < config_.workerThreads; ++i) {
                workers_.emplace_back([this] { runIoContext(); });
            }
            running_.store(true);
            asio::post(acceptStrand_, [this] { doAccept(); });
        } catch (...) {
            running_.store(false);
            ErrorCode ignored;
            acceptor_.close(ignored);
            work_.reset();
            io_.stop();
            for (auto& worker : workers_) {
                if (worker.joinable()) worker.join();
            }
            workers_.clear();
            {
                std::lock_guard<std::mutex> lock(sessionsMutex_);
                sessions_.clear();
            }
            work_.reset();
            boundPort_.store(0);
            throw;
        }
    }

    void stop() noexcept {
        std::lock_guard<std::mutex> lifecycleLock(lifecycleMutex_);
        const bool wasRunning = running_.exchange(false);
        if (wasRunning) {
            try {
                asio::post(acceptStrand_, [this] {
                    ErrorCode ignored;
                    acceptor_.cancel(ignored);
                    acceptor_.close(ignored);

                    std::vector<std::shared_ptr<ClientSession>> sessions;
                    {
                        std::lock_guard<std::mutex> lock(sessionsMutex_);
                        for (const auto& item : sessions_) sessions.push_back(item.second);
                    }
                    for (const auto& session : sessions) session->stop();
                    if (work_) work_->reset();
                });
            } catch (...) {
                io_.stop();
            }
        } else if (!workers_.empty()) {
            io_.stop();
        }

        for (auto& worker : workers_) {
            if (worker.joinable()) worker.join();
        }
        workers_.clear();

        ErrorCode ignored;
        acceptor_.close(ignored);
        work_.reset();
        {
            std::lock_guard<std::mutex> lock(sessionsMutex_);
            sessions_.clear(); // Session destructors close any remaining sockets.
        }
        boundPort_.store(0);
    }

    bool running() const noexcept { return running_.load(); }
    std::uint16_t boundPort() const noexcept { return boundPort_.load(); }

    std::size_t clientCount() const noexcept {
        std::lock_guard<std::mutex> lock(sessionsMutex_);
        return sessions_.size();
    }

    void sendTo(ClientId id, const Message& message) {
        std::shared_ptr<ClientSession> session;
        {
            std::lock_guard<std::mutex> lock(sessionsMutex_);
            const auto found = sessions_.find(id);
            if (found == sessions_.end()) throw std::out_of_range("unknown client ID");
            session = found->second;
        }
        session->send(message);
    }

    void broadcast(const Message& message) {
        std::vector<std::shared_ptr<ClientSession>> sessions;
        {
            std::lock_guard<std::mutex> lock(sessionsMutex_);
            for (const auto& item : sessions_) sessions.push_back(item.second);
        }
        for (const auto& session : sessions) session->send(message);
    }

private:
    void runIoContext() noexcept {
        for (;;) {
            try {
                io_.run();
                return;
            } catch (const std::exception& error) {
                std::cerr << "[voxel-server] handler exception: " << error.what() << '\n';
            } catch (...) {
                std::cerr << "[voxel-server] handler threw a non-standard exception\n";
            }
        }
    }

    void doAccept() {
        if (!running_.load()) return;
        acceptor_.async_accept(asio::bind_executor(acceptStrand_,
            [this](const ErrorCode& error, Tcp::socket socket) {
            if (!error && running_.load()) {
                const ClientId id = nextClientId_.fetch_add(1);
                auto onMessage = [this](ClientId clientId, const Message& message) {
                    if (handler_) handler_(clientId, message);
                };
                auto onClose = [this](ClientId clientId) {
                    std::lock_guard<std::mutex> lock(sessionsMutex_);
                    sessions_.erase(clientId);
                };
                auto session = std::make_shared<ClientSession>(
                    std::move(socket), io_, id, config_.maximumQueuedBytesPerClient,
                    std::move(onMessage), std::move(onClose));
                {
                    std::lock_guard<std::mutex> lock(sessionsMutex_);
                    sessions_.emplace(id, session);
                }
                session->start();
            }
            if (running_.load()) doAccept();
        }));
    }

    ServerConfig config_;
    MessageHandler handler_;
    asio::io_context io_;
    asio::strand<asio::io_context::executor_type> acceptStrand_;
    Tcp::acceptor acceptor_;
    std::optional<WorkGuard> work_;
    std::vector<std::thread> workers_;
    mutable std::mutex sessionsMutex_;
    std::map<ClientId, std::shared_ptr<ClientSession>> sessions_;
    std::mutex lifecycleMutex_;
    std::atomic<ClientId> nextClientId_{1};
    std::atomic<bool> running_{false};
    std::atomic<std::uint16_t> boundPort_{0};
};

NetworkServer::NetworkServer(ServerConfig config, MessageHandler handler)
    : impl_(std::make_unique<Impl>(std::move(config), std::move(handler))) {}
NetworkServer::~NetworkServer() = default;
void NetworkServer::start() { impl_->start(); }
void NetworkServer::stop() noexcept { if (impl_) impl_->stop(); }
bool NetworkServer::running() const noexcept { return impl_ && impl_->running(); }
std::uint16_t NetworkServer::boundPort() const noexcept { return impl_ ? impl_->boundPort() : 0; }
std::size_t NetworkServer::clientCount() const noexcept { return impl_ ? impl_->clientCount() : 0; }
void NetworkServer::sendTo(ClientId id, const Message& message) { impl_->sendTo(id, message); }
void NetworkServer::broadcast(const Message& message) { impl_->broadcast(message); }

} // namespace voxel_network
