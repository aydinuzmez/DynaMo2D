#pragma once

#include <array>
#include <span>

namespace foundation::input {

/// Workspace tabs in the project bar. Each tab owns one set of viewport tools.
enum class EditorTab { rig, mesh, weights, animate };

struct EditorTabInfo {
    EditorTab tab;
    const char* title;
    const char* action;
};
inline constexpr std::array<EditorTabInfo, 4> editor_tabs{{
    {EditorTab::rig, "Rig", "workspace.rigging"},
    {EditorTab::mesh, "Mesh", "workspace.mesh_editing"},
    {EditorTab::weights, "Weights", "workspace.weight_painting"},
    {EditorTab::animate, "Animate", "workspace.animation"},
}};

/// Limits a tool group to the kind of element being edited.
enum class ToolContext { always, bones, points, warp };

/// A registered action. A null label uses the registered label; a null id separates menu runs.
struct ToolItem {
    const char* id;
    const char* label = nullptr;
    /// One of several neighbors of which exactly one is always chosen. They form one joined bar.
    bool choice = false;
};

/// Buttons, followed by an optional menu button for less frequent commands.
struct ToolGroup {
    EditorTab tab;
    const char* title;
    ToolContext context;
    std::span<const ToolItem> buttons;
    const char* menu_title = nullptr;
    std::span<const ToolItem> menu{};
};

namespace tool_items {
inline constexpr ToolItem rig_tools[] = {
    {"tool.create", "Create bone"}, {"tool.translate", "Move"}, {"tool.rotate", "Rotate"},
    {"tool.scale", "Scale"}, {"tool.shear", "Shear"}, {"tool.keep_children", "Don't move"}};
inline constexpr ToolItem axes[] = {
    {"editor.tools.local_axes", "Local", true}, {"editor.tools.world_axes", "World", true}};
inline constexpr ToolItem test_pose[] = {{"character.pose_mode", "Test pose"}};
inline constexpr ToolItem pose_more[] = {{"character.reset_pose"}, {"character.commit_pose"}};
inline constexpr ToolItem mesh_edit[] = {
    {"mesh.viewport_vertices", "Vertices"}, {"mesh.viewport_edges", "Edges"}, {"mesh.viewport_faces", "Faces"},
    {"mesh.viewport_uv", "UV"}, {"mesh.viewport_warp", "Warp grid"}};
inline constexpr ToolItem mesh_change[] = {
    {"mesh.viewport_insert", "Add point"}, {"mesh.viewport_split", "Split edge"}, {"mesh.viewport_delete", "Delete"}};
inline constexpr ToolItem mesh_more[] = {
    {"mesh.viewport_add_face"}, {"mesh.viewport_flip"}, {"mesh.viewport_triangulate"},
    {"mesh.viewport_triangulate_outline"}, {"mesh.viewport_select_boundary_loop"}, {nullptr},
    {"mesh.edit"}, {"mesh.edit_warp_lattice"}, {"mesh.stack_viewport_controls"}, {"mesh.drag_vertex_uv"},
    {"mesh.drag_attachment_uv"}, {nullptr},
    {"ffd.edit_offsets"}, {"ffd.translate"}, {"ffd.rotate"}, {"ffd.scale"}, {"ffd.scale_x"}, {"ffd.scale_y"},
    {"ffd.soft.toggle"}, {"ffd.soft.radius"}, {"ffd.soft.exponent"}, {"ffd.copy_pose"}, {"ffd.paste_pose"},
    {"ffd.clear_offsets"}};
inline constexpr ToolItem mesh_create[] = {
    {"mesh.trace_image", "Trace image"}, {"mesh.generate_hull", "Simple hull"}, {"mesh.from_region", "From image…"}};
inline constexpr ToolItem bind[] = {{"mesh.bind_bones", "Bind bones"}, {"mesh.auto_weights", "Auto weights"}};
inline constexpr ToolItem brush[] = {
    {"tool.weights", "Paint"}, {"mesh.viewport_weight_add", "Add", true},
    {"mesh.viewport_weight_subtract", "Subtract", true}, {"mesh.viewport_weight_replace", "Replace", true},
    {"mesh.viewport_weight_smooth", "Smooth", true},
    {"mesh.viewport_weight_bone", "Use bone"}};
inline constexpr ToolItem weight_fixes[] = {
    {"mesh.clean_weights", "Clean up…"}, {"mesh.copy_weights", "Copy from image…"}, {nullptr},
    {"mesh.show_weights", "Open Weights Panel"}};
inline constexpr ToolItem animate_bones[] = {
    {"tool.translate", "Move"}, {"tool.rotate", "Rotate"}, {"tool.scale", "Scale"}, {"tool.shear", "Shear"}};
inline constexpr ToolItem animate_shape[] = {
    {"mesh.viewport_vertices", "Mesh points"}, {"mesh.viewport_warp", "Warp grid"}};
inline constexpr ToolItem point_shape[] = {{"ffd.soft.toggle", "Soft select"}, {"ffd.reset_to_setup", "Reset"}};
inline constexpr ToolItem point_more[] = {
    {"ffd.translate"}, {"ffd.rotate"}, {"ffd.scale"}, {"ffd.scale_x"}, {"ffd.scale_y"}, {nullptr},
    {"ffd.copy_pose"}, {"ffd.paste_pose"}, {nullptr},
    {"ffd.soft.radius"}, {"ffd.soft.exponent"}};
inline constexpr ToolItem warp_setup[] = {
    {"warp.translate", "Move", true}, {"warp.rotate", "Rotate", true}, {"warp.scale", "Scale", true},
    {"warp.soft.toggle", "Soft select"}};
inline constexpr ToolItem warp_setup_more[] = {{"warp.soft.radius"}, {"warp.soft.exponent"}, {nullptr}, {"warp.clear_offsets"}};
inline constexpr ToolItem warp_shape[] = {
    {"warp.translate", "Move", true}, {"warp.rotate", "Rotate", true}, {"warp.scale", "Scale", true},
    {"warp.soft.toggle", "Soft select"}, {"warp.reset_to_setup", "Reset"}};
inline constexpr ToolItem warp_more[] = {{"warp.soft.radius"}, {"warp.soft.exponent"}};
} // namespace tool_items

inline constexpr std::array<ToolGroup, 15> tool_groups{{
    {EditorTab::rig, "Tools", ToolContext::always, tool_items::rig_tools},
    {EditorTab::rig, "Axes", ToolContext::always, tool_items::axes},
    {EditorTab::rig, "Pose", ToolContext::always, tool_items::test_pose, "Pose", tool_items::pose_more},
    {EditorTab::mesh, "Edit", ToolContext::always, tool_items::mesh_edit},
    {EditorTab::mesh, "Change", ToolContext::always, tool_items::mesh_change, "More", tool_items::mesh_more},
    {EditorTab::mesh, "Create mesh", ToolContext::always, tool_items::mesh_create},
    {EditorTab::mesh, "Warp grid", ToolContext::warp, tool_items::warp_setup, "More", tool_items::warp_setup_more},
    {EditorTab::weights, "Bones", ToolContext::always, tool_items::bind},
    {EditorTab::weights, "Brush", ToolContext::always, tool_items::brush},
    {EditorTab::weights, "Check", ToolContext::always, tool_items::test_pose, "Fix weights", tool_items::weight_fixes},
    {EditorTab::animate, "Bones", ToolContext::always, tool_items::animate_bones},
    {EditorTab::animate, "Shape", ToolContext::always, tool_items::animate_shape},
    {EditorTab::animate, "Axes", ToolContext::bones, tool_items::axes},
    {EditorTab::animate, "Mesh points", ToolContext::points, tool_items::point_shape, "More", tool_items::point_more},
    {EditorTab::animate, "Warp grid", ToolContext::warp, tool_items::warp_shape, "More", tool_items::warp_more},
}};

/// A row of the View menu. A row that belongs to some tabs is hidden in the others.
struct ViewItem {
    const char* id;
    const char* label = nullptr;
    /// Bits of `EditorTab`.
    unsigned tabs = 0b1111;
    /// Also shown in Animate while mesh points or a warp grid are edited there.
    bool with_mesh_tool = false;

    [[nodiscard]] constexpr bool shown(EditorTab tab, ToolContext context) const noexcept {
        return (tabs >> static_cast<unsigned>(tab) & 1U) != 0 ||
            (with_mesh_tool && tab == EditorTab::animate && (context == ToolContext::points || context == ToolContext::warp));
    }
};
[[nodiscard]] constexpr unsigned only(EditorTab tab) noexcept { return 1U << static_cast<unsigned>(tab); }

/// Icon buttons beside the View button, at most three in a tab. They stay when the tools are hidden.
inline constexpr ViewItem view_switches[] = {
    {"viewport.motion_path", "Motion Path", only(EditorTab::animate)},
    {"animation.ghosting", "Ghost Skeleton Poses", only(EditorTab::animate)},
    {"editor.options.show_bones", "Show Bones"}};

/// Display switches and camera commands in the View menu. The rows of Animate come first. The rows of every tab keep
/// their order, and a row that is only unavailable for the moment stays visible.
inline constexpr ViewItem view_items[] = {
    {"viewport.motion_path", "Show Motion Path", only(EditorTab::animate)},
    {"animation.ghosting", nullptr, only(EditorTab::animate)}, {"animation.ghost_options", nullptr, only(EditorTab::animate)}, {nullptr},
    {"viewport.frame_all", "Zoom To Fit"}, {"viewport.frame_selection", "Frame Selection"},
    {"viewport.zoom_100", "Zoom To 100%"}, {"viewport.flip_horizontal", "Flip Horizontally"},
    {"workspace.maximize_viewport", "Focus View"}, {"selection.bring_back_all", "Bring All Back"}, {nullptr},
    {"viewport.grid", "Show Grid"}, {"viewport.overlays", "Show Selection Overlays"},
    {"editor.options.show_bones", "Show Bones"}, {"editor.options.bone_names", "Show Bone Names"},
    {"viewport.wireframe", "Show Wireframe"}, {"viewport.world_axes", "Use World Axes"},
    {"viewport.filter", "Use Nearest-Neighbor Filtering"}, {"viewport.background", "Use Lighter Background"}, {nullptr},
    {"rig.reference_visibility", nullptr, only(EditorTab::rig)},
    {"mesh.viewport_bind_overlay", nullptr, only(EditorTab::mesh) | only(EditorTab::weights), true},
    {"mesh.stack_preview", nullptr, only(EditorTab::mesh), true},
    {"ffd.foldover_overlay", nullptr, only(EditorTab::mesh), true}, {nullptr},
    {"viewport.reload_images", "Reload Images"}};

} // namespace foundation::input
