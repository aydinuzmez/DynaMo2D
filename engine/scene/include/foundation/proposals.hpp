#pragma once

#include "foundation/project.hpp"

namespace foundation {

using ProposalId = std::uint64_t;

/// What a proposal does to one object. `keys` means that a clip gets other keys for the object.
enum class ProposalEffect { created, modified, keys, deleted };
struct ProposalChange {
    ObjectId id;
    /// The name after the change, or the last name of a deleted object.
    std::string name;
    ProposalEffect effect;
    bool operator==(const ProposalChange&) const = default;
};

/// A suggested edit of one document revision. It says what would change, and the project stays as it is.
struct ProposalRequest {
    /// One sentence for the animator. It also names the Undo step.
    std::string title;
    /// Who suggests it, for example "Python".
    std::string source;
    /// The commands as text, for reading only.
    std::string details;
    std::vector<ProjectCommand> commands;
};
struct Proposal {
    ProposalId id{};
    ProposalRequest request;
    DocumentId document;
    Revision revision{};
    /// Deleted objects first, then new objects, changed objects and objects with other keys.
    std::vector<ProposalChange> changes;
    /// Changes outside the objects of the project.
    std::size_t changed_assets{};
    bool changes_settings{};
};

/// Suggested edits that wait for a decision. Only apply() changes the project. The list belongs to one project session,
/// so clear it when another project is opened.
class ProposalList {
public:
    static constexpr std::size_t max_proposals = 32;
    static constexpr std::size_t max_title = 200;

    /// Tries the commands on a private copy. Commands that fail or change nothing are refused.
    [[nodiscard]] ProjectResult<ProposalId> add(const Project& project, ProposalRequest request);
    [[nodiscard]] std::span<const Proposal> items() const noexcept { return items_; }
    [[nodiscard]] const Proposal* find(ProposalId id) const noexcept;
    /// False when the project was edited after the proposal, also when Undo took that edit back.
    [[nodiscard]] static bool current(const Project& project, const Proposal& proposal) noexcept;
    struct Preview {
        /// A read-only copy of the project with the proposal in it.
        std::unique_ptr<Project> project;
        /// New objects in the order of EditReceipt::created_objects. Apply gives them other IDs in the same order.
        std::vector<ObjectId> created;
    };
    [[nodiscard]] ProjectResult<Preview> preview(const Project& project, ProposalId id) const;
    /// Writes the proposal as one Undo step and removes it. A stale or refused proposal stays and changes nothing.
    [[nodiscard]] ProjectResult<EditReceipt> apply(Project& project, ProposalId id);
    bool discard(ProposalId id);
    void clear() noexcept { items_.clear(); }

private:
    std::vector<Proposal> items_;
    ProposalId next_ = 1;
};

} // namespace foundation
