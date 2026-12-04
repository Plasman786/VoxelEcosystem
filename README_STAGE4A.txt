HISTORICAL STAGE NOTES — Stage 4A
This file preserves the original implementation handover for this milestone. It is not the current project status or the current setup guide. For the maintained architecture, build/run instructions and forward roadmap, see README.md, docs/ARCHITECTURE.md, docs/BUILDING_AND_RUNNING.md and docs/ROADMAP.md.

------------------------------------------------------------------------

VOXEL ECOSYSTEM — STAGE 4A
==========================

Contents
--------
voxel-application/       New fourth project (local single-player foundation)
root-CMakeLists.patch   Adds the new project to the workspace build

Install
-------
From the Batch 3 project root, extract this archive so that the
voxel-application directory is placed beside voxel-renderer,
procedural-world-generator, and voxel-client-server. Then apply the root patch:

  patch --dry-run -p0 < root-CMakeLists.patch
  patch -p0 < root-CMakeLists.patch

Build and test
--------------
  cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
  cmake --build build-batch3 --parallel
  ctest --test-dir build-batch3 --output-on-failure

Run help
--------
  ./build-batch3/voxel-application/voxel_app --help

Create a new world with a random seed
-------------------------------------
  ./build-batch3/voxel-application/voxel_app \
      --mode singleplayer --world ./worlds/random-world

Create a world with a specified seed
------------------------------------
  ./build-batch3/voxel-application/voxel_app \
      --mode singleplayer --world ./worlds/seeded-world --seed 12345

Existing worlds
---------------
If world.vxworld exists, the application uses its saved generation settings
and seed. An explicitly supplied numeric seed must match the saved seed.
Use a new world directory to create a different world. The string "random"
means choose a random seed when creating a new world; it does not reroll an
existing world's seed.

Stage 4A intentionally has no graphics or networking dependency. It requests
and loads/generates the initial 3x3x3 region, then reports chunk and persistence
statistics. Rendering integration is Stage 4B; remote client integration is
Stage 4C.
