#include "voxel_network/Protocol.hpp"

#include <algorithm>
#include <limits>

namespace voxel_network {
namespace {

void writeU16(std::uint8_t* out, std::uint16_t value) noexcept {
    out[0] = static_cast<std::uint8_t>(value & 0xffU);
    out[1] = static_cast<std::uint8_t>((value >> 8U) & 0xffU);
}
void writeU32(std::uint8_t* out, std::uint32_t value) noexcept {
    for (unsigned i = 0; i < 4; ++i) out[i] = static_cast<std::uint8_t>((value >> (i * 8U)) & 0xffU);
}
void writeU64(std::uint8_t* out, std::uint64_t value) noexcept {
    for (unsigned i = 0; i < 8; ++i) out[i] = static_cast<std::uint8_t>((value >> (i * 8U)) & 0xffU);
}
std::uint16_t readU16(const std::uint8_t* in) noexcept {
    return static_cast<std::uint16_t>(in[0]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(in[1]) << 8U);
}
std::uint32_t readU32(const std::uint8_t* in) noexcept {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(in[i]) << (i * 8U);
    return value;
}
std::uint64_t readU64(const std::uint8_t* in) noexcept {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= static_cast<std::uint64_t>(in[i]) << (i * 8U);
    return value;
}

bool isKnownMessageType(std::uint16_t raw) noexcept {
    return raw >= static_cast<std::uint16_t>(MessageType::Hello) &&
           raw <= static_cast<std::uint16_t>(MessageType::Error);
}

void writeI64(std::uint8_t* out, std::int64_t value) noexcept {
    writeU64(out, static_cast<std::uint64_t>(value));
}
std::int64_t readI64(const std::uint8_t* in) noexcept {
    const std::uint64_t raw = readU64(in);
    if (raw <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        return static_cast<std::int64_t>(raw);
    }
    const std::uint64_t magnitude = (~raw) + 1U;
    if (magnitude == (std::uint64_t{1} << 63U)) {
        return std::numeric_limits<std::int64_t>::min();
    }
    return -static_cast<std::int64_t>(magnitude);
}

} // namespace

std::array<std::uint8_t, kHeaderSize> encodeHeader(const Message& message) {
    if (message.payload.size() > kMaximumPayloadSize) {
        throw ProtocolError("message payload exceeds protocol maximum");
    }
    const auto rawType = static_cast<std::uint16_t>(message.type);
    if (!isKnownMessageType(rawType)) {
        throw ProtocolError("unknown message type");
    }

    std::array<std::uint8_t, kHeaderSize> bytes{};
    writeU32(bytes.data(), kProtocolMagic);
    writeU16(bytes.data() + 4, kProtocolVersion);
    writeU16(bytes.data() + 6, rawType);
    writeU64(bytes.data() + 8, message.requestId);
    writeU32(bytes.data() + 16, static_cast<std::uint32_t>(message.payload.size()));
    return bytes;
}

DecodedHeader decodeHeader(const std::array<std::uint8_t, kHeaderSize>& bytes) {
    if (readU32(bytes.data()) != kProtocolMagic) {
        throw ProtocolError("invalid protocol magic");
    }
    if (readU16(bytes.data() + 4) != kProtocolVersion) {
        throw ProtocolError("unsupported protocol version");
    }
    const auto rawType = readU16(bytes.data() + 6);
    if (!isKnownMessageType(rawType)) {
        throw ProtocolError("unknown message type");
    }
    const auto payloadSize = readU32(bytes.data() + 16);
    if (payloadSize > kMaximumPayloadSize) {
        throw ProtocolError("declared payload exceeds protocol maximum");
    }
    return {static_cast<MessageType>(rawType), readU64(bytes.data() + 8), payloadSize};
}

std::vector<std::uint8_t> encodeFrame(const Message& message) {
    const auto header = encodeHeader(message);
    std::vector<std::uint8_t> frame;
    frame.reserve(kHeaderSize + message.payload.size());
    frame.insert(frame.end(), header.begin(), header.end());
    frame.insert(frame.end(), message.payload.begin(), message.payload.end());
    return frame;
}

Message decodeFrame(const std::vector<std::uint8_t>& bytes) {
    if (bytes.size() < kHeaderSize) {
        throw ProtocolError("truncated message header");
    }
    std::array<std::uint8_t, kHeaderSize> headerBytes{};
    std::copy_n(bytes.begin(), kHeaderSize, headerBytes.begin());
    const auto header = decodeHeader(headerBytes);
    const std::size_t expectedSize = kHeaderSize + static_cast<std::size_t>(header.payloadSize);
    if (bytes.size() != expectedSize) {
        throw ProtocolError(bytes.size() < expectedSize ? "truncated message payload" : "trailing bytes after message");
    }
    Message message;
    message.type = header.type;
    message.requestId = header.requestId;
    message.payload.assign(bytes.begin() + static_cast<std::ptrdiff_t>(kHeaderSize), bytes.end());
    return message;
}

std::vector<std::uint8_t> encodeHello(const std::string& clientName) {
    if (clientName.empty() || clientName.size() > kMaximumClientNameLength) {
        throw ProtocolError("client name must contain between 1 and 32 bytes");
    }
    std::vector<std::uint8_t> payload;
    payload.reserve(2 + clientName.size());
    const auto length = static_cast<std::uint16_t>(clientName.size());
    payload.push_back(static_cast<std::uint8_t>(length & 0xffU));
    payload.push_back(static_cast<std::uint8_t>((length >> 8U) & 0xffU));
    payload.insert(payload.end(), clientName.begin(), clientName.end());
    return payload;
}

std::string decodeHello(const std::vector<std::uint8_t>& payload) {
    if (payload.size() < 3) throw ProtocolError("Hello payload is too short");
    const auto length = readU16(payload.data());
    if (length == 0 || length > kMaximumClientNameLength || payload.size() != 2U + length) {
        throw ProtocolError("Hello client-name length is invalid");
    }
    std::string name(payload.begin() + 2, payload.end());
    for (const char rawCharacter : name) {
        const auto ch = static_cast<unsigned char>(rawCharacter);
        if (ch < 0x20U || ch == 0x7fU) throw ProtocolError("Hello client name contains control characters");
    }
    return name;
}

std::vector<std::uint8_t> encodeWelcome(std::uint64_t clientId) {
    std::vector<std::uint8_t> payload(8);
    writeU64(payload.data(), clientId);
    return payload;
}

std::uint64_t decodeWelcome(const std::vector<std::uint8_t>& payload) {
    if (payload.size() != 8) throw ProtocolError("Welcome payload must be exactly 8 bytes");
    return readU64(payload.data());
}

std::vector<std::uint8_t> encodeChunkRequest(std::int64_t x, std::int64_t y, std::int64_t z) {
    std::vector<std::uint8_t> payload(24);
    writeI64(payload.data(), x);
    writeI64(payload.data() + 8, y);
    writeI64(payload.data() + 16, z);
    return payload;
}

std::array<std::int64_t, 3> decodeChunkRequest(const std::vector<std::uint8_t>& payload) {
    if (payload.size() != 24) throw ProtocolError("ChunkRequest payload must be exactly 24 bytes");
    return {{readI64(payload.data()), readI64(payload.data() + 8), readI64(payload.data() + 16)}};
}

std::vector<std::uint8_t> encodeChunkData(const ChunkDataPayload& chunk) {
    std::vector<std::uint8_t> payload;
    payload.reserve(kChunkDataPayloadSize);
    for (const auto coordinate : chunk.coordinate) {
        const auto oldSize = payload.size();
        payload.resize(oldSize + 8U);
        writeI64(payload.data() + oldSize, coordinate);
    }
    for (const auto blockId : chunk.blockIds) {
        const auto oldSize = payload.size();
        payload.resize(oldSize + 2U);
        writeU16(payload.data() + oldSize, blockId);
    }
    if (payload.size() != kChunkDataPayloadSize) {
        throw ProtocolError("internal ChunkData payload size mismatch");
    }
    return payload;
}

ChunkDataPayload decodeChunkData(const std::vector<std::uint8_t>& payload) {
    if (payload.size() != kChunkDataPayloadSize) {
        throw ProtocolError("ChunkData payload has an invalid size");
    }
    ChunkDataPayload chunk;
    chunk.coordinate = {{readI64(payload.data()), readI64(payload.data() + 8),
                         readI64(payload.data() + 16)}};
    std::size_t offset = 24U;
    for (auto& blockId : chunk.blockIds) {
        blockId = readU16(payload.data() + offset);
        offset += 2U;
    }
    return chunk;
}

std::vector<std::uint8_t> encodeBlockEdit(std::int64_t x, std::int64_t y,
                                          std::int64_t z,
                                          std::uint16_t expectedBlockId,
                                          std::uint16_t replacementBlockId) {
    std::vector<std::uint8_t> payload(kBlockEditPayloadSize);
    writeI64(payload.data(), x);
    writeI64(payload.data() + 8, y);
    writeI64(payload.data() + 16, z);
    writeU16(payload.data() + 24, expectedBlockId);
    writeU16(payload.data() + 26, replacementBlockId);
    return payload;
}

BlockEdit decodeBlockEdit(const std::vector<std::uint8_t>& payload) {
    if (payload.size() != kBlockEditPayloadSize) {
        throw ProtocolError("BlockEditRequest payload must be exactly 28 bytes");
    }
    return {readI64(payload.data()), readI64(payload.data() + 8),
            readI64(payload.data() + 16), readU16(payload.data() + 24),
            readU16(payload.data() + 26)};
}

std::vector<std::uint8_t> encodeBlockUpdate(const BlockUpdate& update) {
    std::vector<std::uint8_t> payload(kBlockUpdatePayloadSize);
    writeU64(payload.data(), update.sourceClientId);
    writeI64(payload.data() + 8, update.x);
    writeI64(payload.data() + 16, update.y);
    writeI64(payload.data() + 24, update.z);
    writeU16(payload.data() + 32, update.blockId);
    return payload;
}

BlockUpdate decodeBlockUpdate(const std::vector<std::uint8_t>& payload) {
    if (payload.size() != kBlockUpdatePayloadSize) {
        throw ProtocolError("BlockUpdate payload must be exactly 34 bytes");
    }
    return {readU64(payload.data()), readI64(payload.data() + 8),
            readI64(payload.data() + 16), readI64(payload.data() + 24),
            readU16(payload.data() + 32)};
}

} // namespace voxel_network
