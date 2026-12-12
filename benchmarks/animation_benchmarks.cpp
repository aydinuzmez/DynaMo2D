#include "foundation/animation.hpp"
#ifdef FOUNDATION_FORMAT_BENCHMARKS
#include "foundation/project_format.hpp"
#endif

#include <benchmark/benchmark.h>

namespace foundation {
namespace {

struct PlaybackFixture {
    Project project;
    ObjectId clip, rig;
    explicit PlaybackFixture(std::size_t key_count, Interpolation interpolation, bool constrained = false) {
        std::vector<ProjectCommand> data{
            CreateObject{"Beacon", {}, {}, {}, SkeletonDefinition{}},
        };
        for (std::size_t i = 0; i < 32; ++i)
            data.emplace_back(CreateObject{"Bone",
                                           rig_transaction_ref(i ? 1 : 0),
                                           constrained && i == 1 ? Transform2D{{}, {12, 0}} : Transform2D{},
                                           {},
                                           BoneDefinition{}});
        AnimationDefinition motion{rig_transaction_ref(0), static_cast<AnimationTick>(key_count - 1) * 1200,
                                   24};
        std::uint64_t key_id = 0;
        for (std::size_t i = 0; i < 7; ++i) {
            AnimationTrack track{rig_transaction_ref(i + 1), AnimationChannel::translation_y, {}};
            for (std::size_t j = 0; j < key_count; ++j)
                track.keys.push_back({++key_id, static_cast<AnimationTick>(j) * 1200,
                                      static_cast<double>(j % 16), interpolation});
            motion.tracks.push_back(std::move(track));
        }
        if (constrained) {
            ConstraintDefinition ik;
            ik.kind = ConstraintKind::two_bone;
            ik.bone = rig_transaction_ref(1);
            ik.child = rig_transaction_ref(2);
            ik.position = {20, 12};
            const auto target = rig_transaction_ref(data.size());
            data.emplace_back(CreateObject{"Point IK", rig_transaction_ref(0), {}, {}, ik});
            AnimationTrack track{target, AnimationChannel::constraint_y, {}};
            for (std::size_t i = 0; i < key_count; ++i)
                track.keys.push_back({++key_id, static_cast<AnimationTick>(i) * 1200,
                                      12 + static_cast<double>(i % 12), interpolation});
            motion.tracks.push_back(std::move(track));
        }
        data.emplace_back(CreateObject{"Motion", {}, {}, {}, std::move(motion)});
        const auto receipt = project.execute(data).value();
        rig = receipt.created_objects.front();
        clip = receipt.created_objects.back();
    }
};

void BM_AnimationCompile(benchmark::State& state) {
    PlaybackFixture fixture(static_cast<std::size_t>(state.range(0)), Interpolation::bezier);
    for (auto _ : state) {
        auto result = compile_animation(fixture.project, fixture.clip).value();
        benchmark::DoNotOptimize(result.get());
    }
}

void BM_AnimationLookup(benchmark::State& state, Interpolation interpolation) {
    PlaybackFixture fixture(static_cast<std::size_t>(state.range(0)), interpolation);
    const auto animation = compile_animation(fixture.project, fixture.clip).value();
    std::uint64_t position = 1;
    for (auto _ : state) {
        position = position * 1664525 + 1013904223;
        auto sample = sample_animation_number(
            animation->clip().tracks.front(),
            static_cast<AnimationTick>(position % static_cast<std::uint64_t>(animation->clip().duration)));
        benchmark::DoNotOptimize(sample);
    }
}

void BM_AnimationInstances(benchmark::State& state, bool mix, bool seek, bool constrained) {
    PlaybackFixture fixture(static_cast<std::size_t>(state.range(1)), Interpolation::bezier, constrained);
    const auto clip = compile_animation(fixture.project, fixture.clip).value();
    const auto definition = compile_rig(fixture.project, fixture.rig).value();
    std::vector<RigPose> poses(static_cast<std::size_t>(state.range(0)), RigPose(definition));
    AnimationMixer mixer;
    AnimationTick time = 0;
    for (auto _ : state) {
        time = seek ? (time * 313 + 101) % clip->clip().duration : (time + 800) % clip->clip().duration;
        for (auto& pose : poses) {
            const std::array layers{AnimationLayer{clip.get(), time},
                                    AnimationLayer{clip.get(), (time + 600) % clip->clip().duration, 0.25}};
            mixer.sample(pose, std::span{layers}.first(mix ? 2 : 1)).value();
            benchmark::DoNotOptimize(pose.world().data());
        }
    }
}

void BM_AnimationEdit(benchmark::State& state) {
    PlaybackFixture fixture(static_cast<std::size_t>(state.range(0)), Interpolation::linear);
    const auto compiled = compile_animation(fixture.project, fixture.clip).value();
    const auto& track = compiled->clip().tracks.front();
    EditAnimationKeys edit{fixture.clip, {}};
    for (const auto& key : track.keys)
        edit.edits.push_back({track.target, track.channel, key.id, key});
    for (auto _ : state) {
        for (auto& key : edit.edits)
            key.value->value = -std::get<double>(key.value->value);
        auto revision = fixture.project.execute(edit).value().revision;
        benchmark::DoNotOptimize(revision);
    }
}

#ifdef FOUNDATION_FORMAT_BENCHMARKS
void BM_AnimationFormat(benchmark::State& state, bool decode) {
    PlaybackFixture fixture(static_cast<std::size_t>(state.range(0)), Interpolation::bezier);
    const auto data = ProjectFormat::encode(fixture.project).value();
    for (auto _ : state) {
        if (decode) {
            auto project = ProjectFormat::decode(data).value();
            benchmark::DoNotOptimize(project.get());
        } else {
            auto text = ProjectFormat::encode(fixture.project).value();
            benchmark::DoNotOptimize(text.data());
        }
    }
    state.counters["json_bytes"] = static_cast<double>(data.size());
}
#endif

void BM_ClipOwnership(benchmark::State& state, bool duplicated, bool compiling) {
    const auto count = static_cast<std::size_t>(state.range(0));
    PlaybackFixture fixture(120, Interpolation::bezier);
    std::vector<ObjectId> sources{fixture.clip};
    if (duplicated && count > 1) {
        std::vector<ProjectCommand> duplicates(count - 1, DuplicateAnimation{fixture.clip, "Independent"});
        const auto created = fixture.project.execute(duplicates).value().created_objects;
        sources.insert(sources.end(), created.begin(), created.end());
    }
    const auto rig = compile_rig(fixture.project, fixture.rig).value();
    std::vector<std::shared_ptr<const CompiledAnimation>> clips;
    for (const auto id : sources)
        clips.push_back(compile_animation(fixture.project, id).value());
    std::vector<RigPose> poses(count, RigPose(rig));
    AnimationMixer mixer;
    for (auto ignored : state) {
        if (compiling) {
            for (const auto id : sources)
                benchmark::DoNotOptimize(compile_animation(fixture.project, id).value().get());
        } else {
            for (std::size_t i = 0; i < count; ++i) {
                const AnimationLayer layer{clips[duplicated ? i : 0].get(),
                                           static_cast<AnimationTick>(i * 113 % 140000)};
                mixer.sample(poses[i], std::span{&layer, 1U}).value();
                benchmark::DoNotOptimize(poses[i].world().data());
            }
        }
    }
    const auto payload = sources.size() * 7 * 120 * sizeof(AnimationKey);
    state.counters["editable_key_payload_B"] = static_cast<double>(payload);
    state.counters["compiled_key_payload_B"] = static_cast<double>(payload);
    state.counters["instance_pose_min_B"] = static_cast<double>(
        count * (sizeof(RigPose) + 32 * (3 * sizeof(Transform2D) + sizeof(std::optional<Transform2D>))));
}

#define KEYS Arg(16)->Arg(120)->Arg(1200)->Unit(benchmark::kMicrosecond)
#define CHARACTERS                                                                                           \
    Args({1, 120})->Args({10, 120})->Args({100, 120})->Args({1000, 120})->Unit(benchmark::kMicrosecond)
BENCHMARK(BM_AnimationCompile)->KEYS;
BENCHMARK_CAPTURE(BM_AnimationLookup, Linear, Interpolation::linear)->KEYS;
BENCHMARK_CAPTURE(BM_AnimationLookup, Bezier, Interpolation::bezier)->KEYS;
BENCHMARK_CAPTURE(BM_AnimationInstances, Sequential, false, false, false)->CHARACTERS;
BENCHMARK_CAPTURE(BM_AnimationInstances, Random, false, true, false)->CHARACTERS;
BENCHMARK_CAPTURE(BM_AnimationInstances, Mix, true, false, false)->CHARACTERS;
BENCHMARK_CAPTURE(BM_AnimationInstances, Constrained, false, false, true)->CHARACTERS;
BENCHMARK(BM_AnimationEdit)->KEYS;
#ifdef FOUNDATION_FORMAT_BENCHMARKS
BENCHMARK_CAPTURE(BM_AnimationFormat, Encode, false)->KEYS;
BENCHMARK_CAPTURE(BM_AnimationFormat, Decode, true)->KEYS;
#endif
#define OWNERS Arg(1)->Arg(10)->Arg(100)->Arg(1000)->Unit(benchmark::kMicrosecond)
BENCHMARK_CAPTURE(BM_ClipOwnership, SharedEvaluate, false, false)->OWNERS;
BENCHMARK_CAPTURE(BM_ClipOwnership, DuplicateEvaluate, true, false)->OWNERS;
BENCHMARK_CAPTURE(BM_ClipOwnership, SharedCompile, false, true)->OWNERS;
BENCHMARK_CAPTURE(BM_ClipOwnership, DuplicateCompile, true, true)->OWNERS;
#undef OWNERS
#undef CHARACTERS
#undef KEYS

} // namespace
} // namespace foundation
