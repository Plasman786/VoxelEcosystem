# voxel-client-server

A C++17 networking, authoritative voxel-world service and greedy-meshing project. The asynchronous TCP transport is separately buildable; the world-service layer links the procedural generator and persistent chunk storage. The greedy mesher consumes voxel chunks and emits renderer-neutral mesh data.

## Responsibility in the ecosystem

This project connects world data to multiplayer transport and prepares geometry for the renderer:

- `voxel_network::protocol`: versioned little-endian frame/payload encoding and validation.
- `voxel_network::transport`: asynchronous TCP `NetworkClient` and `NetworkServer`.
- `voxel_network::world_service`: server-side cache, disk loading, generation, persistence and authoritative block edits.
- `voxel_meshing::voxel_meshing`: OpenGL-independent greedy mesher used by the application.

The application uses `RemoteWorldSource` to adapt the network client to its `IWorldSource`/`IWorldEditSource` interfaces. The same project can be used without a graphical client through its command-line examples.

## Included

- Protocol version 2 with a 20-byte explicit little-endian frame header.
- 2 MiB maximum payload and strict frame/header validation.
- Hello/Welcome, heartbeat, 3D chunk requests, and fixed 16³ ChunkData payloads.
- Compare-and-set BlockEditRequest payloads with expected and replacement IDs.
- Authoritative BlockUpdate broadcasts carrying source client ID and voxel coordinate.
- Asynchronous TCP client/server, per-session FIFO write queues and strands.
- Bounded server-side LRU chunk cache backed by versioned world/chunk storage.
- On-demand server chunk generation: cache → disk → generator → save.
- Persist-before-broadcast block edits with stale-value conflict rejection.
- Standalone `voxel_world_server` and `voxel_world_client` examples.
- Greedy meshing with optional six neighbouring chunks.

The full-chunk payload is 24 bytes of signed 64-bit chunk coordinates followed by 4096 little-endian uint16 block IDs. It is currently uncompressed and fits under the frame limit. An edit request carries three signed 64-bit voxel coordinates plus expected and replacement uint16 block IDs. An accepted update includes the source client ID.

## Protocol compatibility

Protocol version 2 is not wire-compatible with Stage 4C protocol version 1. Header version validation rejects mismatched peers. Build and run the Stage 4D server and clients from the same source tree; do not mix old v1 and current v2 executables.

## Dependencies

- CMake 3.20+ and C++17 compiler.
- Threads.
- Standalone Asio (preferred; Ubuntu package: `libasio-dev`).
- Boost.Asio 1.70+ CMake package as a fallback if standalone Asio is unavailable.
- The world-service target also needs the sibling `procedural-world-generator` source directory.

## Build and test independently

From the monorepo root:

```bash
cmake -S voxel-client-server \
  -B voxel-client-server/build \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build voxel-client-server/build --parallel
ctest --test-dir voxel-client-server/build --output-on-failure
```

The default CMake setting looks for `../procedural-world-generator`. Override `VOXEL_WORLD_GENERATOR_SOURCE_DIR` if that sibling is elsewhere.

## Examples

### Transport echo

Terminal 1:

```bash
./voxel-client-server/build/voxel_server 43125
```

Terminal 2:

```bash
./voxel-client-server/build/voxel_client \
  127.0.0.1 43125 "hello from client"
```

### World/chunk server

Terminal 1:

```bash
./voxel-client-server/build/voxel_world_server \
  43126 ./worlds/test-world 12345
```

Terminal 2:

```bash
./voxel-client-server/build/voxel_world_client \
  127.0.0.1 43126 -1 2 -3
```

The world client requests one chunk coordinate and prints a block histogram. The server creates/verifies world metadata, then serves chunks from its cache, disk storage or generator.

## Greedy mesher

`voxel_meshing::GreedyMesher` builds renderer-neutral `MeshData`. It removes faces against opaque neighbours, avoids internal water-to-water faces, merges adjacent coplanar faces only when block IDs and face directions match, repeats UV coordinates across merged rectangles, and can inspect all six adjacent chunks to hide seams. The application runs meshing on CPU worker threads and creates GPU resources on its graphics thread.

## Security and current limitations

The world server executable is deliberately hard-coded to bind to `127.0.0.1`. This project stage is for same-machine development/testing only. It does not implement public/LAN deployment, TLS, authentication, reconnect support, permissions, rate limits, server-side edit reach validation or complete player-state synchronisation. Do not expose the prototype server directly to the public internet.

## Roadmap

Networking and meshing follow the shared [development roadmap](../docs/ROADMAP.md). Planned work includes player-state replication, spawn metadata, edit reach/permission checks, authentication/reconnect handling and eventual deployment hardening. Those features are not implied by the current protocol-v2 implementation.
