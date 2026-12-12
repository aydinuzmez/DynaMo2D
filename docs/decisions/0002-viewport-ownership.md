# ADR 0002 — Native viewport ownership

Accepted. Qt owns the native window on the GUI thread and Dawn owns GPU resources. A platform adapter supplies the native presentation surface. Asynchronous initialization and redraw-on-demand keep presentation tied to window events. A dedicated render thread will be considered when measured workloads justify synchronization and ownership changes.

The canonical build resolves Qt and Dawn through the vcpkg manifest. A local validation build may explicitly select the same pinned upstream Qt and Dawn releases through CMAKE_PREFIX_PATH. This build is recorded separately because its packaging and link settings differ from vcpkg.
