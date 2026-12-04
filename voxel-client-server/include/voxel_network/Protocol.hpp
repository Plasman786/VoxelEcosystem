#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace voxel_network {

inline constexpr std::uint32_t kProtocolMagic = 0x574e5856U; // bytes: 'V','X','N','W'
inline constexpr std::uint16_t kProtocolVersion = 2;
inline constexpr std::size_t kHeaderSize = 20;
inline constexpr std::size_t kProtocolChunkSize = 16;
inline constexpr std::size_t kProtocolChunkVolume =
    kProtocolChunkSize * kProtocolChunkSize * kProtocolChunkSize;
inline constexpr std::size_t kChunkDataPayloadSize = 24U + kProtocolChunkVolume * 2U;
inline constexpr std::uint32_t kMaximumPayloadSize = 2U * 1024U * 1024U;
static_assert(kChunkDataPayloadSize <= kMaximumPayloadSize, "one full chunk must fit in one protocol frame");

// Values are part of the client/server wire protocol. Do not reuse old values.
enum class MessageType : std::uint16_t {
    Hello = 1,
    Welcome = 2,
    Heartbeat = 3,
    ChunkRequest = 4,
    ChunkData = 5,
    BlockEditRequest = 6,
    BlockUpdate = 7,
    PlayerState = 8,
    Disconnect = 9,
    Error = 10
};

struct Message {
    MessageType type{};
    std::uint64_t requestId{};
    std::vector<std::uint8_t> payload;
};

struct DecodedHeader {
    MessageType type{};
    std::uint64_t requestId{};
    std::uint32_t payloadSize{};
};

struct ChunkDataPayload {
    std::array<std::int64_t, 3> coordinate{};
    // X-major, then Y, then Z; Z is the contiguous/fastest axis, matching
    // voxel_world::Chunk's stable in-memory iteration order.
    std::array<std::uint16_t, kProtocolChunkVolume> blockIds{};
};

class ProtocolError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

std::array<std::uint8_t, kHeaderSize> encodeHeader(const Message& message);
DecodedHeader decodeHeader(const std::array<std::uint8_t, kHeaderSize>& bytes);
std::vector<std::uint8_t> encodeFrame(const Message& message);
Message decodeFrame(const std::vector<std::uint8_t>& bytes);

// Fixed-width payload helpers. Coordinates are encoded as signed 64-bit
// two's-complement values in little-endian order; IDs are uint16 little-endian.
inline constexpr std::size_t kMaximumClientNameLength = 32;
std::vector<std::uint8_t> encodeHello(const std::string& clientName);
std::string decodeHello(const std::vector<std::uint8_t>& payload);
std::vector<std::uint8_t> encodeWelcome(std::uint64_t clientId);
std::uint64_t decodeWelcome(const std::vector<std::uint8_t>& payload);

std::vector<std::uint8_t> encodeChunkRequest(std::int64_t x, std::int64_t y, std::int64_t z);
std::array<std::int64_t, 3> decodeChunkRequest(const std::vector<std::uint8_t>& payload);
std::vector<std::uint8_t> encodeChunkData(const ChunkDataPayload& chunk);
ChunkDataPayload decodeChunkData(const std::vector<std::uint8_t>& payload);

// Protocol v2 edits carry the value the client expects to replace as well as
// the requested replacement. The server can therefore reject stale edits.
inline constexpr std::size_t kBlockEditPayloadSize = 28;
std::vector<std::uint8_t> encodeBlockEdit(std::int64_t x, std::int64_t y,
                                          std::int64_t z,
                                          std::uint16_t expectedBlockId,
                                          std::uint16_t replacementBlockId);
struct BlockEdit {
    std::int64_t x{};
    std::int64_t y{};
    std::int64_t z{};
    std::uint16_t expectedBlockId{};
    std::uint16_t replacementBlockId{};
};
BlockEdit decodeBlockEdit(const std::vector<std::uint8_t>& payload);

// Every successful edit is broadcast to all connected clients, including
// the originator. requestId remains the originating client's edit ID.
inline constexpr std::size_t kBlockUpdatePayloadSize = 34;
struct BlockUpdate {
    std::uint64_t sourceClientId{};
    std::int64_t x{};
    std::int64_t y{};
    std::int64_t z{};
    std::uint16_t blockId{};
};
std::vector<std::uint8_t> encodeBlockUpdate(const BlockUpdate& update);
BlockUpdate decodeBlockUpdate(const std::vector<std::uint8_t>& payload);

} // namespace voxel_network
