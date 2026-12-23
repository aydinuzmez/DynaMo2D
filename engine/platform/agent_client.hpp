#pragma once

#include "local_socket.hpp"

#include <nlohmann/json.hpp>

#include <string>

namespace foundation::mcp {

/// The side of an agent in the connection to a running editor. It asks one question at a time and connects again when
/// the editor was closed or the animator ended the connection.
class EditorClient {
public:
    explicit EditorClient(std::filesystem::path folder) : folder_(std::move(folder)) {}
    /// The name that the animator sees before allowing the connection.
    void introduce(std::string name) { name_ = std::move(name); }
    /// Sends a request and returns the answer. Throws a Refusal with a sentence for the agent when there is no answer
    /// or the animator has not allowed the connection.
    [[nodiscard]] nlohmann::json ask(const nlohmann::json& request);
    /// Counts connections. The editor on the other end can be another one after a change.
    [[nodiscard]] std::uint64_t connection() const noexcept { return connection_; }

private:
    void connect();
    [[nodiscard]] nlohmann::json exchange(const nlohmann::json& request);

    std::filesystem::path folder_;
    std::string name_ = "Unnamed program";
    LocalSocket socket_;
    std::string received_;
    std::uint64_t connection_{};
};

} // namespace foundation::mcp
