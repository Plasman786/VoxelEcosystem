#include "voxel_renderer/Texture.hpp"

#include <stb_image.h>

#include <stdexcept>
#include <string>
#include <utility>

namespace voxel_renderer {

Texture::Texture(const std::string& imagePath, bool flipVertically) {
    stbi_set_flip_vertically_on_load(flipVertically ? 1 : 0);

    stbi_uc* pixels = stbi_load(imagePath.c_str(), &width_, &height_, nullptr, STBI_rgb_alpha);
    if (pixels == nullptr) {
        const char* reason = stbi_failure_reason();
        throw std::runtime_error("failed to load texture '" + imagePath + "': " +
                                 (reason != nullptr ? reason : "unknown image error"));
    }

    if (width_ <= 0 || height_ <= 0) {
        stbi_image_free(pixels);
        width_ = 0;
        height_ = 0;
        throw std::runtime_error("image has invalid dimensions: " + imagePath);
    }

    glGenTextures(1, &id_);
    if (id_ == 0) {
        stbi_image_free(pixels);
        throw std::runtime_error("OpenGL failed to allocate texture for: " + imagePath);
    }

    GLint previousUnpackAlignment = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousUnpackAlignment);
    glBindTexture(GL_TEXTURE_2D, id_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width_, height_, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, previousUnpackAlignment);
    stbi_image_free(pixels);

}

Texture::~Texture() { if (id_ != 0) glDeleteTextures(1, &id_); }

Texture::Texture(Texture&& other) noexcept
    : id_(std::exchange(other.id_, 0)), width_(std::exchange(other.width_, 0)),
      height_(std::exchange(other.height_, 0)) {}

Texture& Texture::operator=(Texture&& other) noexcept {
    if (this != &other) {
        if (id_ != 0) glDeleteTextures(1, &id_);
        id_ = std::exchange(other.id_, 0);
        width_ = std::exchange(other.width_, 0);
        height_ = std::exchange(other.height_, 0);
    }
    return *this;
}

void Texture::bind(GLuint slot) const noexcept {
    glActiveTexture(GL_TEXTURE0 + slot);
    glBindTexture(GL_TEXTURE_2D, id_);
}
void Texture::unbind() noexcept { glBindTexture(GL_TEXTURE_2D, 0); }

} // namespace voxel_renderer
