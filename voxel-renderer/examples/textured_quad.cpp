#include "voxel_renderer/BufferLayout.hpp"
#include "voxel_renderer/Camera.hpp"
#include "voxel_renderer/IndexBuffer.hpp"
#include "voxel_renderer/Renderer.hpp"
#include "voxel_renderer/Shader.hpp"
#include "voxel_renderer/Texture.hpp"
#include "voxel_renderer/VertexArray.hpp"
#include "voxel_renderer/VertexBuffer.hpp"

#define GLFW_INCLUDE_NONE
#include "voxel_renderer/GL.hpp"
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

namespace {
void framebufferSizeCallback(GLFWwindow*, int width, int height) {
    glViewport(0, 0, width, height);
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

    GLFWwindow* window = glfwCreateWindow(960, 640, "Voxel Renderer - textured quad", nullptr, nullptr);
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
        std::cerr << "GLEW fallback initialisation failed: "
                  << reinterpret_cast<const char*>(glewGetErrorString(loaderStatus)) << '\n';
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    while (glGetError() != GL_NO_ERROR) {}
#else
    const int loadedVersion = gladLoadGL(glfwGetProcAddress);
    if (loadedVersion == 0) {
        std::cerr << "GLAD 2 could not load OpenGL entry points for the current context\n";
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    std::cout << "GLAD loaded OpenGL " << GLAD_VERSION_MAJOR(loadedVersion)
              << '.' << GLAD_VERSION_MINOR(loadedVersion) << '\n';
#endif

    try {
        const auto info = voxel_renderer::Renderer::graphicsInfo();
        std::cout << "OpenGL vendor:   " << info.vendor << '\n'
                  << "OpenGL renderer: " << info.renderer << '\n'
                  << "OpenGL version:  " << info.version << '\n';
#if GLFW_VERSION_MAJOR > 3 || (GLFW_VERSION_MAJOR == 3 && GLFW_VERSION_MINOR >= 4)
        const int platform = glfwGetPlatform();
        if (platform == GLFW_PLATFORM_WAYLAND) std::cout << "GLFW platform: Wayland\n";
        else if (platform == GLFW_PLATFORM_X11) std::cout << "GLFW platform: X11\n";
        else std::cout << "GLFW platform: " << platform << '\n';
#else
        std::cout << "GLFW platform: runtime query requires GLFW 3.4\n";
#endif
        if (info.majorVersion < 3 || (info.majorVersion == 3 && info.minorVersion < 3)) {
            throw std::runtime_error("OpenGL 3.3 or newer is required");
        }
    } catch (const std::exception& error) {
        std::cerr << "Graphics diagnostics failed: " << error.what() << '\n';
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    int exitCode = 0;
    try {
        {
            const std::array<float, 20> vertices{{
                -1.0f, -1.0f, 0.0f, 0.0f, 0.0f,
                 1.0f, -1.0f, 0.0f, 1.0f, 0.0f,
                 1.0f,  1.0f, 0.0f, 1.0f, 1.0f,
                -1.0f,  1.0f, 0.0f, 0.0f, 1.0f
            }};
            const std::array<std::uint32_t, 6> indices{{0, 1, 2, 2, 3, 0}};

            voxel_renderer::VertexArray vertexArray;
            voxel_renderer::VertexBuffer vertexBuffer(vertices.data(), sizeof(vertices));
            voxel_renderer::BufferLayout layout;
            layout.addFloat(3);
            layout.addFloat(2);
            vertexArray.addVertexBuffer(vertexBuffer, layout);
            voxel_renderer::IndexBuffer indexBuffer(indices.data(), indices.size());

            const std::string assetRoot = VOXEL_RENDERER_ASSET_DIR;
            voxel_renderer::Shader shader(assetRoot + "/shaders/basic.shader");
            voxel_renderer::Texture texture(assetRoot + "/textures/checkerboard.ppm");
            voxel_renderer::Renderer renderer;
            voxel_renderer::Camera camera({0.0f, 0.0f, 3.0f});
            renderer.setClearColor(0.08f, 0.09f, 0.12f, 1.0f);
            glEnable(GL_DEPTH_TEST);
            shader.setInt("u_Texture", 0);

            while (glfwWindowShouldClose(window) == GLFW_FALSE) {
                if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
                    glfwSetWindowShouldClose(window, GLFW_TRUE);

                int width = 0;
                int height = 0;
                glfwGetFramebufferSize(window, &width, &height);
                if (height == 0 || width == 0) {
                    glfwWaitEvents();
                    continue;
                }
                glViewport(0, 0, width, height);

                const float time = static_cast<float>(glfwGetTime());
                const glm::mat4 model = glm::rotate(glm::mat4(1.0f), time * 0.35f,
                                                    glm::vec3(0.0f, 0.0f, 1.0f));
                const glm::mat4 view = camera.viewMatrix();
                const glm::mat4 projection = camera.projectionMatrix(
                    static_cast<float>(width) / static_cast<float>(height));
                const glm::mat4 mvp = projection * view * model;

                renderer.clear();
                shader.setMat4("u_MVP", mvp);
                texture.bind(0);
                renderer.drawIndexed(vertexArray, indexBuffer, shader);
                glfwSwapBuffers(window);
                glfwPollEvents();
            }
        } // OpenGL resources are destroyed while the context is still current.
    } catch (const std::exception& error) {
        std::cerr << "Renderer example failed: " << error.what() << '\n';
        exitCode = 1;
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return exitCode;
}
