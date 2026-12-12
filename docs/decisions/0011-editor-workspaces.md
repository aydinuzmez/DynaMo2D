# ADR 0011 — Editor workspace persistence

Accepted for the Phase 07 presentation increment.

Workspace layouts persist versioned Qt main-window dock and toolbar state in per-user settings. Each participating dock or toolbar has a stable object name. Built-in workspaces apply a known arrangement when a saved layout is absent or cannot be restored. A custom workspace copies the current layout. Viewport focus is transient and stores the layout from before docks were hidden.

The editor keeps project ownership, playback state, selection and tool state separate from saved arrangements. Menus and toolbar entry points invoke stable action IDs. Existing authoring commands remain the authority for edits. Development captures and GPU scenarios bypass user layout preferences. The workspace smoke uses isolated settings.
