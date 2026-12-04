# Contributing

Thanks for taking an interest in Voxel Ecosystem. The project is a C++17 monorepo with separate renderer, world-generation and networking/meshing components plus an integrated graphical application.

## Before changing code

1. Read [the architecture guide](docs/ARCHITECTURE.md) to understand module boundaries and thread ownership.
2. Check [the roadmap](docs/ROADMAP.md) and [implementation status](IMPLEMENTATION_STATUS.md) to see whether the work is already planned or implemented.
3. Keep changes within the relevant module where possible. Avoid adding OpenGL dependencies to the generator or greedy mesher.
4. Preserve the original numeric block IDs and consider world-save and network protocol compatibility before changing data structures.

## Build and test

Use the root build for changes that cross module boundaries:

```bash
cmake -S . -B build-batch3 -DCMAKE_BUILD_TYPE=Debug
cmake --build build-batch3 --parallel
ctest --test-dir build-batch3 --output-on-failure
```

Run targeted component tests while iterating, but run the full CTest suite before submitting an integration change.

## Design boundaries

- Keep C++ interfaces and core libraries on C++17.
- Keep `procedural-world-generator` deterministic and independent of graphics/network code.
- Keep greedy meshing renderer-neutral.
- Keep worker/network callbacks away from GLFW/OpenGL calls. Transfer completed data to the application thread.
- Preserve 64-bit world/chunk coordinates and correct negative-coordinate division/modulo.
- Keep local and remote chunk acquisition behind `IWorldSource` and block editing behind `IWorldEditSource`.
- Treat block IDs, generator versions, chunk-storage formats and protocol versions as compatibility contracts.
- Persist an authoritative server edit before broadcasting it.
- Include boundary-neighbour invalidation when a voxel edit changes a chunk face.

## Code quality

The project enables strict compiler warnings (`-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion` on GCC/Clang and `/W4 /permissive-` on MSVC). New code should build without introducing warnings under the configured flags.

Add tests for normal cases, invalid data, coordinate boundaries, negative coordinates, stale requests, timeouts/disconnects and persistence as appropriate to the change.

## Documentation expectations

Update the relevant component README and any affected sections of:

- `README.md`
- `docs/ARCHITECTURE.md`
- `docs/BUILDING_AND_RUNNING.md`
- `docs/ROADMAP.md`
- `docs/TESTING.md`
- `IMPLEMENTATION_STATUS.md`
- `CHANGELOG_BATCH3.md`

Document new command-line options, required assets, protocol/save-format changes, known limitations and manual verification steps. Do not state that a feature is manually verified unless it has actually been run.

## Pull requests

A useful pull request should explain the problem, the architectural impact, the tests run, any manual checks performed and any compatibility consequences. Keep unrelated formatting/refactoring separate from functional changes where practical.

## Licence

No repository-level licence is included yet. Until the maintainers select and add one, do not assume that the project permits reuse or redistribution.
