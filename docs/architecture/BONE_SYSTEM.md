# Bone system

A bone belongs directly to a skeleton or another bone. Its project affine transform is the setup transform. The display segment starts at the local origin and ends at positive X times the authored length. Zero length is valid for a pivot. Visibility and RGB affect editing overlays. Parent links drive pose evaluation.

Create, rename, transform, duplicate and reparent bones through the project command API. Duplicate creates one bone with a new ID and copies the source setup and bone properties. Reparent supports preserving either local or world space. Subtree deletion requires removing external references in the same command group.
