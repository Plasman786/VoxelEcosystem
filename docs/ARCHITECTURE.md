# Architecture and data flow

This document describes the current Stage 4D implementation: the responsibilities of each module, the direction of dependencies, and how chunks, meshes and block edits move through the system.

## 1. Repository architecture

```text
VoxelEcosystem/
|
+-- voxel-renderer/                 OpenGL 3.3 rendering primitives
|
+-- procedural-world-generator/     block, chunk, coordinate, noise,
|                                   terrain and persistent storage types
|
+-- voxel-client-server/            TCP protocol/transport, WorldService,
|                                   greedy mesher and server/client tools
|
+-- voxel-application/              local/remote adapters, streaming,
|                                   camera, raycast, GPU mesh and app loop
|
+-- examples/                       integrated generated-world preview
|
+-- CMakeLists.txt                  workspace integration build
```

The first three directories are core projects. They expose CMake libraries and examples. `voxel-application` is the integration layer and should normally be built from the root CMake project because it links targets defined by the other projects.

## 2. Dependency direction

```text
                 voxel-application
                  /      |       \
                 /       |        \
                v        v         v
       voxel-renderer  voxel-client-server
                           |
                           v
                 procedural-world-generator
```

A more precise breakdown:

- `voxel-renderer` is a lower-level rendering library. It does not know about chunks, block IDs, terrain generation or networking.
- `procedural-world-generator` defines the world data model and deterministic generator. It has no dependency on OpenGL or networking.
- `voxel-client-server` consumes world types. Its greedy mesher is renderer-neutral; its `WorldService` uses the generator and chunk storage; its transport serialises messages.
- `voxel-application` brings the systems together. It consumes the world model, mesher, network transport and renderer, and owns the GLFW/OpenGL application lifecycle.

## 3. World data model

### Blocks

The current block ID catalogue is:

| Numeric ID | Name | Solid | Opaque / rendering role |
|---:|---|---|---|
| 0 | Air | No | Not rendered |
| 1 | Stone | Yes | Opaque |
| 2 | Basalt | Yes | Opaque |
| 3 | Crystal | Yes | Opaque |
| 4 | Soil | Yes | Opaque |
| 5 | Grass | Yes | Opaque; top, bottom and side textures differ |
| 6 | Sand | Yes | Opaque |
| 7 | Water | No | Renderable transparent block |

The C++ enum lives in `procedural-world-generator/include/voxel_world/Block.hpp`; the JSON catalogue lives in `voxel-client-server/assets/blocks.json`. These definitions must stay in agreement. Numeric values are used in chunk files and network payloads, so existing IDs are compatibility-sensitive.

### Chunks and coordinates

- A chunk is 16 × 16 × 16 = 4096 voxels.
- Chunk coordinates are signed 64-bit X/Y/Z values.
- Voxel-to-chunk conversion uses mathematical floor division/modulo, so negative world positions map to the correct chunk/local coordinate.
- There is no heightmap-based vertical boundary in the current prototype; the coordinate model extends in all three axes up to its integer limits.
- `Chunk` provides checked block reads/writes and rejects unknown block IDs.

### Generation and persistence

`procedural-world-generator` samples a deterministic integer-lattice 3D noise field from global voxel coordinates. This means neighbouring chunks evaluate a continuous world field instead of restarting noise at each chunk edge. Generator version 3 combines density, detail and material/aquifer fields to classify Air, Stone, Basalt, Crystal, Soil, Grass, Sand and Water.

`WorldMetadataStorage` records the seed and generator configuration/version. `ChunkStorage` stores a chunk coordinate and its 4096 block IDs. The formats use explicit little-endian fields and CRC-32 validation. Chunk writes use a temporary file followed by a same-directory rename. Generator-version mismatches are rejected instead of producing a mixed world.

## 4. Procedural-world-generator

The generator library provides:

- `WorldConfig`: seed and generation parameters.
- `NoiseGenerator`: deterministic global-coordinate noise sampling.
- `TerrainGenerator`: chunk generation and `sampleBlock` classification.
- `Chunk`, `BlockId` and `ChunkCoord`: shared world data types.
- `WorldMetadataStorage` and `ChunkStorage`: versioned persistence.

The `worldgen_cli` and `worldgen_profile` executables are diagnostic tools. They let a developer inspect a 2D slice of one 3D chunk and profile occupancy/material counts over a region without launching OpenGL.

## 5. voxel-client-server

### Protocol and transport

The network layer uses a length-framed, explicit little-endian protocol. Protocol version 2 has a 20-byte frame header and a 2 MiB maximum payload. The `ChunkData` payload contains signed 64-bit chunk X/Y/Z coordinates followed by 4096 little-endian uint16 block IDs.

`NetworkClient` connects and sends asynchronously. `NetworkServer` accepts connections and dispatches per-client messages through its session/worker machinery. The transport layer itself does not render anything.

### WorldService

`WorldService` is the server-side world access layer. For a requested chunk, it uses the following order:

```text
Chunk request
    |
    v
Bounded LRU cache
    | cache miss
    v
ChunkStorage (load from disk)
    | not saved yet
    v
TerrainGenerator (generate)
    |
    v
Save chunk and cache it
    |
    v
Return chunk to requester
```

The server has a bounded in-memory chunk cache. Its world directory is separate from the source tree and should be treated as persistent runtime data.

### Server-authoritative block edits

A protocol-v2 edit request carries:

- world voxel X/Y/Z;
- expected current block ID;
- replacement block ID.

The server verifies the block IDs and compares the expected block with the current authoritative value. A stale edit is rejected. An accepted edit is written to persistent chunk storage and reflected in the server cache before the server broadcasts `BlockUpdate` to all connected clients, including the originating client. The update includes the source client ID so that request IDs from different connections are not confused.

The server serialises chunk snapshots and edit/broadcast ordering so an older chunk response is not queued after a newer edit update. The current executable binds to `127.0.0.1` only. It is a local testing server, not a remote hosting configuration.

## 6. voxel-renderer and greedy meshing

The renderer library owns low-level OpenGL resources and draw operations. The application owns GLFW window/context creation and makes the context current before loading GLAD functions.

`voxel_meshing::GreedyMesher` is in the client/server project but intentionally has no OpenGL dependency. It accepts a chunk and optional six neighbours (`-X`, `+X`, `-Y`, `+Y`, `-Z`, `+Z`). It hides faces against opaque neighbours, removes internal water-to-water faces, and merges coplanar faces when material and face direction match. It emits a `MeshData` structure with vertices, indices, block IDs, face directions and repeatable UVs.

This separation allows CPU meshing to be tested without creating an OpenGL context.

## 7. voxel-application runtime pipeline

The graphical app uses these main systems:

- `IWorldSource`: asynchronous interface for requesting chunks and collecting finished requests.
- `LocalWorldSource`: loads/generates/saves chunks for a local world.
- `RemoteWorldSource`: adapts the network client to the same chunk-source interface.
- `IWorldEditSource`: separate asynchronous editing interface.
- `ChunkManager`: determines which chunks are needed around the camera, tracks requested/loaded/failed chunks, and applies world updates.
- `WorldCamera`: stores a 64-bit chunk origin and a small local floating-point position. This floating-origin representation avoids pushing very large world coordinates into camera floats.
- `MeshWorker`: runs CPU-side greedy meshing on worker threads using copied chunk/neighbour snapshots.
- `ChunkRenderManager`: tracks loaded/dirty chunks and mesh revisions, accepts only current results, and uploads/draws GPU meshes on the application thread.
- `BlockRaycaster`: traverses the voxel grid using 3D DDA and returns a hit, face normal and adjacent placement voxel.
- `BlockSelectionRenderer`: draws the target outline separately from chunk geometry.

### Chunk-to-screen flow

```text
Camera chunk coordinate
        |
        v
  ChunkManager.update()
        |
        +----------------------------+
        |                            |
        v                            v
 LocalWorldSource              RemoteWorldSource
 load/generate/save            NetworkClient request
        |                            |
        |                       voxel_world_server
        |                            |
        |                        WorldService
        |                            |
        |                   cache -> disk -> generator
        |                            |
        +-------------+--------------+
                      |
             completed chunk data
                      |
                      v
                ChunkManager
                      |
                      v
                MeshWorker
                      |
                GreedyMesher
                      |
                      v
              MeshResult + revision
                      |
                      v
             ChunkRenderManager
                      |
             main-thread GPU upload
                      |
                      v
               voxel-renderer
                      |
                      v
                 OpenGL frame
```

The worker threads prepare CPU data. OpenGL calls and GPU resource creation/destruction remain on the graphics/application thread while the GLFW context is current.

### Single-player edit flow

```text
Mouse click
    |
    v
BlockRaycaster -> BlockHit
    |
    v
IWorldEditSource (LocalWorldSource)
    |
    v
FIFO edit worker
    |
    +--> load/generate target chunk under shared world-data lock
    +--> compare expected old block
    +--> write replacement
    +--> persist chunk through ChunkStorage
    |
    v
Completed edit event
    |
    v
Application thread -> ChunkManager.applyBlockUpdate
    |
    v
ChunkRenderManager marks edited chunk and boundary neighbours dirty
    |
    v
MeshWorker rebuilds CPU mesh -> current revision uploaded to GPU
```

The loaded chunk is changed only after the edit worker reports success following persistence. Chunk generation and editing share a world-data mutex to prevent a concurrent generation/save from overwriting an edit.

### Multiplayer edit flow

```text
Client A click
    |
    v
RemoteWorldSource -> NetworkClient
    |
    | protocol-v2 BlockEditRequest
    v
voxel_world_server
    |
    v
WorldService compare-and-set + persist + update cache
    |
    | only after successful persistence
    v
BlockUpdate broadcast to every connected client
    |
    +-----------------------------+
    |                             |
    v                             v
RemoteWorldSource A          RemoteWorldSource B
    |                             |
    +-------------+---------------+
                  |
          app-thread update
                  |
                  v
       ChunkManager + mesh invalidation
                  |
                  v
          MeshWorker / renderer
```

Clients do not optimistically modify their local world before authoritative acknowledgement. A rejected or stale edit does not change the client chunk.

## 8. Threading boundaries

The design intentionally separates expensive CPU/network work from the render loop:

- Local chunk loading/generation and persistence run through local source workers.
- Local block edits run through a FIFO edit worker.
- Network reads/callbacks run in the network client/server machinery; callbacks enqueue completed events rather than touching the OpenGL renderer.
- Greedy meshing runs on mesh workers using stable chunk snapshots.
- Chunk maps and GPU mesh state are applied/managed on the application thread.
- OpenGL calls are made only while the application owns the current GLFW context.

When extending the application, keep callbacks and worker threads away from direct GLFW/OpenGL calls. Pass immutable/copyable work results back to the application thread instead.

## 9. Current architectural boundaries

The current implementation deliberately does not yet include physics/collision, multiplayer player movement, formal server-provided spawn metadata, inventory/crafting, authentication, TLS, permission roles, reconnect support, server-side player reach validation or public deployment hardening. The roadmap tracks these as later stages.

## Roadmap

The next architectural milestones and their dependencies are listed in [`ROADMAP.md`](ROADMAP.md).
