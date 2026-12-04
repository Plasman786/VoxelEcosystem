#pragma once

#include "voxel_meshing/GreedyMesher.hpp"
#include "voxel_renderer/Texture.hpp"
#include "voxel_world/Block.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

namespace voxel_application {

struct AtlasUvRect {
    float uMin{};
    float vMin{};
    float uMax{1.0f};
    float vMax{1.0f};
};

// Loads the shared block catalogue, maps its face texture names into a regular
// atlas grid, and optionally loads the atlas image. If the PNG is absent, the
// application can continue using its diagnostic material-colour shader path.
class BlockTextureAtlas {
public:
    BlockTextureAtlas(const std::filesystem::path& blockCataloguePath,
                      const std::filesystem::path& atlasMappingPath,
                      const std::filesystem::path& atlasImagePath);

    BlockTextureAtlas(const BlockTextureAtlas&) = delete;
    BlockTextureAtlas& operator=(const BlockTextureAtlas&) = delete;

    bool hasTexture() const noexcept { return static_cast<bool>(texture_); }
    int columns() const noexcept { return columns_; }
    int rows() const noexcept { return rows_; }
    const std::filesystem::path& imagePath() const noexcept { return imagePath_; }

    bool isTransparent(voxel_world::BlockId block) const;
    AtlasUvRect uvRect(voxel_world::BlockId block,
                       voxel_meshing::FaceDirection face) const;
    void bind(unsigned int slot = 0) const noexcept;

private:
    struct BlockMaterial {
        bool renderable{};
        bool transparent{};
        std::string name;
        std::string faceTextures[6];
    };

    struct TileCoordinate {
        int column{};
        int row{};
    };

    std::string textureFor(voxel_world::BlockId block,
                           voxel_meshing::FaceDirection face) const;

    std::filesystem::path imagePath_;
    int columns_{};
    int rows_{};
    int imageWidth_{};
    int imageHeight_{};
    std::unordered_map<std::uint16_t, BlockMaterial> materials_;
    std::unordered_map<std::string, TileCoordinate> tiles_;
    std::unique_ptr<voxel_renderer::Texture> texture_;
};

} // namespace voxel_application
