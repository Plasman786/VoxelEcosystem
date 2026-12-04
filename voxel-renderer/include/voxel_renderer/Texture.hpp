#pragma once

#include "voxel_renderer/GL.hpp"

#include <string>

namespace voxel_renderer {

class Texture {
public:
    explicit Texture(const std::string& imagePath, bool flipVertically = true);
    ~Texture();

    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    Texture(Texture&& other) noexcept;
    Texture& operator=(Texture&& other) noexcept;

    void bind(GLuint slot = 0) const noexcept;
    static void unbind() noexcept;

    int width() const noexcept { return width_; }
    int height() const noexcept { return height_; }
    GLuint id() const noexcept { return id_; }

private:
    GLuint id_{0};
    int width_{0};
    int height_{0};
};

} // namespace voxel_renderer
