#include <foundation/deformation.hpp>
#include <foundation/skeleton.hpp>

#include <benchmark/benchmark.h>

namespace {

void BM_MeshSkin(benchmark::State& state) {
    using namespace foundation;
    const auto count = static_cast<std::size_t>(state.range(0));
    const auto influences = static_cast<std::size_t>(state.range(1));
    MeshGeometry geometry{{1, 1}, 1, {}, {}};
    std::vector<MeshBindBone> bind;
    std::vector<Transform2D> pose;
    for (std::size_t bone = 0; bone < influences; ++bone) {
        bind.push_back({{3, bone + 1}, {}});
        pose.push_back({{}, {static_cast<double>(bone), 1}});
    }
    for (std::size_t i = 0; i < count; ++i) {
        MeshVertex vertex{{2, i + 1}, {static_cast<double>(i % 100), static_cast<double>(i / 100)}, {}, {}};
        for (const auto& bone : bind)
            vertex.influences.push_back({bone.id, 1});
        geometry.vertices.push_back(std::move(vertex));
    }
    const auto mesh = compile_mesh(geometry, {}, bind);
    if (!mesh) {
        state.SkipWithError(mesh.error().detail.c_str());
        return;
    }
    std::vector<Vector2> output(count);
    for (auto iteration : state) {
        if (!(*mesh)->skin(pose, output)) {
            state.SkipWithError("Skinning failed");
            break;
        }
        benchmark::DoNotOptimize(output.data());
        benchmark::ClobberMemory();
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));
}
BENCHMARK(BM_MeshSkin)->Args({100, 1})->Args({1000, 2})->Args({5000, 4})->Args({10000, 8})
    ->Unit(benchmark::kMicrosecond);

void BM_MeshWarp(benchmark::State& state) {
    using namespace foundation;
    const auto count = static_cast<std::size_t>(state.range(0));
    const auto resolution = static_cast<std::uint32_t>(state.range(1));
    std::vector<Vector2> rest;
    for (std::size_t i = 0; i < count; ++i)
        rest.push_back({static_cast<double>(i % 100), static_cast<double>(i / 100)});
    const auto warp = compile_warp({{0, 0}, {100, 100}, resolution, resolution, WarpInterpolation::cubic_bspline}, rest);
    if (!warp) {
        state.SkipWithError(warp.error().detail.c_str());
        return;
    }
    std::vector<Vector2> controls(warp->control_count());
    controls[controls.size() / 2] = {1, 2};
    std::vector<Vector2> output(count);
    for (auto iteration : state) {
        if (!warp->evaluate(controls, 1, output)) {
            state.SkipWithError("Warp evaluation failed");
            break;
        }
        benchmark::DoNotOptimize(output.data());
        benchmark::ClobberMemory();
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));
}
BENCHMARK(BM_MeshWarp)->Args({100, 3})->Args({1000, 5})->Args({5000, 9})->Args({10000, 9})
    ->Unit(benchmark::kMicrosecond);

void BM_MeshOwnership(benchmark::State& state) {
    using namespace foundation;
    const auto count = static_cast<std::size_t>(state.range(0));
    const bool shared = state.range(1) == 0;
    const std::array<MeshBindBone, 1> bind{{{{3, 1}, {}}}};
    MeshGeometry geometry{{1, 1}, 1, {}, {}};
    for (std::size_t i = 0; i < 100; ++i)
        geometry.vertices.push_back({{2, i + 1}, {static_cast<double>(i), 2}, {}, {{{3, 1}, 1}}});
    const auto definitions = shared ? std::size_t{1} : count;
    std::vector<std::shared_ptr<const CompiledMesh>> compiled;
    compiled.reserve(definitions);
    for (std::size_t i = 0; i < definitions; ++i) {
        geometry.id.sequence = i + 1;
        const auto result = compile_mesh(geometry, {}, bind);
        if (!result) {
            state.SkipWithError(result.error().detail.c_str());
            return;
        }
        compiled.push_back(*result);
    }
    std::vector<Vector2> output(count * geometry.vertices.size());
    for (auto iteration : state) {
        for (std::size_t i = 0; i < count; ++i) {
            const std::array pose{Transform2D{{}, {static_cast<double>(i), 1}}};
            auto positions = std::span(output).subspan(i * geometry.vertices.size(), geometry.vertices.size());
            if (!compiled[shared ? 0 : i]->skin(pose, positions)) {
                state.SkipWithError("Mesh ownership evaluation failed");
                return;
            }
        }
        benchmark::DoNotOptimize(output.data());
        benchmark::ClobberMemory();
    }
    state.counters["immutable_vertices"] = static_cast<double>(definitions * geometry.vertices.size());
    state.counters["pose_output_B"] = static_cast<double>(output.size() * sizeof(Vector2));
}
BENCHMARK(BM_MeshOwnership)->ArgsProduct({{1, 10, 100, 1000}, {0, 1}})->Unit(benchmark::kMicrosecond);

void BM_MeshCache(benchmark::State& state) {
    using namespace foundation;
    const auto count = static_cast<std::size_t>(state.range(0));
    const auto mode = state.range(1);
    Project project;
    const auto image = project.execute(RegisterAsset{"synthetic.png", {}});
    if (!image) {
        state.SkipWithError("Could not register the fixture image");
        return;
    }
    const auto bone = rig_transaction_ref(1);
    MeshDefinition geometry;
    geometry.bones.push_back({bone, {}});
    for (std::uint64_t i = 0; i < 100; ++i)
        geometry.vertices.push_back({{1, i + 1}, {static_cast<double>(i % 2), static_cast<double>(i / 2)}, {},
                                     {{bone, 1}}});
    geometry.triangles.push_back({{1, 1}, {{{1, 1}, {1, 2}, {1, 3}}}});
    if (mode != 0)
        geometry.stack = {{1, DeformerKind::ffd, false, 1, {}}, {2, DeformerKind::warp, false, 1, {}},
                          {3, DeformerKind::skinning, true, 1, {}}};
    std::vector<ProjectCommand> commands{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"Slot", bone, {}, {}, SlotDefinition{0, "mesh"}},
        CreateObject{"Geometry", rig_transaction_ref(0), {}, {}, std::move(geometry)},
        CreateObject{"Mesh", rig_transaction_ref(2), {}, image->created_assets.front(),
                     MeshAttachmentDefinition{rig_transaction_ref(3)}},
        CreateObject{"Skin", rig_transaction_ref(0), {}, {},
                     SkinDefinition{true, {{rig_transaction_ref(2), "mesh", rig_transaction_ref(4)}}}}};
    if (mode != 0) {
        commands.emplace_back(CreateObject{"FFD", rig_transaction_ref(3), {}, {}, FfdVertexDefinition{{1, 1}, {1, 2}}});
        commands.emplace_back(CreateObject{"Dormant warp", rig_transaction_ref(3), {}, {},
                                WarpDefinition{WarpGrid{{0, 0}, {1, 49}, 3, 3}}});
        commands.emplace_back(CreateObject{"Point", rig_transaction_ref(7), {}, {}, WarpPointDefinition{1, 1, {2, 3}}});
    }
    const auto objects = project.execute(commands);
    if (!objects) {
        state.SkipWithError(objects.error().detail.c_str());
        return;
    }
    const auto definition = compile_rig(project, objects->created_objects[0]);
    if (!definition) {
        state.SkipWithError(definition.error().detail.c_str());
        return;
    }
    std::vector<RigPose> poses;
    poses.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        poses.emplace_back(*definition);
    bool moved = false;
    for (auto iteration : state) {
        if (mode >= 2) {
            moved = !moved;
            if (!poses.front().override_bone(objects->created_objects[1], {{}, {moved ? 1.0 : -1.0, 0}})) {
                state.SkipWithError("Fixture bone override failed");
                return;
            }
        }
        for (auto& pose : poses) {
            if (mode == 3)
                pose.reevaluate_full();
            else
                pose.evaluate();
        }
        benchmark::DoNotOptimize(poses.data());
    }
    std::size_t recomputed = 0;
    for (const auto& pose : poses)
        recomputed += pose.recomputed_meshes();
    state.counters["last_frame_recomputed_meshes"] = static_cast<double>(recomputed);
}
BENCHMARK(BM_MeshCache)->ArgsProduct({{1, 10, 100, 1000}, {0, 1, 2, 3}})->Unit(benchmark::kMicrosecond);

void BM_RigDependencies(benchmark::State& state) {
    using namespace foundation;
    const auto count = static_cast<std::size_t>(state.range(0));
    const bool full = state.range(1) == 1;
    const bool idle = state.range(1) == 2;
    Project project;
    const auto asset = project.execute(RegisterAsset{"part.png", {}}).value().created_assets.front();
    const auto root = rig_transaction_ref(0);
    std::vector<ProjectCommand> commands{CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}}};
    const auto insert = [&](ObjectId parent, RigDefinition data, AssetId image = {}) {
        const auto id = rig_transaction_ref(commands.size());
        commands.emplace_back(CreateObject{"Fixture", parent, {}, image, std::move(data)});
        return id;
    };
    std::vector<SkinEntry> attachments;
    constexpr std::size_t islands = 24;
    const WarpGrid grid{{0, 0}, {3, 3}, 3, 3};
    for (std::size_t index = 0; index < islands; ++index) {
        const auto bone = insert(root, BoneDefinition{10});
        const auto target = insert(root, ConstraintDefinition{ConstraintKind::aim, bone, {}, {}, {20, 10}});
        const auto control = insert(root, ControlDefinition{});
        insert(root, DriveDefinition{control, target, AnimationChannel::constraint_y, {{-1, 2}, {1, 18}}});
        const auto slot = insert(bone, SlotDefinition{0, "part"});
        MeshDefinition mesh;
        mesh.bones.push_back({bone, {}});
        for (std::uint64_t v = 0; v < 16; ++v)
            mesh.vertices.push_back({{2, v + 1}, {static_cast<double>(v % 4), static_cast<double>(v / 4)}, {}, {{bone, 1}}});
        for (std::uint64_t row = 0; row < 3; ++row)
            for (std::uint64_t column = 0; column < 3; ++column) {
                const auto a = row * 4 + column + 1;
                const auto first = static_cast<std::uint64_t>(mesh.triangles.size()) + 1;
                mesh.triangles.push_back({{3, first}, {{{2, a}, {2, a + 1}, {2, a + 4}}}});
                mesh.triangles.push_back({{3, first + 1}, {{{2, a + 1}, {2, a + 5}, {2, a + 4}}}});
            }
        mesh.stack = {{1, DeformerKind::ffd, true, 1, {}}, {2, DeformerKind::warp, true, 1, {}},
                      {3, DeformerKind::affine, true, 1, {{1, 0.1, 0, 1}, {}}}, {4, DeformerKind::skinning, true, 1, {}}};
        const auto mesh_id = insert(root, std::move(mesh));
        insert(mesh_id, FfdVertexDefinition{{2, 6}, {0.1, 0.2}});
        const auto warp = insert(mesh_id, WarpDefinition{grid});
        const auto nested = insert(warp, WarpDefinition{grid});
        const auto point = insert(warp, WarpPointDefinition{1, 1, {0.2, 1}});
        insert(nested, WarpPointDefinition{1, 1, {0.3, 0.4}});
        insert(root, DriveDefinition{control, point, AnimationChannel::warp_point_x, {{-1, -0.5}, {1, 0.5}}});
        attachments.push_back({slot, "part", insert(slot, MeshAttachmentDefinition{mesh_id}, asset)});
    }
    insert(root, SkinDefinition{true, std::move(attachments)});
    const auto result = project.execute(commands);
    if (!result) {
        state.SkipWithError(result.error().detail.c_str());
        return;
    }
    const auto definition = compile_rig(project, result->created_objects.front());
    if (!definition) {
        state.SkipWithError(definition.error().detail.c_str());
        return;
    }
    std::vector<RigPose> poses;
    poses.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        poses.emplace_back(*definition);
    bool positive = false;
    for (auto iteration : state) {
        positive = !positive;
        if (!idle && !poses.front().override_control((*definition)->controls().front().id, positive ? 0.75 : -0.75)) {
            state.SkipWithError("Fixture control override failed");
            return;
        }
        for (auto& pose : poses) {
            if (full)
                pose.reevaluate_full();
            else
                pose.evaluate();
        }
        benchmark::DoNotOptimize(poses.data());
    }
    std::size_t constraints = 0, warps = 0, meshes = 0, fk = 0, skipped_fk = 0;
    for (const auto& pose : poses) {
        constraints += pose.recomputed_constraints().size();
        warps += pose.recomputed_warp_stages().size();
        meshes += pose.recomputed_meshes();
        fk += pose.recomputed_bones().size();
        skipped_fk += pose.skipped_fk_versions();
    }
    state.counters["constraint_solves"] = static_cast<double>(constraints);
    state.counters["warp_solves"] = static_cast<double>(warps);
    state.counters["mesh_solves"] = static_cast<double>(meshes);
    state.counters["fk_versions"] = static_cast<double>(fk);
    state.counters["skipped_fk_versions"] = static_cast<double>(skipped_fk);
}
BENCHMARK(BM_RigDependencies)->ArgsProduct({{1, 32}, {0, 1, 2}})->Unit(benchmark::kMicrosecond);

} // namespace
