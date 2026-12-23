#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace foundation {

/// A connection between two programs of the same user on this computer. Reads and writes never block.
class LocalSocket {
public:
    using Handle = std::intptr_t;
    LocalSocket() = default;
    explicit LocalSocket(Handle handle) : handle_(handle) {}
    LocalSocket(LocalSocket&& other) noexcept : handle_(std::exchange(other.handle_, -1)) {}
    LocalSocket& operator=(LocalSocket&& other) noexcept;
    LocalSocket(const LocalSocket&) = delete;
    LocalSocket& operator=(const LocalSocket&) = delete;
    ~LocalSocket() { close(); }

    /// Moves what is available. Zero means "try later", and nothing means that the connection ended.
    [[nodiscard]] std::optional<std::size_t> read(std::span<char> into);
    [[nodiscard]] std::optional<std::size_t> write(std::string_view text);
    /// Waits until reading, or writing, can go on. False after the time is over.
    [[nodiscard]] bool wait(bool writing, std::chrono::milliseconds time) const;
    void close() noexcept;
    [[nodiscard]] Handle handle() const noexcept { return handle_; }
    explicit operator bool() const noexcept { return handle_ >= 0; }

private:
    Handle handle_ = -1;
};

/// Accepts connections on a file in a private folder. Closing it removes the file.
class LocalListener {
public:
    [[nodiscard]] static std::expected<LocalListener, std::string> open(const std::filesystem::path& folder);
    LocalListener() = default;
    LocalListener(LocalListener&&) noexcept = default;
    LocalListener& operator=(LocalListener&& other) noexcept;
    ~LocalListener() { close(); }

    /// The next connection of the same user. Empty when there is none.
    [[nodiscard]] LocalSocket accept();
    void close() noexcept;
    [[nodiscard]] LocalSocket::Handle handle() const noexcept { return socket_.handle(); }
    explicit operator bool() const noexcept { return static_cast<bool>(socket_); }

private:
    LocalSocket socket_;
    std::filesystem::path file_;
};

/// Folder of the running editors that accept agents. Only the current user can open it.
[[nodiscard]] std::filesystem::path agent_folder();
/// Connects to every program that listens in the folder. Files of programs that ended are skipped.
[[nodiscard]] std::vector<LocalSocket> connect_local(const std::filesystem::path& folder);

} // namespace foundation
