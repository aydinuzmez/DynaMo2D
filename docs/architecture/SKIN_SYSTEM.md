# Skin system

A skin belongs to a skeleton and maps a pair of slot ID and logical key to a region or mesh attachment under that slot. Mappings are unique within each skin. At most one skin per skeleton can be the fallback. A pose resolves its active skin first and consults the fallback when a mapping is absent. Regions that resolve to hidden authored records produce no draw. Each pose can select its own skin.

Setup skin forms add, replace or remove slot/key mappings and apply the fallback flag atomically. An unavailable active mapping uses the fallback. If both mappings are absent, the slot does not produce a draw. The preview remembers skin selection per rig or character. A character skin or artwork override is authored in the dependent document, including for a pinned external rig.
