#include "voxel_renderer/Shader.hpp"

#include "voxel_renderer/GL.hpp"
#include <glm/gtc/type_ptr.hpp>

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace voxel_renderer {
namespace {

std::string readTextFile(const std::string& path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("could not open shader file: " + path);
    std::ostringstream contents;
    contents << input.rdbuf();
    if (input.bad()) throw std::runtime_error("error while reading shader file: " + path);
    return contents.str();
}

std::string shaderLog(GLuint shader) {
    GLint length = 0;
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
    if (length <= 1) return {};
    std::string log(static_cast<std::size_t>(length), '\0');
    GLsizei written = 0;
    glGetShaderInfoLog(shader, length, &written, log.data());
    log.resize(static_cast<std::size_t>(written));
    return log;
}

std::string programLog(GLuint program) {
    GLint length = 0;
    glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
    if (length <= 1) return {};
    std::string log(static_cast<std::size_t>(length), '\0');
    GLsizei written = 0;
    glGetProgramInfoLog(program, length, &written, log.data());
    log.resize(static_cast<std::size_t>(written));
    return log;
}

} // namespace

Shader::ProgramSource Shader::parse(const std::string& path) {
    const std::string contents = readTextFile(path);
    enum class Stage { None, Vertex, Fragment };
    Stage stage = Stage::None;
    ProgramSource result;
    std::istringstream input(contents);
    std::string line;
    bool sawVertex = false;
    bool sawFragment = false;

    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("#shader", 0) == 0) {
            if (line.find("vertex") != std::string::npos) {
                stage = Stage::Vertex;
                sawVertex = true;
            } else if (line.find("fragment") != std::string::npos) {
                stage = Stage::Fragment;
                sawFragment = true;
            } else {
                throw std::runtime_error("unknown shader stage marker in: " + path);
            }
            continue;
        }

        if (stage == Stage::Vertex) result.vertex += line + '\n';
        else if (stage == Stage::Fragment) result.fragment += line + '\n';
        else if (line.find_first_not_of(" \t\r\n") != std::string::npos) {
            throw std::runtime_error("shader source appears before the first #shader marker in: " + path);
        }
    }

    if (!sawVertex || !sawFragment || result.vertex.empty() || result.fragment.empty()) {
        throw std::runtime_error("combined shader must contain non-empty vertex and fragment stages: " + path);
    }
    return result;
}

unsigned int Shader::compile(unsigned int shaderType, const std::string& source,
                             const std::string& debugName) {
    const GLuint shader = glCreateShader(shaderType);
    if (shader == 0) throw std::runtime_error("OpenGL could not create shader: " + debugName);
    const char* sourcePointer = source.c_str();
    glShaderSource(shader, 1, &sourcePointer, nullptr);
    glCompileShader(shader);

    GLint success = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (success != GL_TRUE) {
        const auto log = shaderLog(shader);
        glDeleteShader(shader);
        throw std::runtime_error("shader compilation failed (" + debugName + "):\n" + log);
    }
    return shader;
}

unsigned int Shader::link(unsigned int vertexShader, unsigned int fragmentShader,
                          const std::string& debugName) {
    const GLuint program = glCreateProgram();
    if (program == 0) throw std::runtime_error("OpenGL could not create shader program: " + debugName);
    glAttachShader(program, vertexShader);
    glAttachShader(program, fragmentShader);
    glLinkProgram(program);

    GLint success = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &success);
    if (success != GL_TRUE) {
        const auto log = programLog(program);
        glDeleteProgram(program);
        throw std::runtime_error("shader program link failed (" + debugName + "):\n" + log);
    }
    return program;
}

Shader::Shader(const std::string& combinedShaderPath) {
    const auto source = parse(combinedShaderPath);
    GLuint vertex = 0;
    GLuint fragment = 0;
    try {
        vertex = compile(GL_VERTEX_SHADER, source.vertex, combinedShaderPath + " [vertex]");
        fragment = compile(GL_FRAGMENT_SHADER, source.fragment, combinedShaderPath + " [fragment]");
        programId_ = link(vertex, fragment, combinedShaderPath);
    } catch (...) {
        if (vertex != 0) glDeleteShader(vertex);
        if (fragment != 0) glDeleteShader(fragment);
        throw;
    }
    glDetachShader(programId_, vertex);
    glDetachShader(programId_, fragment);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
}

Shader::~Shader() { if (programId_ != 0) glDeleteProgram(programId_); }

Shader::Shader(Shader&& other) noexcept
    : programId_(std::exchange(other.programId_, 0)),
      uniformCache_(std::move(other.uniformCache_)) {}

Shader& Shader::operator=(Shader&& other) noexcept {
    if (this != &other) {
        if (programId_ != 0) glDeleteProgram(programId_);
        programId_ = std::exchange(other.programId_, 0);
        uniformCache_ = std::move(other.uniformCache_);
    }
    return *this;
}

void Shader::bind() const noexcept { glUseProgram(programId_); }
void Shader::unbind() noexcept { glUseProgram(0); }

int Shader::uniformLocation(const std::string& name) const {
    const auto found = uniformCache_.find(name);
    if (found != uniformCache_.end()) return found->second;
    const GLint location = glGetUniformLocation(programId_, name.c_str());
    if (location < 0) throw std::runtime_error("shader uniform not found or inactive: " + name);
    uniformCache_.emplace(name, location);
    return location;
}

void Shader::setInt(const std::string& name, int value) const {
    bind();
    glUniform1i(uniformLocation(name), value);
}
void Shader::setFloat(const std::string& name, float value) const {
    bind();
    glUniform1f(uniformLocation(name), value);
}
void Shader::setVec4(const std::string& name, float x, float y, float z, float w) const {
    bind();
    glUniform4f(uniformLocation(name), x, y, z, w);
}
void Shader::setMat4(const std::string& name, const glm::mat4& matrix) const {
    bind();
    glUniformMatrix4fv(uniformLocation(name), 1, GL_FALSE, glm::value_ptr(matrix));
}

} // namespace voxel_renderer
