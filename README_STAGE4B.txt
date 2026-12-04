HISTORICAL STAGE NOTES — Stage 4B
This file preserves the original implementation handover for this milestone. It is not the current project status or the current setup guide. For the maintained architecture, build/run instructions and forward roadmap, see README.md, docs/ARCHITECTURE.md, docs/BUILDING_AND_RUNNING.md and docs/ROADMAP.md.

------------------------------------------------------------------------

VOXEL ECOSYSTEM — STAGE 4B
==========================

This update turns voxel_app into a graphical, locally streamed voxel world.
It builds on Stage 4A and leaves the generator, network protocol and server
implementations unchanged.

Included:
- WorldCamera: integer chunk coordinates plus a rebased local camera position.
- MeshWorker: CPU-only asynchronous greedy-mesh worker pool.
- ChunkGpuMesh: per-chunk VAO/VBO/index-buffer ownership.
- ChunkRenderManager: arrival/removal detection, neighbour invalidation,
  globally unique mesh revisions, main-thread GPU uploads and drawing.
- Configurable 3D chunk view distance from 0 to 4 (default 1).
- Graphical voxel_app with WASD, Space/Ctrl, mouse look, scroll zoom and Escape.
- The colour-coded world preview shader copied into application assets.
- Tests for configurable streaming, camera rebasing and mesh-worker output.

Installation (assuming the ZIP is in ~/Downloads):

  ROOT="$HOME/Projects/01_Development/VoxelEcosystem_Batch3"
  cd "$ROOT"

  unzip -o ~/Downloads/VoxelEcosystem_Stage4B.zip -d "$ROOT"

  # Keep backups of the two renderer camera files.
  [ -e voxel-renderer/include/voxel_renderer/Camera.hpp.before-stage4b ] || \
    cp voxel-renderer/include/voxel_renderer/Camera.hpp \
       voxel-renderer/include/voxel_renderer/Camera.hpp.before-stage4b
  [ -e voxel-renderer/src/Camera.cpp.before-stage4b ] || \
    cp voxel-renderer/src/Camera.cpp \
       voxel-renderer/src/Camera.cpp.before-stage4b

  # Check and apply the floating-origin camera API patch.
  patch --dry-run -p0 < camera-floating-origin.patch
  patch -p0 < camera-floating-origin.patch

  # Reconfigure and build the complete workspace.
  cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
  cmake --build build-batch3 --parallel
  ctest --test-dir build-batch3 --output-on-failure

Run help:

  ./build-batch3/voxel-application/voxel_app --help

Run an existing world:

  ./build-batch3/voxel-application/voxel_app \
    --mode singleplayer --world ./worlds/random-world

Create a new random world by using a new world directory:

  ./build-batch3/voxel-application/voxel_app \
    --mode singleplayer --world ./worlds/new-world

Run with a larger 3D view radius:

  ./build-batch3/voxel-application/voxel_app \
    --mode singleplayer --world ./worlds/random-world --view-distance 2

Controls:
  W/A/S/D       Move
  Space         Move up
  Left Ctrl     Move down
  Mouse         Look around
  Scroll wheel  Zoom
  Escape        Close

Important:
- The camera searches for an air voxel near the initial area before spawning.
- View distance is a radius in all three dimensions. Radius 1 means up to 27
  chunks; radius 2 means up to 125; radius 4 means up to 729.
- Mesh building happens on worker threads. OpenGL resource creation and
  destruction happen on the main thread while its context is current.
- This is still local single-player. Remote mode is Stage 4C; block editing is
  Stage 4D. Materials remain colour-coded; texture-atlas integration is later.
- The renderer Camera patch adds setPosition(), preserving yaw/pitch while
  rebasing its local position.
