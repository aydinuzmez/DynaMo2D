#include "agent_client.hpp"

#include "../scene/project_json.hpp"
#include "mcp_animation.hpp"

#include <array>

namespace foundation::mcp {
namespace {
/// The editor answers between two frames. A dialog of the system can hold it up.
constexpr std::chrono::seconds patience{20};
/// Raised when the connection ends before the answer.
struct Ended {};
} // namespace

void EditorClient::connect() {
    auto found = connect_local(folder_);
    if (found.empty())
        throw Refusal{"DynaMo is not open or does not allow agents. Ask the animator to open the project, open the Agent panel "
                      "and turn on \"Allow agents to connect\"."};
    if (found.size() > 1)
        throw Refusal{"More than one DynaMo window allows agents. Ask the animator to turn it off in the others."};
    socket_ = std::move(found.front());
    received_.clear();
    ++connection_;
    static_cast<void>(exchange({{"op", "hello"}, {"name", name_}}));
}

Json EditorClient::exchange(const Json& request) {
    const auto until = std::chrono::steady_clock::now() + patience;
    const auto wait = [&](bool writing) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now());
        if (left.count() > 0 && socket_.wait(writing, left)) return;
        socket_.close();
        throw Refusal{"DynaMo does not answer. A dialog may be open there. Try again."};
    };
    const auto text = request.dump() + '\n';
    for (std::string_view rest = text; !rest.empty();) {
        const auto sent = socket_.write(rest);
        if (!sent) throw Ended{};
        rest.remove_prefix(*sent);
        if (*sent == 0) wait(true);
    }
    std::array<char, 65536> part{};
    for (std::size_t searched = 0;;) {
        if (const auto end = received_.find('\n', searched); end != received_.npos) {
            auto line = received_.substr(0, end);
            received_.erase(0, end + 1);
            try {
                return project_json::parse(line);
            } catch (const project_json::BadInput&) {
                socket_.close();
                throw Refusal{"DynaMo gave an answer that cannot be read."};
            }
        }
        searched = received_.size();
        const auto count = socket_.read(part);
        if (!count || received_.size() > ProjectFormat::max_bytes * 2) throw Ended{};
        if (*count == 0) wait(false);
        received_.append(part.data(), *count);
    }
}

Json EditorClient::ask(const Json& request) {
    // An ended connection is only noticed when it is used, so the first failure connects again.
    for (bool again = static_cast<bool>(socket_);; again = false) {
        try {
            if (!socket_) connect();
            auto answer = exchange(request);
            const auto state = answer.value("state", std::string{});
            if (state == "waiting")
                throw Refusal{"The animator has not allowed this connection yet. Ask them to choose Allow in the Agent panel of "
                              "DynaMo, and wait for them before you try again."};
            if (state == "refused")
                throw Refusal{"The animator refused or ended this connection. Do not try again unless they ask for it."};
            if (answer.contains("error")) throw Refusal{answer.at("error").get<std::string>()};
            return answer;
        } catch (const Ended&) {
            socket_.close();
            if (!again) throw Refusal{"The connection to DynaMo ended. Try again."};
        }
    }
}

} // namespace foundation::mcp
