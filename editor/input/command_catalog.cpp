#include "command_catalog.hpp"
#include "tool_layout.hpp"
#include <algorithm>
#include <array>
#include <tuple>
#include <unordered_map>

namespace foundation::input {
namespace {
struct Row {
    const char* id;
    CommandHome home;
};
// One target home per action, as approved in docs/design/EDITOR_LAYOUT.md.
constexpr Row homes[] = {
    // project_bar
    {"animation.mode", CommandHome::project_bar},
    {"history.redo", CommandHome::project_bar},
    {"history.undo", CommandHome::project_bar},
    {"project.save", CommandHome::project_bar},
    {"workspace.animation", CommandHome::project_bar},
    {"workspace.mesh_editing", CommandHome::project_bar},
    {"workspace.rigging", CommandHome::project_bar},
    {"workspace.weight_painting", CommandHome::project_bar},
    // project_menu
    {"editor.command_search", CommandHome::project_menu},
    {"project.atlas", CommandHome::project_menu},
    {"project.browse_assets", CommandHome::project_menu},
    {"project.merge", CommandHome::project_menu},
    {"project.new", CommandHome::project_menu},
    {"project.open", CommandHome::project_menu},
    {"project.open_browse", CommandHome::project_menu},
    {"project.open_recent", CommandHome::project_menu},
    {"project.png_export", CommandHome::project_menu},
    {"project.psd_import", CommandHome::project_menu},
    {"project.psd_reimport", CommandHome::project_menu},
    {"project.python_console", CommandHome::project_menu},
    {"project.recover", CommandHome::project_menu},
    {"project.runtime_export", CommandHome::project_menu},
    {"project.runtime_preview", CommandHome::project_menu},
    {"project.save_as", CommandHome::project_menu},
    {"project.welcome", CommandHome::project_menu},
    {"settings.editor", CommandHome::project_menu},
    {"settings.shortcuts", CommandHome::project_menu},
    {"settings.viewport", CommandHome::project_menu},
    // add
    {"animation.audio_import", CommandHome::add},
    {"animation.create", CommandHome::add},
    {"animation.events", CommandHome::add},
    {"character.link", CommandHome::add},
    {"character.link_external", CommandHome::add},
    {"editor.new.new_skin", CommandHome::add},
    {"editor.new.new_slot", CommandHome::add},
    {"mesh.create_rig_control", CommandHome::add},
    {"rig.aim_create", CommandHome::add},
    {"rig.attachment_clipping", CommandHome::add},
    {"rig.attachment_hitbox", CommandHome::add},
    {"rig.attachment_mesh", CommandHome::add},
    {"rig.attachment_path", CommandHome::add},
    {"rig.attachment_point", CommandHome::add},
    {"rig.attachment_region", CommandHome::add},
    {"rig.bone_create", CommandHome::add},
    {"rig.constraint_create", CommandHome::add},
    {"rig.create", CommandHome::add},
    {"rig.ik_create", CommandHome::add},
    {"rig.path_constraint_create", CommandHome::add},
    {"rig.physics_constraint_create", CommandHome::add},
    {"rig.reference_image", CommandHome::add},
    // item_menu
    {"animation.copy_bone_pose", CommandHome::item_menu},
    {"character.make_unique", CommandHome::item_menu},
    {"rig.attach_image", CommandHome::item_menu},
    {"character.preview", CommandHome::item_menu},
    {"character.preview_external_animation", CommandHome::item_menu},
    {"character.refresh", CommandHome::item_menu},
    {"character.reset_transform", CommandHome::item_menu},
    {"editor.selection.draw_order_bottom", CommandHome::item_menu},
    {"editor.selection.draw_order_down", CommandHome::item_menu},
    {"editor.selection.draw_order_down_5", CommandHome::item_menu},
    {"editor.selection.draw_order_top", CommandHome::item_menu},
    {"editor.selection.draw_order_up", CommandHome::item_menu},
    {"editor.selection.draw_order_up_5", CommandHome::item_menu},
    {"rig.animate_order_bottom", CommandHome::item_menu},
    {"rig.animate_order_top", CommandHome::item_menu},
    {"rig.bone_duplicate", CommandHome::item_menu},
    {"rig.bone_visibility", CommandHome::item_menu},
    {"rig.draw_order", CommandHome::item_menu},
    {"rig.duplicate", CommandHome::item_menu},
    {"rig.bone_compensate", CommandHome::item_menu},
    {"rig.reparent", CommandHome::item_menu},
    {"rig.skin_default", CommandHome::item_menu},
    {"rig.skin_select", CommandHome::item_menu},
    {"selection.all", CommandHome::item_menu},
    {"selection.clear", CommandHome::item_menu},
    {"selection.delete", CommandHome::item_menu},
    {"selection.manage_groups", CommandHome::item_menu},
    {"selection.next", CommandHome::item_menu},
    {"selection.previous", CommandHome::item_menu},
    {"selection.put_away", CommandHome::item_menu},
    {"selection.put_away_others", CommandHome::item_menu},
    {"selection.rename", CommandHome::item_menu},
    // properties
    {"character.artwork", CommandHome::properties},
    {"character.length", CommandHome::properties},
    {"character.mesh_attachment", CommandHome::properties},
    {"character.reset_override", CommandHome::properties},
    {"character.skin", CommandHome::properties},
    {"character.translation", CommandHome::properties},
    {"mesh.attachment_uv", CommandHome::properties},
    {"mesh.bind_stack_strength", CommandHome::properties},
    {"mesh.create_warp", CommandHome::properties},
    {"mesh.create_warp_point", CommandHome::properties},
    {"mesh.edit_character_weights", CommandHome::properties},
    {"mesh.edit_deformation", CommandHome::properties},
    {"mesh.edit_stack", CommandHome::properties},
    {"mesh.inspect_geometry", CommandHome::properties},
    {"mesh.inspect_stages", CommandHome::properties},
    {"mesh.inspect_warp_lattice", CommandHome::properties},
    {"mesh.warp_targets", CommandHome::properties},
    {"rig.attachment_configure", CommandHome::properties},
    {"rig.bone_length", CommandHome::properties},
    {"rig.clipping_configure", CommandHome::properties},
    {"rig.constraint_configure", CommandHome::properties},
    {"rig.hitbox_bounds", CommandHome::properties},
    {"rig.hitbox_configure", CommandHome::properties},
    {"rig.image_sequence", CommandHome::properties},
    {"rig.path_configure", CommandHome::properties},
    {"rig.point_coordinates", CommandHome::properties},
    {"rig.skin_configure", CommandHome::properties},
    {"rig.slot_attachment", CommandHome::properties},
    {"rig.slot_configure", CommandHome::properties},
    // controls
    {"mesh.create_drive", CommandHome::controls},
    {"rig.animate_control", CommandHome::controls},
    {"rig.edit_control", CommandHome::controls},
    {"rig.reset_control", CommandHome::controls},
    // viewport_tools
    {"character.commit_pose", CommandHome::viewport_tools},
    {"character.pose_mode", CommandHome::viewport_tools},
    {"character.reset_pose", CommandHome::viewport_tools},
    {"editor.tools.local_axes", CommandHome::viewport_tools},
    {"editor.tools.world_axes", CommandHome::viewport_tools},
    {"ffd.clear_offsets", CommandHome::controls},
    {"ffd.copy_pose", CommandHome::viewport_tools},
    {"ffd.edit_offsets", CommandHome::controls},
    {"ffd.paste_pose", CommandHome::viewport_tools},
    {"ffd.reset_to_setup", CommandHome::viewport_tools},
    {"ffd.rotate", CommandHome::viewport_tools},
    {"ffd.scale", CommandHome::viewport_tools},
    {"ffd.scale_x", CommandHome::viewport_tools},
    {"ffd.scale_y", CommandHome::viewport_tools},
    {"ffd.soft.exponent", CommandHome::viewport_tools},
    {"ffd.soft.radius", CommandHome::viewport_tools},
    {"ffd.soft.toggle", CommandHome::viewport_tools},
    {"ffd.translate", CommandHome::viewport_tools},
    {"mesh.apply_boundary_weld", CommandHome::panels},
    {"mesh.apply_weight_cleanup", CommandHome::panels},
    {"mesh.apply_weight_copy", CommandHome::panels},
    {"mesh.apply_weight_projection", CommandHome::panels},
    {"mesh.auto_weights", CommandHome::viewport_tools},
    {"mesh.bind_bones", CommandHome::viewport_tools},
    {"mesh.cancel_boundary_weld", CommandHome::panels},
    {"mesh.clean_weights", CommandHome::viewport_tools},
    {"mesh.copy_weights", CommandHome::viewport_tools},
    {"mesh.drag_attachment_uv", CommandHome::controls},
    {"mesh.drag_vertex_uv", CommandHome::controls},
    {"mesh.edit", CommandHome::controls},
    {"mesh.edit_warp_lattice", CommandHome::controls},
    {"mesh.fill", CommandHome::viewport_tools},
    {"mesh.retrace", CommandHome::viewport_tools},
    {"mesh.draw_image", CommandHome::viewport_tools},
    {"mesh.redraw", CommandHome::viewport_tools},
    {"mesh.finish_outline", CommandHome::controls},
    {"mesh.reset_shape", CommandHome::viewport_tools},
    {"mesh.from_region", CommandHome::viewport_tools},
    {"mesh.generate_hull", CommandHome::controls},
    {"mesh.preview_boundary_weld", CommandHome::panels},
    {"mesh.preview_weight_cleanup", CommandHome::panels},
    {"mesh.preview_weight_copy", CommandHome::panels},
    {"mesh.preview_weight_projection", CommandHome::panels},
    {"mesh.stack_viewport_controls", CommandHome::controls},
    {"mesh.trace_image", CommandHome::viewport_tools},
    {"mesh.viewport_add_face", CommandHome::controls},
    {"mesh.viewport_delete", CommandHome::controls},
    {"mesh.viewport_edges", CommandHome::viewport_tools},
    {"mesh.viewport_faces", CommandHome::controls},
    {"mesh.viewport_flip", CommandHome::controls},
    {"mesh.viewport_select_boundary_loop", CommandHome::controls},
    {"mesh.viewport_split", CommandHome::controls},
    {"mesh.viewport_triangulate", CommandHome::controls},
    {"mesh.viewport_triangulate_outline", CommandHome::controls},
    {"mesh.viewport_uv", CommandHome::controls},
    {"mesh.viewport_vertices", CommandHome::viewport_tools},
    {"mesh.viewport_warp", CommandHome::viewport_tools},
    {"mesh.viewport_weight_add", CommandHome::viewport_tools},
    {"mesh.viewport_weight_bone", CommandHome::viewport_tools},
    {"mesh.viewport_weight_replace", CommandHome::viewport_tools},
    {"mesh.viewport_weight_smooth", CommandHome::viewport_tools},
    {"mesh.viewport_weight_subtract", CommandHome::viewport_tools},
    {"tool.keep_children", CommandHome::viewport_tools},
    {"tool.create", CommandHome::viewport_tools},
    {"tool.rotate", CommandHome::viewport_tools},
    {"tool.scale", CommandHome::viewport_tools},
    {"tool.shear", CommandHome::viewport_tools},
    {"tool.translate", CommandHome::viewport_tools},
    {"tool.weights", CommandHome::viewport_tools},
    {"warp.clear_offsets", CommandHome::viewport_tools},
    {"warp.reset_to_setup", CommandHome::viewport_tools},
    {"warp.rotate", CommandHome::viewport_tools},
    {"warp.scale", CommandHome::viewport_tools},
    {"warp.soft.exponent", CommandHome::viewport_tools},
    {"warp.soft.radius", CommandHome::viewport_tools},
    {"warp.soft.toggle", CommandHome::viewport_tools},
    {"warp.translate", CommandHome::viewport_tools},
    // view
    {"animation.ghost_options", CommandHome::view},
    {"animation.ghosting", CommandHome::view},
    {"editor.options.bone_names", CommandHome::view},
    {"editor.options.show_bones", CommandHome::view},
    {"selection.bring_back_all", CommandHome::view},
    {"ffd.foldover_overlay", CommandHome::view},
    {"mesh.stack_preview", CommandHome::view},
    {"mesh.viewport_bind_overlay", CommandHome::view},
    {"rig.reference_visibility", CommandHome::view},
    {"viewport.background", CommandHome::view},
    {"viewport.filter", CommandHome::view},
    {"viewport.flip_horizontal", CommandHome::view},
    {"viewport.frame_all", CommandHome::view},
    {"viewport.frame_selection", CommandHome::view},
    {"viewport.grid", CommandHome::view},
    {"viewport.motion_path", CommandHome::view},
    {"viewport.overlays", CommandHome::view},
    {"viewport.reload_images", CommandHome::view},
    {"viewport.wireframe", CommandHome::view},
    {"viewport.world_axes", CommandHome::shortcut},
    {"viewport.zoom_100", CommandHome::view},
    // animation
    {"animation.add_property", CommandHome::animation},
    {"animation.audio_export", CommandHome::animation},
    {"animation.audio_offset", CommandHome::animation},
    {"animation.audio_remove", CommandHome::animation},
    {"animation.auto_key", CommandHome::animation},
    {"animation.collapse_all", CommandHome::animation},
    {"animation.copy_keys", CommandHome::animation},
    {"animation.curve", CommandHome::animation},
    {"animation.curve_frame", CommandHome::animation},
    {"animation.curve_visibility", CommandHome::animation},
    {"animation.cut_keys", CommandHome::animation},
    {"animation.delete_keys", CommandHome::animation},
    {"animation.duplicate_keys", CommandHome::animation},
    {"animation.duration", CommandHome::animation},
    {"animation.expand_all", CommandHome::animation},
    {"animation.first_key", CommandHome::animation},
    {"animation.focus_playhead", CommandHome::animation},
    {"animation.frame_rate", CommandHome::animation},
    {"animation.interpolation.bezier", CommandHome::animation},
    {"animation.interpolation.linear", CommandHome::animation},
    {"animation.interpolation.stepped", CommandHome::animation},
    {"animation.key", CommandHome::animation},
    {"animation.key_active", CommandHome::animation},
    {"animation.key_display_options", CommandHome::animation},
    {"animation.key_edited", CommandHome::animation},
    {"animation.key_pose", CommandHome::animation},
    {"animation.rename_clip", CommandHome::animation},
    {"animation.duplicate_clip", CommandHome::animation},
    {"animation.delete_clip", CommandHome::animation},
    {"animation.key_selected", CommandHome::animation},
    {"animation.key_shown", CommandHome::animation},
    {"animation.key_transform", CommandHome::animation},
    {"animation.key_tracks", CommandHome::animation},
    {"animation.key_visibility", CommandHome::animation},
    {"animation.last_key", CommandHome::animation},
    {"animation.lock_channels", CommandHome::animation},
    {"animation.loop_end", CommandHome::animation},
    {"animation.loop_start", CommandHome::animation},
    {"animation.mix_preview", CommandHome::animation},
    {"animation.next_frame", CommandHome::animation},
    {"animation.next_key", CommandHome::animation},
    {"animation.offset_time", CommandHome::animation},
    {"animation.paste_opposite", CommandHome::animation},
    {"animation.paste_mirrored", CommandHome::animation},
    {"animation.paste_hold", CommandHome::animation},
    {"animation.paste_keys", CommandHome::animation},
    {"animation.pause", CommandHome::animation},
    {"animation.physics_reset", CommandHome::animation},
    {"animation.play_forward", CommandHome::animation},
    {"animation.play_reverse", CommandHome::animation},
    {"animation.playback_speed", CommandHome::animation},
    {"animation.previous_frame", CommandHome::animation},
    {"animation.previous_key", CommandHome::animation},
    {"animation.reduce_keys", CommandHome::animation},
    {"animation.remove_track", CommandHome::animation},
    {"animation.repeat", CommandHome::animation},
    {"animation.restart", CommandHome::animation},
    {"animation.reverse_time", CommandHome::animation},
    {"animation.scale_time", CommandHome::animation},
    {"animation.seek_end", CommandHome::animation},
    {"animation.seek_start", CommandHome::animation},
    {"animation.select_channel_target", CommandHome::animation},
    {"animation.show_dopesheet", CommandHome::animation},
    {"animation.show_graph", CommandHome::animation},
    {"animation.smooth_loop", CommandHome::animation},
    {"animation.snap", CommandHome::animation},
    {"animation.stop", CommandHome::animation},
    {"animation.sync_time_views", CommandHome::animation},
    {"animation.timing_adjust", CommandHome::animation},
    {"animation.timing_offset", CommandHome::animation},
    {"animation.timing_shift", CommandHome::animation},
    {"animation.track", CommandHome::animation},
    {"animation.transition", CommandHome::animation},
    // panels
    {"animation.show_timeline", CommandHome::panels},
    {"character.show_rigs", CommandHome::panels},
    {"diagnostics.panel", CommandHome::panels},
    {"mesh.show_stack", CommandHome::panels},
    {"mesh.show_tools", CommandHome::panels},
    {"mesh.show_weights", CommandHome::panels},
    {"view.agent", CommandHome::panels},
    {"view.animations", CommandHome::panels},
    {"view.inspector", CommandHome::panels},
    {"view.playback", CommandHome::panels},
    {"view.rig_controls", CommandHome::panels},
    {"view.slot_color", CommandHome::panels},
    {"view.tools", CommandHome::panels},
    {"view.tree", CommandHome::panels},
    {"view.viewport_display", CommandHome::panels},
    {"workspace.deformation", CommandHome::panels},
    {"workspace.open_custom", CommandHome::panels},
    {"workspace.rename_custom", CommandHome::panels},
    {"workspace.reset", CommandHome::panels},
    {"workspace.rig_controls", CommandHome::panels},
    {"workspace.save_as", CommandHome::panels},
    // shortcut
    {"animation.back_10", CommandHome::shortcut},
    {"animation.cancel.dopesheet", CommandHome::shortcut},
    {"animation.cancel.graph", CommandHome::shortcut},
    {"animation.copy.dopesheet", CommandHome::shortcut},
    {"animation.copy.graph", CommandHome::shortcut},
    {"animation.cut.dopesheet", CommandHome::shortcut},
    {"animation.cut.graph", CommandHome::shortcut},
    {"animation.delete.dopesheet", CommandHome::shortcut},
    {"animation.delete.graph", CommandHome::shortcut},
    {"animation.forward_10", CommandHome::shortcut},
    {"animation.interpolation.bezier.dopesheet", CommandHome::shortcut},
    {"animation.interpolation.bezier.graph", CommandHome::shortcut},
    {"animation.interpolation.linear.dopesheet", CommandHome::shortcut},
    {"animation.interpolation.linear.graph", CommandHome::shortcut},
    {"animation.interpolation.stepped.dopesheet", CommandHome::shortcut},
    {"animation.interpolation.stepped.graph", CommandHome::shortcut},
    {"animation.next_clip", CommandHome::shortcut},
    {"animation.paste.dopesheet", CommandHome::shortcut},
    {"animation.paste.graph", CommandHome::shortcut},
    {"animation.previous_clip", CommandHome::shortcut},
    {"animation.refresh_tracks", CommandHome::shortcut},
    {"animation.select_all.dopesheet", CommandHome::shortcut},
    {"animation.select_all.graph", CommandHome::shortcut},
    {"editor.general.next_skin", CommandHome::shortcut},
    {"editor.general.previous_skin", CommandHome::shortcut},
    {"editor.main_menu", CommandHome::shortcut},
    {"editor.tools.nudge_down", CommandHome::shortcut},
    {"editor.tools.nudge_down_10", CommandHome::shortcut},
    {"editor.tools.nudge_left", CommandHome::shortcut},
    {"editor.tools.nudge_left_10", CommandHome::shortcut},
    {"editor.tools.nudge_right", CommandHome::shortcut},
    {"editor.tools.nudge_right_10", CommandHome::shortcut},
    {"editor.tools.nudge_up", CommandHome::shortcut},
    {"editor.tools.nudge_up_10", CommandHome::shortcut},
    {"tool.last", CommandHome::shortcut},
    {"viewport.demo", CommandHome::shortcut},
    {"viewport.pan_drag", CommandHome::shortcut},
    {"viewport.zoom_drag", CommandHome::shortcut},
    {"workspace.maximize_viewport", CommandHome::view},
    // application
    {"editor.about", CommandHome::application},
    {"editor.quit", CommandHome::application},
};

// The tab that holds a viewport tool. Tools shared by several tabs name the first one.
QString tool_tab(const QString& id) {
    for (const auto& group : tool_groups)
        for (const auto& items : {group.buttons, group.menu})
            for (const auto& item : items)
                if (item.id && id == QLatin1String(item.id))
                    return QString::fromLatin1(editor_tabs[static_cast<std::size_t>(group.tab)].title);
    return {};
}

constexpr const char* bone_commands[] = {
    "editor.new.new_slot", "rig.aim_create", "rig.ik_create", "rig.constraint_create",
    "rig.path_constraint_create", "rig.physics_constraint_create"};
constexpr const char* slot_commands[] = {
    "rig.attachment_region", "rig.attachment_mesh", "rig.attachment_path", "rig.attachment_hitbox",
    "rig.attachment_clipping", "rig.attachment_point"};

template <std::size_t Count>
bool contains(const char* const (&rows)[Count], const QString& id) {
    return std::ranges::any_of(rows, [&](const char* row) { return id == QLatin1String(row); });
}

// Lower ranks sort first. Every query word must match the label or the location.
std::optional<int> rank(const QString& label, const QString& location, const QStringList& words) {
    int total = 0;
    for (const auto& word : words) {
        const auto at = label.indexOf(word, 0, Qt::CaseInsensitive);
        if (at == 0) continue;
        if (at > 0) total += label.at(at - 1).isLetterOrNumber() ? 2 : 1;
        else if (location.contains(word, Qt::CaseInsensitive)) total += 4;
        else return std::nullopt;
    }
    return total;
}
} // namespace

std::optional<CommandHome> command_home(const QString& id) {
    static const auto index = [] {
        std::unordered_map<QString, CommandHome> result;
        for (const auto& row : homes) result.emplace(QString::fromLatin1(row.id), row.home);
        return result;
    }();
    if (const auto found = index.find(id); found != index.end()) return found->second;
    // Numbered selection groups are generated at startup. Tree navigation only runs from the hierarchy.
    for (const auto* prefix : {"selection.set.", "selection.add.", "selection.store.", "editor.tree."})
        if (id.startsWith(QLatin1String(prefix))) return CommandHome::shortcut;
    return std::nullopt;
}

QString command_location(const QString& id) {
    const auto home = command_home(id);
    if (!home) return {};
    switch (*home) {
    case CommandHome::project_bar:
        return QStringLiteral("Project bar");
    case CommandHome::project_menu: return QStringLiteral("DynaMo menu");
    case CommandHome::add: return QStringLiteral("Hierarchy, Add");
    case CommandHome::item_menu: return QStringLiteral("Hierarchy, item menu");
    case CommandHome::panels: return QStringLiteral("Panels");
    case CommandHome::application: return QStringLiteral("Application menu");
    case CommandHome::shortcut: return QStringLiteral("Shortcut");
    case CommandHome::viewport_tools: return QStringLiteral("Viewport tools, %1").arg(tool_tab(id));
    case CommandHome::view:
        return std::ranges::any_of(view_switches, [&](const ViewItem& item) { return id == QLatin1String(item.id); })
            ? QStringLiteral("Icon beside View") : QStringLiteral("View button");
    case CommandHome::properties:
    case CommandHome::controls:
    case CommandHome::animation: return QStringLiteral("More Commands");
    }
    return {};
}

QString unavailable_reason(const ActionRegistry& registry, const QString& id) {
    const auto found = registry.actions().find(id);
    if (found == registry.actions().end()) return QStringLiteral("Not part of this build");
    const auto& action = found->second;
    if (registry.available(action)) return {};
    if (action.required_mode && *action.required_mode != registry.mode())
        return *action.required_mode == EditorMode::setup ? QStringLiteral("Switch to Setup")
                                                          : QStringLiteral("Switch to Animate");
    if (contains(bone_commands, id)) return QStringLiteral("Select a bone");
    if (contains(slot_commands, id)) return QStringLiteral("Select a slot");
    if (id == QLatin1String("rig.bone_create")) return QStringLiteral("Select a skeleton or bone");
    if (id == QLatin1String("mesh.draw_image") || id == QLatin1String("mesh.trace_image")) return QStringLiteral("This image is hidden or its file is missing");
    if (id == QLatin1String("mesh.create_rig_control")) return QStringLiteral("Select a skeleton");
    if (id == QLatin1String("editor.new.new_skin")) return QStringLiteral("Select part of a skeleton");
    if (id == QLatin1String("character.link_external")) return QStringLiteral("Save the project first");
    if (id == QLatin1String("animation.events")) return QStringLiteral("Open an animation");
    return QStringLiteral("Not available for the current selection");
}

std::vector<CommandMatch> find_commands(const ActionRegistry& registry, const ShortcutManager& shortcuts,
                                        const QString& query) {
    const auto words = query.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    std::vector<std::pair<int, CommandMatch>> ranked;
    for (const auto& [id, action] : registry.actions()) {
        // Held keys need a release. Tree and key view variants need keyboard focus in that panel.
        if (action.momentary || action.context == InputContext::dopesheet || action.context == InputContext::graph ||
            action.context == InputContext::tree ||
            id == QLatin1String("editor.command_search") || id == QLatin1String("editor.main_menu")) continue;
        const auto location = command_location(id);
        const auto score = rank(action.label, location, words);
        if (!score) continue;
        ranked.emplace_back(*score, CommandMatch{id, action.label, location, shortcuts.binding_text(id),
                                                 unavailable_reason(registry, id)});
    }
    std::ranges::stable_sort(ranked, [](const auto& left, const auto& right) {
        const auto key = [](const auto& row) { return std::tuple{!row.second.unavailable.isEmpty(), row.first}; };
        if (key(left) != key(right)) return key(left) < key(right);
        return QString::compare(left.second.label, right.second.label, Qt::CaseInsensitive) < 0;
    });
    std::vector<CommandMatch> result;
    result.reserve(ranked.size());
    for (auto& row : ranked) result.push_back(std::move(row.second));
    return result;
}

} // namespace foundation::input
