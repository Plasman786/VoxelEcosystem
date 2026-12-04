#include "voxel_application/ChunkGpuMesh.hpp"

#include "voxel_renderer/BufferLayout.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace voxel_application {
namespace {

struct DrawVertex {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
    float atlasUMin, atlasVMin, atlasUMax, atlasVMax;
    float blockId;
    float materialAlpha;
};

std::array<float, 3> normalFor(voxel_meshing::FaceDirection face) {
    using voxel_meshing::FaceDirection;
    switch (face) {
    case FaceDirection::NegativeX: return {{-1.0f, 0.0f, 0.0f}};
    case FaceDirection::PositiveX: return {{ 1.0f, 0.0f, 0.0f}};
    case FaceDirection::NegativeY: return {{0.0f, -1.0f, 0.0f}};
    case FaceDirection::PositiveY: return {{0.0f,  1.0f, 0.0f}};
    case FaceDirection::NegativeZ: return {{0.0f, 0.0f, -1.0f}};
    case FaceDirection::PositiveZ: return {{0.0f, 0.0f,  1.0f}};
    }
    throw std::logic_error("unknown greedy-mesh face direction");
}

} // namespace

ChunkGpuMesh::ChunkGpuMesh(const voxel_meshing::MeshData& mesh,
                           const BlockTextureAtlas& atlas) {
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        throw std::invalid_argument("cannot create a GPU mesh from empty geometry");
    }
    if (mesh.vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
        throw std::length_error("chunk mesh has too many vertices for 32-bit indices");
    }
    if ((mesh.vertices.size() % 4U) != 0U || (mesh.indices.size() % 6U) != 0U) {
        throw std::invalid_argument("greedy mesh must contain complete four-vertex/six-index quads");
    }

    std::vector<DrawVertex> vertices;
    vertices.reserve(mesh.vertices.size());
    for (const auto& vertex : mesh.vertices) {
        const auto normal = normalFor(vertex.face);
        const AtlasUvRect rectangle = atlas.uvRect(vertex.block, vertex.face);
        const float alpha = atlas.isTransparent(vertex.block) ? 0.58f : 1.0f;
        vertices.push_back({
            vertex.x, vertex.y, vertex.z,
            normal[0], normal[1], normal[2],
            vertex.u, vertex.v,
            rectangle.uMin, rectangle.vMin, rectangle.uMax, rectangle.vMax,
            static_cast<float>(static_cast<std::uint16_t>(vertex.block)),
            alpha
        });
    }

    std::vector<std::uint32_t> opaqueIndices;
    std::vector<std::uint32_t> transparentIndices;
    opaqueIndices.reserve(mesh.indices.size());
    transparentIndices.reserve(mesh.indices.size() / 8U);

    for (std::size_t index = 0; index < mesh.indices.size(); index += 6U) {
        const std::uint32_t first = mesh.indices[index];
        if (first >= vertices.size()) {
            throw std::invalid_argument("chunk mesh contains an out-of-range index");
        }
        const auto block = mesh.vertices[first].block;
        auto& destination = atlas.isTransparent(block) ? transparentIndices : opaqueIndices;
        for (std::size_t corner = 0; corner < 6U; ++corner) {
            const auto vertexIndex = mesh.indices[index + corner];
            if (vertexIndex >= vertices.size()) {
                throw std::invalid_argument("chunk mesh contains an out-of-range index");
            }
            destination.push_back(vertexIndex);
        }
    }

    vertexArray_ = std::make_unique<voxel_renderer::VertexArray>();
    vertexBuffer_ = std::make_unique<voxel_renderer::VertexBuffer>(
        vertices.data(), vertices.size() * sizeof(DrawVertex));

    voxel_renderer::BufferLayout layout;
    layout.addFloat(3); // position
    layout.addFloat(3); // face normal
    layout.addFloat(2); // repeating face-local UV coordinates
    layout.addFloat(4); // atlas UV rectangle
    layout.addFloat(1); // diagnostic block ID (used when atlas image is absent)
    layout.addFloat(1); // material alpha (water is translucent)
    vertexArray_->addVertexBuffer(*vertexBuffer_, layout);

    if (!opaqueIndices.empty()) {
        opaqueIndexCount_ = opaqueIndices.size();
        opaqueIndexBuffer_ = std::make_unique<voxel_renderer::IndexBuffer>(
            opaqueIndices.data(), opaqueIndices.size());
    }
    if (!transparentIndices.empty()) {
        transparentIndexCount_ = transparentIndices.size();
        transparentIndexBuffer_ = std::make_unique<voxel_renderer::IndexBuffer>(
            transparentIndices.data(), transparentIndices.size());
    }
}

void ChunkGpuMesh::drawOpaque(const voxel_renderer::Renderer& renderer,
                              const voxel_renderer::Shader& shader) const noexcept {
    if (opaqueIndexBuffer_) renderer.drawIndexed(*vertexArray_, *opaqueIndexBuffer_, shader);
}

void ChunkGpuMesh::drawTransparent(const voxel_renderer::Renderer& renderer,
                                   const voxel_renderer::Shader& shader) const noexcept {
    if (transparentIndexBuffer_) renderer.drawIndexed(*vertexArray_, *transparentIndexBuffer_, shader);
}

} // namespace voxel_application
