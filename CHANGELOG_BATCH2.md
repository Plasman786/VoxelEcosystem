# Batch 2 change log

## Renderer

- Replaced the normal GLEW loader path with GLAD 2 v2.0.8, generated for OpenGL
  3.3 core.
- Updated dependency acquisition to use CMake FetchContent with `SOURCE_SUBDIR
  cmake`, matching GLAD's repository layout.
- Changed GLAD initialisation to pass `glfwGetProcAddress` directly.
- Added runtime OpenGL vendor/renderer/version and GLFW platform diagnostics.
- Added a vertex-attribute width guard (1–4 components).
- Removed a duplicate include.

## Procedural world generator

- Recalibrated 3D density frequencies, weights and fine-detail contribution.
- Added density-profile tool and X/Y/Z cross-section inspection.
- Added a regional occupancy regression test and validation for `detailWeight`.
- Persisted generator algorithm version and all current density/noise settings in
  v2 world metadata (124 bytes).
- Added generator version to the v2 chunk header (60 bytes), so chunks produced
  by a different generator revision are rejected instead of silently reused.
- Replaced a misleading adjacent-density-delta test with checks that directly
  verify the chunk boundaries use the same global-coordinate field.

## Client/server transport

- Added standalone Asio TCP server/client APIs and standalone executables.
- Added server-assigned IDs and Hello/Welcome handshake.
- Added exact-length asynchronous header and payload reads.
- Added per-session strands and FIFO asynchronous write queues with limits.
- Added a separate server acceptor strand for serialized start/stop/accept work.
- Added broadcast and targeted-send operations.
- Added real loopback tests for multiple clients, message ordering, broadcast,
  targeted delivery, fragmented/coalesced frames, invalid/oversized frames,
  disconnection, retry, restart and callback exceptions.
- Updated the example client to wait for a heartbeat response using a bounded
  condition-variable wait rather than a fixed sleep.
- Updated the server signal flag to use `sig_atomic_t`.

## Documentation

- Rewrote the root and per-project READMEs to describe the actual batch-2 scope.
- Corrected binary format sizes and build prerequisites.
- Documented that server/world integration, greedy meshing and the unified
  application are still future work.
