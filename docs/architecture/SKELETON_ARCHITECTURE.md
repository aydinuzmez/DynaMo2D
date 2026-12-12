# Skeleton architecture

The document registry stores typed skeleton, bone, slot, region, skin and constraint records. All authoring records retain the persistent identity, history, validation and notification rules of the existing project model. Skeletons are project roots. The same document may contain several independent rigs and ordinary project nodes.

`compile_rig` reads one skeleton from a specific document revision and produces a shared immutable definition. Each `RigPose` owns its local and world transforms, input overrides and evaluated regions. The viewport converts evaluated regions to renderer items using the existing texture and blend pipeline. See [ADR 0006](../decisions/0006-rig-project-nodes.md).
