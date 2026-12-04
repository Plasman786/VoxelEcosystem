#include "voxel_application/BlockTextureAtlas.hpp"
#include "voxel_application/MeshWorker.hpp"
#include "voxel_application/WorldCamera.hpp"

#include "voxel_renderer/Camera.hpp"
#include "voxel_world/Block.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <limits>
#include <cstdint>
#include <stdexcept>
#include <thread>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void waitForMesh(voxel_application::MeshWorker& worker,
                 voxel_application::MeshResult& result) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        auto results = worker.collectCompleted();
        if (!results.empty()) {
            result = std::move(results.front());
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    throw std::runtime_error("timed out waiting for asynchronous greedy mesh");
}


void testBlockCatalogueAtlasMapping() {
#ifndef VOXEL_APPLICATION_ASSET_DIR
#error VOXEL_APPLICATION_ASSET_DIR must be defined for graphics tests
#endif
#ifndef VOXEL_APPLICATION_BLOCK_CATALOGUE_PATH
#error VOXEL_APPLICATION_BLOCK_CATALOGUE_PATH must be defined for graphics tests
#endif
    const std::filesystem::path assetDirectory(VOXEL_APPLICATION_ASSET_DIR);
    const std::filesystem::path mappingPath = assetDirectory / "textures" / "atlas_mapping.json";
    const std::filesystem::path missingImagePath = assetDirectory / "textures" / "atlas_image_not_installed_for_tests.png";
    voxel_application::BlockTextureAtlas atlas(
        VOXEL_APPLICATION_BLOCK_CATALOGUE_PATH, mappingPath, missingImagePath);

    using voxel_meshing::FaceDirection;
    const auto grassTop = atlas.uvRect(voxel_world::BlockId::Grass, FaceDirection::PositiveY);
    const auto grassBottom = atlas.uvRect(voxel_world::BlockId::Grass, FaceDirection::NegativeY);
    const auto grassSide = atlas.uvRect(voxel_world::BlockId::Grass, FaceDirection::PositiveX);
    const auto stone = atlas.uvRect(voxel_world::BlockId::Stone, FaceDirection::PositiveY);

    require(grassTop.uMin != grassBottom.uMin || grassTop.vMin != grassBottom.vMin,
            "grass top and bottom must resolve to different atlas tiles");
    require(grassSide.uMin != grassTop.uMin,
            "grass side and top must resolve to different atlas columns");
    require(stone.uMin != grassTop.uMin || stone.vMin != grassTop.vMin,
            "stone must resolve to its own atlas tile");
    require(atlas.isTransparent(voxel_world::BlockId::Water),
            "catalogue water material must be classified as transparent");
    require(!atlas.isTransparent(voxel_world::BlockId::Stone),
            "stone must remain opaque");
    require(!atlas.hasTexture(),
            "missing optional PNG must leave the diagnostic material path available");
    require(atlas.columns() == 4 && atlas.rows() == 4,
            "default atlas mapping must expose a 4 by 4 grid");
}

void testCameraPositiveAndNegativeRebasing() {
    voxel_application::WorldCamera camera({0, 0, 0}, {15.0f, 8.0f, 8.0f});
    camera.processKeyboard(voxel_renderer::CameraMovement::Right, 0.25f);
    require(camera.chunkCoordinate().x == 1,
            "moving past the positive X boundary must increment the chunk coordinate");
    require(camera.localPosition().x > 0.0f && camera.localPosition().x < 1.0f,
            "positive X rebase must retain a small local position");

    camera.processKeyboard(voxel_renderer::CameraMovement::Left, 0.25f);
    require(camera.chunkCoordinate().x == 0,
            "moving back across the negative X boundary must restore the chunk coordinate");
    require(camera.localPosition().x > 14.0f && camera.localPosition().x < 16.0f,
            "negative X rebase must wrap the local position into the chunk");
}

void testCameraVerticalAndDepthRebasing() {
    voxel_application::WorldCamera camera({2, 3, 4}, {8.0f, 15.0f, 0.5f});
    camera.processKeyboard(voxel_renderer::CameraMovement::Up, 0.25f);
    require(camera.chunkCoordinate().y == 4 && camera.localPosition().y < 1.0f,
            "positive Y boundary crossing must rebase vertically");

    camera.processKeyboard(voxel_renderer::CameraMovement::Down, 0.25f);
    require(camera.chunkCoordinate().y == 3 && camera.localPosition().y > 14.0f,
            "negative Y boundary crossing must rebase vertically");

    camera.processKeyboard(voxel_renderer::CameraMovement::Forward, 0.25f);
    require(camera.chunkCoordinate().z == 3 && camera.localPosition().z > 14.0f,
            "forward movement along negative Z must rebase to the preceding chunk");
    camera.processKeyboard(voxel_renderer::CameraMovement::Backward, 0.25f);
    require(camera.chunkCoordinate().z == 4 && camera.localPosition().z < 1.0f,
            "backward movement along positive Z must rebase to the next chunk");
}


void testCameraRejectsVoxelWorldOverflow() {
    const auto maximumChunk = std::numeric_limits<std::int64_t>::max() /
                              voxel_world::kChunkSize;
    voxel_application::WorldCamera camera({maximumChunk, 0, 0},
                                           {15.0f, 8.0f, 8.0f});
    bool rejected = false;
    try {
        camera.processKeyboard(voxel_renderer::CameraMovement::Right, 0.25f);
    } catch (const std::overflow_error&) {
        rejected = true;
    }
    require(rejected,
            "camera must reject movement beyond the maximum representable voxel-world chunk");
}

void testMeshWorkerCreatesGreedyMesh() {
    voxel_application::MeshWorker worker(1);
    voxel_application::MeshJob job;
    job.chunk = voxel_world::Chunk({4, -2, 7});
    job.chunk.set(3, 4, 5, voxel_world::BlockId::Stone);
    job.revision = 9;
    worker.submit(std::move(job));

    voxel_application::MeshResult result;
    waitForMesh(worker, result);
    require(result.succeeded(), "worker should successfully mesh an isolated voxel");
    require(result.coordinate == voxel_world::ChunkCoord{4, -2, 7},
            "mesh result must preserve the requested chunk coordinate");
    require(result.revision == 9, "mesh result must preserve its revision number");
    require(result.mesh.quadCount() == 6,
            "isolated solid voxel should produce six greedy-mesh faces");
    worker.shutdown();
}

void testMeshWorkerUsesNeighbourSnapshots() {
    voxel_application::MeshWorker worker(1);
    voxel_application::MeshJob job;
    job.chunk = voxel_world::Chunk({0, 0, 0});
    job.chunk.set(15, 4, 5, voxel_world::BlockId::Stone);
    job.neighbours[1] = voxel_world::Chunk({1, 0, 0});
    job.neighbours[1]->set(0, 4, 5, voxel_world::BlockId::Stone);
    job.revision = 1;
    worker.submit(std::move(job));

    voxel_application::MeshResult result;
    waitForMesh(worker, result);
    require(result.succeeded(), "mesher should accept copied neighbour snapshots");
    require(result.mesh.quadCount() == 5,
            "shared opaque face between adjacent chunks should be culled");
    worker.shutdown();
}

} // namespace

int main() {
    try {
        testBlockCatalogueAtlasMapping();
        testCameraPositiveAndNegativeRebasing();
        testCameraVerticalAndDepthRebasing();
        testCameraRejectsVoxelWorldOverflow();
        testMeshWorkerCreatesGreedyMesh();
        testMeshWorkerUsesNeighbourSnapshots();
        std::cout << "All Stage 4B graphics/meshing tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Stage 4B graphics test failure: " << error.what() << '\n';
        return 1;
    }
}
