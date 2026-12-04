#pragma once

#include "voxel_application/BlockTextureAtlas.hpp"
#include "voxel_application/ChunkGpuMesh.hpp"
#include "voxel_application/ChunkManager.hpp"
#include "voxel_application/MeshWorker.hpp"
#include "voxel_application/WorldCamera.hpp"

#include "voxel_renderer/Renderer.hpp"
#include "voxel_renderer/Shader.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace voxel_application {

class ChunkRenderManager {
public:
    ChunkRenderManager(MeshWorker& worker, const BlockTextureAtlas& atlas)
        : worker_(worker), atlas_(atlas) {}
    ~ChunkRenderManager();

    ChunkRenderManager(const ChunkRenderManager&) = delete;
    ChunkRenderManager& operator=(const ChunkRenderManager&) = delete;

    // Detects arrivals/removals, schedules background meshes, and accepts only
    // results whose revision still matches the current chunk neighbourhood.
    void update(const ChunkMap& loadedChunks);

    // Invalidates the edited chunk and only those face-neighbours whose shared
    // boundary may have changed visibility.
    void notifyBlockChanged(const std::array<std::int64_t, 3>& worldVoxel,
                            const ChunkMap& loadedChunks);

    void render(const WorldCamera& camera, float aspectRatio,
                const voxel_renderer::Renderer& renderer,
                const voxel_renderer::Shader& shader) const;

    // Must be called before destroying the OpenGL context.
    void clear() noexcept;

    std::size_t gpuMeshCount() const noexcept { return gpuMeshes_.size(); }
    std::size_t dirtyChunkCount() const noexcept { return dirty_.size(); }

private:
    static bool offsetCoordinate(voxel_world::ChunkCoord base, int dx, int dy, int dz,
                                 voxel_world::ChunkCoord& result) noexcept;
    static bool relativeCoordinate(std::int64_t coordinate, std::int64_t origin,
                                  std::int64_t& difference) noexcept;

    void markDirty(voxel_world::ChunkCoord coordinate);
    void markLoadedNeighboursDirty(voxel_world::ChunkCoord coordinate,
                                   const ChunkMap& loadedChunks);
    void synchroniseLoadedChunks(const ChunkMap& loadedChunks);
    void dispatchDirtyMeshes(const ChunkMap& loadedChunks);
    void collectMeshResults(const ChunkMap& loadedChunks);
    std::uint64_t nextRevision();

    MeshWorker& worker_;
    const BlockTextureAtlas& atlas_;
    std::unordered_set<voxel_world::ChunkCoord, voxel_world::ChunkCoordHash> knownLoaded_;
    std::unordered_set<voxel_world::ChunkCoord, voxel_world::ChunkCoordHash> dirty_;
    std::unordered_map<voxel_world::ChunkCoord, std::uint64_t,
                       voxel_world::ChunkCoordHash> revisions_;
    std::uint64_t revisionCounter_{};
    std::unordered_map<voxel_world::ChunkCoord, std::unique_ptr<ChunkGpuMesh>,
                       voxel_world::ChunkCoordHash> gpuMeshes_;
};

} // namespace voxel_application
