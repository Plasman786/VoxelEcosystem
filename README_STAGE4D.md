# Stage 4D — block selection, editing and multiplayer updates

Stage 4D adds voxel interaction to the Stage 4C graphical application. Chunk acquisition (`IWorldSource`) remains separate from asynchronous block editing (`IWorldEditSource`), so the same interaction loop works with local and remote worlds.

## Delivered

- 3D DDA raycasting from the camera with a six-block maximum reach.
- Correct handling of signed 64-bit world/chunk coordinates, negative coordinates and chunk boundaries.
- Stops the ray at unloaded chunks rather than treating unknown data as Air.
- Separate block-selection outline.
- Left-click break; right-click place into the adjacent loaded voxel when it contains Air.
- Keys 1–7 select Stone, Basalt, Crystal, Soil, Grass, Sand and Water.
- Local asynchronous editing, conflict detection and atomic chunk persistence.
- Server-authoritative compare-and-set editing using protocol v2; the server saves before broadcasting the accepted update to every connected client.
- Boundary-aware mesh invalidation; stale asynchronous mesh results are rejected by the existing revision tracking.

## Build and automated test

From the workspace root:

```bash
cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
cmake --build build-batch3 --parallel
ctest --test-dir build-batch3 --output-on-failure
```

The development laptop completed the full graphical build and all ten CTest suites passed.

## Controls

| Input | Action |
|---|---|
| WASD | Fly horizontally |
| Space / Left Ctrl | Fly up / down |
| Mouse | Look around |
| Scroll wheel | Adjust camera zoom |
| Left click | Break selected block (replace with Air) |
| Right click | Place selected block in adjacent loaded Air voxel |
| 1–7 | Select Stone, Basalt, Crystal, Soil, Grass, Sand or Water |
| F1 | Release / recapture mouse |
| F11 | Maximise / restore window |
| Escape | Close application |

The selection ray is six blocks long. Water is selectable/raycastable but is non-solid. The outline is rendered separately from chunk geometry. Editing is active while the cursor is captured. Clicks are edge-triggered; release the button between edits. Edits are asynchronous, so wait for one edit result before deliberately repeating an edit at the same location.

## Persistence and multiplayer behaviour

In single-player, the local edit worker verifies the expected old block, writes the replacement and persists the chunk before reporting success to the application.

In multiplayer, `RemoteWorldSource` sends a protocol-v2 edit request containing position, expected block and replacement block. The server validates the request, persists the update and then broadcasts the authoritative change. A stale expected value is rejected instead of overwriting a newer edit. Clients update their loaded chunk only after receiving the authoritative update.

### Single-player

```bash
./build-batch3/voxel-application/voxel_app \
  --mode singleplayer --world ./worlds/stage4d-singleplayer
```

Break/place blocks, close the application, relaunch with the same world directory and inspect the edited area.

### Multiplayer loopback

Terminal 1 — server:

```bash
./build-batch3/voxel-client-server/voxel_world_server \
  43126 ./worlds/stage4d-server-world 12345
```

Terminal 2 — client A:

```bash
./build-batch3/voxel-application/voxel_app \
  --mode client --server 127.0.0.1:43126
```

Terminal 3 — client B:

```bash
./build-batch3/voxel-application/voxel_app \
  --mode client --server 127.0.0.1:43126
```

The server is intentionally bound to `127.0.0.1`; this is a same-machine test. Make an edit in each client and confirm the other window updates. Stop clients/server, restart the server with the same directory and seed, reconnect and inspect the changed area.

## Manual validation record

The development laptop successfully built the complete Stage 4D application and passed all ten CTest suites. The graphical application launched with OpenGL 4.6 on the AMD Radeon 840M under Wayland.

The two-client manual integration test has also been verified: edits from Client A appeared in Client B, edits from Client B appeared in Client A, and accepted edits remained after stopping and restarting the server with the same world directory and seed.

The final atlas artwork remains absent, so the app uses diagnostic material colours when `assets/textures/blocks_atlas.png` is unavailable.

## Protocol compatibility

Stage 4D increments the wire protocol from version 1 to version 2. The edit request includes the expected existing block ID and replacement block ID. The broadcast includes the source client ID so request IDs shared numerically by different clients cannot be confused. Version 1 and version 2 peers are incompatible; rebuild the Stage 4D server and clients together.

## Current limitations

- The server binds to `127.0.0.1` only. No LAN/public deployment is enabled.
- The application remains free-flying. Player synchronisation, formal spawn metadata, gravity, collision/physics, custom block hitboxes and inventory/crafting are future work.
- The server validates block IDs and expected old block values, but it does not yet validate player reach or permission to edit a region.
- Authentication, TLS, permission roles, reconnect support, rate limiting and deployment hardening are not implemented.
- Placement requires an adjacent voxel in a loaded chunk that currently contains Air. A ray reaching an unloaded chunk stops there.

See [`docs/ROADMAP.md`](docs/ROADMAP.md) for the next planned stages and [`IMPLEMENTATION_STATUS.md`](IMPLEMENTATION_STATUS.md) for the broader validation record.
