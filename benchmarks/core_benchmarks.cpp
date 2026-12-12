#include "foundation/core.hpp"

#include <benchmark/benchmark.h>
#include <chrono>

namespace {

void StopwatchElapsed(benchmark::State& state) {
    const foundation::Stopwatch timer;
    for (auto iteration : state) {
        static_cast<void>(iteration);
        auto elapsed = timer.elapsed().count();
        benchmark::DoNotOptimize(elapsed);
    }
}

void EngineStart(benchmark::State& state) {
    foundation::Engine engine;
    for (auto iteration : state) {
        static_cast<void>(iteration);
        const foundation::Stopwatch timer;
        auto result = engine.start();
        state.SetIterationTime(std::chrono::duration<double>(timer.elapsed()).count());
        benchmark::DoNotOptimize(result);
        engine.stop();
    }
}

void EngineStop(benchmark::State& state) {
    foundation::Engine engine;
    for (auto iteration : state) {
        static_cast<void>(iteration);
        auto result = engine.start();
        benchmark::DoNotOptimize(result);
        const foundation::Stopwatch timer;
        engine.stop();
        state.SetIterationTime(std::chrono::duration<double>(timer.elapsed()).count());
        benchmark::DoNotOptimize(engine);
    }
}

BENCHMARK(StopwatchElapsed);
BENCHMARK(EngineStart)->UseManualTime();
BENCHMARK(EngineStop)->UseManualTime();

}
