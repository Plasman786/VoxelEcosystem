#pragma once

#include <glm/mat4x4.hpp>

#include <string>
#include <unordered_map>

namespace voxel_renderer {

class Shader {
public:
    explicit Shader(const std::string& combinedShaderPath);
    ~Shader();

    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    Shader(Shader&& other) noexcept;
    Shader& operator=(Shader&& other) noexcept;

    void bind() const noexcept;
    static void unbind() noexcept;

    void setInt(const std::string& name, int value) const;
    void setFloat(const std::string& name, float value) const;
    void setVec4(const std::string& name, float x, float y, float z, float w) const;
    void setMat4(const std::string& name, const glm::mat4& matrix) const;

    unsigned int id() const noexcept { return programId_; }

private:
    struct ProgramSource {
        std::string vertex;
        std::string fragment;
    };

    static ProgramSource parse(const std::string& path);
    static unsigned int compile(unsigned int shaderType, const std::string& source,
                                const std::string& debugName);
    static unsigned int link(unsigned int vertexShader, unsigned int fragmentShader,
                             const std::string& debugName);
    int uniformLocation(const std::string& name) const;

    unsigned int programId_{0};
    mutable std::unordered_map<std::string, int> uniformCache_;
};

} // namespace voxel_renderer
