#include "foundation/skeleton.hpp"
#ifdef FOUNDATION_FORMAT_BENCHMARKS
#include "foundation/project_format.hpp"
#endif

#include <benchmark/benchmark.h>

namespace foundation {
namespace {

struct RigFixture {
    Project project{{0, 0}};
    std::vector<ObjectId> ids;

    static std::vector<ProjectCommand> commands(std::size_t count) {
        std::vector<ProjectCommand> result;
        result.reserve(count + 1);
        result.emplace_back(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}});
        for (std::size_t i = 1; i <= count; ++i) {
            const auto parent = i / 2;
            result.emplace_back(
                CreateObject{"Bone", rig_transaction_ref(parent), {{}, {1, 0}}, {}, BoneDefinition{1}});
        }
        return result;
    }

    explicit RigFixture(std::size_t count, std::optional<ConstraintKind> solver = {}) {
        ids = project.execute(commands(count)).value().created_objects;
        if (solver) {
            ConstraintDefinition constraint;
            constraint.kind = *solver;
            constraint.bone = ids[1];
            if (*solver == ConstraintKind::two_bone)
                constraint.child = ids[2];
            if (*solver == ConstraintKind::transform) {
                constraint.bone = ids[2];
                constraint.target = ids[3];
            }
            constraint.position = {2, 1};
            ids.push_back(project.execute(CreateObject{"IK", ids.front(), {}, {}, constraint})
                              .value()
                              .created_objects.front());
        }
    }
};

void BM_RigCreate(benchmark::State& state) {
    const auto commands = RigFixture::commands(static_cast<std::size_t>(state.range(0)));
    for (auto _ : state) {
        state.PauseTiming();
        auto project = std::make_unique<Project>(HistoryLimits{0, 0});
        state.ResumeTiming();
        auto receipt = project->execute(commands).value();
        benchmark::DoNotOptimize(receipt.revision);
        state.PauseTiming();
        project.reset();
        state.ResumeTiming();
    }
}

void BM_RigCompile(benchmark::State& state) {
    RigFixture fixture(static_cast<std::size_t>(state.range(0)));
    for (auto _ : state) {
        const auto result = compile_rig(fixture.project, fixture.ids.front()).value();
        benchmark::DoNotOptimize(result.get());
    }
}

void BM_RigPose(benchmark::State& state, bool leaf, std::optional<ConstraintKind> solver) {
    RigFixture fixture(static_cast<std::size_t>(state.range(0)), solver);
    const auto definition = compile_rig(fixture.project, fixture.ids.front()).value();
    RigPose pose(definition);
    pose.evaluate();
    double delta = 1;
    for (auto _ : state) {
        delta = -delta;
        auto edited =
            solver && *solver != ConstraintKind::transform
                ? pose.override_target(fixture.ids.back(), {2, delta})
                : pose.override_bone(leaf ? fixture.ids.back() : fixture.ids[1], Transform2D{{}, {delta, 0}});
        benchmark::DoNotOptimize(edited);
        pose.evaluate();
        benchmark::DoNotOptimize(pose.world().data());
        benchmark::ClobberMemory();
    }
}

void BM_RigRegions(benchmark::State& state) {
    const auto count = static_cast<std::size_t>(state.range(0));
    Project project{{0, 0}};
    const auto asset = project.execute(RegisterAsset{"region.png", {}}).value().created_assets.front();
    auto commands = RigFixture::commands(count);
    SkinDefinition skin{true, {}};
    for (std::size_t i = 1; i <= count; ++i) {
        const auto slot = commands.size();
        commands.emplace_back(
            CreateObject{"Slot", rig_transaction_ref(i), {}, {}, SlotDefinition{0, "region"}});
        commands.emplace_back(
            CreateObject{"Region", rig_transaction_ref(slot), {}, asset, RegionDefinition{}});
        skin.entries.push_back({rig_transaction_ref(slot), "region", rig_transaction_ref(slot + 1)});
    }
    commands.emplace_back(CreateObject{"Skin", rig_transaction_ref(0), {}, {}, std::move(skin)});
    const auto ids = project.execute(commands).value().created_objects;
    RigPose pose(compile_rig(project, ids.front()).value());
    pose.evaluate();
    for (auto _ : state) {
        auto edited = pose.override_bone(ids[1], {});
        benchmark::DoNotOptimize(edited);
        pose.evaluate();
        benchmark::DoNotOptimize(pose.regions().data());
        benchmark::ClobberMemory();
    }
}

void BM_RigInstances(benchmark::State& state) {
    RigFixture fixture(static_cast<std::size_t>(state.range(0)));
    const auto definition = compile_rig(fixture.project, fixture.ids.front()).value();
    for (auto _ : state) {
        std::vector<RigPose> instances;
        instances.reserve(8);
        for (int i = 0; i < 8; ++i) {
            instances.emplace_back(definition);
            instances.back().evaluate();
        }
        benchmark::DoNotOptimize(instances.data());
    }
    state.counters["8_pose_transform_payload_B"] = static_cast<double>(
        8 * definition->bones().size() * (2 * sizeof(Transform2D) + sizeof(std::optional<Transform2D>)));
}

#ifdef FOUNDATION_FORMAT_BENCHMARKS
void BM_RigFormat(benchmark::State& state, bool decode) {
    RigFixture fixture(static_cast<std::size_t>(state.range(0)));
    const auto data = ProjectFormat::encode(fixture.project).value();
    for (auto _ : state) {
        if (decode) {
            const auto project = ProjectFormat::decode(data, {0, 0}).value();
            benchmark::DoNotOptimize(project.get());
        } else {
            const auto encoded = ProjectFormat::encode(fixture.project).value();
            benchmark::DoNotOptimize(encoded.data());
        }
    }
    state.counters["encoded_B"] = static_cast<double>(data.size());
}
#endif

#define RIG_SIZES Arg(32)->Arg(128)->Arg(512)->Arg(1024)->Arg(10000)->Unit(benchmark::kMicrosecond)
BENCHMARK(BM_RigCreate)->RIG_SIZES;
BENCHMARK(BM_RigCompile)->RIG_SIZES;
BENCHMARK_CAPTURE(BM_RigPose, FullFK, false, std::nullopt)->RIG_SIZES;
BENCHMARK_CAPTURE(BM_RigPose, LeafFK, true, std::nullopt)->RIG_SIZES;
BENCHMARK_CAPTURE(BM_RigPose, TwoBoneIK, false, ConstraintKind::two_bone)->RIG_SIZES;
BENCHMARK_CAPTURE(BM_RigPose, AimIK, false, ConstraintKind::aim)->RIG_SIZES;
BENCHMARK_CAPTURE(BM_RigPose, TransformConstraint, false, ConstraintKind::transform)->RIG_SIZES;
BENCHMARK(BM_RigInstances)->RIG_SIZES;
BENCHMARK(BM_RigRegions)->Arg(32)->Arg(128)->Arg(512)->Arg(1024)->Unit(benchmark::kMicrosecond);
#ifdef FOUNDATION_FORMAT_BENCHMARKS
BENCHMARK_CAPTURE(BM_RigFormat, Encode, false)->RIG_SIZES;
BENCHMARK_CAPTURE(BM_RigFormat, Decode, true)->RIG_SIZES;
#endif
#undef RIG_SIZES

} // namespace
} // namespace foundation
