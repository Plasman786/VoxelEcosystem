# Testing and validation

## Automated test suite

From the repository root, after a successful root build:

```bash
ctest --test-dir build-batch3 --output-on-failure
```

The current ten suites are:

| Test | Coverage |
|---|---|
| `worldgen_tests` | Deterministic generation, terrain/material classification, coordinate and generator invariants |
| `mesher_tests` | Greedy face merging, block/material separation, neighbour-aware boundaries and mesh correctness |
| `world_service_tests` | Server-side chunk caching, disk persistence, metadata and authoritative edit behaviour |
| `world_transfer_tests` | Real loopback TCP chunk transfer and returned data validation |
| `protocol_tests` | Frame/payload encoding, decoding, malformed data and protocol-version checks |
| `transport_tests` | Asynchronous TCP client/server behaviour, queues, disconnect/error paths and framing |
| `application_tests` | Application core, chunk source/manager and asynchronous application behaviour |
| `application_graphics_tests` | Graphics-side application structures and atlas/renderer setup tests |
| `block_raycast_tests` | DDA hits/misses, range, face/placement coordinates, negative coordinates, chunk edges and water |
| `remote_world_source_tests` | Remote chunk requests, asynchronous edits, two-client broadcasts, request correlation, conflicts and disconnect behaviour |

CTest success verifies the automated test cases that ran. It does not replace launching the graphical app or manually interacting with multiple windows.

## Development-machine validation record

The current Stage 4D source was built on the development Ubuntu laptop after adding the explicit `<glm/geometric.hpp>` include required by `BlockRaycaster.cpp`.

Recorded results:

- Full root CMake build completed and produced `voxel_app`.
- All ten CTest suites passed (10/10).
- The graphical app initialised OpenGL 4.6 using Mesa on the AMD Radeon 840M under Wayland. The logical window was 1280 × 800 and the framebuffer was 1706 × 1066.
- The application detected that the atlas artwork was absent and used diagnostic material colours.
- The user manually verified two graphical clients receiving block edits from each other in both directions.
- The user manually verified that accepted multiplayer edits remained after stopping and restarting the server with the same world directory and seed, then reconnecting a client.

The manual multiplayer confirmation is based on the developer's reported test. It is distinct from the automated two-client tests.

## Suggested manual regression checklist

### Graphical startup

1. Launch a new local world.
2. Confirm that the window opens and the terminal identifies the OpenGL renderer/platform.
3. Confirm chunks stream into view.
4. Test mouse look, WASD, vertical movement, zoom, F1 cursor capture and F11 window toggle.

### Single-player editing

1. Aim at a loaded visible block and wait for the selection outline.
2. Break one block with a left click.
3. Select a different material with keys 1–7 and place it with a right click into adjacent loaded Air.
4. Wait for edit completion before submitting another edit to the same voxel.
5. Close the application, reopen the same world directory and inspect the edited location.

### Multiplayer

1. Start one server and two clients on loopback.
2. Break a block from Client A and confirm Client B updates without reconnecting.
3. Place a block from Client B and confirm Client A updates.
4. Stop both clients, stop the server, restart the server with the same directory/seed and reconnect.
5. Confirm the edits are still present.

The current app has provisional free-fly spawn positions and does not synchronise player avatars. The multiplayer test is for world edits, not player movement.

## Useful diagnostics

```bash
# Print registered CTest names.
ctest --test-dir build-batch3 -N

# Run one test with detailed output.
ctest --test-dir build-batch3 -R block_raycast_tests --output-on-failure

# Rebuild after source changes.
cmake --build build-batch3 --parallel

# Reconfigure after CMake changes.
cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
```

## Roadmap

The manual and automated completion standards for future work are described in [`ROADMAP.md`](ROADMAP.md).
