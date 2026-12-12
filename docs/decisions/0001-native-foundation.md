# ADR 0001 — Native foundation

Accepted. Use C++23 and CMake/Ninja with a pinned vcpkg registry. Keep the engine independent of its hosts. Use Qt 6 Widgets for the desktop and Dawn for Metal and Direct3D 12 presentation. The host and its platform surface adapter own native window integration. Reserve Python and MCP for adapters to a common command API.
