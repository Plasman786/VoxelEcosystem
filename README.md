# Voxel Ecosystem

A modular C++17 voxel-world technology project. The repository contains three separately buildable core projects and a graphical application that integrates them into a local single-player and loopback multiplayer prototype.

The project is organised as a **monorepo**. The generator owns the world types and block IDs used by meshing, networking and the application; the renderer remains a world-agnostic graphics library. The root CMake build connects the components and runs the integration test suite. The three core projects can also be built independently where supported.

## Project modules

| Module | Responsibility | Main output / public interface |
|---|---|---|
| [`voxel-renderer/`](voxel-renderer/README.md) | OpenGL 3.3 core rendering primitives: shader, texture, vertex array, vertex/index buffers, renderer and camera | `voxel_renderer` CMake library; textured quad and cube examples |
| [`procedural-world-generator/`](procedural-world-generator/README.md) | Deterministic 3D terrain generation, block/chunk/world types, world metadata and chunk persistence | `voxel_world` CMake library; `worldgen_cli`, `worldgen_profile` |
| [`voxel-client-server/`](voxel-client-server/README.md) | Versioned TCP protocol, asynchronous client/server transport, authoritative world service and renderer-neutral greedy mesher | Network, world-service and meshing libraries; server/client examples |
| [`voxel-application/`](voxel-application/README.md) | Integrates local/remote chunk sources, camera, chunk streaming, worker meshing, OpenGL rendering, raycasting and block editing | `voxel_app` graphical application |

The root `voxel_world_preview` executable is a small integration example: it generates a 3 × 3 × 3 sample region, meshes it and renders it. It is a visual smoke test, not a replacement for `voxel_app`.

## Current project state

**Stage 4D is implemented and manually verified on the development Ubuntu machine.** The complete root build succeeded, all ten CTest suites passed, and the two-client multiplayer check confirmed live block updates in both directions and persistence after restarting the server with the same world directory.

The application has also been launched successfully with OpenGL 4.6 on an AMD Radeon 840M under Wayland. The final texture atlas artwork is not included yet; while `blocks_atlas.png` is absent, the application uses diagnostic block colours.

See [`IMPLEMENTATION_STATUS.md`](IMPLEMENTATION_STATUS.md) for the validation record and [the roadmap](docs/ROADMAP.md) for planned work. The roadmap is a forward-looking plan, not a promise that every proposed feature is already implemented.

## Roadmap at a glance

| Stage | Focus | Status |
|---|---|---|
| 4D | Block raycasting, selection, local editing and authoritative multiplayer edits | Complete and manually verified |
| 4E | Player controller, gravity, jumping and voxel collision | Planned |
| 4F | Multiplayer spawn information and player-state synchronisation | Planned |
| 4G | Inventory, crafting and richer block behaviour | Planned |
| 4H | Server-side reach checks, permissions, authentication and reconnect reliability | Planned |
| 4I | Dedicated-server deployment and operations hardening | Planned |
| 5 | Profiling, performance, scale and world tooling | Exploratory |

Texture artwork and legacy `.dat` world import are separate parallel workstreams. The [detailed roadmap](docs/ROADMAP.md) describes each stage, dependencies and completion expectations.

## Quick start: clone, build and test

### 1. Clone the repository

Replace the placeholder with the GitHub URL for the repository:

```bash
git clone https://github.com/<OWNER>/<REPOSITORY>.git
cd <REPOSITORY>
```

To update an existing clone later:

```bash
git pull --ff-only
```

### 2. Install Ubuntu build dependencies

The currently documented and manually tested platform is Ubuntu Linux. Install the system packages:

```bash
sudo apt update
sudo apt install \
  build-essential cmake git pkg-config \
  python3 python3-jinja2 \
  libgl1-mesa-dev libglfw3-dev libglm-dev libasio-dev
```

The normal renderer build fetches the pinned GLAD 2 v2.0.8 source on the first CMake configure, so the first configure needs Git/network access. GLAD's source generator also needs Python 3 and Jinja2. Standalone Asio (`libasio-dev`) is preferred; the networking CMake project has a Boost.Asio fallback if standalone Asio is unavailable.

Requirements: CMake 3.20 or newer, a C++17 compiler, OpenGL development libraries, GLFW 3.4, GLM, Python 3/Jinja2 for GLAD generation, and Asio (or the supported Boost.Asio fallback).

### 3. Configure and build the whole workspace

Run these commands from the repository root:

```bash
cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
cmake --build build-batch3 --parallel
```

### 4. Run all tests

```bash
ctest --test-dir build-batch3 --output-on-failure
```

The current workspace registers ten suites: `worldgen_tests`, `mesher_tests`, `world_service_tests`, `world_transfer_tests`, `protocol_tests`, `transport_tests`, `application_tests`, `application_graphics_tests`, `block_raycast_tests` and `remote_world_source_tests`.

For more build variants, component-only builds, executable locations and runtime examples, see [Building and running](docs/BUILDING_AND_RUNNING.md).

## Run the integrated application

### Local single-player

```bash
./build-batch3/voxel-application/voxel_app \
  --mode singleplayer \
  --world ./worlds/singleplayer \
  --seed 12345
```

The world directory stores metadata and generated/edited chunks. A newly created world can receive a numeric 64-bit seed or `--seed random`. When reopening an existing world directory, its stored world configuration is reused; do not point a new seed at an existing world unless you intend to test the metadata mismatch handling.

### Loopback multiplayer

Start the dedicated server in terminal 1:

```bash
./build-batch3/voxel-client-server/voxel_world_server \
  43126 ./worlds/server-world 12345
```

Start one or more graphical clients in separate terminals (terminals 2 and 3):

```bash
./build-batch3/voxel-application/voxel_app \
  --mode client --server 127.0.0.1:43126
```

The current server executable is deliberately bound to `127.0.0.1`. This setup is for multiple clients on the **same machine**; LAN/public hosting is not enabled or documented as safe for this prototype. The server persists accepted edits before broadcasting them to connected clients.

### Controls

| Input | Action |
|---|---|
| WASD | Fly horizontally |
| Space / Left Ctrl | Fly up / down |
| Mouse | Look around |
| Scroll wheel | Adjust zoom |
| Left click | Break the selected block (replace with Air) |
| Right click | Place the selected material in the adjacent loaded Air voxel |
| 1–7 | Select Stone, Basalt, Crystal, Soil, Grass, Sand or Water |
| F1 | Release / recapture mouse |
| F11 | Maximise / restore window |
| Escape | Close application |

The first controller is free-flying; gravity, player collision and multiplayer player movement are planned later. The DDA selection ray has a six-block reach and stops at an unloaded chunk rather than treating unknown terrain as empty.

Generated worlds and saved chunks live under the local `worlds/` directory. They are runtime data, are excluded by the root `.gitignore`, and are not required to clone or build the source.

## How the modules work together

At the data-model level, the generator owns the canonical `BlockId`, `Chunk`, `ChunkCoord` and `WorldConfig` types. Chunks are 16 × 16 × 16 voxels and use signed 64-bit chunk coordinates. The mesher consumes those chunks and produces renderer-neutral geometry. The renderer turns the geometry into OpenGL resources. The application coordinates the steps and chooses whether chunk data comes from a local world or a remote server.

- **Single-player chunk path:** `ChunkManager` asks `LocalWorldSource` for missing chunks. Its workers load a saved chunk or generate and save a new one. Completed chunks are handed back to the application thread.
- **Multiplayer chunk path:** `ChunkManager` asks `RemoteWorldSource`, which sends a protocol-v2 request through `NetworkClient`. `voxel_world_server` delegates the request to `WorldService`, which checks its cache, disk storage and then the generator. The server returns a `ChunkData` response.
- **Rendering path:** `ChunkManager` owns the currently loaded region. `MeshWorker` makes CPU-side snapshots and runs `GreedyMesher` away from the frame loop. `ChunkRenderManager` validates mesh revisions and creates/updates GPU meshes on the application/OpenGL thread.
- **Editing path:** the camera raycaster identifies a target voxel. Local mode submits an asynchronous edit to `LocalWorldSource`; client mode submits it to `RemoteWorldSource`. The local editor persists the edit, or the server validates and persists it before sending a `BlockUpdate`. The application then updates its loaded chunk and invalidates affected meshes.

See [Architecture and data flow](docs/ARCHITECTURE.md) for the complete explanation, including the request, edit, persistence and mesh-invalidation sequences.

## Version and compatibility notes

- The terrain generator algorithm version is **3**. Existing worlds carrying generator version 2 are rejected rather than silently mixed with version-3 terrain.
- The network protocol is **version 2**. It is not wire-compatible with Stage 4C protocol-v1 executables. Rebuild the Stage 4D server and clients from the same source revision.
- Numeric block IDs are part of the saved-world and network compatibility contract. Do not renumber existing IDs casually; adding/removing block types requires a deliberate format/protocol compatibility plan.
- The old legacy `.dat` importer is not implemented. Existing legacy data is left untouched.

## Assets

`voxel-client-server/assets/blocks.json` is the block catalogue. `voxel-application/assets/textures/atlas_mapping.json` maps the named block textures into a 4 × 4 atlas grid. The artwork file `voxel-application/assets/textures/blocks_atlas.png` is not included in this source snapshot; the application falls back to diagnostic colours until the image is supplied. See [Building and running](docs/BUILDING_AND_RUNNING.md#texture-atlas) for the asset location and mapping requirements.

The renderer's `stb_image` source/header are already included under `voxel-renderer/third_party/stb_image/`. A fresh clone does **not** need access to the original development repository. `COPY_EXISTING_ASSETS.sh` is a legacy local migration helper, not part of the normal clone/build procedure.

## Documentation index

- [Architecture and component interactions](docs/ARCHITECTURE.md)
- [Build and run guide](docs/BUILDING_AND_RUNNING.md)
- [Testing guide](docs/TESTING.md)
- [Development roadmap](docs/ROADMAP.md)
- [Historical stage handovers](docs/HISTORY.md)
- [Contributing](CONTRIBUTING.md)
- [Implementation and validation status](IMPLEMENTATION_STATUS.md)
- [Stage 4D interaction details](README_STAGE4D.md)

## Licence

No repository-level licence has been selected in this source snapshot. Until a licence is added, do not assume that the code is licensed for reuse, redistribution or modification. Choose and add a licence before presenting the repository as open source.
