HISTORICAL STAGE NOTES — Stage 4B.1 / 4B.2
This file preserves the original implementation handover for this milestone. It is not the current project status or the current setup guide. For the maintained architecture, build/run instructions and forward roadmap, see README.md, docs/ARCHITECTURE.md, docs/BUILDING_AND_RUNNING.md and docs/ROADMAP.md.

------------------------------------------------------------------------

VOXEL ECOSYSTEM — STAGE 4B.1 + 4B.2 UPDATE
============================================

This update applies the approved window/viewport correction and block texture
atlas pipeline to the existing Stage 4B application.

CHANGES
-------

4B.1 — Window and framebuffer
- Explicitly enables decorated, resizable GLFW windows.
- Keeps the initial window size at 1280x800 and sets an 800x600 minimum.
- Sets the OpenGL viewport immediately after GLAD initialisation.
- Updates the viewport from framebuffer pixel dimensions on resize and every
  render iteration (rather than using logical window dimensions).
- Adds F11 maximise/restore.
- Adds F1 to release/capture the mouse so window borders can be dragged while
  the cursor is not locked.
- Prints logical window size and framebuffer size at startup.

4B.2 — Block texture atlas
- Reads the canonical voxel-client-server/assets/blocks.json catalogue.
- Reads voxel-application/assets/textures/atlas_mapping.json for tile positions.
- Loads voxel-application/assets/textures/blocks_atlas.png when it exists.
- Uses each block's catalogue face mapping (including grass top/bottom/side).
- Repeats atlas tiles over greedy-meshed faces instead of stretching them.
- Separates transparent block indices from opaque block indices.
- Renders opaque geometry first, then water in a blended back-to-front chunk pass.
- Keeps diagnostic material colours as a fallback until the atlas PNG is added.

FILES TO OVERWRITE
------------------

voxel-application/CMakeLists.txt
voxel-application/src/main.cpp
voxel-application/src/BlockTextureAtlas.cpp             [new]
voxel-application/src/ChunkGpuMesh.cpp
voxel-application/src/ChunkRenderManager.cpp
voxel-application/include/voxel_application/BlockTextureAtlas.hpp [new]
voxel-application/include/voxel_application/ChunkGpuMesh.hpp
voxel-application/include/voxel_application/ChunkRenderManager.hpp
voxel-application/assets/voxel_world.shader
voxel-application/assets/textures/atlas_mapping.json   [new]
voxel-application/tests/graphics_tests.cpp

No root CMake change is required. The existing root already includes
voxel-application. No renderer Camera patch is required for this update.

INSTALLATION
------------

1. Back up the files listed above before extracting the ZIP.
2. Extract the ZIP into the VoxelEcosystem_Batch3 project root, preserving paths.
3. Reconfigure and rebuild:

   cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
   cmake --build build-batch3 --parallel
   ctest --test-dir build-batch3 --output-on-failure

4. Launch:

   ./build-batch3/voxel-application/voxel_app \
       --mode singleplayer --world ./worlds/random-world

WINDOW CONTROLS
---------------

W/A/S/D       Move
Space         Move up
Left Ctrl     Move down
Mouse         Look around while captured
F1            Toggle mouse capture. Release the cursor before resizing borders.
F11           Maximise / restore
Scroll wheel  Zoom
Escape        Close

TEXTURE ATLAS YOU NEED TO CREATE
--------------------------------

Create one 256x256 RGBA PNG named:

  blocks_atlas.png

Place it at:

  voxel-application/assets/textures/blocks_atlas.png

The mapping file configures a 4-column by 4-row atlas. Each cell is 64x64
pixels. Row 0 means the top row of the PNG. Keep the cell positions aligned:

  Row 0:  stone | basalt | crystal | soil
  Row 1:  grass_top | dirt | grass_side | sand
  Row 2:  water | empty | empty | empty
  Row 3:  empty | empty | empty | empty

Required named tiles (nine):

  stone       Reuse original GraphicsEngine/Stone.png if desired.
  basalt      New dark volcanic/basalt texture.
  crystal     New purple/blue crystalline texture.
  soil        New brown earth texture.
  grass_top   Reuse original GraphicsEngine/Grass_Block_Top.png if desired.
  dirt        Reuse original GraphicsEngine/Dirt.png if desired.
  grass_side  Reuse original GraphicsEngine/Grass_Block_Side.png if desired.
  sand        New sandy texture.
  water       New blue water texture.

The original individual images are 100x100. Resize/crop them to 64x64 for this
atlas. The old BlockAtlas1.png is 200x200 and the old Block_Textures.json only
maps the old grass/stone layout, so they are useful references but are not the
new atlas configuration. The new application uses the current block catalogue
and the new atlas_mapping.json instead.

All opaque tiles should be fully opaque. Save the atlas as PNG (not JPEG) so
water can retain alpha. Water is drawn with blending and an additional material
opacity multiplier. Tile textures should be seamless because greedy-meshed
faces repeat them across larger faces.

Until blocks_atlas.png exists, the application deliberately falls back to the
original diagnostic colour palette. The application will print that it is
using this fallback. Once the atlas image is installed, it will load it
automatically; no source edit is required.

VALIDATION NOTES
----------------

The catalogue and atlas mapping were smoke-tested together: all seven
renderable block types resolved all six face directions, grass's three face
texture names resolve to separate tiles, and water is classified as
transparent. The atlas image was not supplied in this update because you are
creating it manually. The full GLFW/OpenGL build and runtime still need to be
verified on your Ubuntu laptop after installation.
