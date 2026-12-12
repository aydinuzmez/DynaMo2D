# GPU resource management

The Qt surface adapter owns native integration. SceneRenderer owns Dawn instance, surface and device, and GpuScene owns the queue, shared camera uniform, vertex and index buffers, four pipelines, two samplers and cached texture bindings. Buffers grow geometrically to a per-buffer 128 MiB limit. Pending submissions retain Dawn references when a cache entry or buffer is replaced. Surface unconfiguration precedes release of device-owned state.

The GUI thread creates and submits frames. Adapter and device completion, capture mapping and timestamp mapping use the Dawn event pump. Resize and DPR changes reconfigure on the next exposed draw. Minimized windows do not acquire textures. On device loss the viewport discards device-owned state and makes one recovery attempt. A repeated failure is surfaced in the viewport status. The capture and profiling paths leave timing absent until a mapping completes.

Diagnostics include uploaded bytes, draw batches, vertices, triangles, textures, pipeline count and estimated live buffer/texture bytes. Estimates exclude presentation textures, driver overhead and allocations retained by in-flight work.
