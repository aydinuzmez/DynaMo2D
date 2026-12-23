# Rig editing

Use the Rig menu to show the native rig dock, create bones and constraints, choose skins and switch between Setup and Pose modes. The dock lists object names and includes rig properties. The viewport shows bones, hierarchy lines, selection and IK target markers. Setup drag commits through the project API. Pose drag updates the instance and supports reset or an explicit grouped setup commit of bone overrides. Delete Selected Subtree asks for confirmation and follows the same reference validation as CLI edits.

File Open, Save and Save As use native dialogs and safe project replacement. Open failures retain the current project. Closing or replacing a dirty project offers Save, Discard and Cancel.

The full slot, skin and attachment editing workflow is available through typed project commands. The native dock covers inspection, order and skin selection. Bone names are shown in the dock. The viewport scale gizmo is uniform.

## DynaMo shared rigs

Use Link Character to choose an embedded rig. Use Preview Character or double-click a character in the rig hierarchy to switch the viewport. The inspector lists the source and override count. The Rig menu exposes character skin, bone translation and length, reset, Make Unique and external refresh controls. The full override contract is available through the project command API. The preview shows one character at a time.

Cross-directory Save As rebases registered paths without copying assets. The relocated document opens as a clean session. See [shared rig assets](SHARED_RIG_ASSETS.md).

## Constraint authoring

In Setup, select a bone and use Add IK Constraint or Add Transform Constraint. Edit an existing constraint in its Inspector sections. In the dialog, choose the affected bone, a direct child for two-bone IK, and the target. IK and aim can use a world point. Transform constraints use a bone target and can use either local or world coordinates. Evaluation order sorts by the entered value and then by persistent ID. The hierarchy order remains separate. The project journal validates references and evaluation dependencies and commits the accepted dialog as one edit.

The Inspector and hierarchy describe the chain and target. In the viewport the selected constraint highlights its target and chain, and a failed solver displays a marked target and the evaluator diagnostic. Rotating a bone that a constraint sets moves a free target around the joint instead of changing the bone, and a target can be dragged in Animate. Both write the constraint position in Setup and its position channels in a clip. Animate retains the existing Inspector keying and transient previews. Structural configuration belongs to master Setup. Standalone duplicated constraints start disabled.
