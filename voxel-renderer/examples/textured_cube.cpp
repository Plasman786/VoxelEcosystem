#include "voxel_renderer/BufferLayout.hpp"
#include "voxel_renderer/Camera.hpp"
#include "voxel_renderer/GL.hpp"
#include "voxel_renderer/IndexBuffer.hpp"
#include "voxel_renderer/Renderer.hpp"
#include "voxel_renderer/Shader.hpp"
#include "voxel_renderer/Texture.hpp"
#include "voxel_renderer/VertexArray.hpp"
#include "voxel_renderer/VertexBuffer.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

namespace {
const char* glfwPlatformName() noexcept {
    switch (glfwGetPlatform()) {
    case GLFW_PLATFORM_WAYLAND: return "Wayland";
    case GLFW_PLATFORM_X11: return "X11";
    case GLFW_PLATFORM_WIN32: return "Win32";
    case GLFW_PLATFORM_COCOA: return "Cocoa";
    case GLFW_PLATFORM_NULL: return "Null";
    default: return "Unknown";
    }
}

struct Vertex {
    float x;
    float y;
    float z;
    float u;
    float v;
};

void framebufferSizeCallback(GLFWwindow*, int width, int height) {
    glViewport(0, 0, width, height);
}

void appendFace(std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices,
                const std::array<glm::vec3, 4>& corners) {
    const std::array<glm::vec2, 4> uv{{
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}
    }};
    const auto base = static_cast<std::uint32_t>(vertices.size());
    for (std::size_t i = 0; i < corners.size(); ++i) {
        vertices.push_back({corners[i].x, corners[i].y, corners[i].z, uv[i].x, uv[i].y});
    }
    indices.insert(indices.end(), {base, base + 1U, base + 2U,
                                   base + 2U, base + 3U, base});
}

void buildCube(std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices) {
    const float n = -1.0f;
    const float p = 1.0f;
    // Each face has four independent vertices so the texture coordinates and
    // normals can be changed per face later without sharing incompatible data.
    appendFace(vertices, indices, {{{n,n,p}, {p,n,p}, {p,p,p}, {n,p,p}}}); // +Z
    appendFace(vertices, indices, {{{p,n,n}, {n,n,n}, {n,p,n}, {p,p,n}}}); // -Z
    appendFace(vertices, indices, {{{n,n,n}, {n,n,p}, {n,p,p}, {n,p,n}}}); // -X
    appendFace(vertices, indices, {{{p,n,p}, {p,n,n}, {p,p,n}, {p,p,p}}}); // +X
    appendFace(vertices, indices, {{{n,p,p}, {p,p,p}, {p,p,n}, {n,p,n}}}); // +Y
    appendFace(vertices, indices, {{{n,n,n}, {p,n,n}, {p,n,p}, {n,n,p}}}); // -Y
}
}

int main() {
    if (glfwInit() != GLFW_TRUE) {
        std::cerr << "GLFW initialisation failed\n";
        return 1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(960, 720, "Voxel Renderer - textured 3D cube", nullptr, nullptr);
    if (window == nullptr) {
        std::cerr << "Could not create GLFW window\n";
        glfwTerminate();
        return 1;
    }

    glfwMakeContextCurrent(window);
    glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);
    glfwSwapInterval(1);

#ifdef VOXEL_RENDERER_GLEW_FALLBACK
    glewExperimental = GL_TRUE;
    const GLenum loaderStatus = glewInit();
    if (loaderStatus != GLEW_OK) {
        std::cerr << "GLEW initialisation failed: "
                  << reinterpret_cast<const char*>(glewGetErrorString(loaderStatus)) << '\n';
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    while (glGetError() != GL_NO_ERROR) {}
#else
    const int loadedVersion = gladLoadGL(glfwGetProcAddress);
    if (loadedVersion == 0) {
        std::cerr << "GLAD could not load OpenGL functions\n";
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
#endif

    int result = 0;
    try {
        const auto info = voxel_renderer::Renderer::graphicsInfo();
        std::cout << "OpenGL: " << info.version << " | " << info.renderer << '\n'
                  << "GLFW platform: " << glfwPlatformName() << '\n';

        std::vector<Vertex> vertices;
        std::vector<std::uint32_t> indices;
        vertices.reserve(24);
        indices.reserve(36);
        buildCube(vertices, indices);

        {
            voxel_renderer::VertexArray vertexArray;
            voxel_renderer::VertexBuffer vertexBuffer(vertices.data(), vertices.size() * sizeof(Vertex));
            voxel_renderer::BufferLayout layout;
            layout.addFloat(3);
            layout.addFloat(2);
            vertexArray.addVertexBuffer(vertexBuffer, layout);
            voxel_renderer::IndexBuffer indexBuffer(indices.data(), indices.size());
            const std::string assetRoot = VOXEL_RENDERER_ASSET_DIR;
            voxel_renderer::Shader shader(assetRoot + "/shaders/basic.shader");
            voxel_renderer::Texture texture(assetRoot + "/textures/checkerboard.ppm");
            voxel_renderer::Renderer renderer;
            voxel_renderer::Camera camera({0.0f, 0.0f, 4.2f});

            renderer.setClearColor(0.035f, 0.045f, 0.065f, 1.0f);
            glEnable(GL_DEPTH_TEST);
            glEnable(GL_CULL_FACE);
            glCullFace(GL_BACK);
            shader.setInt("u_Texture", 0);

            std::cout << "Rendering a textured 3D cube. Press Escape to close.\n";
            while (glfwWindowShouldClose(window) == GLFW_FALSE) {
                if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
                    glfwSetWindowShouldClose(window, GLFW_TRUE);
                }
                int width = 0;
                int height = 0;
                glfwGetFramebufferSize(window, &width, &height);
                if (width <= 0 || height <= 0) {
                    glfwWaitEvents();
                    continue;
                }
                glViewport(0, 0, width, height);
                const float time = static_cast<float>(glfwGetTime());
                const glm::mat4 model =
                    glm::rotate(glm::mat4(1.0f), time * 0.65f, glm::vec3(0.0f, 1.0f, 0.0f)) *
                    glm::rotate(glm::mat4(1.0f), time * 0.31f, glm::vec3(1.0f, 0.0f, 0.0f));
                const glm::mat4 view = camera.viewMatrix();
                const glm::mat4 projection = camera.projectionMatrix(
                    static_cast<float>(width) / static_cast<float>(height));
                shader.setMat4("u_MVP", projection * view * model);

                renderer.clear();
                texture.bind(0);
                renderer.drawIndexed(vertexArray, indexBuffer, shader);
                glfwSwapBuffers(window);
                glfwPollEvents();
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "Textured cube example failed: " << error.what() << '\n';
        result = 1;
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
