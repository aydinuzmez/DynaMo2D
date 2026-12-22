# Architecture overview

The application is a native 2D skeletal animation editor. It has a C++23 core, a headless host, and a Qt Widgets host with a Dawn viewport. Rigging, animation, deformation and their editing operations share one command surface.

The core owns application lifecycle services. Hosts own the core and consume public headers. The renderer owns graphics resources outside the core and accepts a native surface from a platform adapter.

The [native project core](CORE_ENGINE.md) and authoring JSON adapter serve both the headless host and the desktop editor.

## Editor

[Editor presentation](EDITOR_PRESENTATION.md) covers panels and property editing, and [editor input](EDITOR_INPUT.md) covers actions, shortcuts and routing.

## Animation and deformation

See the [animation system](ANIMATION_SYSTEM.md) and [deformation](DEFORMATION.md).

## Rigging

[The skeleton architecture](SKELETON_ARCHITECTURE.md) connects typed project records to independent runtime pose instances. See [inheritance](TRANSFORM_INHERITANCE.md), [pose evaluation](POSE_EVALUATION.md), [slots](SLOT_SYSTEM.md), [region attachments](ATTACHMENTS.md), [skins](SKIN_SYSTEM.md), [constraints](CONSTRAINT_SYSTEM.md) and [rig editing](RIG_EDITING.md).

[Shared rig assets](SHARED_RIG_ASSETS.md) documents DynaMo's linked-character authoring and runtime model.
