#include "local_socket.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace foundation {
namespace {

int descriptor(LocalSocket::Handle handle) { return static_cast<int>(handle); }

/// The folder must belong to this user and be closed to all others.
bool private_folder(const std::filesystem::path& folder) {
    struct stat info {};
    return lstat(folder.c_str(), &info) == 0 && S_ISDIR(info.st_mode) && info.st_uid == geteuid() && (info.st_mode & 077) == 0;
}

std::optional<sockaddr_un> address(const std::filesystem::path& file) {
    sockaddr_un result{};
    result.sun_family = AF_UNIX;
    const auto& text = file.native();
    if (text.size() >= sizeof(result.sun_path)) return {};
    std::ranges::copy(text, result.sun_path);
    return result;
}

LocalSocket prepared(int handle) {
    if (handle < 0) return {};
    LocalSocket socket(handle);
    const int flags = fcntl(handle, F_GETFL);
    if (flags < 0 || fcntl(handle, F_SETFL, flags | O_NONBLOCK) != 0 || fcntl(handle, F_SETFD, FD_CLOEXEC) != 0) return {};
#ifdef SO_NOSIGPIPE
    const int on = 1;
    if (setsockopt(handle, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on)) != 0) return {};
#endif
    return socket;
}

bool same_user(int handle) {
#ifdef __linux__
    ucred peer{};
    socklen_t size = sizeof(peer);
    return getsockopt(handle, SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0 && peer.uid == geteuid();
#else
    uid_t user{};
    gid_t group{};
    return getpeereid(handle, &user, &group) == 0 && user == geteuid();
#endif
}

/// The process that made a socket file, from its name.
pid_t owner(const std::filesystem::path& file) {
    const auto name = file.stem().string();
    pid_t process{};
    const auto [end, error] = std::from_chars(name.data(), name.data() + name.size(), process);
    return error == std::errc{} && end == name.data() + name.size() && file.extension() == ".sock" ? process : 0;
}

std::vector<std::filesystem::path> socket_files(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> files;
    std::error_code error;
    for (auto item = std::filesystem::directory_iterator(folder, error); !error && item != std::filesystem::directory_iterator{};
         item.increment(error))
        if (owner(item->path()) > 0) files.push_back(item->path());
    std::ranges::sort(files);
    return files;
}

} // namespace

LocalSocket& LocalSocket::operator=(LocalSocket&& other) noexcept {
    if (this != &other) {
        close();
        handle_ = std::exchange(other.handle_, -1);
    }
    return *this;
}

void LocalSocket::close() noexcept {
    if (handle_ >= 0) ::close(descriptor(std::exchange(handle_, -1)));
}

std::optional<std::size_t> LocalSocket::read(std::span<char> into) {
    const auto count = ::recv(descriptor(handle_), into.data(), into.size(), 0);
    if (count > 0) return static_cast<std::size_t>(count);
    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return 0;
    return {};
}

std::optional<std::size_t> LocalSocket::write(std::string_view text) {
#ifdef MSG_NOSIGNAL
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif
    const auto count = ::send(descriptor(handle_), text.data(), text.size(), flags);
    if (count >= 0) return static_cast<std::size_t>(count);
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return 0;
    return {};
}

bool LocalSocket::wait(bool writing, std::chrono::milliseconds time) const {
    pollfd item{descriptor(handle_), static_cast<short>(writing ? POLLOUT : POLLIN), 0};
    return ::poll(&item, 1, static_cast<int>(time.count())) > 0;
}

LocalListener& LocalListener::operator=(LocalListener&& other) noexcept {
    if (this != &other) {
        close();
        socket_ = std::move(other.socket_);
        file_ = std::exchange(other.file_, {});
    }
    return *this;
}

void LocalListener::close() noexcept {
    if (!socket_) return;
    socket_.close();
    ::unlink(file_.c_str());
}

std::expected<LocalListener, std::string> LocalListener::open(const std::filesystem::path& folder) {
    if (::mkdir(folder.c_str(), 0700) != 0 && errno != EEXIST) return std::unexpected("The connection folder cannot be made.");
    if (!private_folder(folder)) return std::unexpected("The connection folder is open to other users.");
    // Files of editors that crashed stay behind.
    for (const auto& old : socket_files(folder))
        if (owner(old) == getpid() || (::kill(owner(old), 0) != 0 && errno == ESRCH)) ::unlink(old.c_str());
    LocalListener result;
    result.file_ = folder / (std::to_string(getpid()) + ".sock");
    const auto place = address(result.file_);
    if (!place) return std::unexpected("The path of the connection folder is too long.");
    result.socket_ = prepared(::socket(AF_UNIX, SOCK_STREAM, 0));
    const auto* raw = reinterpret_cast<const sockaddr*>(&*place);
    if (!result.socket_ || ::bind(descriptor(result.handle()), raw, sizeof(*place)) != 0 ||
        ::listen(descriptor(result.handle()), 4) != 0) {
        return std::unexpected(std::string("The connection cannot be opened: ") + std::strerror(errno));
    }
    return result;
}

LocalSocket LocalListener::accept() {
    auto socket = prepared(::accept(descriptor(handle()), nullptr, nullptr));
    if (socket && !same_user(descriptor(socket.handle()))) return {};
    return socket;
}

std::filesystem::path agent_folder() {
#ifdef __APPLE__
    // The per-user folder of the system. Programs started without TMPDIR find it too.
    char text[1024];
    const auto size = confstr(_CS_DARWIN_USER_TEMP_DIR, text, sizeof(text));
    if (size > 0 && size <= sizeof(text)) return std::filesystem::path(text) / "dynamo2d-agent";
#else
    if (const auto* runtime = std::getenv("XDG_RUNTIME_DIR"); runtime && *runtime) return std::filesystem::path(runtime) / "dynamo2d-agent";
#endif
    return std::filesystem::path("/tmp") / ("dynamo2d-agent-" + std::to_string(geteuid()));
}

std::vector<LocalSocket> connect_local(const std::filesystem::path& folder) {
    std::vector<LocalSocket> found;
    if (!private_folder(folder)) return found;
    for (const auto& file : socket_files(folder)) {
        const auto place = address(file);
        auto socket = place ? prepared(::socket(AF_UNIX, SOCK_STREAM, 0)) : LocalSocket{};
        if (socket && ::connect(descriptor(socket.handle()), reinterpret_cast<const sockaddr*>(&*place), sizeof(*place)) == 0 &&
            same_user(descriptor(socket.handle())))
            found.push_back(std::move(socket));
    }
    return found;
}

} // namespace foundation
