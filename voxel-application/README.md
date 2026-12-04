# Voxel Application

The integrated graphical voxel-world application. It uses the renderer, procedural world model, networking/world-service code and greedy mesher to support local single-player and loopback multiplayer worlds.

## Responsibility in the ecosystem

`voxel-application` is the orchestrator rather than a replacement for the other modules. It owns the GLFW window and OpenGL frame loop, chooses local or remote world adapters, streams chunks around the camera, schedules mesh work, draws GPU meshes, raycasts for block selection and applies completed block edits.

### Main runtime classes

| Type | Role |
|---|---|
| `IWorldSource` | Asynchronous chunk-request interface |
| `LocalWorldSource` | Loads saved chunks or generates/saves missing chunks for single-player |
| `RemoteWorldSource` | Uses `NetworkClient` to request chunks and receive authoritative updates |
| `IWorldEditSource` | Separate asynchronous block-edit interface |
| `ChunkManager` | Tracks required, requested, loaded and failed chunks around the camera |
| `WorldCamera` | Maintains chunk-coordinate origin plus local position for floating-origin movement |
| `MeshWorker` | CPU-side background greedy meshing using chunk/neighbour snapshots |
| `ChunkRenderManager` | Mesh revision tracking, dirty chunk invalidation and OpenGL mesh rendering |
| `BlockRaycaster` | Six-block 3D DDA selection ray |
| `BlockSelectionRenderer` | Separate wireframe outline for the selected block |

The architecture guide explains the full chunk and edit flows: [`../docs/ARCHITECTURE.md`](../docs/ARCHITECTURE.md).

## Build

Build this module through the workspace root so all required library targets are defined:

```bash
cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
cmake --build build-batch3 --parallel
```

The standalone `voxel-application` CMake directory expects `voxel_world`, `voxel_meshing`, network transport and renderer targets to have already been defined by its parent build.

## Run single-player

```bash
./build-batch3/voxel-application/voxel_app \
  --mode singleplayer --world ./worlds/singleplayer --seed 12345
```

## Run a loopback multiplayer client

Start the server using the `voxel_world_server` instructions in [`../docs/BUILDING_AND_RUNNING.md`](../docs/BUILDING_AND_RUNNING.md#multiplayer-on-one-machine), then run:

```bash
./build-batch3/voxel-application/voxel_app \
  --mode client --server 127.0.0.1:43126
```

Run the client command in another terminal to open another client. Both connect to the same local server and share chunks and accepted block edits. The current server is loopback-only; this is not a LAN/public connection setup.

## Controls

- WASD: fly horizontally.
- Space / Left Ctrl: fly up/down.
- Mouse: look; scroll: zoom.
- Left click: break selected block.
- Right click: place selected material in the adjacent loaded Air voxel.
- Keys 1–7: Stone, Basalt, Crystal, Soil, Grass, Sand, Water.
- F1: release/recapture cursor; F11: maximise/restore; Escape: close.

The current camera is still free-flying. Gravity, jumping, collision and player avatars/network movement are planned later.

## Assets

`assets/textures/atlas_mapping.json` describes a 4 × 4 atlas layout. The image `assets/textures/blocks_atlas.png` is absent from this source snapshot, so diagnostic material colours are displayed until the artwork is supplied. The block definitions live in `../voxel-client-server/assets/blocks.json`.

## Tests

The application test targets are built from the root workspace. They cover application core behaviour, graphics-side setup, DDA raycasting and remote world-source/edit behaviour. Run all ten workspace tests with:

```bash
ctest --test-dir build-batch3 --output-on-failure
```

## Roadmap

The application roadmap is part of [`../docs/ROADMAP.md`](../docs/ROADMAP.md): player controller/physics and collision, spawn metadata and player-state replication, gameplay systems, and server authority/reliability work are future stages.
