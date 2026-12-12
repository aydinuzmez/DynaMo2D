# Runtime skeleton

`CompiledRig` stores dense parent-first bones with parent indices and exclusive subtree ends. Persistent project IDs resolve to indices inside that definition. Slots retain a dense bone index. Regions, skins and constraints are read-only definition data. Multiple `RigPose` instances share the immutable definition and own separate evaluation buffers. Pose views are borrowed until the next mutation or evaluation.

Compile on the project owner thread. Share immutable definitions across threads and assign each mutable pose to one owner at a time. Recompile after relevant document commits. The native library has no Qt, Dawn, Python or MCP dependency. Runtime export, binary layout and engine bindings remain future interfaces.

## Character instances

Resolve dependencies at the host boundary. A character can reuse the same compiled setup as other characters with different appearance. A character with effective setup or constraint changes shares only with an equivalent configuration. Instances own independent pose buffers and never read external files during frame evaluation. Hosts explicitly acquire a new snapshot after an edit. Future clips bind a rig root ID and persistent bone IDs before evaluation. Dense indices belong only to the resolved definition.
