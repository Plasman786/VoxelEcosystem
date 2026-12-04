# Procedural World Generator

A standalone C++17 generator for a three-dimensional voxel density/material field. Chunks are 16 × 16 × 16 and identified by signed 64-bit X/Y/Z chunk coordinates. There is no heightmap or configured vertical world boundary; the integer coordinate model is finite at its signed 64-bit limits.

## Responsibility in the ecosystem

This project owns the core world data types used by the rest of the repository:

- `BlockId`: stable numeric block identifiers.
- `Chunk`: a 16³ collection of block IDs.
- `ChunkCoord`: signed 64-bit chunk coordinates and correct world/local coordinate conversion, including negative positions.
- `WorldConfig` and `TerrainGenerator`: deterministic world generation.
- `WorldMetadataStorage` and `ChunkStorage`: versioned persistent world/chunk files.

The networking/server project uses these types to generate and persist authoritative server chunks. The application uses them for local single-player worlds and for the data received from the server. This library has no OpenGL or network dependency.

## Generation model

The current density field uses deterministic integer-lattice 3D gradient noise sampled from global voxel coordinates, so adjacent chunks share the same underlying field. Generator algorithm version 3 adds detail and deterministic material/aquifer fields. Exposed upward-facing surfaces can become grass or sand, other exposed surfaces become soil, interiors use stone/basalt/crystal, and some enclosed cavities become water. There is no global sea-level plane. This remains a procedural prototype rather than a finished biome system.

## Build and test independently

From the monorepo root:

```bash
cmake -S procedural-world-generator \
  -B procedural-world-generator/build \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build procedural-world-generator/build --parallel
ctest --test-dir procedural-world-generator/build --output-on-failure
```

## Inspect a generated chunk

```bash
./procedural-world-generator/build/worldgen_cli \
  12345 0 0 0 y 8
```

Arguments are `<seed> <chunk-x> <chunk-y> <chunk-z> <axis> <slice-index>`. Axis is `x`, `y` or `z`; slice is 0–15. The CLI prints a 16 × 16 ASCII slice and occupancy count.

## Profile a region

```bash
./procedural-world-generator/build/worldgen_profile 12345
./procedural-world-generator/build/worldgen_profile 12345 -2 -2 -2 5
```

The optional region starts at a chunk coordinate and uses a count of chunks on each axis (1–16). The profiler reports occupancy distribution, empty/full chunk counts and totals per block ID. Region profiling is useful when changing density/material parameters; keep the density threshold global rather than recalculating it per chunk, or chunk boundaries can become discontinuous.

## Persistence and compatibility

`WorldMetadataStorage` writes a versioned world file containing the seed and noise parameters. `ChunkStorage` writes a versioned chunk file containing its 3D coordinate and all 4096 uint16 block IDs. Both formats use explicit little-endian fields and CRC-32 checks. Chunk writes use a temporary file and same-directory rename. Generator version 3 worlds reject version-2 metadata rather than mixing algorithms. The old legacy `.dat` format is not imported yet; source legacy data is left untouched.

Block numeric IDs are part of the save/network compatibility contract. If changing or adding block IDs, update the C++ enum, `voxel-client-server/assets/blocks.json`, texture mapping and any relevant persistence/protocol tests together.

## Build in the full workspace

The recommended full build is from the monorepo root:

```bash
cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
cmake --build build-batch3 --parallel
ctest --test-dir build-batch3 --output-on-failure
```

The workspace root also builds the root `voxel_world_preview`, which connects generation to greedy meshing and OpenGL rendering.

## Roadmap

The generator's future work is included in [`../docs/ROADMAP.md`](../docs/ROADMAP.md): legacy save import, generator/material refinement and later performance profiling are potential workstreams. Any generator algorithm change must include an explicit generator-version and save-compatibility decision.
