#include "voxel_network/WorldService.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = std::filesystem::temp_directory_path() /
                      ("voxel-world-service-test-" + std::to_string(stamp));
    try {
        voxel_world::WorldConfig config;
        config.seed = 991827;
        voxel_world::Chunk expected;
        {
            voxel_network::WorldService service(root, config, 2);
            expected = service.getOrGenerate({-2, 1, -3});
            auto same = service.getOrGenerate({-2, 1, -3});
            require(same == expected, "world service cache returned different chunk data");
            const auto stats = service.stats();
            require(stats.generatedChunks == 1 && stats.cacheHits == 1,
                    "world service generation/cache counters are incorrect");
            const auto payload = voxel_network::WorldService::toNetworkPayload(expected);
            require(payload.coordinate[0] == -2 && payload.coordinate[1] == 1 &&
                    payload.coordinate[2] == -3,
                    "world service did not preserve the requested chunk coordinates");

            const auto originalBlock = expected.get(0, 0, 0);
            const auto replacement = originalBlock == voxel_world::BlockId::Air
                ? voxel_world::BlockId::Stone : voxel_world::BlockId::Air;
            std::string editError;
            const bool applied = service.applyBlockEdit(-32, 16, -48,
                originalBlock, replacement, editError);
            require(applied && editError.empty(),
                    "world service did not persist a valid compare-and-set edit");
            expected.set(0, 0, 0, replacement);
            require(!service.applyBlockEdit(-32, 16, -48,
                        originalBlock, voxel_world::BlockId::Crystal, editError),
                    "world service must reject a stale expected block value");
            require(editError.find("conflict") != std::string::npos,
                    "world service conflict must provide a useful error");
        }
        {
            voxel_network::WorldService reopened(root, config, 2);
            const auto loaded = reopened.getOrGenerate({-2, 1, -3});
            require(loaded == expected, "chunk changed after world service restart");
            const auto stats = reopened.stats();
            require(stats.loadedFromDisk == 1 && stats.generatedChunks == 0,
                    "world service did not load persisted chunk after restart");
        }
        // Network conversion must never serialise an invalid block identifier.
        voxel_world::Chunk invalidPayloadChunk({9, 9, 9});
        invalidPayloadChunk.blocksForStorage()[0] =
            static_cast<voxel_world::BlockId>(65535);
        bool invalidPayloadRejected = false;
        try { (void)voxel_network::WorldService::toNetworkPayload(invalidPayloadChunk); }
        catch (const std::runtime_error&) { invalidPayloadRejected = true; }
        require(invalidPayloadRejected,
                "world service must reject invalid block IDs before network serialization");

        auto incompatible = config;
        incompatible.seed += 1;
        bool rejected = false;
        try { voxel_network::WorldService wrongWorld(root, incompatible, 2); }
        catch (const std::runtime_error&) { rejected = true; }
        require(rejected, "world service must reject incompatible existing world settings");
    } catch (const std::exception& error) {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        std::cerr << "World service test failure: " << error.what() << '\n';
        return 1;
    }
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    std::cout << "All world service tests passed.\n";
    return 0;
}
