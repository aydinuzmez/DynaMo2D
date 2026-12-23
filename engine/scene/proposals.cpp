#include "foundation/proposals.hpp"

#include "foundation/project_format.hpp"

#include <algorithm>
#include <set>

namespace foundation {
namespace {

std::unexpected<ProjectError> fail(ProjectErrorCode code, std::string detail) {
    return std::unexpected(ProjectError{code, std::move(detail)});
}

struct Staged {
    std::unique_ptr<Project> project;
    EditReceipt receipt;
    ProjectChange change;
};

ProjectResult<Staged> stage(const Project& project, std::span<const ProjectCommand> commands) {
    const auto text = ProjectFormat::encode(project);
    if (!text) return std::unexpected(text.error());
    auto copy = ProjectFormat::decode(*text);
    if (!copy) return std::unexpected(copy.error());
    Staged staged{std::move(*copy), {}, {}};
    const auto observed = staged.project->subscribe([&](const ProjectChange& change) { staged.change = change; });
    auto receipt = staged.project->execute(commands);
    if (!receipt) return std::unexpected(std::move(receipt.error()));
    staged.receipt = std::move(*receipt);
    return staged;
}

/// Objects whose keys differ between two versions of a clip.
void changed_targets(const AnimationDefinition* before, const AnimationDefinition* after, std::set<ObjectId>& targets) {
    const auto compare = [&](const AnimationDefinition* from, const AnimationDefinition* to) {
        if (!from) return;
        for (const auto& track : from->tracks)
            if (!to || !std::ranges::contains(to->tracks, track)) targets.insert(track.target);
    };
    compare(before, after);
    compare(after, before);
}

std::vector<ProposalChange> describe(const Project& before, const Staged& staged) {
    std::vector<ProposalChange> changes;
    std::set<ObjectId> listed, targets;
    for (const auto& object : staged.change.objects) {
        const auto old = before.object(object.id), now = staged.project->object(object.id);
        const auto& shown = now ? now : old;
        if (!shown) continue;
        changes.push_back({object.id, shown->name, !now ? ProposalEffect::deleted : !old ? ProposalEffect::created
                                                                                      : ProposalEffect::modified});
        listed.insert(object.id);
        if (!now) continue;
        const auto* clip = std::get_if<AnimationDefinition>(&now->rig);
        if (clip) changed_targets(old ? std::get_if<AnimationDefinition>(&old->rig) : nullptr, clip, targets);
    }
    for (const auto id : targets)
        if (const auto object = staged.project->object(id); object && !listed.contains(id))
            changes.push_back({id, object->name, ProposalEffect::keys});
    const auto rank = [](const ProposalChange& change) {
        switch (change.effect) {
        case ProposalEffect::deleted: return 0;
        case ProposalEffect::created: return 1;
        case ProposalEffect::modified: return 2;
        case ProposalEffect::keys: return 3;
        }
        return 4;
    };
    std::ranges::stable_sort(changes, {}, rank);
    return changes;
}

} // namespace

ProjectResult<ProposalId> ProposalList::add(const Project& project, ProposalRequest request) {
    if (project.read_only()) return fail(ProjectErrorCode::read_only, "A preview cannot get a proposal");
    if (request.title.find_first_not_of(" \t\r\n") == std::string::npos || request.title.size() > max_title)
        return fail(ProjectErrorCode::invalid_name, "A proposal needs a title of at most 200 bytes");
    if (items_.size() >= max_proposals)
        return fail(ProjectErrorCode::exhausted, "Apply or discard a proposal before adding another one");
    const auto staged = stage(project, request.commands);
    if (!staged) return std::unexpected(staged.error());
    Proposal proposal{next_, std::move(request), project.id(), project.revision(), describe(project, *staged),
                      staged->change.assets.size(), staged->change.metadata_changed || staged->change.settings_changed};
    if (proposal.changes.empty() && proposal.changed_assets == 0 && !proposal.changes_settings)
        return fail(ProjectErrorCode::empty_transaction, "The proposal changes nothing");
    items_.push_back(std::move(proposal));
    return next_++;
}

const Proposal* ProposalList::find(ProposalId id) const noexcept {
    const auto found = std::ranges::find(items_, id, &Proposal::id);
    return found == items_.end() ? nullptr : &*found;
}

bool ProposalList::current(const Project& project, const Proposal& proposal) noexcept {
    return project.id() == proposal.document && project.revision() == proposal.revision;
}

ProjectResult<ProposalList::Preview> ProposalList::preview(const Project& project, ProposalId id) const {
    const auto* proposal = find(id);
    if (!proposal) return fail(ProjectErrorCode::invalid_id, "The proposal is no longer open");
    if (!current(project, *proposal)) return fail(ProjectErrorCode::stale_revision, "The project changed");
    auto staged = stage(project, proposal->request.commands);
    if (!staged) return std::unexpected(std::move(staged.error()));
    staged->project->make_read_only("Apply or discard the proposal before you edit");
    return Preview{std::move(staged->project), std::move(staged->receipt.created_objects)};
}

ProjectResult<EditReceipt> ProposalList::apply(Project& project, ProposalId id) {
    const auto* proposal = find(id);
    if (!proposal) return fail(ProjectErrorCode::invalid_id, "The proposal is no longer open");
    if (!current(project, *proposal)) return fail(ProjectErrorCode::stale_revision, "The project changed");
    // A listener may change the list while the project reports the edit, so work with a copy.
    const auto request = proposal->request;
    auto receipt = project.execute(request.commands, {proposal->document, proposal->revision, request.title});
    if (receipt) discard(id);
    return receipt;
}

bool ProposalList::discard(ProposalId id) {
    return std::erase_if(items_, [id](const Proposal& proposal) { return proposal.id == id; }) != 0;
}

} // namespace foundation
