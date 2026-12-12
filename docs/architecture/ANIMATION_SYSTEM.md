# Animation system

## Authoring and persistence

An animation clip is a typed project root identified by a persistent ObjectId. It references an embedded master skeleton by ID. Tracks identify a stable rig node and a channel. Key and marker identities are unique within their clip. The project tracks an identity watermark across normal edits and undo/redo. New keys use IDs above that watermark. Duplicate Animation creates a fresh clip ID and preserves its clip-local IDs. Duplicate Rig and Make Unique leave existing clips bound to the original rig. Binding a clip to a unique copy requires explicit remapping.

Use CreateObject, RenameObject, DeleteObject, DuplicateAnimation and UpdateRig for clip operations. EditAnimationKeys batches insertion, replacement, retiming and deletion against one clip. Track edits and key identity collisions validate before commit. Two keys at the same time in the same channel are rejected. Clip duration and frame rate edits keep tick positions unchanged. The v4 writer persists tracks, events, loop bounds and the identity watermark. Projects without animations continue to write the applicable v1, v2 or v3 format. All three legacy formats remain readable.

## Time, curves and poses

One tick is 1/48,000 second. Frame coordinates are converted by rounding to the nearest tick, with halfway cases away from zero. Valid authoring frame rates are 1 through 1,000 fps. Runtime positions clamp to the clip duration. Before the first key, a track contributes no value. The last key holds through the clip end.

Stepped segments retain the previous value. Linear interpolation uses the authored numeric channel. Cubic Bézier handles are outgoing normalized time/value coordinates. Handle times must be ordered in [0,1]. Handle value coordinates may overshoot. Evaluation bisects the time polynomial for 48 iterations, then evaluates the value polynomial. Rotation is a signed, unwrapped radian channel, preserving multi-turn values. Draw order, IK bend and attachment keys are stepped.

Compile the master rig layout and resolve target indices once. Bind the immutable compiled clip to any resolved character with the same document, master ID and rig content revision. The character supplies its own resolved setup, skin and image overrides. Bone translation adds in parent-local axes. Rotation, scale multipliers and shear compose a local delta after the setup linear matrix. Slot tint, constraint mix and transform-constraint influences are absolute normalized playback values. Point-target IK coordinates use absolute rig-space positions. Attachment choice and draw order are discrete. The runtime applies sampled channels to transient pose inputs, then evaluates FK, constraints, attachments and draw order. Viewport rendering consumes the result.

## Layers and events

Layers evaluate in array order. Override blends the accumulated channel toward the sampled value. Additive blends the sampled displacement from neutral. Scale neutral is 1. Translation, rotation and shear neutral are 0. Tint and constraint mix use the resolved setup as neutral. Missing channels preserve the preceding value or the setup when a prior layer has not written the channel. Discrete values switch when their layer reaches half weight. A crossfade uses overlapping clip clocks and increasing weight on the incoming override layer.

Each AnimationPlayback owns its integer clock, direction, quantized speed and loop flag. Tick advancement carries the fixed-point remainder to avoid accumulated floating-point drift. Seek is silent. Event collection traverses (old,new] forwards and [new,old) backwards. Loop restart emits markers at the restart boundary. Equal-time markers use ascending ID order forwards and descending ID order backwards. A caller-specified limit bounds event output on large steps. The clock advances through the full step even when event output overflows. Each playback clock exposes its own events, including during a crossfade.

## Editor foundations

The Animation dock offers a playhead, clip and channel selection, Dopesheet and Graph tabs, play/reverse/stop, repeat and loop edits, frame snapping, key selection and one-transaction dragging. Copy, paste, delete and time scaling operate on the selected channel. Bézier handle visualization, dragging, numeric edits and graph value dragging use the same journal. Animate Mode manipulates transient bone poses. Auto Key or Key Edited commits changed translation, rotation or scale channels to the clip. Unkeyed edits remain transient and are cleared on a playhead or clip change. Setup Mode continues to use the original rig commands.

The Dopesheet draws filtered lanes with rig hierarchy paths. Selection and drag edits are confined to one channel at a time. Key Active/Selected/Shown operate on existing channels. They do not automatically create every possible rig property channel. Onion skinning draws non-pickable bone outlines from a separate pose sampled two frames before and after the playhead. External animation assets, animated path/physics systems and runtime state machines remain future work.

### Phase 05.1 Dopesheet

The timeline and Graph Editor share clip-local key selection. Dopesheet rows resolve to stable rig target and property pairs. Filtering and collapsing tracks only change visibility. Gestures preview locally and completed edits submit one key batch to the authoritative command journal. Clipboard entries preserve stable channel targets and get fresh key IDs when applied. An occupied destination rejects the entire batch. See the [channel readiness audit](ANIMATION_CHANNEL_READINESS.md) for future property and value type work.
