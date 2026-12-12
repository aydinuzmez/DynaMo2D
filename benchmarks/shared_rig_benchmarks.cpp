#include "foundation/skeleton.hpp"
#ifdef FOUNDATION_FORMAT_BENCHMARKS
#include "foundation/project_format.hpp"
#endif
#include <benchmark/benchmark.h>

namespace foundation {
namespace {

struct LinkedFixture {
    Project project;
    ObjectId rig, bone, target;
    std::vector<ObjectId> linked;
    explicit LinkedFixture(std::size_t count, bool distinct, bool ik) {
        std::vector<ProjectCommand> edits;
        edits.emplace_back(CreateObject{"Master", {}, {}, {}, SkeletonDefinition{}});
        for (std::size_t i = 1; i <= 32; ++i)
            edits.emplace_back(
                CreateObject{"Pivot", rig_transaction_ref(i / 2), {{}, {1, 0}}, {}, BoneDefinition{1}});
        if (ik) {
            ConstraintDefinition c;
            c.kind = ConstraintKind::two_bone;
            c.bone = rig_transaction_ref(1);
            c.child = rig_transaction_ref(2);
            c.position = {2.4, 0.1};
            edits.emplace_back(CreateObject{"IK", rig_transaction_ref(0), {}, {}, c});
        }
        const auto begin = edits.size();
        for (std::size_t i = 0; i < count; ++i) {
            CharacterDefinition link{rig_transaction_ref(0), {}, {}};
            if (distinct)
                link.bones.emplace(rig_transaction_ref(1),
                                   CharacterBoneOverride{Transform2D{{}, {1, static_cast<double>(i)}}, {}});
            edits.emplace_back(CreateObject{"Character", {}, {}, {}, std::move(link)});
        }
        const auto ids = project.execute(edits).value().created_objects;
        rig = ids[0];
        bone = ids[1];
        if (ik)
            target = ids[33];
        linked.assign(ids.begin() + static_cast<std::ptrdiff_t>(begin), ids.end());
    }
};

void BM_LinkedResolve(benchmark::State& state, bool distinct) {
    LinkedFixture f(static_cast<std::size_t>(state.range(0)), distinct, false);
    for (auto _ : state) {
        CharacterRigCache cache;
        for (const auto id : f.linked)
            benchmark::DoNotOptimize(cache.resolve(f.project, id).value().definition.get());
    }
}

void BM_LinkedInstances(benchmark::State& state, bool evaluate, bool ik) {
    LinkedFixture f(static_cast<std::size_t>(state.range(0)), false, ik);
    CharacterRigCache cache;
    const auto def = cache.resolve(f.project, f.linked.front()).value().definition;
    std::vector<RigPose> poses(f.linked.size(), RigPose(def));
    double delta = 0.1;
    for (auto _ : state) {
        if (evaluate) {
            delta = -delta;
            for (auto& pose : poses) {
                if (ik)
                    static_cast<void>(pose.override_target(f.target, {2.4, delta}));
                else
                    static_cast<void>(pose.override_bone(f.bone, {{}, {delta, 0}}));
                pose.evaluate();
                benchmark::DoNotOptimize(pose.world().data());
            }
        } else {
            std::vector<RigPose> instances;
            instances.reserve(f.linked.size());
            for (std::size_t i = 0; i < f.linked.size(); ++i)
                instances.emplace_back(def);
            benchmark::DoNotOptimize(instances.data());
        }
    }
    state.counters["pose_transform_payload_B"] =
        static_cast<double>(f.linked.size() * def->bones().size() *
                            (2 * sizeof(Transform2D) + sizeof(std::optional<Transform2D>)));
}

void BM_LinkedUpdate(benchmark::State& state) {
    LinkedFixture f(static_cast<std::size_t>(state.range(0)), false, false);
    CharacterRigCache cache;
    double delta = 0.1;
    for (auto _ : state) {
        delta = -delta;
        auto receipt = f.project.execute(UpdateTransform{f.bone, {{}, {delta, 0}}}).value();
        benchmark::DoNotOptimize(receipt.revision);
        for (const auto id : f.linked)
            benchmark::DoNotOptimize(cache.resolve(f.project, id).value().definition.get());
    }
}

void BM_LinkedMakeUnique(benchmark::State& state) {
    LinkedFixture f(static_cast<std::size_t>(state.range(0)), false, false);
    for (auto _ : state) {
        auto receipt = f.project.execute(MakeUnique{f.linked.front(), "Unique"}).value();
        benchmark::DoNotOptimize(receipt.revision);
        state.PauseTiming();
        static_cast<void>(f.project.undo().value());
        state.ResumeTiming();
    }
}

#ifdef FOUNDATION_FORMAT_BENCHMARKS
void BM_LinkedFormat(benchmark::State& state, bool decode) {
    LinkedFixture f(static_cast<std::size_t>(state.range(0)), false, false);
    const auto data = ProjectFormat::encode(f.project).value();
    for (auto _ : state) {
        if (decode)
            benchmark::DoNotOptimize(ProjectFormat::decode(data).value().get());
        else
            benchmark::DoNotOptimize(ProjectFormat::encode(f.project).value().data());
    }
}
#endif

void BM_LinkedMemory(benchmark::State& state, bool duplicated) {
    LinkedFixture fixture(static_cast<std::size_t>(state.range(0)), false, false);
    CharacterRigCache cache;
    const auto shared = cache.resolve(fixture.project, fixture.linked.front()).value().definition;
    std::vector<RigPose> poses;
    poses.reserve(fixture.linked.size());
    for (std::size_t i = 0; i < fixture.linked.size(); ++i) {
        auto definition = duplicated && i != 0 ? compile_rig(fixture.project, fixture.rig).value() : shared;
        poses.emplace_back(std::move(definition));
    }
    for (auto _ : state) {
        for (std::size_t i = 0; i < poses.size(); ++i) {
            auto& pose = poses[i];
            static_cast<void>(pose.override_bone(fixture.bone, {{}, {static_cast<double>(i), 0}}));
            pose.evaluate();
            benchmark::DoNotOptimize(pose.world().data());
        }
    }
    const auto definitions = duplicated ? poses.size() : 1;
    state.counters["compiled_definitions"] = static_cast<double>(definitions);
    state.counters["immutable_bone_rows_B"] =
        static_cast<double>(definitions * shared->bones().size() * sizeof(CompiledRig::Bone));
    state.counters["pose_transform_payload_B"] =
        static_cast<double>(poses.size() * shared->bones().size() *
                            (2 * sizeof(Transform2D) + sizeof(std::optional<Transform2D>)));
    state.counters["editable_override_rows"] = 0;
    state.counters["render_buffers_B"] = 0;
}
BENCHMARK_CAPTURE(BM_LinkedMemory, Shared, false)->Arg(10)->Arg(100)->Arg(1000)->Iterations(1);
BENCHMARK_CAPTURE(BM_LinkedMemory, Duplicated, true)->Arg(10)->Arg(100)->Arg(1000)->Iterations(1);

#define LINKED_COUNTS Arg(1)->Arg(10)->Arg(100)->Arg(1000)->Unit(benchmark::kMicrosecond)
BENCHMARK_CAPTURE(BM_LinkedResolve, Shared, false)->LINKED_COUNTS;
BENCHMARK_CAPTURE(BM_LinkedResolve, Distinct, true)->LINKED_COUNTS;
BENCHMARK_CAPTURE(BM_LinkedInstances, Create, false, false)->LINKED_COUNTS;
BENCHMARK_CAPTURE(BM_LinkedInstances, FK, true, false)->LINKED_COUNTS;
BENCHMARK_CAPTURE(BM_LinkedInstances, IK, true, true)->LINKED_COUNTS;
BENCHMARK(BM_LinkedUpdate)->LINKED_COUNTS;
BENCHMARK(BM_LinkedMakeUnique)->LINKED_COUNTS;
#ifdef FOUNDATION_FORMAT_BENCHMARKS
BENCHMARK_CAPTURE(BM_LinkedFormat, Encode, false)->LINKED_COUNTS;
BENCHMARK_CAPTURE(BM_LinkedFormat, Decode, true)->LINKED_COUNTS;
#endif
#undef LINKED_COUNTS

} // namespace
} // namespace foundation
