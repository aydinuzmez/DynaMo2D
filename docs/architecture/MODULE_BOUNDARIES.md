# Module boundaries

The headless host and desktop host both link the core. The desktop host also links the renderer and Qt. The renderer depends on Dawn and a thin platform surface adapter. The core and future runtime remain independent of Qt, Dawn, CPython, MCP, and the editor.

Project commands target stable identifiers and operate in transactions. The separate authoring format target reads and writes versioned JSON. Future schema versions will use explicit migrations. Performance-sensitive data will use data-oriented layouts based on measured access patterns. The owning host controls resource lifetimes using RAII.
