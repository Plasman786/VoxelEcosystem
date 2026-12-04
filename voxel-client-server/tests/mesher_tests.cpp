#include "voxel_meshing/GreedyMesher.hpp"
#include "voxel_world/TerrainGenerator.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

using voxel_world::BlockId;
using voxel_world::Chunk;
using voxel_meshing::ChunkNeighbours;
using voxel_meshing::GreedyMesher;

std::size_t naiveVisibleFaceCount(const Chunk& chunk, const ChunkNeighbours& n = {}) {
    std::size_t visible = 0;
    for (std::int32_t x = 0; x < voxel_world::kChunkSize; ++x) {
        for (std::int32_t y = 0; y < voxel_world::kChunkSize; ++y) {
            for (std::int32_t z = 0; z < voxel_world::kChunkSize; ++z) {
                const BlockId current = chunk.get(x, y, z);
                if (!voxel_world::isRenderable(current)) continue;
                const std::array<BlockId, 6> adjacent{{
                    x > 0 ? chunk.get(x - 1, y, z) :
                        (n.negativeX ? n.negativeX->get(voxel_world::kChunkSize - 1, y, z) : BlockId::Air),
                    x + 1 < voxel_world::kChunkSize ? chunk.get(x + 1, y, z) :
                        (n.positiveX ? n.positiveX->get(0, y, z) : BlockId::Air),
                    y > 0 ? chunk.get(x, y - 1, z) :
                        (n.negativeY ? n.negativeY->get(x, voxel_world::kChunkSize - 1, z) : BlockId::Air),
                    y + 1 < voxel_world::kChunkSize ? chunk.get(x, y + 1, z) :
                        (n.positiveY ? n.positiveY->get(x, 0, z) : BlockId::Air),
                    z > 0 ? chunk.get(x, y, z - 1) :
                        (n.negativeZ ? n.negativeZ->get(x, y, voxel_world::kChunkSize - 1) : BlockId::Air),
                    z + 1 < voxel_world::kChunkSize ? chunk.get(x, y, z + 1) :
                        (n.positiveZ ? n.positiveZ->get(x, y, 0) : BlockId::Air)
                }};
                for (const auto other : adjacent) {
                    const bool faceVisible = current == BlockId::Water
                        ? other == BlockId::Air
                        : (other == BlockId::Air || other == BlockId::Water);
                    if (faceVisible) ++visible;
                }
            }
        }
    }
    return visible;
}

void testSingleVoxelProducesSixFaces() {
    Chunk chunk({0, 0, 0});
    chunk.set(3, 4, 5, BlockId::Stone);
    const auto mesh = GreedyMesher{}.build(chunk);
    require(mesh.quadCount() == 6, "one isolated solid voxel must produce six quads");
    require(mesh.vertices.size() == 24 && mesh.indices.size() == 36,
            "one isolated voxel must produce 24 vertices and 36 indices");
    require(std::abs(mesh.coveredFaceArea() - 6.0) < 1e-9,
            "one isolated voxel must have six square units of surface area");
}

void testQuadWindingPointsOutward() {
    Chunk chunk({0, 0, 0});
    chunk.set(3, 4, 5, BlockId::Stone);
    const auto mesh = GreedyMesher{}.build(chunk);
    require(mesh.vertices.size() == 24, "single voxel must create six four-vertex quads");
    for (std::size_t i = 0; i < mesh.vertices.size(); i += 4) {
        const auto& a = mesh.vertices[i];
        const auto& b = mesh.vertices[i + 1];
        const auto& c = mesh.vertices[i + 2];
        const double e1x = static_cast<double>(b.x - a.x);
        const double e1y = static_cast<double>(b.y - a.y);
        const double e1z = static_cast<double>(b.z - a.z);
        const double e2x = static_cast<double>(c.x - a.x);
        const double e2y = static_cast<double>(c.y - a.y);
        const double e2z = static_cast<double>(c.z - a.z);
        const double nx = e1y * e2z - e1z * e2y;
        const double ny = e1z * e2x - e1x * e2z;
        const double nz = e1x * e2y - e1y * e2x;
        double alignment = 0.0;
        switch (a.face) {
        case voxel_meshing::FaceDirection::NegativeX: alignment = -nx; break;
        case voxel_meshing::FaceDirection::PositiveX: alignment = nx; break;
        case voxel_meshing::FaceDirection::NegativeY: alignment = -ny; break;
        case voxel_meshing::FaceDirection::PositiveY: alignment = ny; break;
        case voxel_meshing::FaceDirection::NegativeZ: alignment = -nz; break;
        case voxel_meshing::FaceDirection::PositiveZ: alignment = nz; break;
        }
        require(alignment > 0.0, "quad winding must face outward for OpenGL back-face culling");
    }
}

void testIncorrectNeighbourCoordinateRejected() {
    Chunk source({0, 0, 0});
    Chunk wrong({2, 0, 0});
    ChunkNeighbours neighbours;
    neighbours.positiveX = &wrong;
    bool rejected = false;
    try { (void)GreedyMesher{}.build(source, neighbours); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "mesher must reject a neighbour pointer for the wrong coordinate");
}

void testFullChunkGreedilyMergesToSixQuads() {
    Chunk chunk({0, 0, 0});
    for (std::int32_t x = 0; x < voxel_world::kChunkSize; ++x)
        for (std::int32_t y = 0; y < voxel_world::kChunkSize; ++y)
            for (std::int32_t z = 0; z < voxel_world::kChunkSize; ++z)
                chunk.set(x, y, z, BlockId::Stone);

    const auto mesh = GreedyMesher{}.build(chunk);
    require(mesh.quadCount() == 6, "solid chunk without neighbours should merge to six quads");
    require(mesh.indices.size() == 36, "six merged quads should contain 36 indices");
    require(std::abs(mesh.coveredFaceArea() - 6.0 * 16.0 * 16.0) < 1e-9,
            "merged full-chunk surface area is incorrect");
}

void testAdjacentChunkHidesSharedFace() {
    Chunk left({0, 0, 0});
    Chunk right({1, 0, 0});
    for (std::int32_t x = 0; x < voxel_world::kChunkSize; ++x) {
        for (std::int32_t y = 0; y < voxel_world::kChunkSize; ++y) {
            for (std::int32_t z = 0; z < voxel_world::kChunkSize; ++z) {
                left.set(x, y, z, BlockId::Stone);
                right.set(x, y, z, BlockId::Stone);
            }
        }
    }
    ChunkNeighbours neighbours;
    neighbours.positiveX = &right;
    const auto mesh = GreedyMesher{}.build(left, neighbours);
    require(mesh.quadCount() == 5, "neighbouring solid chunk should hide one shared side");
    require(std::abs(mesh.coveredFaceArea() - 5.0 * 16.0 * 16.0) < 1e-9,
            "shared chunk boundary was counted as visible surface");
}

void testTwoBlocksMergeButKeepCorrectSurfaceArea() {
    Chunk chunk({0, 0, 0});
    chunk.set(4, 4, 4, BlockId::Stone);
    chunk.set(5, 4, 4, BlockId::Stone);
    const auto mesh = GreedyMesher{}.build(chunk);
    require(mesh.quadCount() == 6, "two adjacent same-material voxels should merge into six quads");
    require(std::abs(mesh.coveredFaceArea() - 10.0) < 1e-9,
            "two adjacent voxels should expose ten unit faces");
}

void testDifferentMaterialsDoNotMergeCoplanarFaces() {
    Chunk chunk({0, 0, 0});
    chunk.set(4, 4, 4, BlockId::Stone);
    chunk.set(5, 4, 4, BlockId::Basalt);
    const auto mesh = GreedyMesher{}.build(chunk);
    require(mesh.quadCount() > 6,
            "coplanar faces with different block IDs must not be greedily merged");
    require(std::abs(mesh.coveredFaceArea() - 10.0) < 1e-9,
            "different-material pair has incorrect exposed area");
}

void testWaterOnlyRendersAgainstAir() {
    Chunk chunk({0, 0, 0});
    chunk.set(1, 1, 1, BlockId::Water);
    const auto mesh = GreedyMesher{}.build(chunk);
    require(mesh.quadCount() == 6, "isolated water voxel should expose six faces");
    chunk.set(2, 1, 1, BlockId::Water);
    const auto joined = GreedyMesher{}.build(chunk);
    require(std::abs(joined.coveredFaceArea() - 10.0) < 1e-9,
            "adjacent water blocks should not expose their internal interface");
}

void testGeneratedChunkMeshAreaMatchesNaiveFaces() {
    voxel_world::WorldConfig config;
    config.seed = 20261127;
    voxel_world::TerrainGenerator generator(config);
    const auto center = generator.generateChunk({0, 0, 0});
    const auto nx = generator.generateChunk({-1, 0, 0});
    const auto px = generator.generateChunk({1, 0, 0});
    const auto ny = generator.generateChunk({0, -1, 0});
    const auto py = generator.generateChunk({0, 1, 0});
    const auto nz = generator.generateChunk({0, 0, -1});
    const auto pz = generator.generateChunk({0, 0, 1});
    ChunkNeighbours neighbours{&nx, &px, &ny, &py, &nz, &pz};
    const auto mesh = GreedyMesher{}.build(center, neighbours);
    const auto visibleUnitFaces = naiveVisibleFaceCount(center, neighbours);
    require(std::abs(mesh.coveredFaceArea() - static_cast<double>(visibleUnitFaces)) < 1e-9,
            "greedy rectangles must cover exactly the visible unit-face area");
    require(mesh.indices.size() == mesh.quadCount() * 6U,
            "greedy mesh index count must be six per quad");
    for (const auto index : mesh.indices) {
        require(index < mesh.vertices.size(), "mesh index references a missing vertex");
    }
}

} // namespace

int main() {
    try {
        testSingleVoxelProducesSixFaces();
        testQuadWindingPointsOutward();
        testIncorrectNeighbourCoordinateRejected();
        testFullChunkGreedilyMergesToSixQuads();
        testAdjacentChunkHidesSharedFace();
        testTwoBlocksMergeButKeepCorrectSurfaceArea();
        testDifferentMaterialsDoNotMergeCoplanarFaces();
        testWaterOnlyRendersAgainstAir();
        testGeneratedChunkMeshAreaMatchesNaiveFaces();
        std::cout << "All greedy mesher tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Greedy mesher test failure: " << error.what() << '\n';
        return 1;
    }
}
