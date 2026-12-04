# Development roadmap

This roadmap records the intended direction after the current Stage 4D milestone. It separates completed capabilities from proposed work. The ordering is a planning sequence and can change when implementation dependencies or test results suggest a better order.

## Current milestone: Stage 4D — block selection, editing and replication

**Status: implemented, automated tests passing, and manual multiplayer verification completed.**

Delivered:

- Integer-grid 3D DDA raycasting from the camera, with six-block reach.
- Selection outline separate from chunk meshes.
- Left-click break and right-click placement, with keys 1–7 for material selection.
- Separate asynchronous `IWorldEditSource` interface for local and remote modes.
- Local edit worker with persistence and coordination with chunk generation.
- Protocol-v2 compare-and-set edits, server persistence before broadcast, and source-client IDs for safe request correlation.
- Main-thread application of authoritative edit events and invalidation of edited chunks/boundary neighbours.
- Automated raycast, persistence, protocol, conflict, disconnect, request-correlation and two-client tests.
- Full development-laptop build and 10/10 CTest pass; manual two-client live update in both directions and server-restart persistence check confirmed.

Known boundaries remain: the camera is free-flying; there is no avatar movement synchronisation, server-side reach validation, permission system, authentication, TLS, reconnect handling or remote deployment configuration.

## Stage 4E — player controller, movement and collision

**Status: planned.**

Goal: replace free-flying inspection movement with a first player controller while retaining a developer free-camera mode for testing.

Proposed scope:

- Separate player/controller state from the render camera.
- Ground-plane movement, vertical velocity, gravity and jumping.
- A player-sized axis-aligned bounding box (AABB).
- Collision against solid voxels, with water remaining non-solid under the current block rules.
- Ground detection, stepping/falling behaviour and movement constrained by loaded world data.
- Correct handling of negative coordinates and chunk-boundary collision queries.
- Tests for corners, ceilings, floors, narrow spaces, unloaded chunk edges and high-speed movement/tunnelling cases.

A previous design discussion suggested an initial player footprint around 0.6 × 0.6 blocks and height around 1.8 blocks. Those are starting parameters to validate, not fixed requirements.

## Stage 4F — multiplayer player state and spawn information

**Status: planned.**

Goal: make connected users represent actual players in a shared world, not just independent cameras viewing the same server world.

Proposed scope:

- Extend the handshake/world information so clients receive an authoritative spawn location and relevant world metadata.
- Define a versioned player-state message containing world position, orientation and movement state.
- Publish player updates at a controlled rate and avoid tying network traffic directly to the render frame rate.
- Interpolate remote player state for smooth rendering and handle stale/out-of-order updates.
- Add player join/leave notifications and stable IDs.
- Integrate player physics locally while keeping server-side validation in mind.

This stage depends on a defined player controller and a protocol design that can evolve without confusing player IDs, block-edit request IDs and chunk request IDs.

## Stage 4G — gameplay systems and block behaviour

**Status: planned.**

Goal: move from a world-inspection prototype towards a playable voxel sandbox.

Potential scope:

- Inventory/hotbar model rather than only direct number-key material selection.
- Block interaction rules and place/break restrictions.
- Block metadata and future custom hitboxes/shapes.
- Crafting or other construction mechanics, if retained in the project design.
- Clear separation between visual material, collision shape, solidity and interaction behaviour.

The existing block catalogue is a useful starting point, but catalogue schema/versioning will need deliberate treatment before adding more block properties.

## Stage 4H — multiplayer authority, permissions and reliability

**Status: planned.**

Goal: strengthen the server beyond the current trusted local prototype.

Potential scope:

- Server-side reach validation for block edits based on authoritative player state.
- Permissions/roles and world-edit policies.
- Authentication and session lifecycle.
- Reconnect/resume behaviour and explicit handling of outstanding requests after disconnect.
- Rate limits and bounded per-client work/queues.
- Clear error reporting and server-side audit/logging for edits.
- A threat-model and protocol review before any remote-hosting mode is considered.

The current server validates block IDs and expected old values, but it does not yet prove that an edit is within a player's reach or that a client is authorised to edit a region.

## Stage 4I — deployment and operations

**Status: planned; depends on Stage 4H.**

Goal: make the dedicated server deployable and maintainable outside a single-machine development test.

Potential scope:

- Configurable bind address and explicit safe defaults.
- Network encryption/authenticated transport where appropriate.
- Linux service configuration and clean startup/shutdown.
- Configuration files and command-line settings for world directory, seed, port, cache and worker counts.
- Backups, retention, save validation and recovery documentation.
- Server metrics, structured logs and operational health checks.
- Documented firewall/network requirements and deployment checklist.

Until this work is completed, the server remains loopback-only and should not be exposed to a LAN or the public internet.

## Stage 5 — performance, scale and world tooling

**Status: exploratory.**

Candidate areas to profile and prioritise after core gameplay/network correctness:

- Chunk generation and mesh throughput under larger view distances.
- Memory/cache behaviour and chunk eviction.
- Network payload compression and delta/update strategies.
- More efficient mesh upload and draw submission.
- World inspection/editing tools and profiling output.
- Larger-world regression fixtures and performance benchmarks.

Optimisations should follow measurements rather than assumptions. Preserve deterministic generation, chunk-boundary correctness and protocol/save compatibility while optimising.

## Parallel workstreams

These can progress alongside the numbered stages without blocking the core architecture:

### Texture artwork and material polish

The atlas loader and mapping JSON are integrated. The actual `blocks_atlas.png` art is missing from this source snapshot. Complete a 4 × 4 atlas whose tiles match `voxel-application/assets/textures/atlas_mapping.json`, then visually review tiling, UV seams, water transparency and mip/filter behaviour.

### Legacy world import

The old `.dat` format is not currently imported. A future importer should be read-only against original data, validate source files, preserve the original files and convert into a new versioned world directory. Do not silently mix legacy chunks with generator-version-3 worlds.

### Documentation and release engineering

Keep the architecture, build/run guide, roadmap, implementation status and protocol/save compatibility notes updated whenever public interfaces or formats change. Add a repository licence before describing the project as open source.

## Milestone completion standard

A stage should not be marked complete based solely on code being written. At minimum, a stage should have:

1. A clear scope and architecture/design decision.
2. Automated tests for core logic and failure paths.
3. A full root build and CTest run on the supported development platform.
4. Manual integration checks where the feature touches graphics, networking, persistence or user input.
5. Updated documentation for how to build, run, configure and test the feature.
6. A status/changelog entry identifying any known limitations and compatibility changes.
