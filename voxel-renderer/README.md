# Voxel Renderer

A reusable C++17 OpenGL 3.3 core rendering library. It assumes an OpenGL context already exists and has been made current by the calling application. Window/context creation and destruction deliberately remain outside the library.

## Responsibility in the ecosystem

`voxel-renderer` is the low-level graphics layer. It provides shader handling, texture loading, vertex arrays, vertex/index buffers, camera support and drawing helpers. It does not know about chunks, terrain generation, block catalogues or network messages.

The integrated application creates the GLFW window/context, loads GLAD and then uses the renderer. The greedy mesher is in `voxel-client-server` and emits renderer-neutral `MeshData`; the application translates that CPU mesh into GPU buffers and draws it through this library.

## Dependencies

- CMake 3.20+ and a C++17 compiler.
- OpenGL development libraries.
- GLFW 3.4+.
- GLM.
- Python 3 and Jinja2 for GLAD 2 source generation.
- Git/network access on first configure to fetch pinned GLAD 2 v2.0.8 through CMake FetchContent.

GLAD is generated during configuration and loaded via `glfwGetProcAddress` after the GLFW context is current. `stb_image.h` and its implementation are already included under `third_party/stb_image/`; a fresh clone does not need the original development repository or `COPY_EXISTING_ASSETS.sh`.

## Build independently

From the monorepo root:

```bash
cmake -S voxel-renderer -B voxel-renderer/build -DCMAKE_BUILD_TYPE=Debug
cmake --build voxel-renderer/build --parallel
```

Run examples from the renderer directory:

```bash
cd voxel-renderer
./build/renderer_textured_quad
./build/renderer_textured_cube
```

The quad is the minimal texture/rendering smoke test. The cube exercises six independent faces, depth testing, back-face culling, perspective projection, per-face UVs and animated transforms. Both examples print OpenGL vendor/renderer/version and the selected GLFW platform. Press Escape to close.

## Build through the integrated workspace

The root build also builds the examples:

```bash
cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
cmake --build build-batch3 --parallel
./build-batch3/voxel-application/voxel_app --help
```

The separate `voxel_world_preview` target is the example that connects generator → greedy mesher → renderer. The renderer's own quad/cube examples do not use the terrain generator.

## Roadmap

Renderer roadmap items are tracked in [`../docs/ROADMAP.md`](../docs/ROADMAP.md). Upcoming ecosystem work will mainly exercise this library through chunk GPU mesh management, texture-atlas polish, and later rendering/performance profiling; the renderer remains independent of world-generation and networking concepts.
