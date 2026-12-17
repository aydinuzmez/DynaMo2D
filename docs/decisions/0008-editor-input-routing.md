# ADR 0008 — Editor input routing

DynaMo freezes its default input reference to the supplied reference editor 4.3.00 macOS configuration. Preserve the original source file and load it as an immutable Qt resource. User-supplied profiles are loaded separately. Assign stable IDs to live editor actions and bind reference rows by category and name. Track unavailable features in the compatibility matrix until their handlers exist.

The editor-level router receives Qt keyboard and viewport pointer events. Context and focus rules decide whether to pass an event through. The shortcut manager matches only pre-parsed chords and refuses ties at equal precedence. Menu actions invoke the same registry handlers. Pointer gestures use viewport coordinates and commit through the existing preview and project transaction paths. No input dependency enters the headless core.
