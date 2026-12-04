HISTORICAL STAGE NOTES — Stage 4C
This file preserves the original implementation handover for this milestone. It is not the current project status or the current setup guide. For the maintained architecture, build/run instructions and forward roadmap, see README.md, docs/ARCHITECTURE.md, docs/BUILDING_AND_RUNNING.md and docs/ROADMAP.md.

------------------------------------------------------------------------

VOXEL ECOSYSTEM — STAGE 4C
Remote multiplayer chunk streaming
===================================

This is an incremental update to the existing Stage 4B workspace. It does not
replace the procedural generator, TCP protocol, dedicated server, renderer,
greedy mesher, camera, texture atlas, or local world source.

NEW FILES
---------
voxel-application/include/voxel_application/RemoteWorldSource.hpp
voxel-application/src/RemoteWorldSource.cpp
voxel-application/tests/remote_world_source_tests.cpp

REPLACED FILES
--------------
voxel-application/src/main.cpp
voxel-application/CMakeLists.txt

IMPLEMENTATION
--------------
RemoteWorldSource implements the existing IWorldSource interface by adapting
the existing NetworkClient and protocol. The network callback runs on the
network I/O thread; received chunks are decoded and copied into a protected
completion queue. The application thread collects them through
collectCompletedRequests(), and the existing ChunkManager, MeshWorker,
greedy mesher, ChunkRenderManager and OpenGL renderer consume them unchanged.

Responses are matched by request ID and checked for:
- matching requested chunk coordinate;
- expected chunk payload size (handled by the protocol decoder);
- known block IDs;
- server Error messages.

Duplicate in-flight coordinate requests are suppressed. Outstanding requests
have a 30-second default response timeout. A disconnected server resolves all
outstanding requests as failures. Automatic reconnect is not included yet.

BUILD
-----
From the workspace root:

  cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
  cmake --build build-batch3 --parallel
  ctest --test-dir build-batch3 --output-on-failure

There should be nine CTest entries: the existing eight plus
remote_world_source_tests.

LOCAL MULTIPLAYER TEST
----------------------
The current world server binds to 127.0.0.1, so this test is for a server and
client running on the same computer.

Terminal 1 — dedicated server:

  cd ~/Projects/01_Development/VoxelEcosystem_Batch3
  ./build-batch3/voxel-client-server/voxel_world_server \
      43126 ./worlds/server-world 12345

Terminal 2 — graphical remote client:

  cd ~/Projects/01_Development/VoxelEcosystem_Batch3
  ./build-batch3/voxel-application/voxel_app \
      --mode client --server 127.0.0.1:43126

The server creates or reopens ./worlds/server-world and owns its seed and
chunk generation. The client requests chunks and meshes/renders the returned
block data locally. The client does not generate authoritative terrain.

The existing single-player path remains:

  ./build-batch3/voxel-application/voxel_app \
      --mode singleplayer --world ./worlds/random-world

COMMAND-LINE NOTES
------------------
--mode client requires --server HOST:PORT.
--world and --seed are single-player options and are rejected in client mode.
--view-distance works in both modes and remains bounded to 0..4.
IPv6 endpoints must use [address]:port syntax.

CURRENT LIMITATIONS
-------------------
- The current Hello/Welcome exchange only supplies a client ID. Remote mode
  therefore starts at the provisional free-fly position chunk (0,1,2), local
  position (8.5,8.5,8.5). Formal world metadata and spawn negotiation can be
  added later without changing IWorldSource.
- The server currently binds to 127.0.0.1. Configurable interface binding is
  needed before connecting from another computer.
- Reconnection after a server disconnect is not implemented. Restart the
  client to reconnect.
- Block editing, player synchronisation, collision and physics are not part
  of Stage 4C.

BACKUPS
-------
Before extracting this archive, back up:
- voxel-application/CMakeLists.txt
- voxel-application/src/main.cpp

No other existing source files are replaced. The three core projects and the
original repository are not modified by this update.
