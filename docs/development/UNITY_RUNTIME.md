# Unity runtime import and playback

The DynaMo2D Unity package supports Runtime v1 JSON and binary packages in the built-in render pipeline. The verified host is Unity 6000.3.23f1 Editor and a macOS ARM64 Player with Metal.

1. Configure DynaMo2D with `FOUNDATION_PROJECT_FORMAT=ON` and `FOUNDATION_RUNTIME_BRIDGE=ON`. Build the `dynamo_runtime_bridge` target for the Unity host architecture.
2. In Unity Package Manager, add [the local DynaMo2D package](../../runtimes/unity/package.json). Place the matching native bridge in the Unity project's `Assets/Plugins` and enable it for the Editor and Player platform and architecture.
3. In the editor, use **Export for Game Engine** in the project menu and choose a folder under Unity `Assets`. It writes the rig as `.dynrt` with its atlas, and a later export to the same folder updates these files and keeps the ones Unity adds. For an export from the command line, copy the runtime export and its declared atlas manifest and PNG pages into a folder under Unity `Assets`. Preserve their relative paths. Name the package payload with the extension `.dynrt`; the importer detects JSON or binary from its contents. The imported asset contains the native payload, clip metadata and materials. Unity reimports it when its atlas manifest or page changes.
4. Add **DynaMo2D → Rig Player** to a GameObject and assign the imported rig asset. Select the initial clip by its zero-based index and enter Play Mode. The component also exposes `ShowPose()`, `Seek(clip, tick)` and `Play(clip)`. The clock uses 48,000 ticks per second, and Play stops at the final tick unless looping is enabled.

The importer consumes the package with its declared atlas. It restores trimmed and rotated regions. Players using one imported rig share the compiled skeleton, clips and atlas bindings. Each player owns its playback clock, pose, procedural overrides and physics state. This checkpoint supports textured regions and deforming mesh attachments with Normal, Additive, Multiply and Screen blending. Clipping supports ordinary and inverse masks through the configured end slot. The renderer uses primary and secondary tint and animated draw order. Use Linear color space and a stencil-backed camera target. Unreal integration targets v1.1.

Use `Play(clip, true)` for the authored loop range or the whole clip when no range is authored. The end tick is inclusive. `Seek` pauses at an exact tick, `Pause` retains the current frame, and `AdvanceTicks` steps active playback by an exact elapsed interval. Bone metadata exposes stable IDs. `SetBoneLocalOverride` replaces the bone’s parent-local affine transform before constraint evaluation for that player only. The override survives seek, loop and Setup sampling. Use `ClearBoneLocalOverride` to restore animation input. Disabling the player or replacing its asset clears overrides.

Use `SelectSkin(skinId)` with a stable package ID. Null restores the fallback. `SetAttachment(slotId, key)` selects a placeholder. An empty key hides the slot and null restores the animated or Setup key. Explicit keys persist across skin changes and hide the slot if neither skin resolves them. `SetSequenceFrame(attachmentId, index)` holds a zero-based frame. `ClearSequenceFrame(attachmentId)` restores authored playback. These selections are local to the player and clear on disable or asset replacement.

Use `CrossFade(clip, durationTicks, curve)` to transition from the current clip. The target starts at tick zero. Both clips advance during the fade. Numeric channels blend relative to Setup, including channels keyed by only one clip. Discrete channels follow the native half-weight rule. The default curve is linear. A custom Unity `AnimationCurve` must start at (0, 0) and end at (1, 1). Seek, Play or ShowPose cancels an active transition.

Use `SetLayers` to set up to 16 ordered overlays, each with an explicit clip, sample tick, weight and Override or Additive mode. Overlay sample ticks stay fixed until the caller changes them. Overlays apply after the base or crossfade and remain local to the player. Call `SetLayers()` to clear them.

Subscribe to `DynamoRigPlayer.EventReceived` for clip-local markers. The event carries clip index, marker ID, tick, name and a None, Boolean, Number or Text payload. Seek, Setup, initial Play and explicit overlays are silent. Playback delivers markers crossed in (previous tick, next tick], ordered by tick and ID. A loop emits its end marker when reached and its start marker once on each wrap. The incoming clip owns events during a fade. Callbacks run after pose and clock commit. A subscribed advance that exceeds the native event budget (1,024 markers per call) rejects before advancing or notifying listeners.

## Native Unity acceptance fixture

Use a disposable Unity project with the package and bridge installed. The [fixture source and atlas](../../tests/runtime_hosts/unity/Player/Fixture) are synthetic. Export the source rig (`bf29d7e4632e16f00000000000000001`) using `foundation_headless export-runtime`, once with `json` and once with `binary`, both referencing `atlas.json`. Save the outputs in `Assets/Fixture` as `rig-json.dynrt` and `rig-binary.dynrt`. Copy the fixture atlas and PNG alongside them.

Place [PackagedRigSmoke.cs](../../tests/runtime_hosts/unity/Player/PackagedRigSmoke.cs) in `Assets` and [BuildPackagedRigSmoke.cs](../../tests/runtime_hosts/unity/Player/BuildPackagedRigSmoke.cs) in `Assets/Editor`. Run the Unity Editor with `-batchmode -quit -executeMethod BuildPackagedRigSmoke.Run`, setting `DYNAMO_UNITY_PLAYER_OUTPUT` to an absolute disposable `.app` path. Then run that app's executable with `-batchmode -logFile player.log`, leaving graphics enabled. Require successful process exits, both Editor markers (`DYNAMO_UNITY_IMPORT_REIMPORT_PASS`, `DYNAMO_UNITY_PLAYER_BUILD_PASS`), six exact Player frame markers and `DYNAMO_UNITY_PACKAGED_RUNTIME_PASS`.

For PRO-073, export the [Appearance fixture](../../tests/runtime_hosts/unity/Player/Appearance) with the same rig ID and manifest name. Place both payloads, the atlas and PNG under `Assets/Appearance` using the filenames above. Require both PRO-073 Player markers.

For PRO-076, run `python3 tests/runtime_hosts/unity/Player/prepare_mesh_reference.py HEADLESS EDITOR UNITY_PROJECT/Assets/Mesh` before building the fixture. The script stages both package encodings, native pose samples and Metal reference frames. Require all six PRO-076 Player markers.

For PRO-077, run `python3 tests/runtime_hosts/unity/Player/prepare_constraint_reference.py HEADLESS UNITY_PROJECT/Assets/Constraints`. The packaged fixture compares the matrices exposed by `CopyBoneTransform` against native samples and independent solver expectations. The returned affine matrix is in rig space.

For PRO-078, run `python3 tests/runtime_hosts/unity/Player/prepare_render_reference.py HEADLESS EDITOR UNITY_PROJECT/Assets/Render` and require all six PRO-078 Player markers.

For PRO-079, reuse the PRO-077 constraint assets and require both instance-isolation markers from the packaged Player.

### Runtime diagnostics

Read `DynamoRigPlayer.LastFrameGeometry` for the drawable, vertex and index counts from the last successfully displayed pose. Counts include clipping geometry and clear when the player is disabled. In a profiling-enabled build, inspect `DynaMo.Runtime.Evaluate` for native animation evaluation and draw-data generation and `DynaMo.Runtime.Upload` for Unity mesh updates on the CPU.

For PRO-080, reuse the PRO-076 mesh assets and run the packaged Player smoke. Require all three `PRO-080 instances=` measurements and `DYNAMO_UNITY_RUNTIME_DIAGNOSTICS_PASS`. See the [benchmark scope and measured results](PHASE_07_VERIFICATION.md#pro-080-unity-runtime-diagnostics-and-performance).
