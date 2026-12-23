#pragma once

#include "clip_delta.hpp"
#include "foundation/project.hpp"

#include <list>
#include <set>

namespace foundation {

namespace project_detail {

template <typename Record>
struct Delta { std::optional<Record> before; std::optional<Record> after; };

using Edges = std::set<std::pair<ObjectId, ObjectId>>;

struct Journal {
    std::string description;
    std::map<ObjectId, Delta<ObjectRecord>> objects;
    /// Edited clips. In the history they are here and not in `objects`. A replay puts both sides back for its duration.
    std::map<ObjectId, ClipDelta> clips;
    std::map<AssetId, Delta<AssetRecord>> assets;
    std::optional<std::pair<ProjectMetadata, ProjectMetadata>> metadata;
    std::optional<std::pair<Properties, Properties>> settings;
    Revision before_token = 0;
    Revision after_token = 0;
    std::size_t bytes = 0;
};

[[nodiscard]] bool finite(Transform2D value) noexcept;
[[nodiscard]] bool valid_text(std::string_view value) noexcept;
[[nodiscard]] bool valid_properties(const Properties& properties) noexcept;
[[nodiscard]] bool valid_asset_path(std::string_view path, bool linked = false) noexcept;
[[nodiscard]] std::unexpected<ProjectError> fail(ProjectErrorCode code, std::string detail);

} // namespace project_detail

struct Project::State {
    explicit State(HistoryLimits limits);

    DocumentId document;
    std::uint64_t identity_scope;
    std::uint64_t next_id = 1;
    /// Allocation scopes with the position in which they were issued. A larger position is newer.
    std::map<std::uint64_t, std::size_t> issued_scopes;
    Revision revision = 0;
    Revision token = 0;
    Revision saved_token = 0;
    std::size_t saved_scope_count = 0;
    ProjectMetadata metadata;
    Properties settings;
    std::map<ObjectId, ObjectRecord> objects;
    std::map<ObjectId, Revision> rig_revisions;
    std::size_t character_count = 0;
    std::size_t path_count = 0;
    std::map<ObjectId, std::uint64_t> animation_identities;
    std::map<AssetId, AssetRecord> assets;
    std::map<std::string, AssetId, std::less<>> asset_paths;
    std::map<AssetId, std::size_t> asset_uses;
    project_detail::Edges edges;
    mutable std::map<ObjectId, Transform2D> world_cache;
    std::list<project_detail::Journal> undo_entries;
    /// Edits that the limits removed from the start of the history.
    std::uint64_t trimmed_entries{};
    std::list<project_detail::Journal> redo_entries;
    std::vector<std::weak_ptr<const Listener>> listeners;
    HistoryLimits limits;
    std::size_t history_bytes = 0;
    bool notifying = false;
    std::optional<std::string> read_only_reason;

    struct Draft;

    [[nodiscard]] ProjectResult<void> check_context(EditContext context) const;
    [[nodiscard]] ProjectResult<EditReceipt> replay(EditKind kind, EditContext context);
    [[nodiscard]] ProjectChange publish(const project_detail::Journal& journal, EditKind kind);
    void notify(const ProjectChange& event) noexcept;
    void trim_history() noexcept;
};

} // namespace foundation
