#pragma once

#include "voxel_application/BlockRaycaster.hpp"
#include "voxel_application/WorldCamera.hpp"
#include "voxel_renderer/Shader.hpp"

#include <optional>
#include <string>

#include <glad/gl.h>

namespace voxel_application {

// Draws a thin wireframe cube around the currently selected voxel. The mesh is
// independent of chunk meshes and is positioned relative to the camera's
// floating origin each frame.
class BlockSelectionRenderer {
public:
    explicit BlockSelectionRenderer(const std::string& shaderPath);
    ~BlockSelectionRenderer();

    BlockSelectionRenderer(const BlockSelectionRenderer&) = delete;
    BlockSelectionRenderer& operator=(const BlockSelectionRenderer&) = delete;

    void render(const std::optional<BlockHit>& hit,
                const WorldCamera& camera, float aspectRatio) const;

private:
    voxel_renderer::Shader shader_;
    GLuint vertexArray_{};
    GLuint vertexBuffer_{};
};

} // namespace voxel_application
