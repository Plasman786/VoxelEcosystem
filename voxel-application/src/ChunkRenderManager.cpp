#include "voxel_application/ChunkRenderManager.hpp"

#include "voxel_renderer/GL.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace voxel_application {

ChunkRenderManager::~ChunkRenderManager() { clear(); }

bool ChunkRenderManager::offsetCoordinate(voxel_world::ChunkCoord base,
                                          int dx, int dy, int dz,
                                          voxel_world::ChunkCoord& result) noexcept {
    const auto add = [](std::int64_t value, int offset, std::int64_t& output) noexcept {
        if ((offset > 0 && value > std::numeric_limits<std::int64_t>::max() - offset) ||
            (offset < 0 && value < std::numeric_limits<std::int64_t>::min() - offset)) {
            return false;
        }
        output = value + offset;
        return true;
    };
    return add(base.x, dx, result.x) && add(base.y, dy, result.y) &&
           add(base.z, dz, result.z);
}

bool ChunkRenderManager::relativeCoordinate(std::int64_t coordinate,
                                            std::int64_t origin,
                                            std::int64_t& difference) noexcept {
    if ((origin > 0 && coordinate < std::numeric_limits<std::int64_t>::min() + origin) ||
        (origin < 0 && coordinate > std::numeric_limits<std::int64_t>::max() + origin)) {
        return false;
    }
    difference = coordinate - origin;
    return true;
}

void ChunkRenderManager::markDirty(voxel_world::ChunkCoord coordinate) {
    dirty_.insert(coordinate);
}

void ChunkRenderManager::markLoadedNeighboursDirty(
    voxel_world::ChunkCoord coordinate, const ChunkMap& loadedChunks) {
    constexpr int offsets[6][3] = {
        {-1, 0, 0}, {1, 0, 0}, {0, -1, 0},
        {0, 1, 0}, {0, 0, -1}, {0, 0, 1}
    };
    for (const auto& offset : offsets) {
        voxel_world::ChunkCoord neighbour{};
        if (!offsetCoordinate(coordinate, offset[0], offset[1], offset[2], neighbour)) continue;
        if (loadedChunks.find(neighbour) != loadedChunks.end()) markDirty(neighbour);
    }
}

void ChunkRenderManager::synchroniseLoadedChunks(const ChunkMap& loadedChunks) {
    for (auto it = knownLoaded_.begin(); it != knownLoaded_.end();) {
        if (loadedChunks.find(*it) != loadedChunks.end()) {
            ++it;
            continue;
        }

        const auto removed = *it;
        gpuMeshes_.erase(removed);
        dirty_.erase(removed);
        revisions_.erase(removed); // invalidate any in-flight result
        it = knownLoaded_.erase(it);
        markLoadedNeighboursDirty(removed, loadedChunks);
    }

    for (const auto& entry : loadedChunks) {
        const auto inserted = knownLoaded_.insert(entry.first);
        if (inserted.second) {
            markDirty(entry.first);
            markLoadedNeighboursDirty(entry.first, loadedChunks);
        }
    }
}

std::uint64_t ChunkRenderManager::nextRevision() {
    if (revisionCounter_ == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("global mesh revision counter exhausted");
    }
    return ++revisionCounter_;
}

void ChunkRenderManager::dispatchDirtyMeshes(const ChunkMap& loadedChunks) {
    for (auto it = dirty_.begin(); it != dirty_.end();) {
        const auto coordinate = *it;
        const auto current = loadedChunks.find(coordinate);
        if (current == loadedChunks.end()) {
            it = dirty_.erase(it);
            continue;
        }

        MeshJob job;
        job.chunk = current->second;
        job.revision = nextRevision();
        revisions_[coordinate] = job.revision;

        constexpr int offsets[6][3] = {
            {-1, 0, 0}, {1, 0, 0}, {0, -1, 0},
            {0, 1, 0}, {0, 0, -1}, {0, 0, 1}
        };
        for (std::size_t i = 0; i < 6; ++i) {
            voxel_world::ChunkCoord neighbourCoordinate{};
            if (!offsetCoordinate(coordinate, offsets[i][0], offsets[i][1],
                                  offsets[i][2], neighbourCoordinate)) {
                continue;
            }
            const auto neighbour = loadedChunks.find(neighbourCoordinate);
            if (neighbour != loadedChunks.end()) {
                job.neighbours[i] = neighbour->second;
            }
        }

        try {
            worker_.submit(std::move(job));
            it = dirty_.erase(it);
        } catch (const std::exception& error) {
            std::cerr << "Could not submit mesh for chunk (" << coordinate.x << ','
                      << coordinate.y << ',' << coordinate.z << "): "
                      << error.what() << '\n';
            ++it;
            break;
        }
    }
}

void ChunkRenderManager::collectMeshResults(const ChunkMap& loadedChunks) {
    auto results = worker_.collectCompleted();
    for (auto& result : results) {
        const auto current = loadedChunks.find(result.coordinate);
        const auto revision = revisions_.find(result.coordinate);
        if (current == loadedChunks.end() || revision == revisions_.end() ||
            revision->second != result.revision) {
            continue; // chunk was unloaded or the neighbourhood changed
        }
        if (!result.succeeded()) {
            std::cerr << "Meshing failed for chunk (" << result.coordinate.x << ','
                      << result.coordinate.y << ',' << result.coordinate.z << "): "
                      << result.error << '\n';
            continue;
        }
        if (result.mesh.vertices.empty() || result.mesh.indices.empty()) {
            gpuMeshes_.erase(result.coordinate);
            continue;
        }

        try {
            // GPU objects are constructed only here, on the application thread.
            gpuMeshes_.insert_or_assign(result.coordinate,
                std::make_unique<ChunkGpuMesh>(result.mesh, atlas_));
        } catch (const std::exception& error) {
            std::cerr << "GPU mesh upload failed for chunk (" << result.coordinate.x << ','
                      << result.coordinate.y << ',' << result.coordinate.z << "): "
                      << error.what() << '\n';
        }
    }
}

void ChunkRenderManager::notifyBlockChanged(
    const std::array<std::int64_t, 3>& worldVoxel,
    const ChunkMap& loadedChunks) {
    const auto x = voxel_world::splitWorldCoordinate(worldVoxel[0]);
    const auto y = voxel_world::splitWorldCoordinate(worldVoxel[1]);
    const auto z = voxel_world::splitWorldCoordinate(worldVoxel[2]);
    const voxel_world::ChunkCoord coordinate{x.chunk, y.chunk, z.chunk};
    if (loadedChunks.find(coordinate) == loadedChunks.end()) return;
    markDirty(coordinate);

    const auto markNeighbour = [this, &coordinate, &loadedChunks](int dx, int dy, int dz) {
        voxel_world::ChunkCoord neighbour{};
        if (offsetCoordinate(coordinate, dx, dy, dz, neighbour) &&
            loadedChunks.find(neighbour) != loadedChunks.end()) {
            markDirty(neighbour);
        }
    };
    if (x.local == 0U) markNeighbour(-1, 0, 0);
    if (x.local == static_cast<std::uint8_t>(voxel_world::kChunkSize - 1)) markNeighbour(1, 0, 0);
    if (y.local == 0U) markNeighbour(0, -1, 0);
    if (y.local == static_cast<std::uint8_t>(voxel_world::kChunkSize - 1)) markNeighbour(0, 1, 0);
    if (z.local == 0U) markNeighbour(0, 0, -1);
    if (z.local == static_cast<std::uint8_t>(voxel_world::kChunkSize - 1)) markNeighbour(0, 0, 1);
}

void ChunkRenderManager::update(const ChunkMap& loadedChunks) {
    synchroniseLoadedChunks(loadedChunks);
    // Dispatch before collecting results so a just-invalidated old revision
    // cannot be accepted in the same frame.
    dispatchDirtyMeshes(loadedChunks);
    collectMeshResults(loadedChunks);
}

void ChunkRenderManager::render(const WorldCamera& camera, float aspectRatio,
                                const voxel_renderer::Renderer& renderer,
                                const voxel_renderer::Shader& shader) const {
    const auto origin = camera.chunkCoordinate();
    const auto view = camera.rendererCamera().viewMatrix();
    const auto projection = camera.rendererCamera().projectionMatrix(aspectRatio, 0.1f, 512.0f);
    const glm::vec3 cameraLocal = camera.localPosition();

    struct TransparentItem {
        const ChunkGpuMesh* mesh{};
        glm::vec3 translation{};
        float distanceSquared{};
    };
    std::vector<TransparentItem> transparent;
    transparent.reserve(gpuMeshes_.size());

    // Opaque geometry writes depth first. This also ensures that transparent
    // water behind opaque terrain is correctly hidden by the depth test.
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    for (const auto& entry : gpuMeshes_) {
        std::int64_t dx{};
        std::int64_t dy{};
        std::int64_t dz{};
        if (!relativeCoordinate(entry.first.x, origin.x, dx) ||
            !relativeCoordinate(entry.first.y, origin.y, dy) ||
            !relativeCoordinate(entry.first.z, origin.z, dz)) {
            continue;
        }
        if (dx < -8 || dx > 8 || dy < -8 || dy > 8 || dz < -8 || dz > 8) continue;

        const glm::vec3 translation(
            static_cast<float>(dx) * static_cast<float>(voxel_world::kChunkSize),
            static_cast<float>(dy) * static_cast<float>(voxel_world::kChunkSize),
            static_cast<float>(dz) * static_cast<float>(voxel_world::kChunkSize));
        const glm::mat4 model = glm::translate(glm::mat4(1.0f), translation);
        shader.setMat4("u_Model", model);
        shader.setMat4("u_MVP", projection * view * model);
        entry.second->drawOpaque(renderer, shader);

        if (entry.second->transparentIndexCount() != 0U) {
            const glm::vec3 centre = translation + glm::vec3(
                static_cast<float>(voxel_world::kChunkSize) * 0.5f);
            const glm::vec3 delta = centre - cameraLocal;
            transparent.push_back({entry.second.get(), translation,
                                   glm::dot(delta, delta)});
        }
    }

    // Sort transparent chunk meshes back-to-front. Water faces are kept in a
    // separate index buffer by ChunkGpuMesh, without changing the CPU mesher.
    std::sort(transparent.begin(), transparent.end(),
              [](const TransparentItem& a, const TransparentItem& b) {
                  return a.distanceSquared > b.distanceSquared;
              });
    if (!transparent.empty()) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        for (const auto& item : transparent) {
            const glm::mat4 model = glm::translate(glm::mat4(1.0f), item.translation);
            shader.setMat4("u_Model", model);
            shader.setMat4("u_MVP", projection * view * model);
            item.mesh->drawTransparent(renderer, shader);
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
}
void ChunkRenderManager::clear() noexcept {
    gpuMeshes_.clear();
    knownLoaded_.clear();
    dirty_.clear();
    revisions_.clear();
    revisionCounter_ = 0;
}

} // namespace voxel_application
