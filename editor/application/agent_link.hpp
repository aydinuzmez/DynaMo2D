#pragma once

#include "foundation/proposals.hpp"
#include "local_socket.hpp"
#include "skills.hpp"

#include <QObject>
#include <QStringList>
#include <functional>
#include <memory>
#include <vector>

class QSocketNotifier;

namespace foundation {

class Viewport;

/// What an agent found out about a clip before its first proposal, as text for the animator.
struct AgentAnalysis {
    QString source, clip;
    /// A title and an answer for each point.
    std::vector<std::pair<QString, QString>> points;
    QStringList questions;
};

/// Lets agents of the same user read the open project and suggest changes, after the animator allowed each of them.
/// It answers on the GUI thread and never changes the project. Allowing ends with the connection and with the project.
class AgentLink final : public QObject {
  public:
    enum class Access { waiting, allowed, refused };
    struct Client {
        std::uint64_t id{};
        QString name;
        Access access = Access::waiting;
        /// The agent can also open the image files of the project.
        bool images{};
    };

    AgentLink(Viewport& viewport, QObject* parent);
    ~AgentLink() override;

    /// Listens for agents. Returns why it cannot, or nothing.
    [[nodiscard]] QString open(const std::filesystem::path& folder);
    /// Ends every connection.
    void close();
    [[nodiscard]] bool is_open() const noexcept { return static_cast<bool>(listener_); }
    /// Programs that introduced themselves, in the order of their connection. Refused ones are left out.
    [[nodiscard]] std::vector<Client> clients() const;
    void allow(std::uint64_t client, bool allowed);
    void show_images(std::uint64_t client, bool shown);
    /// Another project is open. Every program has to ask again.
    void project_changed();
    /// Tells the program what the animator did with its proposal.
    void decided(ProposalId proposal, bool applied);

    /// Adds a card for a proposal.
    std::function<ProjectResult<ProposalId>(ProposalRequest)> propose;
    /// True while the proposal is open and fits the project.
    std::function<std::optional<bool>(ProposalId)> is_current;
    /// The skills that an agent can read now.
    std::function<Skills()> skills;
    /// Receives the analysis of a clip.
    std::function<void(AgentAnalysis)> analyzed;
    /// Called when a program connects, asks, or leaves.
    std::function<void()> changed;

    static constexpr std::size_t max_clients = 4;

  private:
    struct Connection;
    void accept();
    void receive(std::uint64_t id);
    void flush(Connection& connection);
    void remove(std::uint64_t id);
    [[nodiscard]] Connection* find(std::uint64_t id) const;
    [[nodiscard]] std::string answer(Connection& connection, const std::string& line);

    Viewport& viewport_;
    LocalListener listener_;
    std::unique_ptr<QSocketNotifier> waiting_;
    std::vector<std::unique_ptr<Connection>> connections_;
    std::uint64_t next_ = 1;
};

} // namespace foundation
