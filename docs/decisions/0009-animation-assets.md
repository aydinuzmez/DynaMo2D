# ADR 0009 — Animation assets and sampling

Store an editable clip as a typed root in the existing project journal. Target references use the master rig and stable node IDs. Clip-local key and event identity is explicit. A clip belongs to the source rig when a character becomes unique. Copying a rig does not silently bind source animation to new bone IDs.

Runtime compilation captures immutable clip data and resolves bone indices once. Instances share compiled clips and keep their own clocks and pose inputs. Start from the character's resolved setup. Apply sampled setup-relative channels, then resolve existing FK, constraints and attachment output. Sampling and playback do not mutate the document.

Use signed 48 kHz ticks and strict time ordering per track. Frame rate changes affect the authoring grid only. Bézier handles are normalized against the outgoing key segment with ordered time handles and unrestricted finite value handles.
