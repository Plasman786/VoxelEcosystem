# Building and running

This guide is written for someone cloning the repository for the first time. Commands below assume Ubuntu Linux and are run from the repository root unless a section says otherwise.

## 1. Requirements

- CMake 3.20 or newer.
- C++17 compiler (`g++` or `clang++`; MSVC flags are present but Windows has not been manually validated in this project snapshot).
- Git.
- OpenGL development libraries.
- GLFW 3.4.
- GLM.
- Python 3 and Jinja2 for the GLAD 2 generator.
- Standalone Asio (preferred) or Boost.Asio development package.

### Ubuntu packages

```bash
sudo apt update
sudo apt install \
  build-essential cmake git pkg-config \
  python3 python3-jinja2 \
  libgl1-mesa-dev libglfw3-dev libglm-dev libasio-dev
```

The renderer CMake project fetches the pinned GLAD 2 `v2.0.8` source through CMake FetchContent on first configuration. Allow network access for that first configure. Subsequent builds use the fetched source in the CMake build directory.

`voxel-client-server` first looks for standalone `asio.hpp`. If not found, it uses a Boost.Asio compatibility path and asks CMake for Boost 1.70 or newer. Installing `libasio-dev` avoids relying on that fallback on Ubuntu.

## 2. Clone and update

```bash
git clone https://github.com/<OWNER>/<REPOSITORY>.git
cd <REPOSITORY>
```

Update an existing checkout with:

```bash
git pull --ff-only
```

After pulling changes to CMake files, protocol code or shared headers, re-run CMake configure and rebuild. Do not run a Stage 4C protocol-v1 binary against a Stage 4D protocol-v2 binary.

## 3. Recommended: build the entire workspace

The root CMake project declares all modules and the main app's dependencies. It is the simplest way to build the complete system:

```bash
cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
cmake --build build-batch3 --parallel
```

The executable paths produced by this root build include:

| Executable | Build path | Purpose |
|---|---|---|
| `worldgen_cli` | `build-batch3/procedural-world-generator/worldgen_cli` | Print a slice of a generated chunk |
| `worldgen_profile` | `build-batch3/procedural-world-generator/worldgen_profile` | Profile a generated chunk region |
| `renderer_textured_quad` | `build-batch3/voxel-renderer/renderer_textured_quad` | Renderer texture smoke test |
| `renderer_textured_cube` | `build-batch3/voxel-renderer/renderer_textured_cube` | 3D renderer smoke test |
| `voxel_server` / `voxel_client` | `build-batch3/voxel-client-server/` | Basic transport demonstration |
| `voxel_world_server` | `build-batch3/voxel-client-server/voxel_world_server` | Dedicated local voxel-world server |
| `voxel_world_client` | `build-batch3/voxel-client-server/voxel_world_client` | Request and inspect one server chunk |
| `voxel_world_preview` | `build-batch3/voxel_world_preview` | Generator → mesher → renderer integration preview |
| `voxel_app` | `build-batch3/voxel-application/voxel_app` | Integrated single-player/multiplayer app |

## 4. Build the individual core projects

The three core libraries retain their own CMake projects. Building each independently is useful when working on one component at a time.

### Renderer only

```bash
cmake -S voxel-renderer -B voxel-renderer/build -DCMAKE_BUILD_TYPE=Debug
cmake --build voxel-renderer/build --parallel
```

Run the renderer examples from the `voxel-renderer` directory:

```bash
cd voxel-renderer
./build/renderer_textured_quad
./build/renderer_textured_cube
cd ..
```

The renderer library expects the caller to create and make current an OpenGL context. The examples show a complete GLFW application around the renderer.

### Procedural world generator only

```bash
cmake -S procedural-world-generator \
  -B procedural-world-generator/build \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build procedural-world-generator/build --parallel
ctest --test-dir procedural-world-generator/build --output-on-failure
```

Inspect a horizontal Y slice from one generated chunk:

```bash
./procedural-world-generator/build/worldgen_cli \
  12345 0 0 0 y 8
```

The CLI arguments are `<seed> <chunk-x> <chunk-y> <chunk-z> <axis> <slice-index>`. Axis is `x`, `y` or `z`; the slice index is 0–15. For example, replace `y 8` with `x 4` or `z 12` to inspect another orientation. The output prints a 16 × 16 ASCII slice and non-air count.

Profile a region of 5 × 5 × 5 chunks starting at (-2,-2,-2):

```bash
./procedural-world-generator/build/worldgen_profile \
  12345 -2 -2 -2 5
```

The profiler accepts a seed, optional starting chunk X/Y/Z and optional count per axis (1–16). It reports chunk occupancy percentiles and block totals.

### Client/server and meshing only

```bash
cmake -S voxel-client-server \
  -B voxel-client-server/build \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build voxel-client-server/build --parallel
ctest --test-dir voxel-client-server/build --output-on-failure
```

The network CMake project uses the sibling `procedural-world-generator` source directory by default for world features. Override `VOXEL_WORLD_GENERATOR_SOURCE_DIR` if your checkout stores that sibling elsewhere. This project builds transport, protocol, meshing and world-service tests/examples. It does not need an OpenGL context.

The integrated `voxel-application` should be built using the root workspace because its CMake targets link libraries from the other modules.

## 5. Run the standalone demonstrations

### Transport echo

Terminal 1:

```bash
./build-batch3/voxel-client-server/voxel_server 43125
```

Terminal 2:

```bash
./build-batch3/voxel-client-server/voxel_client \
  127.0.0.1 43125 "hello from client"
```

### Request one chunk from the world server

Terminal 1:

```bash
./build-batch3/voxel-client-server/voxel_world_server \
  43126 ./worlds/diagnostic-server-world 12345
```

Terminal 2:

```bash
./build-batch3/voxel-client-server/voxel_world_client \
  127.0.0.1 43126 -1 2 -3
```

This requests chunk (-1, 2, -3), validates the response and prints a block histogram. The server creates the world metadata on first use and gets chunk data from its cache, disk or generator.

### Root world preview

```bash
./build-batch3/voxel_world_preview
```

The preview generates a small sample 3D region, gives adjacent chunk data to the greedy mesher and renders the resulting mesh with diagnostic materials.

## 6. Run the graphical application

### Single-player

```bash
./build-batch3/voxel-application/voxel_app \
  --mode singleplayer \
  --world ./worlds/my-world \
  --seed 12345
```

Options:

- `--mode singleplayer`: local generated world; this is the default mode.
- `--world PATH`: directory for the local world's metadata and chunks.
- `--seed NUMBER`: unsigned 64-bit seed for a new world.
- `--seed random`: choose a random seed when creating a new world.
- `--view-distance N`: chunk radius in all three axes, from 0 to 4; default 1.
- `--help`: print application options.

The number of chunks requested for a full cubic region is `(2 × view-distance + 1)^3`: default view distance 1 gives 27 chunks. Existing world metadata determines the saved world's seed/configuration when reopening it.

### Multiplayer on one machine

The server currently binds to `127.0.0.1` in source code. It cannot accept connections from other computers with this configuration. Use the loopback recipe below to run one server and two or more local client processes.

Terminal 1 — server:

```bash
./build-batch3/voxel-client-server/voxel_world_server \
  43126 ./worlds/multiplayer-world 12345
```

The positional arguments are `[port] [world-directory] [seed]`. Defaults are port 43126 and `./worlds/voxel-demo-v3` when omitted. Keep the seed and directory consistent when restarting the same world.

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

The client mode is controlled by the server's world data. `--world` and `--seed` are local single-player options and are not accepted in client mode. The current Welcome message assigns a client ID but does not include a formal spawn point, so clients use the same provisional starting position. Player positions and movement are not replicated yet; only world chunks and accepted block edits are shared.

Stop clients with Escape and stop the server with Ctrl+C. Accepted edits are saved by the server before being broadcast. Restart the server using the same world directory, reconnect a client and revisit the edited region to check persistence.

## Texture atlas

The block catalogue is `voxel-client-server/assets/blocks.json`. The atlas layout is described by `voxel-application/assets/textures/atlas_mapping.json`, which defines a 4-column × 4-row atlas and named tiles for stone, basalt, crystal, soil, grass top, dirt, grass side, sand and water.

The expected image path is:

```text
voxel-application/assets/textures/blocks_atlas.png
```

That PNG is not in the current source snapshot. The app detects the missing atlas and uses diagnostic material colours, so the rest of the application can be tested without final artwork. Supply an image whose tiles match the mapping JSON before expecting textured block materials. Keep the JSON mapping and block catalogue in sync when adding or changing materials.

## 8. Tests

After the root build, run:

```bash
ctest --test-dir build-batch3 --output-on-failure
```

To list registered tests without running them:

```bash
ctest --test-dir build-batch3 -N
```

The suite currently contains ten tests covering generator output, greedy meshing, world-service persistence, real TCP world transfer, protocol validation, transport behaviour, application core, graphics setup, block raycasting and remote world-source/edit behaviour. See [Testing](TESTING.md) for what each group covers and what still needs manual interaction checks.

## 9. Troubleshooting

- **GLAD configure/download failure:** check Git/network access and re-run the root configure. GLAD 2 v2.0.8 is fetched on first configure.
- **Jinja2 missing:** install `python3-jinja2`, then re-run CMake configure.
- **GLFW/GLM/OpenGL package missing:** install the Ubuntu development packages above.
- **Asio header not found:** install `libasio-dev`; otherwise ensure a Boost 1.70+ CMake package is available for the fallback.
- **Address already in use:** use another port for the server and the matching `--server HOST:PORT` in every client.
- **Client cannot connect from another computer:** this is expected; the server is hard-coded to bind to `127.0.0.1` in this prototype.
- **Blocks show diagnostic colours:** `blocks_atlas.png` is not installed; this is the expected fallback.
- **A block edit is rejected as a conflict:** an edit request's expected old block no longer matches the authoritative value. Wait for the previous edit result and aim at the current target before trying again.
- **Chunk/world metadata version mismatch:** do not reuse old version-2 generator worlds as version 3. Create a new world directory or retain the older world unchanged for a future importer.

## Roadmap

Feature status, planned gameplay/networking work and release hardening are tracked in [`ROADMAP.md`](ROADMAP.md).
