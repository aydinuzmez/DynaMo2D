#include "local_socket.hpp"

// The connection has no Windows version yet. The editor says so in the Agent panel.
namespace foundation {

LocalSocket& LocalSocket::operator=(LocalSocket&& other) noexcept {
    handle_ = std::exchange(other.handle_, -1);
    return *this;
}
void LocalSocket::close() noexcept { handle_ = -1; }
std::optional<std::size_t> LocalSocket::read(std::span<char>) { return {}; }
std::optional<std::size_t> LocalSocket::write(std::string_view) { return {}; }
bool LocalSocket::wait(bool, std::chrono::milliseconds) const { return false; }

LocalListener& LocalListener::operator=(LocalListener&& other) noexcept {
    socket_ = std::move(other.socket_);
    file_ = std::move(other.file_);
    return *this;
}
void LocalListener::close() noexcept { socket_.close(); }
std::expected<LocalListener, std::string> LocalListener::open(const std::filesystem::path&) {
    return std::unexpected("Agents cannot connect on Windows yet.");
}
LocalSocket LocalListener::accept() { return {}; }

std::filesystem::path agent_folder() { return {}; }
std::vector<LocalSocket> connect_local(const std::filesystem::path&) { return {}; }

} // namespace foundation
