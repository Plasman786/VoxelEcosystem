# Changelog — Batch 3

- Added a rotating textured 3D cube renderer example; retained the quad example.
- Added a workspace-level generated-world preview wiring generator → greedy
  mesher → GPU vertex/index buffers → renderer.
- Bumped procedural generator algorithm version to 3.
- Added deterministic 3D temperature, moisture and aquifer fields.
- Added six-neighbour surface classification for grass, sand, soil and rare water
  pockets, while retaining internal stone/basalt/crystal materials.
- Added public `TerrainGenerator::sampleBlock` and used it for chunk generation.
- Added `voxel_meshing::GreedyMesher`, six-neighbour chunk visibility, block-aware
  merging, repeating UV coordinates, and winding/area tests.
- Added fixed-width full-chunk ChunkData protocol serialization.
- Added `WorldService` with metadata validation, bounded LRU cache, disk load,
  on-demand generation and persistence; invalid block IDs are rejected before
  network serialization.
- Added `voxel_world_server` and `voxel_world_client`; the client validates the
  response request ID and chunk coordinate.
- Added integration tests proving real loopback chunk transfer and persisted/cache
  behaviour.
- Updated READMEs and implementation status to distinguish the current preview
  harness from the future unified application.


## Stage 4D — block interaction and edits

- Added protocol v2 compare-and-set block-edit requests and authoritative block-update broadcasts.
- Added persisted local edits, a FIFO edit worker, and generation/edit serialisation.
- Added authoritative server edits with conflict detection, cache update, persist-before-broadcast ordering, serialised chunk-snapshot/broadcast ordering, and request-ID isolation across clients.
- Added an int64-coordinate DDA raycaster, selection outline renderer, break/place controls, and number-key block selection.
- Added loaded-chunk updates and boundary-aware greedy-mesh invalidation after successful edits.
- Added tests for local and remote edits, persistence, stale conflicts, two-client updates, raycasting, protocol-v2 compatibility, timeouts, and disconnects.

## 2026-12-04 — Stage 4D manual verification and documentation baseline

- Full root build completed on the development Ubuntu laptop after adding the explicit GLM geometric header include required by `BlockRaycaster.cpp`.
- All ten workspace CTest suites passed.
- The graphical application launched with OpenGL 4.6 on the AMD Radeon 840M under Wayland.
- Manual two-client integration verification confirmed block edits propagate from Client A to Client B and from Client B to Client A while connected.
- Manual persistence verification confirmed accepted edits remain after stopping and restarting the server with the same world directory and seed.
- Expanded the root README and module READMEs with project roles, dependencies, clone/build/run instructions and architecture links.
- Added architecture/data-flow, build/run, testing, roadmap, history and contribution documentation.
- Added a root `.gitignore` for generated build trees, local worlds, backups, IDE state and local files.
- Final texture atlas artwork and the legacy `.dat` importer remain outstanding.
