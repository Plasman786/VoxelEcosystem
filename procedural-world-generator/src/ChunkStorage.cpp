#include "voxel_world/ChunkStorage.hpp"

#include <array>
#include <atomic>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <system_error>
#include <vector>

namespace voxel_world {
namespace {

constexpr std::array<std::uint8_t, 8> kMagic{{'V','X','C','H','N','K','0','2'}};
constexpr std::uint16_t kFormatVersion = 2;
constexpr std::uint16_t kHeaderSize = 60;
constexpr std::uint32_t kPayloadSize = static_cast<std::uint32_t>(kChunkVolume * sizeof(std::uint16_t));
std::atomic<std::uint64_t> gTemporaryFileCounter{0};

void appendU16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xffU));
}
void appendU32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>((value >> (8U * i)) & 0xffU));
}
void appendU64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) out.push_back(static_cast<std::uint8_t>((value >> (8U * i)) & 0xffU));
}

std::uint16_t readU16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[1]) << 8U);
}
std::uint32_t readU32(const std::uint8_t* p) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(p[i]) << (8U * i);
    return value;
}
std::uint64_t readU64(const std::uint8_t* p) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= static_cast<std::uint64_t>(p[i]) << (8U * i);
    return value;
}

std::int64_t readI64(const std::uint8_t* p) {
    const std::uint64_t raw = readU64(p);
    if (raw <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        return static_cast<std::int64_t>(raw);
    const std::uint64_t magnitude = (~raw) + 1U;
    if (magnitude == (std::uint64_t{1} << 63U))
        return std::numeric_limits<std::int64_t>::min();
    return -static_cast<std::int64_t>(magnitude);
}

std::uint32_t crc32(const std::uint8_t* data, std::size_t size) noexcept {
    std::uint32_t crc = 0xffffffffU;
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            const std::uint32_t mask = 0U - (crc & 1U);
            crc = (crc >> 1U) ^ (0xedb88320U & mask);
        }
    }
    return ~crc;
}

std::vector<std::uint8_t> encodePayload(const Chunk& chunk) {
    std::vector<std::uint8_t> payload;
    payload.reserve(kPayloadSize);
    for (const auto id : chunk.blocks()) {
        const auto raw = static_cast<std::uint16_t>(id);
        appendU16(payload, raw);
    }
    return payload;
}

std::vector<std::uint8_t> encodeHeader(ChunkCoord coordinate, std::uint64_t seed,
                                       std::uint32_t generatorVersion, std::uint32_t checksum) {
    std::vector<std::uint8_t> header;
    header.reserve(kHeaderSize);
    header.insert(header.end(), kMagic.begin(), kMagic.end());
    appendU16(header, kFormatVersion);
    appendU16(header, kHeaderSize);
    appendU64(header, static_cast<std::uint64_t>(coordinate.x));
    appendU64(header, static_cast<std::uint64_t>(coordinate.y));
    appendU64(header, static_cast<std::uint64_t>(coordinate.z));
    header.push_back(static_cast<std::uint8_t>(kChunkSize));
    header.push_back(static_cast<std::uint8_t>(kChunkSize));
    header.push_back(static_cast<std::uint8_t>(kChunkSize));
    header.push_back(1U); // block encoding: little-endian uint16 IDs
    appendU64(header, seed);
    appendU32(header, generatorVersion);
    appendU32(header, kPayloadSize);
    appendU32(header, checksum);
    return header;
}

std::string coordString(ChunkCoord c) {
    std::ostringstream out;
    out << '(' << c.x << ',' << c.y << ',' << c.z << ')';
    return out.str();
}

} // namespace

ChunkStorage::ChunkStorage(std::filesystem::path root, std::uint64_t worldSeed,
                           std::uint32_t generatorVersion)
    : root_(std::move(root)), worldSeed_(worldSeed), generatorVersion_(generatorVersion) {
    if (root_.empty()) {
        throw std::invalid_argument("chunk storage root cannot be empty");
    }
    if (generatorVersion_ != WorldConfig::kGeneratorVersion) {
        throw std::invalid_argument("ChunkStorage generator version must match the compiled generator version");
    }
}

std::filesystem::path ChunkStorage::chunkPath(ChunkCoord coordinate) const {
    // Refuse chunk coordinates whose voxels cannot be represented by int64 world positions.
    (void)worldCoordinate(coordinate.x, 0);
    (void)worldCoordinate(coordinate.y, 0);
    (void)worldCoordinate(coordinate.z, 0);
    return root_ / "chunks" / std::to_string(coordinate.x) /
           std::to_string(coordinate.y) / (std::to_string(coordinate.z) + ".vxchunk");
}

void ChunkStorage::save(const Chunk& chunk) const {
    std::lock_guard<std::mutex> lock(mutex_);

    // Confirm this coordinate denotes a valid int64 world-space origin.
    (void)worldCoordinate(chunk.coordinate().x, 0);
    (void)worldCoordinate(chunk.coordinate().y, 0);
    (void)worldCoordinate(chunk.coordinate().z, 0);
    for (const auto id : chunk.blocks()) {
        if (!isKnownBlockId(id)) {
            throw std::invalid_argument("cannot save chunk containing an unknown block ID");
        }
    }
    const auto payload = encodePayload(chunk);
    const auto checksum = crc32(payload.data(), payload.size());
    const auto header = encodeHeader(chunk.coordinate(), worldSeed_, generatorVersion_, checksum);
    const auto destination = chunkPath(chunk.coordinate());

    std::error_code ec;
    std::filesystem::create_directories(destination.parent_path(), ec);
    if (ec) {
        throw std::system_error(ec, "creating chunk directory " + destination.parent_path().string());
    }

    // A unique temporary name avoids collisions between interrupted writes.
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    auto temporary = destination;
    temporary += ".tmp." + std::to_string(stamp) + "." +
                 std::to_string(gTemporaryFileCounter.fetch_add(1, std::memory_order_relaxed));

    try {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw std::runtime_error("could not open temporary chunk file for writing: " + temporary.string());
        }
        out.write(reinterpret_cast<const char*>(header.data()), static_cast<std::streamsize>(header.size()));
        out.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
        out.flush();
        if (!out) {
            throw std::runtime_error("failed while writing chunk file: " + temporary.string());
        }
        out.close();
        if (!out) {
            throw std::runtime_error("failed while closing chunk file: " + temporary.string());
        }

        // On the target Linux filesystem, rename within the same directory is
        // atomic. The old file remains intact if writing the temporary file fails.
        std::filesystem::rename(temporary, destination, ec);
        if (ec) {
            throw std::system_error(ec, "atomically replacing chunk file " + destination.string());
        }
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw;
    }
}

std::optional<Chunk> ChunkStorage::load(ChunkCoord expectedCoordinate) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto path = chunkPath(expectedCoordinate);

    std::error_code ec;
    const auto fileSize = std::filesystem::file_size(path, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        return std::nullopt;
    }
    if (ec) {
        throw std::system_error(ec, "checking chunk file " + path.string());
    }
    if (fileSize != static_cast<std::uintmax_t>(kHeaderSize) + kPayloadSize) {
        throw std::runtime_error("invalid chunk file size: " + path.string());
    }

    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("could not open chunk file: " + path.string());
    }

    std::array<std::uint8_t, kHeaderSize> header{};
    in.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
    if (in.gcount() != static_cast<std::streamsize>(header.size())) {
        throw std::runtime_error("truncated chunk header: " + path.string());
    }

    if (!std::equal(kMagic.begin(), kMagic.end(), header.begin())) {
        throw std::runtime_error("invalid chunk magic identifier: " + path.string());
    }
    const auto version = readU16(header.data() + 8);
    const auto headerSize = readU16(header.data() + 10);
    if (version != kFormatVersion || headerSize != kHeaderSize) {
        throw std::runtime_error("unsupported chunk format version/header size: " + path.string());
    }

    const ChunkCoord stored{
        readI64(header.data() + 12),
        readI64(header.data() + 20),
        readI64(header.data() + 28)
    };
    if (stored != expectedCoordinate) {
        throw std::runtime_error("chunk coordinate mismatch: expected " + coordString(expectedCoordinate) +
                                 ", file contains " + coordString(stored));
    }
    if (header[36] != kChunkSize || header[37] != kChunkSize || header[38] != kChunkSize || header[39] != 1U) {
        throw std::runtime_error("unsupported chunk dimensions or block encoding: " + path.string());
    }
    const auto storedSeed = readU64(header.data() + 40);
    if (storedSeed != worldSeed_) {
        throw std::runtime_error("chunk belongs to a different world seed: " + path.string());
    }
    const auto generatorVersion = readU32(header.data() + 48);
    if (generatorVersion != generatorVersion_) {
        throw std::runtime_error("chunk generator version does not match this world's generator version: " + path.string());
    }
    const auto payloadSize = readU32(header.data() + 52);
    const auto expectedChecksum = readU32(header.data() + 56);
    if (payloadSize != kPayloadSize) {
        throw std::runtime_error("unsupported chunk payload size: " + path.string());
    }

    std::vector<std::uint8_t> payload(payloadSize);
    in.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
    if (in.gcount() != static_cast<std::streamsize>(payload.size())) {
        throw std::runtime_error("truncated chunk payload: " + path.string());
    }
    if (in.peek() != std::char_traits<char>::eof()) {
        throw std::runtime_error("unexpected trailing bytes in chunk file: " + path.string());
    }
    if (crc32(payload.data(), payload.size()) != expectedChecksum) {
        throw std::runtime_error("chunk checksum mismatch: " + path.string());
    }

    Chunk chunk(expectedCoordinate);
    auto& blocks = chunk.blocksForStorage();
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        const auto raw = readU16(payload.data() + i * 2);
        const auto id = static_cast<BlockId>(raw);
        if (!isKnownBlockId(id)) {
            throw std::runtime_error("unknown block ID in chunk file: " + path.string());
        }
        blocks[i] = id;
    }
    return chunk;
}

} // namespace voxel_world
