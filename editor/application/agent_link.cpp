#include "agent_link.hpp"

#include "../viewport/viewport.hpp"
#include "agent_commands.hpp"
#include "agent_text.hpp"
#include "foundation/project_format.hpp"

#include <QFileInfo>
#include <QSocketNotifier>
#include <algorithm>
#include <array>
#include <nlohmann/json.hpp>

namespace foundation {
namespace {
using Json = nlohmann::json;
/// Before the animator allowed a program, it can only say its name.
constexpr std::size_t max_greeting = 4096, max_request = 16 * 1024 * 1024;
constexpr std::size_t max_details = 64 * 1024;

/// The end of the connection notifier runs inside its own signal, so it is removed later.
struct Later { void operator()(QSocketNotifier* object) const {
    object->setEnabled(false);
    object->disconnect();
    object->deleteLater();
} };
using Notifier = std::unique_ptr<QSocketNotifier, Later>;
} // namespace

struct AgentLink::Connection {
    Client client;
    LocalSocket socket;
    std::string in, out;
    /// The proposals of this program with the decision of the animator.
    struct Offer { ProposalId id; std::string title; std::optional<bool> applied; };
    std::vector<Offer> offers;
    Notifier readable, writable;
};

AgentLink::AgentLink(Viewport& viewport, QObject* parent) : QObject(parent), viewport_(viewport) {}
AgentLink::~AgentLink() {
    changed = {};
    close();
}

QString AgentLink::open(const std::filesystem::path& folder) {
    if (listener_) return {};
    auto opened = LocalListener::open(folder);
    if (!opened) return QString::fromStdString(opened.error());
    listener_ = std::move(*opened);
    waiting_ = std::make_unique<QSocketNotifier>(listener_.handle(), QSocketNotifier::Read);
    connect(waiting_.get(), &QSocketNotifier::activated, this, [this] { accept(); });
    return {};
}

void AgentLink::close() {
    waiting_.reset();
    connections_.clear();
    listener_.close();
    if (changed) changed();
}

std::vector<AgentLink::Client> AgentLink::clients() const {
    std::vector<Client> result;
    for (const auto& connection : connections_)
        if (!connection->client.name.isEmpty() && connection->client.access != Access::refused) result.push_back(connection->client);
    return result;
}

AgentLink::Connection* AgentLink::find(std::uint64_t id) const {
    const auto found = std::ranges::find_if(connections_, [id](const auto& item) { return item->client.id == id; });
    return found == connections_.end() ? nullptr : found->get();
}

void AgentLink::allow(std::uint64_t client, bool allowed) {
    auto* connection = find(client);
    if (!connection) return;
    connection->client.access = allowed ? Access::allowed : Access::refused;
    if (!allowed) connection->client.images = false;
    if (changed) changed();
}

void AgentLink::show_images(std::uint64_t client, bool shown) {
    if (auto* connection = find(client)) connection->client.images = shown;
}

void AgentLink::project_changed() {
    for (auto& connection : connections_) {
        if (connection->client.access == Access::allowed) connection->client.access = Access::waiting;
        connection->client.images = false;
        connection->offers.clear();
    }
    if (changed) changed();
}

void AgentLink::decided(ProposalId proposal, bool applied) {
    for (auto& connection : connections_)
        for (auto& offer : connection->offers)
            if (offer.id == proposal) offer.applied = applied;
}

void AgentLink::accept() {
    while (auto socket = listener_.accept()) {
        if (connections_.size() >= max_clients) continue;
        auto connection = std::make_unique<Connection>();
        const auto id = next_++;
        connection->client.id = id;
        connection->readable.reset(new QSocketNotifier(socket.handle(), QSocketNotifier::Read));
        connection->writable.reset(new QSocketNotifier(socket.handle(), QSocketNotifier::Write));
        connection->writable->setEnabled(false);
        connect(connection->readable.get(), &QSocketNotifier::activated, this, [this, id] { receive(id); });
        connect(connection->writable.get(), &QSocketNotifier::activated, this, [this, id] {
            if (auto* found = find(id)) flush(*found);
        });
        connection->socket = std::move(socket);
        connections_.push_back(std::move(connection));
    }
}

void AgentLink::remove(std::uint64_t id) {
    std::erase_if(connections_, [id](const auto& item) { return item->client.id == id; });
    if (changed) changed();
}

void AgentLink::flush(Connection& connection) {
    while (!connection.out.empty()) {
        const auto sent = connection.socket.write(connection.out);
        if (!sent) return remove(connection.client.id);
        if (*sent == 0) break;
        connection.out.erase(0, *sent);
    }
    connection.writable->setEnabled(!connection.out.empty());
}

void AgentLink::receive(std::uint64_t id) {
    auto* connection = find(id);
    if (!connection) return;
    std::array<char, 65536> part{};
    const auto count = connection->socket.read(part);
    if (!count) return remove(id);
    connection->in.append(part.data(), *count);
    for (;;) {
        const auto end = connection->in.find('\n');
        const auto limit = connection->client.access == Access::allowed ? max_request : max_greeting;
        if (std::min(end, connection->in.size()) > limit) return remove(id);
        if (end == connection->in.npos) return;
        const auto line = connection->in.substr(0, end);
        connection->in.erase(0, end + 1);
        // One answer waits at a time, so a program that does not read cannot fill the memory.
        if (!connection->out.empty()) return remove(id);
        connection->out = answer(*connection, line) + '\n';
        flush(*connection);
        // The answer can end the connection.
        connection = find(id);
        if (!connection) return;
    }
}

std::string AgentLink::answer(Connection& connection, const std::string& line) {
    auto& client = connection.client;
    const auto problem = [](const std::string& text) { return Json{{"error", text}}.dump(-1, ' ', false, Json::error_handler_t::replace); };
    try {
        const auto request = Json::parse(line);
        const auto op = request.at("op").get<std::string>();
        if (op == "hello") {
            if (client.name.isEmpty()) {
                client.name = one_line(request.at("name").get<std::string>(), 60);
                if (client.name.isEmpty()) client.name = QStringLiteral("Unnamed program");
                if (changed) changed();
            }
            return Json::object().dump();
        }
        if (client.access != Access::allowed)
            return Json{{"state", client.access == Access::waiting ? "waiting" : "refused"}}.dump();
        // The project itself, also while a proposal is previewed.
        const auto& project = viewport_.own_document();
        const auto session = viewport_.own_session();
        if (op == "project") {
            const auto path = viewport_.project_path();
            Json result{{"session", session}, {"images", client.images},
                        {"folder", client.images && !path.isEmpty() ? QFileInfo(path).absolutePath().toStdString() : std::string{}}};
            if (request.value("session", Json{}) != session || request.value("revision", Json{}) != project.revision()) {
                auto encoded = ProjectFormat::encode(project);
                if (!encoded) return problem(encoded.error().detail);
                result["project"] = std::move(*encoded);
            }
            return result.dump();
        }
        if (op == "propose") {
            if (request.at("session") != session || request.at("revision") != project.revision())
                return problem("The project changed. Read it again and make a new plan.");
            const auto& text = request.at("commands").get_ref<const std::string&>();
            auto commands = decode_agent_commands(text);
            if (!commands) return problem(commands.error().detail);
            const auto title = one_line(request.at("title").get<std::string>(), 160).toStdString();
            if (title.empty()) return problem("The proposal needs a title.");
            auto details = text.size() <= max_details ? Json::parse(text).dump(2)
                                                      : std::to_string(commands->size()) + " commands, too long to show";
            const auto id = propose({title, client.name.toStdString(), std::move(details), std::move(*commands)});
            if (!id) return problem(id.error().detail);
            connection.offers.push_back({*id, title, {}});
            return Json{{"proposal", *id}}.dump();
        }
        if (op == "skills") {
            auto list = Json::array();
            for (const auto& [name, skill] : skills())
                list.push_back({{"name", name}, {"version", skill.version}, {"description", skill.description},
                                {"dependencies", skill.dependencies}, {"prompt", skill.prompt}});
            return Json{{"skills", std::move(list)}}.dump();
        }
        if (op == "analysis") {
            const auto& data = request.at("analysis");
            const auto text = [&](const char* name) { return one_line(data.at(name).get<std::string>(), 2000); };
            AgentAnalysis report{client.name, text("clip"), {}, {}};
            const auto basis = data.at("view_basis").get<std::string>();
            const auto view = text("view").replace('_', ' ') + (basis == "animator" ? QStringLiteral(", from the animator")
                                                               : basis == "images"  ? QStringLiteral(", from the images")
                                                                                    : QStringLiteral(", a guess"));
            report.points = {{QStringLiteral("Action"), text("action")},           {QStringLiteral("View"), view},
                             {QStringLiteral("Character"), text("character")},     {QStringLiteral("Style"), text("style")},
                             {QStringLiteral("Rig"), text("rig_findings")},        {QStringLiteral("Missing"), text("missing")},
                             {QStringLiteral("Deformation"), text("deformation")}, {QStringLiteral("Plan"), text("plan")}};
            for (const auto& question : data.value("questions", Json::array())) {
                if (report.questions.size() == 20) break;
                report.questions.append(one_line(question.get<std::string>(), 500));
            }
            analyzed(std::move(report));
            return Json::object().dump();
        }
        if (op == "proposals") {
            auto list = Json::array();
            for (const auto& offer : connection.offers) {
                const auto current = is_current(offer.id);
                const char* state = offer.applied ? (*offer.applied ? "applied" : "discarded") : !current ? "discarded" : *current ? "waiting" : "outdated";
                list.push_back({{"proposal", offer.id}, {"title", offer.title}, {"state", state}});
            }
            return Json{{"proposals", std::move(list)}}.dump();
        }
        return problem("Unknown request");
    } catch (const Json::exception&) {
        return problem("Malformed request");
    }
}

} // namespace foundation
