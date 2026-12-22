# Core engine

The C++23 `foundation_core` target owns value math, project state, hierarchy evaluation, and transactional editing. It depends only on the standard library. The optional `foundation_format` target links the core and uses pinned nlohmann JSON internally. Qt, Dawn, Python and MCP remain outside both public APIs.

Hosts own projects and edit them through a single command surface. A document is single-owner-thread state. Runtime snapshots contain dense, immutable parent-first records suitable for evaluation clients and worker threads. Authoring objects are concrete records. Typed skeleton records use the same stable IDs and journal. The runtime compiles them into shared immutable definitions and independent pose instances.

See [project model](PROJECT_MODEL.md), [commands](COMMAND_SYSTEM.md), [object identity](OBJECT_IDENTITY.md), [math](MATH_CONVENTIONS.md), and the [public API](../api/CORE_API.md). [Skeleton evaluation](SKELETON_ARCHITECTURE.md) is implemented. Runtime package export and the [Unity runtime](../development/UNITY_RUNTIME.md) are implemented. The plugin ABI and Unreal runtime are planned.
