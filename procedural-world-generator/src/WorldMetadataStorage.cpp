#include "voxel_world/WorldMetadataStorage.hpp"

#include <array>
#include <atomic>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <vector>
#include <utility>

namespace voxel_world {
namespace {

constexpr std::array<std::uint8_t, 8> kWorldMagic{{'V','X','W','R','L','D','0','2'}};
constexpr std::uint16_t kWorldFormatVersion = 2;
constexpr std::uint16_t kWorldMetadataSize = 124;
std::atomic<std::uint64_t> gMetadataTemporaryFileCounter{0};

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

std::uint64_t doubleBits(double value) {
    static_assert(sizeof(double) == sizeof(std::uint64_t), "world metadata requires 64-bit double");
    static_assert(std::numeric_limits<double>::is_iec559, "world metadata requires IEEE-754 double");
    std::uint64_t bits{};
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

double bitsDouble(std::uint64_t bits) {
    double value{};
    std::memcpy(&value, &bits, sizeof(value));
    if (!std::isfinite(value)) throw std::runtime_error("world metadata contains a non-finite floating-point value");
    return value;
}

std::vector<std::uint8_t> encode(const WorldConfig& config) {
    config.validate();
    std::vector<std::uint8_t> bytes;
    bytes.reserve(kWorldMetadataSize);
    bytes.insert(bytes.end(), kWorldMagic.begin(), kWorldMagic.end());
    appendU16(bytes, kWorldFormatVersion);
    appendU16(bytes, kWorldMetadataSize);
    appendU32(bytes, WorldConfig::kGeneratorVersion);
    appendU64(bytes, config.seed);
    for (const auto size : config.densityCellSizes) appendU64(bytes, static_cast<std::uint64_t>(size));
    for (const auto weight : config.densityWeights) appendU64(bytes, doubleBits(weight));
    appendU64(bytes, doubleBits(config.solidThreshold));
    appendU64(bytes, static_cast<std::uint64_t>(config.materialCellSize));
    appendU64(bytes, static_cast<std::uint64_t>(config.detailCellSize));
    appendU64(bytes, doubleBits(config.detailWeight));
    appendU32(bytes, crc32(bytes.data(), bytes.size()));
    if (bytes.size() != kWorldMetadataSize) throw std::logic_error("internal world metadata size mismatch");
    return bytes;
}

WorldConfig decode(const std::array<std::uint8_t, kWorldMetadataSize>& bytes) {
    if (!std::equal(kWorldMagic.begin(), kWorldMagic.end(), bytes.begin()))
        throw std::runtime_error("invalid world metadata magic identifier");
    if (readU16(bytes.data() + 8) != kWorldFormatVersion ||
        readU16(bytes.data() + 10) != kWorldMetadataSize)
        throw std::runtime_error("unsupported world metadata format version or size");
    if (readU32(bytes.data() + 12) != WorldConfig::kGeneratorVersion)
        throw std::runtime_error("world was created with an unsupported generator version");
    if (crc32(bytes.data(), kWorldMetadataSize - 4) != readU32(bytes.data() + kWorldMetadataSize - 4))
        throw std::runtime_error("world metadata checksum mismatch");

    WorldConfig config;
    config.seed = readU64(bytes.data() + 16);
    std::size_t offset = 24;
    for (auto& size : config.densityCellSizes) {
        const auto raw = readU64(bytes.data() + offset);
        if (raw > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            throw std::runtime_error("world metadata cell size is out of range");
        size = static_cast<std::int64_t>(raw);
        offset += 8;
    }
    for (auto& weight : config.densityWeights) {
        weight = bitsDouble(readU64(bytes.data() + offset));
        offset += 8;
    }
    config.solidThreshold = bitsDouble(readU64(bytes.data() + offset)); offset += 8;
    const auto materialSize = readU64(bytes.data() + offset); offset += 8;
    const auto detailSize = readU64(bytes.data() + offset); offset += 8;
    const auto detailWeight = bitsDouble(readU64(bytes.data() + offset));
    if (materialSize > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) ||
        detailSize > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        throw std::runtime_error("world metadata material/detail scale is out of range");
    config.materialCellSize = static_cast<std::int64_t>(materialSize);
    config.detailCellSize = static_cast<std::int64_t>(detailSize);
    config.detailWeight = detailWeight;
    config.validate();
    return config;
}

} // namespace

WorldMetadataStorage::WorldMetadataStorage(std::filesystem::path worldDirectory)
    : worldDirectory_(std::move(worldDirectory)) {
    if (worldDirectory_.empty()) throw std::invalid_argument("world directory cannot be empty");
}

std::filesystem::path WorldMetadataStorage::metadataPath() const {
    return worldDirectory_ / "world.vxworld";
}

void WorldMetadataStorage::save(const WorldConfig& config) const {
    const auto bytes = encode(config);
    std::error_code ec;
    std::filesystem::create_directories(worldDirectory_, ec);
    if (ec) throw std::system_error(ec, "creating world directory " + worldDirectory_.string());

    const auto destination = metadataPath();
    auto temporary = destination;
    temporary += ".tmp." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                 "." + std::to_string(gMetadataTemporaryFileCounter.fetch_add(1, std::memory_order_relaxed));

    try {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("could not open temporary world metadata file");
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) throw std::runtime_error("failed while writing world metadata");
        out.close();
        if (!out) throw std::runtime_error("failed while closing world metadata");
        std::filesystem::rename(temporary, destination, ec);
        if (ec) throw std::system_error(ec, "replacing world metadata file");
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw;
    }
}

std::optional<WorldConfig> WorldMetadataStorage::load() const {
    const auto path = metadataPath();
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec == std::errc::no_such_file_or_directory) return std::nullopt;
    if (ec) throw std::system_error(ec, "checking world metadata file");
    if (size != kWorldMetadataSize) throw std::runtime_error("invalid world metadata file size");

    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("could not open world metadata file");
    std::array<std::uint8_t, kWorldMetadataSize> bytes{};
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (in.gcount() != static_cast<std::streamsize>(bytes.size()))
        throw std::runtime_error("truncated world metadata file");
    return decode(bytes);
}

} // namespace voxel_world
