# Slot system

A slot links one bone to the logical attachment key used during setup. Evaluated slots are ordered by ascending authored draw order, then persistent ID. Slot visibility gates attachment output. Each slot owns RGBA tint and a normal, additive, multiply or screen blend mode. A pose can override the key or use an empty key to hide it. Region tint is multiplied by slot tint during extraction.

New Slot and Configure Slot work in master Setup. A slot can be renamed or moved to another bone in its rig while keeping its identity and skin mappings. Choose Slot Attachment sets the logical key in Setup or stages the existing attachment channel in Animate. An empty key hides the slot. The visual draw-order list supports moving one slot or a group as a single guarded edit. The list does not change hierarchy sibling order or constraint evaluation order.
