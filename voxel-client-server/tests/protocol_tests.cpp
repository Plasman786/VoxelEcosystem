#include "voxel_network/Protocol.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Fn>
void requireProtocolError(Fn&& fn, const char* message) {
    bool threw = false;
    try { fn(); } catch (const voxel_network::ProtocolError&) { threw = true; }
    require(threw, message);
}

void testFrameRoundTrip() {
    using namespace voxel_network;
    Message original;
    original.type = MessageType::ChunkData;
    original.requestId = 0xfedcba9876543210ULL;
    original.payload = {0, 1, 2, 3, 127, 128, 254, 255};
    const auto wire = encodeFrame(original);
    const auto decoded = decodeFrame(wire);
    require(decoded.type == original.type, "message type changed during round-trip");
    require(decoded.requestId == original.requestId, "request ID changed during round-trip");
    require(decoded.payload == original.payload, "payload changed during round-trip");
}

void testChunkRequestPayload() {
    using namespace voxel_network;
    const auto payload = encodeChunkRequest(-1234567890123LL, 0, 9876543210123LL);
    const auto coords = decodeChunkRequest(payload);
    require(coords[0] == -1234567890123LL && coords[1] == 0 && coords[2] == 9876543210123LL,
            "chunk request coordinate round-trip failed");
    const auto extremes = decodeChunkRequest(encodeChunkRequest(
        std::numeric_limits<std::int64_t>::min(), 0,
        std::numeric_limits<std::int64_t>::max()));
    require(extremes[0] == std::numeric_limits<std::int64_t>::min() &&
            extremes[2] == std::numeric_limits<std::int64_t>::max(),
            "signed 64-bit coordinate extremes must round-trip");
}

void testBlockEditPayload() {
    using namespace voxel_network;
    const auto payload = encodeBlockEdit(-16, 1024, -1, 7, 513);
    require(payload.size() == kBlockEditPayloadSize,
            "BlockEditRequest payload has an unexpected size");
    const auto edit = decodeBlockEdit(payload);
    require(edit.x == -16 && edit.y == 1024 && edit.z == -1 &&
            edit.expectedBlockId == 7 && edit.replacementBlockId == 513,
            "block edit compare-and-set payload round-trip failed");
    auto truncated = payload;
    truncated.pop_back();
    requireProtocolError([&] { (void)decodeBlockEdit(truncated); },
                         "truncated BlockEditRequest must be rejected");

    const BlockUpdate original{0xfedcba9876543210ULL, -16, 1024, -1, 6};
    const auto updatePayload = encodeBlockUpdate(original);
    require(updatePayload.size() == kBlockUpdatePayloadSize,
            "BlockUpdate payload has an unexpected size");
    const auto update = decodeBlockUpdate(updatePayload);
    require(update.sourceClientId == original.sourceClientId &&
            update.x == original.x && update.y == original.y && update.z == original.z &&
            update.blockId == original.blockId,
            "BlockUpdate broadcast payload round-trip failed");
}

void testMalformedFramesRejected() {
    using namespace voxel_network;
    Message message{MessageType::Heartbeat, 1, {}};
    auto frame = encodeFrame(message);

    auto badMagic = frame;
    badMagic[0] ^= 0xffU;
    requireProtocolError([&] { (void)decodeFrame(badMagic); }, "bad magic must be rejected");

    auto oldVersion = frame;
    oldVersion[4] = 99;
    requireProtocolError([&] { (void)decodeFrame(oldVersion); }, "unsupported version must be rejected");

    auto truncatedHeader = frame;
    truncatedHeader.pop_back();
    requireProtocolError([&] { (void)decodeFrame(truncatedHeader); }, "truncated frame must be rejected");

    auto trailing = frame;
    trailing.push_back(0);
    requireProtocolError([&] { (void)decodeFrame(trailing); }, "trailing bytes must be rejected");

    auto unknownType = frame;
    unknownType[6] = 0xffU;
    unknownType[7] = 0x7fU;
    requireProtocolError([&] { (void)decodeFrame(unknownType); }, "unknown message type must be rejected");

    auto badSize = frame;
    // Payload length field begins at byte 16; declare one byte without adding it.
    badSize[16] = 1;
    requireProtocolError([&] { (void)decodeFrame(badSize); }, "mismatched payload length must be rejected");

    Message tooLarge{MessageType::ChunkData, 2, std::vector<std::uint8_t>(kMaximumPayloadSize + 1U)};
    requireProtocolError([&] { (void)encodeFrame(tooLarge); }, "oversized payload must be rejected");
    requireProtocolError([&] { (void)decodeChunkRequest({1, 2, 3}); },
                         "malformed chunk request payload must be rejected");
}

void testHandshakePayloads() {
    using namespace voxel_network;
    const std::string expectedName = "Framework-Laptop";
    require(decodeHello(encodeHello(expectedName)) == expectedName,
            "Hello payload name round-trip failed");
    require(decodeWelcome(encodeWelcome(0xfedcba9876543210ULL)) == 0xfedcba9876543210ULL,
            "Welcome client ID round-trip failed");
    bool rejected = false;
    try { (void)encodeHello(std::string(kMaximumClientNameLength + 1U, 'x')); }
    catch (const ProtocolError&) { rejected = true; }
    require(rejected, "overlong client name must be rejected");
    rejected = false;
    try { (void)decodeHello({1, 0, 0x01}); }
    catch (const ProtocolError&) { rejected = true; }
    require(rejected, "control characters in client name must be rejected");
}


void testChunkDataPayloadRoundTrip() {
    using namespace voxel_network;
    ChunkDataPayload original;
    original.coordinate = {{-123456789, 0, 987654321}};
    for (std::size_t i = 0; i < original.blockIds.size(); ++i) {
        original.blockIds[i] = static_cast<std::uint16_t>((i * 7U) % 8U);
    }
    const auto encoded = encodeChunkData(original);
    require(encoded.size() == kChunkDataPayloadSize,
            "ChunkData payload has an unexpected encoded size");
    const auto decoded = decodeChunkData(encoded);
    require(decoded.coordinate == original.coordinate,
            "ChunkData coordinates did not round-trip");
    require(decoded.blockIds == original.blockIds,
            "ChunkData voxel IDs did not round-trip");
    auto truncated = encoded;
    truncated.pop_back();
    requireProtocolError([&] { (void)decodeChunkData(truncated); },
                         "truncated ChunkData must be rejected");
}

} // namespace

int main() {
    try {
        testFrameRoundTrip();
        testChunkDataPayloadRoundTrip();
        testChunkRequestPayload();
        testBlockEditPayload();
        testMalformedFramesRejected();
        testHandshakePayloads();
        std::cout << "All network protocol tests passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Network protocol test failure: " << e.what() << '\n';
        return 1;
    }
}
