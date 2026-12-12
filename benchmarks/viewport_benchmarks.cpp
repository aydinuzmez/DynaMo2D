#include "renderer/scene.hpp"
#include <benchmark/benchmark.h>

namespace foundation::render {
namespace {
struct Workload {
    Mesh mesh = quad(8, 8);
    std::vector<Item> items;
    explicit Workload(std::size_t n) {
        items.reserve(n);
        for (std::size_t i = 0; i < n; ++i)
            items.push_back({{1, i + 1},
                             {{}, {static_cast<double>(i % 320) * 10, static_cast<double>(i / 320) * 10}},
                             &mesh,
                             1});
    }
};
void SceneStage(benchmark::State& state) {
    Workload workload(static_cast<std::size_t>(state.range(0)));
    Geometry staged;
    for (auto iteration : state) {
        static_cast<void>(iteration);
        staged.rebuild(workload.items);
        benchmark::DoNotOptimize(staged);
    }
}
void ScenePickMiss(benchmark::State& state) {
    Workload workload(static_cast<std::size_t>(state.range(0)));
    for (auto iteration : state) {
        static_cast<void>(iteration);
        auto id = pick(workload.items, {-10, -10});
        benchmark::DoNotOptimize(id);
    }
}
void CameraNavigation(benchmark::State& state) {
    Camera camera{{}, {850, 533}, 1};
    for (auto iteration : state) {
        static_cast<void>(iteration);
        camera.pan({3, -5});
        camera.zoom_at({100, 240}, 1.03);
        camera.zoom_at({100, 240}, 1 / 1.03);
        benchmark::DoNotOptimize(camera);
    }
}
void DynamicMeshStage(benchmark::State& state) {
    const auto count = static_cast<std::size_t>(state.range(0));
    Mesh mesh;
    for (std::size_t i = 0; i < count; ++i) {
        const auto tile = quad(1, 1);
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.insert(mesh.vertices.end(), tile.vertices.begin(), tile.vertices.end());
        for (auto index : tile.indices)
            mesh.indices.push_back(first + index);
    }
    const std::array items{Item{{1, 1}, {}, &mesh}};
    Geometry staged;
    float x = 0;
    for (auto iteration : state) {
        static_cast<void>(iteration);
        x = 1 - x;
        for (auto& v : mesh.vertices)
            v.y = x;
        staged.rebuild(items);
        benchmark::DoNotOptimize(staged);
    }
}
BENCHMARK(SceneStage)->Arg(100)->Arg(1000)->Arg(10000)->Arg(100000);
BENCHMARK(ScenePickMiss)->Arg(100)->Arg(1000)->Arg(10000)->Arg(100000);
BENCHMARK(CameraNavigation);
BENCHMARK(DynamicMeshStage)->Arg(100)->Arg(1000)->Arg(10000);
} // namespace
} // namespace foundation::render
