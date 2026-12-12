#pragma once

#include <cassert>
#include <chrono>
#include <functional>
#include <string_view>

#define FOUNDATION_ASSERT(condition) assert(condition)

namespace foundation {

enum class Platform { macos, windows, other };
enum class Level { info, error };
enum class StartResult { started, already_running };

/// Result fields are process-lifetime strings supplied by the build.
struct BuildInfo {
    std::string_view version;
    std::string_view configuration;
    std::string_view compiler;
};

/// Reports the compiled target platform.
[[nodiscard]] Platform platform() noexcept;
/// Returns a stable, printable platform name.
[[nodiscard]] std::string_view platform_name(Platform value) noexcept;
/// Reports the project version, build configuration and compiler.
[[nodiscard]] BuildInfo build_info() noexcept;

/// An elapsed-time measurement backed by a monotonic clock.
class Stopwatch {
public:
    using Clock = std::chrono::steady_clock;
    using Duration = Clock::duration;
    /// Starts measuring immediately on construction.
    Stopwatch() noexcept = default;
    /// Returns the time since construction or the last reset.
    [[nodiscard]] Duration elapsed() const noexcept;
    /// Starts a new measurement.
    void reset() noexcept;

private:
    Clock::time_point start_ = Clock::now();
};

/// Synchronous log records. Views remain valid for the duration of the sink call.
struct LogRecord {
    Level level;
    std::string_view event;
    std::string_view message;
};

using LogSink = std::function<void(LogRecord)>;

/// Single-owner lifecycle. Use from the constructing thread.
/// Sink failures are isolated from lifecycle transitions. Sinks must avoid re-entry.
class Engine {
public:
    explicit Engine(LogSink sink = {});
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    [[nodiscard]] StartResult start() noexcept;
    void stop() noexcept;
    [[nodiscard]] bool running() const noexcept;

private:
    void log(LogRecord record) const noexcept;
    LogSink sink_;
    bool running_ = false;
};

} // namespace foundation
