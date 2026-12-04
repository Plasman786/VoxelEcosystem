#pragma once

#include "voxel_application/BlockTextureAtlas.hpp"
#include "voxel_meshing/GreedyMesher.hpp"
#include "voxel_renderer/IndexBuffer.hpp"
#include "voxel_renderer/Renderer.hpp"
#include "voxel_renderer/Shader.hpp"
#include "voxel_renderer/VertexArray.hpp"
#include "voxel_renderer/VertexBuffer.hpp"

#include <cstddef>
#include <memory>

namespace voxel_application {

// Owns one chunk's GPU buffers. Construction and destruction must happen while
// the application's OpenGL context is current on the main render thread.
class ChunkGpuMesh {
public:
    ChunkGpuMesh(const voxel_meshing::MeshData& mesh,
                 const BlockTextureAtlas& atlas);
    ~ChunkGpuMesh() = default;

    ChunkGpuMesh(const ChunkGpuMesh&) = delete;
    ChunkGpuMesh& operator=(const ChunkGpuMesh&) = delete;
    ChunkGpuMesh(ChunkGpuMesh&&) noexcept = default;
    ChunkGpuMesh& operator=(ChunkGpuMesh&&) noexcept = default;

    void drawOpaque(const voxel_renderer::Renderer& renderer,
                    const voxel_renderer::Shader& shader) const noexcept;
    void drawTransparent(const voxel_renderer::Renderer& renderer,
                         const voxel_renderer::Shader& shader) const noexcept;

    std::size_t opaqueIndexCount() const noexcept { return opaqueIndexCount_; }
    std::size_t transparentIndexCount() const noexcept { return transparentIndexCount_; }
    std::size_t indexCount() const noexcept { return opaqueIndexCount_ + transparentIndexCount_; }

private:
    std::unique_ptr<voxel_renderer::VertexArray> vertexArray_;
    std::unique_ptr<voxel_renderer::VertexBuffer> vertexBuffer_;
    std::unique_ptr<voxel_renderer::IndexBuffer> opaqueIndexBuffer_;
    std::unique_ptr<voxel_renderer::IndexBuffer> transparentIndexBuffer_;
    std::size_t opaqueIndexCount_{};
    std::size_t transparentIndexCount_{};
};

} // namespace voxel_application
