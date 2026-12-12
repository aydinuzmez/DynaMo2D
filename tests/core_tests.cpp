#include "foundation/core.hpp"

#include <gtest/gtest.h>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace foundation;

TEST(Engine, InitializesOnceAndCanRestart) {
    Engine engine;
    EXPECT_FALSE(engine.running());
    EXPECT_EQ(engine.start(), StartResult::started);
    EXPECT_TRUE(engine.running());
    EXPECT_EQ(engine.start(), StartResult::already_running);
    engine.stop();
    EXPECT_FALSE(engine.running());
    EXPECT_EQ(engine.start(), StartResult::started);
}

TEST(Engine, LogsOneShutdownPerStartIncludingDestruction) {
    std::vector<std::string_view> events;
    {
        Engine engine([&events](LogRecord record) { events.push_back(record.event); });
        engine.stop();
        ASSERT_EQ(engine.start(), StartResult::started);
        engine.stop();
        engine.stop();
        ASSERT_EQ(engine.start(), StartResult::started);
    }
    EXPECT_EQ(events, (std::vector<std::string_view>{
        "engine.started", "engine.stopped", "engine.started", "engine.stopped"}));
}

TEST(Engine, IsolatesSinkFailures) {
    Engine engine([](LogRecord) { throw std::runtime_error("sink failed"); });
    EXPECT_EQ(engine.start(), StartResult::started);
    EXPECT_TRUE(engine.running());
    engine.stop();
    EXPECT_FALSE(engine.running());
}

TEST(Build, ReportsConfiguredVersionAndCompiler) {
    const auto info = build_info();
    EXPECT_EQ(info.version, EXPECTED_VERSION);
    EXPECT_FALSE(info.compiler.empty());
    EXPECT_FALSE(info.configuration.empty());
}

TEST(Build, DetectsTargetPlatform) {
#if defined(__APPLE__)
    EXPECT_EQ(platform(), Platform::macos);
    EXPECT_EQ(platform_name(platform()), "macOS");
#elif defined(_WIN32)
    EXPECT_EQ(platform(), Platform::windows);
    EXPECT_EQ(platform_name(platform()), "Windows");
#else
    EXPECT_EQ(platform(), Platform::other);
    EXPECT_EQ(platform_name(platform()), "Other");
#endif
}

TEST(Stopwatch, MeasuresElapsedTimeAndResets) {
    Stopwatch timer;
    const auto start = Stopwatch::Clock::now();
    while (Stopwatch::Clock::now() - start < std::chrono::milliseconds(2)) {
    }
    EXPECT_GE(timer.elapsed(), std::chrono::milliseconds(2));
    const auto before_reset = Stopwatch::Clock::now();
    timer.reset();
    EXPECT_GE(timer.elapsed(), Stopwatch::Duration::zero());
    const auto since_reset = timer.elapsed();
    EXPECT_LE(since_reset, Stopwatch::Clock::now() - before_reset);
}

}
