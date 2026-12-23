#pragma once

#include "foundation/proposals.hpp"

#include <QDockWidget>
#include <QPointer>
#include <QWindow>
#include <filesystem>
#include <functional>
#include <vector>

class QCheckBox;
class QLabel;
class QListWidget;
class QMainWindow;
class QPushButton;
class QToolButton;
class QVBoxLayout;

namespace foundation {

class AgentLink;
struct AgentAnalysis;
class SkillSection;
class AnimationPanel;
class Viewport;

/// Names the proposal that is shown on the character, between the viewport and its tools, with Apply and Discard.
class ProposalBar final : public QWidget {
  public:
    explicit ProposalBar(QWidget* parent);
    void open(const QString& title);
    std::function<void()> apply, discard, leave;
    /// Ends the preview after the current key event, so that Escape does not reach another command.
    void leave_later();

  private:
    QLabel* title_{};
};

/// Suggested changes, one card for each. The project stays as it is until the animator chooses Apply, which is one Undo
/// step. A script or a connected program adds the proposals.
class AgentPanel final : public QDockWidget {
  public:
    AgentPanel(QMainWindow& window, Viewport& viewport, AnimationPanel& animation);
    ~AgentPanel() override;

    /// Tries the commands on a copy, adds a card and shows the panel. Refused commands add nothing.
    [[nodiscard]] ProjectResult<ProposalId> add(ProposalRequest request);
    /// Shows the proposal on the character and in the timeline. The project does not change.
    bool preview(ProposalId id);
    /// Shows the project again and keeps the proposal.
    void end_preview();
    /// Writes the proposal as one Undo step. A stale one is refused.
    [[nodiscard]] ProjectResult<EditReceipt> apply(ProposalId id);
    /// Removes the proposal and ends its preview.
    void discard(ProposalId id);
    /// Follows the project: proposals of a closed project go away and those of an edited one become stale.
    void sync();

    /// Lets programs of this user ask for the project, or ends every connection. The folder is where they look for it.
    void allow_connections(bool allowed, const std::filesystem::path& folder);
    [[nodiscard]] AgentLink& link() const noexcept { return *link_; }
    [[nodiscard]] SkillSection& skills() const noexcept { return *skills_; }
    /// Shows what an agent found out about a clip, in place of the analysis before. Questions open the panel.
    void show_analysis(const AgentAnalysis& analysis);

    [[nodiscard]] const ProposalList& proposals() const noexcept { return proposals_; }
    [[nodiscard]] ProposalId previewed() const noexcept { return previewed_; }
    [[nodiscard]] ProposalBar& bar() const noexcept { return *bar_; }
    /// Opens the timeline for a proposal that changes a clip. The result returns to the place before.
    std::function<std::function<void()>()> open_timeline;
    /// Called after the document on screen or the project changed.
    std::function<void()> changed;

  private:
    struct Card {
        ProposalId id{};
        QWidget* frame{};
        QLabel* problem{};
        QListWidget* objects{};
        QPushButton *preview{}, *apply{}, *discard{};
    };
    void build_connection(QWidget& content);
    /// Shows who asks and who reads the project.
    void refresh_connection();
    void clear_analysis();
    void build_cards();
    void refresh_cards();
    void add_card(const Proposal& proposal);
    void select(const Proposal& proposal, const ProposalChange& change);
    void say(const QString& text);
    /// The object in the shown document. A new object exists only while its proposal is previewed.
    [[nodiscard]] ObjectId shown_object(const Proposal& proposal, const ProposalChange& change) const;
    [[nodiscard]] ObjectId changed_clip(const Proposal& proposal) const;

    QMainWindow& window_;
    Viewport& viewport_;
    AnimationPanel& animation_;
    ProposalList proposals_;
    ProposalBar* bar_{};
    AgentLink* link_{};
    QCheckBox* connections_{};
    QLabel* connection_state_{};
    QVBoxLayout* clients_{};
    std::vector<QWidget*> client_rows_;
    std::size_t waiting_clients_{};
    SkillSection* skills_{};
    QToolButton* analysis_toggle_{};
    QWidget* analysis_{};
    QVBoxLayout* analysis_rows_{};
    QVBoxLayout* column_{};
    QLabel* empty_{};
    std::vector<Card> cards_;
    ProposalId previewed_{};
    std::vector<ObjectId> created_;
    std::function<void()> return_;
    QPointer<QWindow> guard_;
    std::uint64_t session_{};
    Revision revision_{};
    bool ending_{};
};

/// Runs the panel without a visible window. Returns the exit code of the process.
[[nodiscard]] int run_agent_panel_smoke();

} // namespace foundation
