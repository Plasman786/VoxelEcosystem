#include "voxel_application/BlockTextureAtlas.hpp"
#include "voxel_application/BlockRaycaster.hpp"
#include "voxel_application/BlockSelectionRenderer.hpp"
#include "voxel_application/IWorldEditSource.hpp"
#include "voxel_application/ChunkManager.hpp"
#include "voxel_application/ChunkRenderManager.hpp"
#include "voxel_application/LocalWorldSource.hpp"
#include "voxel_application/RemoteWorldSource.hpp"
#include "voxel_application/MeshWorker.hpp"
#include "voxel_application/WorldCamera.hpp"

#include "voxel_renderer/GL.hpp"
#include "voxel_renderer/Renderer.hpp"
#include "voxel_renderer/Shader.hpp"

#include "voxel_world/TerrainGenerator.hpp"
#include "voxel_world/ChunkCoord.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace {

struct Options {
    std::string mode{"singleplayer"};
    std::filesystem::path worldDirectory{"./worlds/singleplayer"};
    std::optional<std::uint64_t> seed;
    int viewDistance{1};
    std::string serverHost;
    std::uint16_t serverPort{};
    bool serverSeen{false};
    bool worldSeen{false};
    bool seedSeen{false};
    bool help{false};
};

struct MouseState {
    voxel_application::WorldCamera* camera{};
    bool firstMovement{true};
    bool cursorCaptured{true};
    double lastX{};
    double lastY{};
};

struct SpawnLocation {
    voxel_world::ChunkCoord chunk;
    glm::vec3 localPosition;
};

SpawnLocation findAirSpawn(const voxel_world::WorldConfig& config) {
    // Find an actual air voxel near a convenient starting area. The camera is
    // free-flying, but starting inside an opaque voxel can hide the terrain
    // because the renderer uses back-face culling.
    const voxel_world::TerrainGenerator generator(config);
    constexpr std::int64_t baseX = 8;
    constexpr std::int64_t baseY = 24;
    constexpr std::int64_t baseZ = 40;
    constexpr int maximumSearchRadius = 16;

    for (int radius = 0; radius <= maximumSearchRadius; ++radius) {
        for (int dx = -radius; dx <= radius; ++dx) {
            for (int dy = -radius; dy <= radius; ++dy) {
                for (int dz = -radius; dz <= radius; ++dz) {
                    const int distance = std::abs(dx) + std::abs(dy) + std::abs(dz);
                    if (distance != radius) continue;

                    const auto worldX = baseX + dx;
                    const auto worldY = baseY + dy;
                    const auto worldZ = baseZ + dz;
                    if (generator.sampleBlock(worldX, worldY, worldZ) !=
                        voxel_world::BlockId::Air) {
                        continue;
                    }

                    const auto x = voxel_world::splitWorldCoordinate(worldX);
                    const auto y = voxel_world::splitWorldCoordinate(worldY);
                    const auto z = voxel_world::splitWorldCoordinate(worldZ);
                    return {
                        {x.chunk, y.chunk, z.chunk},
                        {static_cast<float>(x.local) + 0.5f,
                         static_cast<float>(y.local) + 0.5f,
                         static_cast<float>(z.local) + 0.5f}
                    };
                }
            }
        }
    }
    throw std::runtime_error("could not find an air voxel for the initial camera position");
}

std::uint64_t parseSeed(std::string_view text) {
    if (text.empty() || text.front() == '-') {
        throw std::invalid_argument("seed must be an unsigned 64-bit integer or 'random'");
    }
    std::uint64_t value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        throw std::invalid_argument("invalid seed: " + std::string(text));
    }
    return value;
}

std::pair<std::string, std::uint16_t> parseServerAddress(std::string_view text) {
    std::string_view host;
    std::string_view portText;

    if (!text.empty() && text.front() == '[') {
        const auto closingBracket = text.find(']');
        if (closingBracket == std::string_view::npos ||
            closingBracket + 1U >= text.size() || text[closingBracket + 1U] != ':') {
            throw std::invalid_argument(
                "IPv6 server addresses must use [address]:port syntax");
        }
        host = text.substr(1U, closingBracket - 1U);
        portText = text.substr(closingBracket + 2U);
    } else {
        const auto separator = text.rfind(':');
        if (separator == std::string_view::npos ||
            text.find(':') != separator) {
            throw std::invalid_argument(
                "server must be HOST:PORT (IPv6 addresses must be bracketed)");
        }
        host = text.substr(0U, separator);
        portText = text.substr(separator + 1U);
    }

    if (host.empty() || portText.empty()) {
        throw std::invalid_argument("server host and port cannot be empty");
    }
    unsigned int parsedPort{};
    const auto parsed = std::from_chars(
        portText.data(), portText.data() + portText.size(), parsedPort);
    if (parsed.ec != std::errc{} || parsed.ptr != portText.data() + portText.size() ||
        parsedPort == 0U || parsedPort > 65535U) {
        throw std::invalid_argument("server port must be an integer between 1 and 65535");
    }
    return {std::string(host), static_cast<std::uint16_t>(parsedPort)};
}

int parseViewDistance(std::string_view text) {
    int value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        throw std::invalid_argument("view distance must be an integer from 0 to " +
                                    std::to_string(voxel_application::ChunkManager::kMaximumViewDistance));
    }
    if (value < 0 || value > voxel_application::ChunkManager::kMaximumViewDistance) {
        throw std::invalid_argument("view distance must be between 0 and " +
                                    std::to_string(voxel_application::ChunkManager::kMaximumViewDistance));
    }
    return value;
}

Options parseOptions(int argc, char** argv) {
    Options options;
    bool modeSeen = false;
    bool viewDistanceSeen = false;

    for (int i = 1; i < argc; ++i) {
        const std::string argument(argv[i]);
        if (argument == "--help" || argument == "-h") {
            options.help = true;
        } else if (argument == "--mode") {
            if (modeSeen) throw std::invalid_argument("--mode may only be specified once");
            if (++i >= argc) throw std::invalid_argument("--mode requires a value");
            options.mode = argv[i];
            modeSeen = true;
        } else if (argument == "--world") {
            if (options.worldSeen) throw std::invalid_argument("--world may only be specified once");
            if (++i >= argc) throw std::invalid_argument("--world requires a directory");
            options.worldDirectory = argv[i];
            options.worldSeen = true;
        } else if (argument == "--seed") {
            if (options.seedSeen) throw std::invalid_argument("--seed may only be specified once");
            if (++i >= argc) throw std::invalid_argument("--seed requires a number or 'random'");
            const std::string value(argv[i]);
            if (value != "random") options.seed = parseSeed(value);
            options.seedSeen = true;
        } else if (argument == "--server") {
            if (options.serverSeen) throw std::invalid_argument("--server may only be specified once");
            if (++i >= argc) throw std::invalid_argument("--server requires HOST:PORT");
            const auto endpoint = parseServerAddress(argv[i]);
            options.serverHost = endpoint.first;
            options.serverPort = endpoint.second;
            options.serverSeen = true;
        } else if (argument == "--view-distance") {
            if (viewDistanceSeen) throw std::invalid_argument("--view-distance may only be specified once");
            if (++i >= argc) throw std::invalid_argument("--view-distance requires an integer");
            options.viewDistance = parseViewDistance(argv[i]);
            viewDistanceSeen = true;
        } else {
            throw std::invalid_argument("unknown argument: " + argument);
        }
    }
    return options;
}

void printUsage(const char* executable) {
    std::cout
        << "Usage: " << executable << " [options]\n\n"
        << "Graphical voxel application with local and remote world modes.\n\n"
        << "Options:\n"
        << "  --mode singleplayer   Use a local generated world (default)\n"
        << "  --mode client         Connect to a dedicated voxel server\n"
        << "  --world PATH          Local world directory\n"
        << "  --seed NUMBER         Set a new local world's 64-bit seed\n"
        << "  --seed random         Choose a random seed for a new local world\n"
        << "  --server HOST:PORT    Remote server endpoint (required in client mode)\n"
        << "  --view-distance N     Chunk radius in all 3 dimensions (0-4, default 1)\n"
        << "  --help                Show this help\n\n"
        << "Controls: WASD move, Space/Ctrl vertical movement, mouse look,\n"
        << "          left-click breaks, right-click places, 1-7 selects a block,\n"
        << "          F1 releases/captures the mouse, F11 maximise/restore,\n"
        << "          scroll zoom, Escape closes the application.\n"
        << "Remote mode currently uses a provisional starting position;\n"
        << "the server does not yet send formal world spawn metadata.\n";
}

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

void framebufferSizeCallback(GLFWwindow*, int width, int height) {
    if (width > 0 && height > 0) glViewport(0, 0, width, height);
}

void cursorPositionCallback(GLFWwindow* window, double x, double y) {
    auto* state = static_cast<MouseState*>(glfwGetWindowUserPointer(window));
    if (state == nullptr || state->camera == nullptr || !state->cursorCaptured) return;
    if (state->firstMovement) {
        state->lastX = x;
        state->lastY = y;
        state->firstMovement = false;
        return;
    }
    const float xOffset = static_cast<float>(x - state->lastX);
    const float yOffset = static_cast<float>(state->lastY - y);
    state->lastX = x;
    state->lastY = y;
    state->camera->processMouseMovement(xOffset, yOffset);
}

void scrollCallback(GLFWwindow* window, double, double yOffset) {
    auto* state = static_cast<MouseState*>(glfwGetWindowUserPointer(window));
    if (state != nullptr && state->camera != nullptr) {
        state->camera->processScroll(static_cast<float>(yOffset));
    }
}

void processKeyboard(GLFWwindow* window, voxel_application::WorldCamera& camera,
                     float deltaSeconds) {
    using voxel_renderer::CameraMovement;
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
        camera.processKeyboard(CameraMovement::Forward, deltaSeconds);
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
        camera.processKeyboard(CameraMovement::Backward, deltaSeconds);
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
        camera.processKeyboard(CameraMovement::Left, deltaSeconds);
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
        camera.processKeyboard(CameraMovement::Right, deltaSeconds);
    if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS)
        camera.processKeyboard(CameraMovement::Up, deltaSeconds);
    if (glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS)
        camera.processKeyboard(CameraMovement::Down, deltaSeconds);
    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        glfwSetWindowShouldClose(window, GLFW_TRUE);
}

int runGraphics(voxel_application::IWorldSource& worldSource,
                voxel_application::IWorldEditSource& editSource,
                const Options& options,
                const SpawnLocation& spawn,
                const std::string& worldDescription) {
    if (glfwInit() != GLFW_TRUE) {
        throw std::runtime_error("GLFW initialisation failed");
    }

    GLFWwindow* window = nullptr;
    try {
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
        glfwWindowHint(GLFW_DECORATED, GLFW_TRUE);
        window = glfwCreateWindow(1280, 800, "Voxel Application", nullptr, nullptr);
        if (window == nullptr) {
            throw std::runtime_error("could not create GLFW window");
        }
        glfwSetWindowSizeLimits(window, 800, 600, GLFW_DONT_CARE, GLFW_DONT_CARE);
        glfwMakeContextCurrent(window);
        glfwSwapInterval(1);

        const int loadedVersion = gladLoadGL(glfwGetProcAddress);
        if (loadedVersion == 0) {
            throw std::runtime_error("GLAD could not load OpenGL functions");
        }

        glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);
        int initialFramebufferWidth = 0;
        int initialFramebufferHeight = 0;
        glfwGetFramebufferSize(window, &initialFramebufferWidth, &initialFramebufferHeight);
        if (initialFramebufferWidth > 0 && initialFramebufferHeight > 0) {
            glViewport(0, 0, initialFramebufferWidth, initialFramebufferHeight);
        }
        int initialWindowWidth = 0;
        int initialWindowHeight = 0;
        glfwGetWindowSize(window, &initialWindowWidth, &initialWindowHeight);

        const auto graphics = voxel_renderer::Renderer::graphicsInfo();
        std::cout << "Voxel Application — Stage 4D\n"
                  << "OpenGL: " << graphics.version << " | " << graphics.renderer << '\n'
                  << "GLFW platform: " << glfwPlatformName() << '\n'
                  << "Window size: " << initialWindowWidth << 'x' << initialWindowHeight
                  << " | framebuffer: " << initialFramebufferWidth << 'x' << initialFramebufferHeight << '\n'
                  << worldDescription << '\n'
                  << "View distance: " << options.viewDistance << " (" 
                  << (2 * options.viewDistance + 1) * (2 * options.viewDistance + 1) *
                     (2 * options.viewDistance + 1) << " maximum chunks)\n";

        {
            voxel_renderer::Renderer renderer;
            renderer.setClearColor(0.035f, 0.045f, 0.065f, 1.0f);
            glEnable(GL_DEPTH_TEST);
            glEnable(GL_CULL_FACE);
            glCullFace(GL_BACK);

            const std::filesystem::path assetDirectory(VOXEL_APPLICATION_ASSET_DIR);
            const std::filesystem::path shaderPath = assetDirectory / "voxel_world.shader";
            const std::filesystem::path mappingPath = assetDirectory / "textures" / "atlas_mapping.json";
            const std::filesystem::path atlasImagePath = assetDirectory / "textures" / "blocks_atlas.png";
            voxel_application::BlockTextureAtlas atlas(
                VOXEL_APPLICATION_BLOCK_CATALOGUE_PATH, mappingPath, atlasImagePath);
            voxel_renderer::Shader shader(shaderPath.string());
            voxel_application::BlockSelectionRenderer selectionRenderer(
                (assetDirectory / "block_selection.shader").string());
            shader.bind();
            shader.setInt("u_BlockAtlas", 0);
            shader.setInt("u_UseAtlas", atlas.hasTexture() ? 1 : 0);
            if (atlas.hasTexture()) {
                std::cout << "Block texture atlas: " << atlasImagePath << " ("
                          << atlas.columns() << 'x' << atlas.rows() << " tiles)\n";
            } else {
                std::cout << "Block texture atlas not found at " << atlasImagePath
                          << "; using diagnostic material colours until blocks_atlas.png is installed.\n";
            }

            voxel_application::WorldCamera camera(spawn.chunk, spawn.localPosition);
            std::cout << "Camera spawn chunk: (" << spawn.chunk.x << ',' << spawn.chunk.y
                      << ',' << spawn.chunk.z << ") | local position: ("
                      << spawn.localPosition.x << ',' << spawn.localPosition.y << ','
                      << spawn.localPosition.z << ")\n";
            MouseState mouseState;
            mouseState.camera = &camera;
            glfwSetWindowUserPointer(window, &mouseState);
            glfwSetCursorPosCallback(window, cursorPositionCallback);
            glfwSetScrollCallback(window, scrollCallback);
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
            bool f1WasDown = false;
            bool f11WasDown = false;
            bool leftMouseWasDown = false;
            bool rightMouseWasDown = false;
            voxel_world::BlockId selectedBlock = voxel_world::BlockId::Stone;

            voxel_application::ChunkManager chunkManager(worldSource, 32, options.viewDistance);
            voxel_application::MeshWorker meshWorker(2);
            voxel_application::ChunkRenderManager renderManager(meshWorker, atlas);

            std::cout << "Controls: WASD move, Space/Ctrl vertical, mouse look, scroll zoom;\n"
                      << "Left click breaks, right click places, 1-7 selects a block;\n"
                      << "F1 releases/captures mouse, F11 maximises/restores, Escape closes.\n"
                      << (options.mode == "client"
                              ? "Connected to remote world; requesting chunks from server...\n"
                              : "Streaming locally generated chunks around the camera...\n");

            auto previousFrame = std::chrono::steady_clock::now();
            auto lastTitleUpdate = previousFrame;
            while (glfwWindowShouldClose(window) == GLFW_FALSE) {
                glfwPollEvents();
                const bool f1Down = glfwGetKey(window, GLFW_KEY_F1) == GLFW_PRESS;
                if (f1Down && !f1WasDown) {
                    mouseState.cursorCaptured = !mouseState.cursorCaptured;
                    mouseState.firstMovement = true;
                    glfwSetInputMode(window, GLFW_CURSOR,
                        mouseState.cursorCaptured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
                }
                f1WasDown = f1Down;

                const bool f11Down = glfwGetKey(window, GLFW_KEY_F11) == GLFW_PRESS;
                if (f11Down && !f11WasDown) {
                    if (glfwGetWindowAttrib(window, GLFW_MAXIMIZED) == GLFW_TRUE) {
                        glfwRestoreWindow(window);
                    } else {
                        glfwMaximizeWindow(window);
                    }
                }
                f11WasDown = f11Down;

                const auto now = std::chrono::steady_clock::now();
                const float deltaSeconds = std::chrono::duration<float>(now - previousFrame).count();
                previousFrame = now;

                processKeyboard(window, camera, deltaSeconds);
                chunkManager.update(camera.chunkCoordinate());

                // Apply completed edits only on the application thread. The
                // source emits success after local persistence or a server broadcast.
                for (const auto& editResult : editSource.collectCompletedBlockEdits()) {
                    if (!editResult.succeeded) {
                        std::cerr << "Block edit rejected: " << editResult.error << '\n';
                        continue;
                    }
                    if (chunkManager.applyBlockUpdate(
                            {{editResult.edit.x, editResult.edit.y, editResult.edit.z}},
                            editResult.edit.replacementBlock)) {
                        renderManager.notifyBlockChanged(
                            {{editResult.edit.x, editResult.edit.y, editResult.edit.z}},
                            chunkManager.loadedChunks());
                    }
                }

                for (int key = GLFW_KEY_1; key <= GLFW_KEY_7; ++key) {
                    if (glfwGetKey(window, key) == GLFW_PRESS) {
                        selectedBlock = static_cast<voxel_world::BlockId>(
                            static_cast<std::uint16_t>(key - GLFW_KEY_0));
                    }
                }

                const auto selectedHit = voxel_application::BlockRaycaster::cast(
                    camera.chunkCoordinate(), camera.localPosition(),
                    camera.rendererCamera().front(), chunkManager.loadedChunks(), 6.0f);
                const bool leftMouseDown =
                    glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
                const bool rightMouseDown =
                    glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
                const bool leftClicked = leftMouseDown && !leftMouseWasDown;
                const bool rightClicked = rightMouseDown && !rightMouseWasDown;
                leftMouseWasDown = leftMouseDown;
                rightMouseWasDown = rightMouseDown;

                if (mouseState.cursorCaptured && selectedHit.has_value() &&
                    selectedHit->faceNormal != glm::ivec3(0)) {
                    try {
                        if (leftClicked) {
                            editSource.requestBlockEdit({
                                selectedHit->voxel[0], selectedHit->voxel[1], selectedHit->voxel[2],
                                selectedHit->block, voxel_world::BlockId::Air});
                        } else if (rightClicked) {
                            const auto adjacentBlock = voxel_application::BlockRaycaster::blockAt(
                                selectedHit->adjacentVoxel, chunkManager.loadedChunks());
                            if (adjacentBlock.has_value() &&
                                *adjacentBlock == voxel_world::BlockId::Air) {
                                editSource.requestBlockEdit({
                                    selectedHit->adjacentVoxel[0],
                                    selectedHit->adjacentVoxel[1],
                                    selectedHit->adjacentVoxel[2],
                                    voxel_world::BlockId::Air, selectedBlock});
                            }
                        }
                    } catch (const std::exception& error) {
                        std::cerr << "Could not submit block edit: " << error.what() << '\n';
                    }
                }

                renderManager.update(chunkManager.loadedChunks());

                int width = 0;
                int height = 0;
                glfwGetFramebufferSize(window, &width, &height);
                if (width <= 0 || height <= 0) {
                    glfwWaitEventsTimeout(0.05);
                    continue;
                }
                // Always use framebuffer pixels, not logical window units. On
                // HiDPI/Wayland these dimensions can differ.
                glViewport(0, 0, width, height);
                atlas.bind(0);

                renderer.clear();
                const float aspectRatio = static_cast<float>(width) / static_cast<float>(height);
                renderManager.render(camera, aspectRatio, renderer, shader);
                selectionRenderer.render(selectedHit, camera, aspectRatio);
                glfwSwapBuffers(window);

                if (now - lastTitleUpdate >= std::chrono::milliseconds(500)) {
                    const std::string title = "Voxel Application | chunks " +
                        std::to_string(chunkManager.loadedCount()) + "/" +
                        std::to_string(chunkManager.requiredCount()) + " | meshes " +
                        std::to_string(renderManager.gpuMeshCount()) + " | failed chunks " +
                        std::to_string(chunkManager.failedCount()) + " | pending mesh jobs " +
                        std::to_string(meshWorker.queuedCount());
                    glfwSetWindowTitle(window, title.c_str());
                    lastTitleUpdate = now;
                }
            }

            // Stop CPU workers and release all GPU meshes before the context dies.
            meshWorker.shutdown();
            renderManager.clear();
        }

        glfwDestroyWindow(window);
        window = nullptr;
        glfwTerminate();
        return 0;
    } catch (...) {
        if (window != nullptr) glfwDestroyWindow(window);
        glfwTerminate();
        throw;
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        const Options options = parseOptions(argc, argv);
        if (options.help) {
            printUsage(argv[0]);
            return 0;
        }

        if (options.mode == "singleplayer") {
            if (options.serverSeen) {
                throw std::invalid_argument("--server is only valid with --mode client");
            }
            if (options.worldDirectory.empty()) {
                throw std::invalid_argument("world directory cannot be empty");
            }

            voxel_application::LocalWorldSource worldSource(options.worldDirectory, options.seed, 2);
            const SpawnLocation spawn = findAirSpawn(worldSource.config());
            const std::string description = "World seed: " +
                std::to_string(worldSource.config().seed);
            const int result = runGraphics(worldSource, worldSource, options, spawn, description);
            worldSource.shutdown();
            return result;
        }

        if (options.mode == "client") {
            if (!options.serverSeen) {
                throw std::invalid_argument("--mode client requires --server HOST:PORT");
            }
            if (options.worldSeen || options.seedSeen) {
                throw std::invalid_argument(
                    "--world and --seed are local single-player options; the server controls remote world data");
            }

            std::cout << "Connecting to voxel server " << options.serverHost << ':'
                      << options.serverPort << "...\n";
            voxel_application::RemoteWorldSource worldSource(
                options.serverHost, options.serverPort, "voxel-application");
            std::cout << "Connected. Assigned client ID: " << worldSource.clientId() << '\n';

            // The current protocol's Welcome message contains only a client ID.
            // Until a WorldInfo/spawn message is added, remote mode starts at
            // this conventional free-fly position.
            const SpawnLocation spawn{{0, 1, 2}, {8.5f, 8.5f, 8.5f}};
            const std::string description = "Remote server: " + options.serverHost + ':' +
                std::to_string(options.serverPort) + " | client ID: " +
                std::to_string(worldSource.clientId());
            const int result = runGraphics(worldSource, worldSource, options, spawn, description);
            worldSource.shutdown();
            return result;
        }

        throw std::invalid_argument("--mode must be either singleplayer or client");
    } catch (const std::exception& error) {
        std::cerr << "voxel_app: " << error.what() << '\n';
        return 1;
    }
}
