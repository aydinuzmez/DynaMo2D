# Attachments

A region belongs to a slot and references a registered project asset. It has dimensions, normalized pivot and UV bounds, tint, visibility and an affine offset from the bone. The core produces world-space region data. The editor resolves the asset under the project directory and displays a placeholder for unavailable images. The original Beacon fixture uses generated PNGs. Mesh attachments reference an existing same-rig geometry asset. Creating or copying an attachment retains that geometry rather than creating a second mesh. Atlas packing is outside this workflow.

Use New Region Attachment or New Mesh Attachment from a selected slot. Configure Attachment preserves the attachment identity when changing its name, registered image, affine offset or compatible geometry reference. The texture cache invalidates when the object starts using a different registered asset. Deleting authored attachments through the hierarchy removes affected skin mappings in the same transaction.
