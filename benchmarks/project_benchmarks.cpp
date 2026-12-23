#include "foundation/project.hpp"
#ifdef FOUNDATION_FORMAT_BENCHMARKS
#include "foundation/project_format.hpp"
#endif

#include <algorithm>
#include <benchmark/benchmark.h>
#include <cstddef>
#include <ranges>

namespace foundation {
namespace {

template <typename T>
T required(ProjectResult<T> result) {
    return std::move(result).value();
}

std::vector<ProjectCommand> roots(std::size_t count) {
    return std::vector<ProjectCommand>(count, CreateObject{"Node"});
}

struct Fixture {
    explicit Fixture(std::size_t count) : project({0, 0}) {
        const auto branches = required(project.execute(roots((count + 99) / 100))).created_objects;
        branch = branches.front();
        auto children = roots(count - branches.size());
        for (std::size_t index = 0; index < children.size(); ++index) {
            std::get<CreateObject>(children[index]).parent = branches[index % branches.size()];
        }
        if (!children.empty()) required(project.execute(children));
        ids = project.traversal();
    }

    Project project;
    ObjectId branch;
    std::vector<ObjectId> ids;
};

std::size_t size(const benchmark::State& state) { return static_cast<std::size_t>(state.range(0)); }

void ProjectCreate(benchmark::State& state) {
    const auto items = roots(size(state));
    for (auto iteration : state) {
        static_cast<void>(iteration);
        state.PauseTiming();
        {
            Project project;
            state.ResumeTiming();
            auto result = required(project.execute(items));
            benchmark::DoNotOptimize(result.revision);
            state.PauseTiming();
            state.counters["history_B"] = static_cast<double>(project.history_usage().estimated_bytes);
        }
        state.ResumeTiming();
    }
    state.SetItemsProcessed(state.iterations() * state.range(0));
}

void ProjectLookup(benchmark::State& state) {
    Fixture fixture(size(state));
    std::size_t index = 0;
    for (auto iteration : state) {
        static_cast<void>(iteration);
        auto record = fixture.project.object(fixture.ids[index]);
        benchmark::DoNotOptimize(record);
        index = (index + 1) % fixture.ids.size();
    }
}

void ProjectTraversal(benchmark::State& state) {
    Fixture fixture(size(state));
    for (auto iteration : state) {
        static_cast<void>(iteration);
        auto result = fixture.project.traversal();
        benchmark::DoNotOptimize(result);
    }
    state.SetItemsProcessed(state.iterations() * state.range(0));
}

void ProjectWorldEvaluation(benchmark::State& state) {
    Fixture fixture(size(state));
    const auto branches = fixture.project.children();
    double offset = 0;
    for (auto iteration : state) {
        static_cast<void>(iteration);
        state.PauseTiming();
        offset = 1 - offset;
        std::vector<ProjectCommand> updates;
        for (const auto branch : branches) {
            updates.push_back(UpdateTransform{branch, Transform2D{{}, {offset, 0}}});
        }
        required(fixture.project.execute(updates));
        state.ResumeTiming();
        auto result = required(fixture.project.runtime_snapshot());
        benchmark::DoNotOptimize(result);
    }
    state.SetItemsProcessed(state.iterations() * state.range(0));
}

void ProjectIncrementalTransform(benchmark::State& state) {
    Fixture fixture(size(state));
    const auto children = fixture.project.children(fixture.branch);
    double offset = 0;
    required(fixture.project.runtime_snapshot());
    for (auto iteration : state) {
        static_cast<void>(iteration);
        offset = 1 - offset;
        required(fixture.project.execute(UpdateTransform{fixture.branch, Transform2D{{}, {offset, 0}}}));
        for (const auto child : children) {
            auto result = required(fixture.project.world_transform(child));
            benchmark::DoNotOptimize(result);
        }
    }
    state.counters["affected_nodes"] = static_cast<double>(children.size() + 1);
}

void ProjectEdit(benchmark::State& state) {
    Fixture fixture(size(state));
    std::string name = "Even";
    for (auto iteration : state) {
        static_cast<void>(iteration);
        name = name == "Even" ? "Odd" : "Even";
        auto receipt = required(fixture.project.execute(RenameObject{fixture.branch, name}));
        benchmark::DoNotOptimize(receipt.revision);
    }
}

void ProjectTransaction(benchmark::State& state) {
    Fixture fixture(size(state));
    std::vector<ProjectCommand> group;
    for (const auto id : fixture.ids | std::views::take(16)) group.push_back(RenameObject{id, "Even"});
    bool even = false;
    for (auto iteration : state) {
        static_cast<void>(iteration);
        state.PauseTiming();
        even = !even;
        for (auto& command : group) std::get<RenameObject>(command).name = even ? "Even" : "Odd";
        state.ResumeTiming();
        auto receipt = required(fixture.project.execute(group));
        benchmark::DoNotOptimize(receipt.revision);
    }
}

void ProjectUndoRedo(benchmark::State& state) {
    Project project;
    auto added = required(project.execute(roots(size(state))));
    required(project.execute(RenameObject{added.created_objects.front(), "Edited"}));
    for (auto iteration : state) {
        static_cast<void>(iteration);
        auto undo = required(project.undo());
        auto redo = required(project.redo());
        benchmark::DoNotOptimize(undo.revision);
        benchmark::DoNotOptimize(redo.revision);
    }
}

#ifdef FOUNDATION_FORMAT_BENCHMARKS
void ProjectEncode(benchmark::State& state) {
    Fixture fixture(size(state));
    const auto bytes = required(ProjectFormat::encode(fixture.project)).size();
    for (auto iteration : state) {
        static_cast<void>(iteration);
        auto result = required(ProjectFormat::encode(fixture.project));
        benchmark::DoNotOptimize(result);
    }
    state.counters["json_B"] = static_cast<double>(bytes);
}

void ProjectDecode(benchmark::State& state) {
    Fixture fixture(size(state));
    const auto data = required(ProjectFormat::encode(fixture.project));
    for (auto iteration : state) {
        static_cast<void>(iteration);
        auto result = required(ProjectFormat::decode(data, {0, 0}));
        benchmark::DoNotOptimize(result);
    }
    state.counters["json_B"] = static_cast<double>(data.size());
}
#endif

/// Memory that one key edit keeps in the history, by the number of keys in the clip.
void ProjectHistoryKeyEdit(benchmark::State& state) {
    Project project;
    const auto rig = required(project.execute(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}})).created_objects.front();
    AnimationDefinition clip{.rig = rig, .duration = 48000 * 60};
    ObjectId target;
    for (std::size_t left = size(state); left > 0; left -= std::min<std::size_t>(left, 60)) {
        target = required(project.execute(CreateObject{"Bone", rig, {}, {}, BoneDefinition{}})).created_objects.front();
        AnimationTrack track{target, AnimationChannel::rotation, {}};
        for (std::size_t key = 0; key < std::min<std::size_t>(left, 60); ++key)
            track.keys.push_back({++clip.last_identity, static_cast<AnimationTick>(key * 4000), 0.0});
        clip.tracks.push_back(std::move(track));
    }
    const auto key = clip.last_identity;
    const auto time = clip.tracks.back().keys.back().time;
    const auto id = required(project.execute(CreateObject{"Clip", {}, {}, {}, std::move(clip)})).created_objects.front();
    double value = 0;
    const auto edit = [&] {
        value += 0.5;
        return EditAnimationKeys{id, {{target, AnimationChannel::rotation, key, AnimationKey{key, time, value}}}};
    };
    const auto before = project.history_usage().estimated_bytes;
    required(project.execute(edit()));
    const auto step = project.history_usage().estimated_bytes - before;
    for (auto iteration : state) {
        static_cast<void>(iteration);
        benchmark::DoNotOptimize(required(project.execute(edit())).revision);
    }
    state.counters["step_B"] = static_cast<double>(step);
    state.counters["steps_kept"] = static_cast<double>(project.history_usage().undo_entries);
}

void sizes(benchmark::Benchmark* benchmark) {
    for (const auto count : {100, 1000, 10000, 100000}) benchmark->Arg(count);
}

BENCHMARK(ProjectCreate)->Apply(sizes);
BENCHMARK(ProjectLookup)->Apply(sizes);
BENCHMARK(ProjectTraversal)->Apply(sizes);
BENCHMARK(ProjectWorldEvaluation)->Apply(sizes);
BENCHMARK(ProjectIncrementalTransform)->Apply(sizes);
BENCHMARK(ProjectEdit)->Apply(sizes);
BENCHMARK(ProjectTransaction)->Apply(sizes);
BENCHMARK(ProjectUndoRedo)->Apply(sizes);
BENCHMARK(ProjectHistoryKeyEdit)->Arg(360)->Arg(2400)->Arg(21600)->Iterations(1100)->Unit(benchmark::kMillisecond);
#ifdef FOUNDATION_FORMAT_BENCHMARKS
BENCHMARK(ProjectEncode)->Apply(sizes);
BENCHMARK(ProjectDecode)->Apply(sizes);
#endif

} // namespace
} // namespace foundation
