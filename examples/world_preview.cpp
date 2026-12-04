#include "voxel_meshing/GreedyMesher.hpp"
#include "voxel_renderer/BufferLayout.hpp"
#include "voxel_renderer/GL.hpp"
#include "voxel_renderer/IndexBuffer.hpp"
#include "voxel_renderer/Renderer.hpp"
#include "voxel_renderer/Shader.hpp"
#include "voxel_renderer/VertexArray.hpp"
#include "voxel_renderer/VertexBuffer.hpp"
#include "voxel_world/TerrainGenerator.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <cstdint>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <unordered_map>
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

struct DrawVertex {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
    float blockId;
};

void framebufferSizeCallback(GLFWwindow*, int width, int height) {
    glViewport(0, 0, width, height);
}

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

using ChunkMap = std::unordered_map<voxel_world::ChunkCoord, voxel_world::Chunk,
                                    voxel_world::ChunkCoordHash>;

// This deterministic sample region includes the full set of current prototype
// materials for seed 12345, while remaining small enough for an instant preview.
constexpr std::int64_t kPreviewCenterX = -1;
constexpr std::int64_t kPreviewCenterY = 2;
constexpr std::int64_t kPreviewCenterZ = -3;

const voxel_world::Chunk* findChunk(const ChunkMap& chunks, voxel_world::ChunkCoord coordinate) {
    const auto found = chunks.find(coordinate);
    return found == chunks.end() ? nullptr : &found->second;
}

void appendMesh(const voxel_meshing::MeshData& mesh, voxel_world::ChunkCoord coordinate,
                std::vector<DrawVertex>& vertices, std::vector<std::uint32_t>& indices) {
    if (mesh.vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()) -
                                   vertices.size()) {
        throw std::length_error("preview mesh exceeds 32-bit index range");
    }
    const auto base = static_cast<std::uint32_t>(vertices.size());
    const float originX = static_cast<float>(coordinate.x - kPreviewCenterX) *
                          static_cast<float>(voxel_world::kChunkSize) - 8.0f;
    const float originY = static_cast<float>(coordinate.y - kPreviewCenterY) *
                          static_cast<float>(voxel_world::kChunkSize) - 8.0f;
    const float originZ = static_cast<float>(coordinate.z - kPreviewCenterZ) *
                          static_cast<float>(voxel_world::kChunkSize) - 8.0f;

    for (const auto& vertex : mesh.vertices) {
        const auto normal = normalFor(vertex.face);
        vertices.push_back({
            vertex.x + originX, vertex.y + originY, vertex.z + originZ,
            normal[0], normal[1], normal[2],
            vertex.u, vertex.v,
            static_cast<float>(static_cast<std::uint16_t>(vertex.block))
        });
    }
    for (const auto index : mesh.indices) {
        if (index > std::numeric_limits<std::uint32_t>::max() - base) {
            throw std::length_error("preview mesh index overflow");
        }
        indices.push_back(base + index);
    }
}

void buildPreviewWorld(const voxel_world::TerrainGenerator& generator,
                       std::vector<DrawVertex>& vertices,
                       std::vector<std::uint32_t>& indices) {
    ChunkMap chunks;
    chunks.reserve(27);
    for (std::int64_t x = kPreviewCenterX - 1; x <= kPreviewCenterX + 1; ++x) {
        for (std::int64_t y = kPreviewCenterY - 1; y <= kPreviewCenterY + 1; ++y) {
            for (std::int64_t z = kPreviewCenterZ - 1; z <= kPreviewCenterZ + 1; ++z) {
                const voxel_world::ChunkCoord coordinate{x, y, z};
                chunks.emplace(coordinate, generator.generateChunk(coordinate));
            }
        }
    }

    const voxel_meshing::GreedyMesher mesher;
    std::size_t quadCount = 0;
    for (std::int64_t x = kPreviewCenterX - 1; x <= kPreviewCenterX + 1; ++x) {
        for (std::int64_t y = kPreviewCenterY - 1; y <= kPreviewCenterY + 1; ++y) {
            for (std::int64_t z = kPreviewCenterZ - 1; z <= kPreviewCenterZ + 1; ++z) {
                const voxel_world::ChunkCoord coordinate{x, y, z};
                const auto* current = findChunk(chunks, coordinate);
                if (current == nullptr) throw std::logic_error("preview chunk map is incomplete");

                const voxel_meshing::ChunkNeighbours neighbours{
                    findChunk(chunks, {x - 1, y, z}),
                    findChunk(chunks, {x + 1, y, z}),
                    findChunk(chunks, {x, y - 1, z}),
                    findChunk(chunks, {x, y + 1, z}),
                    findChunk(chunks, {x, y, z - 1}),
                    findChunk(chunks, {x, y, z + 1})
                };
                const auto mesh = mesher.build(*current, neighbours);
                quadCount += mesh.quadCount();
                appendMesh(mesh, coordinate, vertices, indices);
            }
        }
    }

    std::cout << "Generated 27 chunks (3 x 3 x 3) around chunk ("
              << kPreviewCenterX << ',' << kPreviewCenterY << ',' << kPreviewCenterZ << ").\n"
              << "Greedy mesh: " << quadCount << " quads, " << vertices.size()
              << " vertices, " << indices.size() << " indices.\n";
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

    GLFWwindow* window = glfwCreateWindow(1280, 800,
        "Voxel World Preview - generator + greedy mesher + renderer", nullptr, nullptr);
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

    int exitCode = 0;
    try {
        const auto graphics = voxel_renderer::Renderer::graphicsInfo();
        std::cout << "OpenGL " << graphics.version << " | " << graphics.renderer << '\n'
                  << "GLFW platform: " << glfwPlatformName() << '\n';

        voxel_world::WorldConfig config;
        config.seed = 12345;
        const voxel_world::TerrainGenerator generator(config);
        std::vector<DrawVertex> vertices;
        std::vector<std::uint32_t> indices;
        buildPreviewWorld(generator, vertices, indices);
        if (vertices.empty() || indices.empty()) {
            throw std::runtime_error("generated preview region produced an empty mesh");
        }

        {
            voxel_renderer::VertexArray vertexArray;
            voxel_renderer::VertexBuffer vertexBuffer(vertices.data(), vertices.size() * sizeof(DrawVertex));
            voxel_renderer::BufferLayout layout;
            layout.addFloat(3); // position
            layout.addFloat(3); // face normal
            layout.addFloat(2); // tiled texture coordinates (reserved for atlas rendering)
            layout.addFloat(1); // block ID for the diagnostic material palette
            vertexArray.addVertexBuffer(vertexBuffer, layout);
            voxel_renderer::IndexBuffer indexBuffer(indices.data(), indices.size());
            voxel_renderer::Shader shader("examples/world_preview.shader");
            voxel_renderer::Renderer renderer;
            renderer.setClearColor(0.035f, 0.045f, 0.065f, 1.0f);
            glEnable(GL_DEPTH_TEST);
            glEnable(GL_CULL_FACE);
            glCullFace(GL_BACK);

            const glm::vec3 cameraPosition(55.0f, 39.0f, 62.0f);
            const glm::mat4 view = glm::lookAt(cameraPosition, glm::vec3(0.0f),
                                               glm::vec3(0.0f, 1.0f, 0.0f));
            std::cout << "Rendering generated voxel terrain. Press Escape to close.\n";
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
                const glm::mat4 model = glm::rotate(glm::mat4(1.0f), time * 0.12f,
                                                    glm::vec3(0.0f, 1.0f, 0.0f));
                const glm::mat4 projection = glm::perspective(
                    glm::radians(48.0f), static_cast<float>(width) / static_cast<float>(height),
                    0.1f, 250.0f);
                shader.setMat4("u_Model", model);
                shader.setMat4("u_MVP", projection * view * model);
                renderer.clear();
                renderer.drawIndexed(vertexArray, indexBuffer, shader);
                glfwSwapBuffers(window);
                glfwPollEvents();
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "Voxel world preview failed: " << error.what() << '\n';
        exitCode = 1;
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return exitCode;
}
