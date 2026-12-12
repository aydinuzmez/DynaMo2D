#include "foundation/core.hpp"

#include <utility>

namespace foundation {

Platform platform() noexcept {
#if defined(__APPLE__) && defined(__MACH__)
    return Platform::macos;
#elif defined(_WIN32)
    return Platform::windows;
#else
    return Platform::other;
#endif
}

std::string_view platform_name(Platform value) noexcept {
    switch (value) {
    case Platform::macos: return "macOS";
    case Platform::windows: return "Windows";
    case Platform::other: return "Other";
    }
    return "Other";
}

BuildInfo build_info() noexcept {
    return {FOUNDATION_VERSION, FOUNDATION_BUILD_CONFIG, FOUNDATION_COMPILER};
}

Stopwatch::Duration Stopwatch::elapsed() const noexcept {
    return Clock::now() - start_;
}

void Stopwatch::reset() noexcept {
    start_ = Clock::now();
}

Engine::Engine(LogSink sink) : sink_(std::move(sink)) {}
Engine::~Engine() { stop(); }

StartResult Engine::start() noexcept {
    if (running_) {
        return StartResult::already_running;
    }
    running_ = true;
    log({Level::info, "engine.started", "Engine initialized"});
    return StartResult::started;
}

void Engine::stop() noexcept {
    if (running_) {
        running_ = false;
        log({Level::info, "engine.stopped", "Engine shut down"});
    }
}

bool Engine::running() const noexcept { return running_; }

void Engine::log(LogRecord record) const noexcept {
    if (sink_) {
        try {
            sink_(record);
        } catch (...) {
            // Diagnostic failures must not interrupt lifecycle or destruction.
        }
    }
}

} // namespace foundation
