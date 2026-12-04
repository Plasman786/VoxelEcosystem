# Voxel Ecosystem — implementation and validation status

This document describes the source snapshot associated with the current Stage 4D milestone. See [`docs/ROADMAP.md`](docs/ROADMAP.md) for planned work and [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for module responsibilities/data flow.

## High-level status

| Area | Status |
|---|---|
| Standalone OpenGL renderer | Implemented; examples included |
| Deterministic procedural generator | Implemented prototype, generator version 3 |
| Chunk/world persistence | Implemented, versioned and checksummed |
| Greedy meshing | Implemented, neighbour-aware and renderer-neutral |
| TCP client/server transport | Implemented, asynchronous |
| Authoritative server world service | Implemented with bounded LRU cache and disk-backed chunks |
| Integrated local graphical application | Implemented and launched on development Ubuntu laptop |
| Remote chunk rendering | Verified in Stage 4C and retained in Stage 4D |
| Block raycasting and selection | Implemented and automated tests pass |
| Local block editing | Implemented with asynchronous persistence and automated tests |
| Multiplayer block edit replication | Implemented; two-client live update manually verified |
| Multiplayer edit persistence | Server-restart persistence manually verified |
| Final texture atlas artwork | Outstanding; diagnostic material fallback is active |
| Player controller / collision | Planned |
| Multiplayer player movement | Planned |
| Server security/deployment hardening | Planned |

## Module implementation

### Renderer

- Reusable C++17 OpenGL 3.3 core library.
- Shader, texture, vertex-array, vertex-buffer and index-buffer abstractions.
- Camera and renderer helpers.
- Textured quad and 3D cube standalone examples.
- Root generated-world preview connects the generator, mesher and renderer.
- GLFW window/context ownership remains with the calling application.

### Procedural world generator

- 16 × 16 × 16 chunks and signed 64-bit X/Y/Z chunk coordinates.
- Deterministic integer-lattice 3D noise sampled from global voxel coordinates.
- Generator algorithm version 3 combines density/detail and deterministic material/aquifer fields.
- Current block IDs: Air 0, Stone 1, Basalt 2, Crystal 3, Soil 4, Grass 5, Sand 6, Water 7.
- Versioned world metadata and chunk storage with explicit little-endian fields and CRC-32 checks.
- Chunk writes use a temporary file and same-directory rename.
- Version-2 generator worlds are rejected by version-3 code; legacy `.dat` import is future work.

### Greedy meshing

- Renderer-neutral `voxel_meshing::GreedyMesher`.
- Merges coplanar faces where block ID and face direction match.
- Removes opaque-to-opaque internal faces and water-to-water faces.
- Uses optional six-neighbour chunk data to hide chunk-boundary seams.
- Emits quad geometry with block ID, face direction and repeatable UVs.

### Networking and world service

- Asynchronous TCP transport and versioned explicit little-endian protocol.
- Protocol version 2: chunk request/data, compare-and-set block edit and authoritative block update messages.
- Fixed 16³ chunk payload with signed 64-bit chunk coordinate values and 4096 uint16 block IDs.
- `WorldService` verifies world metadata, uses a bounded LRU cache, loads saved chunks, generates missing chunks and persists them.
- Server compares the expected old block value, persists accepted edits, updates its cache and then broadcasts to all connected clients.
- Server message ordering serialises chunk snapshots against edits/broadcasts.
- Server executable currently binds to `127.0.0.1` only.

### Integrated application

- Local and remote asynchronous implementations behind `IWorldSource`.
- Separate `IWorldEditSource` for local and remote edit requests.
- Chunk streaming through `ChunkManager`.
- 64-bit chunk-origin camera with local floating-point coordinates.
- CPU-side background meshing through `MeshWorker`.
- Main-thread GPU mesh management through `ChunkRenderManager`.
- DDA raycasting, selection outline, break/place input and selected materials.
- Local edits persist before completion is applied to the loaded chunk.
- Remote edits only update client chunks after authoritative server broadcasts.
- Changed chunks and relevant loaded face-neighbours are marked dirty; obsolete mesh results are rejected by revision checks.

## Automated validation

The current development laptop completed:

```bash
cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
cmake --build build-batch3 --parallel
ctest --test-dir build-batch3 --output-on-failure
```

Recorded result: full build reached 100%; **10/10 CTest suites passed**.

The ten suites are:

1. `worldgen_tests`
2. `mesher_tests`
3. `world_service_tests`
4. `world_transfer_tests`
5. `protocol_tests`
6. `transport_tests`
7. `application_tests`
8. `application_graphics_tests`
9. `block_raycast_tests`
10. `remote_world_source_tests`

## Manual development-laptop validation

- Graphical application launched successfully on Ubuntu/Wayland.
- OpenGL reported 4.6 (Core Profile), Mesa and AMD Radeon 840M Graphics.
- Logical window size was 1280 × 800; framebuffer size was 1706 × 1066.
- Missing `blocks_atlas.png` was detected and the diagnostic material-colour fallback was used.
- The user manually verified two graphical clients receiving block edits from one another in both directions while connected.
- The user manually verified edits persisted after stopping and restarting the server with the same world directory and seed, then reconnecting.

These manual multiplayer checks are reported by the developer and complement the automated two-client tests.

## Known limitations

- The selection ray stops at unloaded chunks and cannot target terrain beyond them until loaded.
- Placement requires the adjacent voxel to be loaded and Air.
- Remote clients currently use a provisional spawn location; the server does not yet send formal world spawn metadata.
- Player movement/avatars are not synchronised. The app is still free-flying rather than a physics-driven player controller.
- No gravity, jumping, collision, custom block hitboxes, inventory or crafting.
- No server-side edit reach validation or permission roles.
- No authentication, TLS, reconnect/resume system, rate limiting or external deployment hardening.
- Server is hard-coded to loopback (`127.0.0.1`).
- Final block atlas artwork is absent. The mapping JSON is present and diagnostic colours remain the fallback.
- Legacy `.dat` world importer is not implemented.

## Compatibility contracts

- Terrain generator algorithm version: **3**.
- Network protocol version: **2**; incompatible with Stage 4C protocol-v1 peers.
- Chunk size: 16³.
- Numeric block IDs are part of save/network compatibility. Do not renumber existing IDs without a migration/versioning plan.

## Historical validation notes

Earlier implementation-container validation did not have the complete OpenGL/GLFW/GLM graphical dependency set and therefore did not build the full app there. The development Ubuntu laptop subsequently completed the full root build and graphical launch described above. Historical Stage 4A–4C notes remain available in the corresponding stage README files.
