#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <fstream>
#include "foundation/project_format.hpp"
#include "foundation/runtime_package.hpp"
#include "foundation/animation.hpp"
#include "foundation/audio.hpp"
#include "foundation/deformation.hpp"
#include "foundation/skeleton.hpp"
#include <gtest/gtest.h>

namespace foundation {
namespace {
TEST(RigFormat, LooseImagesKeepTheirPlaceAndOlderReferencesStayTheSame) {
    Project project;
    const auto image = project.execute(RegisterAsset{"arm.png", {}});
    ASSERT_TRUE(image);
    const auto asset = image->created_assets.front();
    const Transform2D place{{0, 2, -1, 0}, {-40, 25}};
    const auto created = project.execute(std::array<ProjectCommand, 2>{
        CreateObject{"Reference", {}, {}, asset, ReferenceImageDefinition{}},
        CreateObject{"Arm", {}, place, asset, ReferenceImageDefinition{false, true}}});
    ASSERT_TRUE(created);
    const auto text = ProjectFormat::encode(project);
    ASSERT_TRUE(text);
    // Only a loose image writes the field, so files with other reference images stay as they were.
    const auto field = text->find("\"loose\"");
    ASSERT_NE(field, std::string::npos);
    EXPECT_EQ(text->find("\"loose\"", field + 1), std::string::npos);
    const auto loaded = ProjectFormat::decode(*text);
    ASSERT_TRUE(loaded);
    for (const auto id : created->created_objects) EXPECT_EQ((*loaded)->object(id), project.object(id));
    const auto runtime = (*loaded)->runtime_snapshot();
    ASSERT_TRUE(runtime);
    EXPECT_TRUE(runtime->nodes().empty());
}
TEST(RigFormat, RuntimePackageResolvesRotatedAtlasRegion) {
    auto project = std::make_unique<Project>();
    const auto registered = project->execute(RegisterAsset{"sprite.png", {}});
    ASSERT_TRUE(registered);
    const auto id = registered->created_assets.front();
    const auto text = id_string(id);
    const auto key = text.substr(0, 16) + ":" + text.substr(16);
    const RuntimePackage package{std::move(project), {}, {}, "atlas/atlas.json"};
    const auto manifest = std::string{R"({"version":1,"pages":["page-1.png"],"regions":[{"asset":")"} +
        key + R"(","page":0,"x":2,"y":3,"width":4,"height":6,"sourceWidth":10,"sourceHeight":10,"trimX":1,"trimY":2,"trimWidth":6,"trimHeight":4,"rotatedClockwise":true}]})";
    const auto mapped = package.resolve_atlas(manifest);
    ASSERT_TRUE(mapped);
    const auto& region = mapped->at(id);
    EXPECT_EQ(region.page, "page-1.png");
    EXPECT_EQ(region.width, 4);
    EXPECT_EQ(region.trim_width, 6);
    EXPECT_TRUE(region.rotated_clockwise);
    const auto dimensions = [](std::string_view) {
        return std::optional{std::pair{6U, 9U}};
    };
    EXPECT_TRUE(package.resolve_atlas(manifest, dimensions));
    EXPECT_FALSE(package.resolve_atlas(manifest, [](std::string_view) {
        return std::optional{std::pair{6U, 8U}};
    }));
    EXPECT_FALSE(package.resolve_atlas(R"({"version":1,"pages":["page-1.png"],"regions":[]})"));
    EXPECT_FALSE(package.resolve_atlas(R"({"version":1,"pages":["../page.png"],"regions":[]})"));
}

TEST(RigFormat, RuntimeV1GoldenSkeletonLoads) {
    constexpr std::string_view golden = R"({
        "format":"dynamo-runtime","version":1,
        "document":"00000000000000010000000000000002",
        "rig":"00000000000000030000000000000001","atlas":"","assets":[],
        "objects":[
            {"id":"00000000000000030000000000000001","name":"Rig","parent":null,
             "transform":[1,0,0,1,2,0],"asset":null,"rig":{"kind":"skeleton"}},
            {"id":"00000000000000030000000000000002","name":"Bone","parent":"00000000000000030000000000000001",
             "transform":[1,0,0,1,3,0],"asset":null,
             "rig":{"kind":"bone","length":12,"inheritance":0,"visible":true,"display_rgb":8421504}}
        ]
    })";
    const auto package = RuntimePackage::decode(golden, RuntimeEncoding::json);
    ASSERT_TRUE(package) << package.error().detail;
    const auto rig = compile_rig(*package->project, package->rig);
    ASSERT_TRUE(rig);
    RigPose pose(*rig);
    EXPECT_DOUBLE_EQ(pose.world().front().translation.x, 5);
}

TEST(RigFormat, RuntimePackageEncodingsEvaluateTheSameClip) {
    Project source;
    const auto created = source.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{12}},
        CreateObject{"Clip", {}, {}, {}, AnimationDefinition{rig_transaction_ref(0), 4800, 24, {},
            {{rig_transaction_ref(1), AnimationChannel::translation_x, {{1, 0, 0.}, {2, 4800, 14.}}}}}}});
    ASSERT_TRUE(created);
    const auto rig = created->created_objects.front();
    const auto unrelated = source.execute(CreateObject{"Other rig", {}, {}, {}, SkeletonDefinition{}});
    ASSERT_TRUE(unrelated);
    const auto revision = source.revision();
    for (const auto encoding : {RuntimeEncoding::json, RuntimeEncoding::binary}) {
        const auto bytes = RuntimePackage::encode(source, rig, "atlas/atlas.json", encoding);
        ASSERT_TRUE(bytes) << bytes.error().detail;
        const auto repeated = RuntimePackage::encode(source, rig, "atlas/atlas.json", encoding);
        ASSERT_TRUE(repeated);
        EXPECT_EQ(*repeated, *bytes);
        auto package = RuntimePackage::decode(*bytes, encoding);
        ASSERT_TRUE(package) << package.error().detail;
        ASSERT_EQ(package->rig, rig);
        EXPECT_FALSE(package->project->object(unrelated->created_objects.front()));
        EXPECT_EQ(source.revision(), revision);
        ASSERT_EQ(package->clips.size(), 1);
        ASSERT_EQ(package->atlas, "atlas/atlas.json");
        const auto compiled = compile_rig(*package->project, package->rig);
        ASSERT_TRUE(compiled);
        const auto clip = compile_animation(*package->project, package->clips.front());
        ASSERT_TRUE(clip);
        RigPose pose(*compiled);
        AnimationMixer mixer;
        const AnimationLayer layer{clip->get(), 2400};
        ASSERT_TRUE(mixer.sample(pose, std::span{&layer, 1}));
        EXPECT_DOUBLE_EQ(pose.world().front().translation.x, 7);
        EXPECT_FALSE(RuntimePackage::decode(bytes->substr(0, bytes->size() / 2), encoding));
        EXPECT_FALSE(RuntimePackage::encode(source, rig, "../outside.json", encoding));
        EXPECT_FALSE(RuntimePackage::encode(source, rig, "atlas/CON.png", encoding));
        EXPECT_FALSE(RuntimePackage::encode(source, rig, "LPT9/atlas.json", encoding));
    }
}

TEST(RigFormat, MergeSelectedSkeletonAndCompatibleClipAtomically) {
    Project source, destination;
    const auto fixture = [](Project& project) {
        return project.execute(std::vector<ProjectCommand>{
            CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{12}},
            CreateObject{"Motion", {}, {}, {}, AnimationDefinition{rig_transaction_ref(0), 4800, 24, {},
                {{rig_transaction_ref(1), AnimationChannel::translation_x, {{1, 1200, 7.}}}}}}});
    };
    const auto from = fixture(source), to = fixture(destination);
    ASSERT_TRUE(from);
    ASSERT_TRUE(to);
    const auto source_ids = from->created_objects, destination_ids = to->created_objects;
    const auto before = ProjectFormat::encode(destination);
    const auto source_before = ProjectFormat::encode(source);
    ASSERT_TRUE(before);
    ASSERT_TRUE(source_before);
    const auto history = destination.history_usage();
    const std::array rigs{source_ids[0]};
    const std::array clips{std::pair{source_ids[2], ObjectId{}}};
    const auto merged = ProjectFormat::merge(destination, source, {}, {}, rigs, clips);
    ASSERT_TRUE(merged) << merged.error().detail;
    ASSERT_EQ(merged->created_objects.size(), 3);
    const auto new_ids = merged->created_objects;
    EXPECT_EQ(destination.object(new_ids[0])->name, "Rig (2)");
    EXPECT_EQ(destination.object(new_ids[1])->parent, new_ids[0]);
    EXPECT_EQ(destination.object(new_ids[2])->name, "Motion (2)");
    const auto clip = std::get<AnimationDefinition>(destination.object(new_ids[2])->rig);
    EXPECT_EQ(clip.rig, new_ids[0]);
    ASSERT_EQ(clip.tracks.size(), 1);
    EXPECT_EQ(clip.tracks.front().target, new_ids[1]);
    EXPECT_EQ(destination.history_usage().undo_entries, history.undo_entries + 1);
    ASSERT_TRUE(destination.undo());
    EXPECT_FALSE(destination.object(new_ids[0]));
    ASSERT_TRUE(destination.redo());
    const auto encoded = ProjectFormat::encode(destination);
    ASSERT_TRUE(encoded);
    const auto reopened = ProjectFormat::decode(*encoded);
    ASSERT_TRUE(reopened);
    EXPECT_EQ((*reopened)->object(new_ids[2]), destination.object(new_ids[2]));
    const std::array target{std::pair{source_ids[2], destination_ids[0]}};
    const auto copied = ProjectFormat::merge(destination, source, {}, {}, {}, target);
    ASSERT_TRUE(copied) << copied.error().detail;
    const auto copied_clip = std::get<AnimationDefinition>(destination.object(copied->created_objects.front())->rig);
    EXPECT_EQ(copied_clip.rig, destination_ids[0]);
    EXPECT_EQ(copied_clip.tracks.front().target, destination_ids[1]);
    EXPECT_EQ(*ProjectFormat::encode(source), *source_before);
    ASSERT_TRUE(destination.execute(UpdateTransform{destination_ids[0], {{}, {8, 0}}}));
    EXPECT_FALSE(ProjectFormat::merge(destination, source, {}, {}, {}, target));
    ASSERT_TRUE(destination.undo());
    ASSERT_TRUE(destination.execute(UpdateRig{destination_ids[1], BoneDefinition{13}}));
    const auto reject_before = ProjectFormat::encode(destination);
    const auto revision = destination.revision();
    const auto undo_before = destination.history_usage().undo_entries;
    EXPECT_FALSE(ProjectFormat::merge(destination, source, {}, {}, rigs, target));
    EXPECT_EQ(destination.revision(), revision);
    EXPECT_EQ(destination.history_usage().undo_entries, undo_before);
    EXPECT_EQ(*ProjectFormat::encode(destination), *reject_before);
}

TEST(RigFormat, AudioReferenceAtomicHistoryAndPcmExport) {
    Project project;
    const auto rig = project.execute(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}});
    ASSERT_TRUE(rig);
    AnimationDefinition clip{rig->created_objects.front(), 24, 24};
    const auto created = project.execute(CreateObject{"Clip", {}, {}, {}, clip});
    ASSERT_TRUE(created);
    const auto id = created->created_objects.front();
    clip.audio_offset = 6;
    const std::vector<ProjectCommand> edits{RegisterAsset{"voice.wav", {}},
        AssignAsset{id, {}, 0}, UpdateRig{id, clip}};
    ASSERT_TRUE(project.execute(edits));
    const auto authored = project.object(id);
    ASSERT_TRUE(authored);
    ASSERT_TRUE(authored->asset);
    EXPECT_FALSE(project.execute(RemoveAsset{authored->asset}));
    ASSERT_TRUE(project.undo());
    EXPECT_FALSE(project.object(id)->asset);
    EXPECT_EQ(std::get<AnimationDefinition>(project.object(id)->rig).audio_offset, 0);
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(project.object(id), authored);
    const auto bytes = ProjectFormat::encode(project);
    ASSERT_TRUE(bytes);
    const auto loaded = ProjectFormat::decode(*bytes);
    ASSERT_TRUE(loaded);
    EXPECT_EQ((*loaded)->object(id), authored);
    const auto saved = ProjectFormat::encode(**loaded);
    ASSERT_TRUE(saved);
    EXPECT_EQ(*bytes, *saved);
    const PcmWave wave{8000, 1, {100, -32768, 200}};
    const auto output = encode_timeline_wav(wave, 6, 30);
    ASSERT_TRUE(output);
    const auto decoded = decode_pcm_wav(*output);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->samples, (std::vector<std::int16_t>{0,100,-32768,200,0}));
    EXPECT_EQ(decoded->waveform_peaks(1), std::vector<double>{1});
    EXPECT_FALSE(decode_pcm_wav(std::span{*output}.first(10)));
    EXPECT_FALSE(encode_timeline_wav(wave, 0, max_animation_tick));
}

TEST(RigFormat, PcmWavCroppedRangeRetainsAbsoluteSampleGrid) {
    PcmWave wave{44100, 1, std::vector<std::int16_t>(500)};
    wave.samples[182] = 123;
    wave.samples[183] = -456;
    const auto bytes = encode_timeline_wav(wave, 1, 200, 400);
    ASSERT_TRUE(bytes);
    const auto cropped = decode_pcm_wav(*bytes);
    ASSERT_TRUE(cropped);
    ASSERT_EQ(cropped->samples.size(), 184);
    EXPECT_EQ(cropped->samples[0], 123);
    EXPECT_EQ(cropped->samples[1], -456);
}

TEST(RigFormat, PcmWavFractionalOffsetUsesSharedSampleGrid) {
    const PcmWave wave{44100, 1, {123, -456}};
    EXPECT_EQ(audio_timeline_frame(1, 44100), 0);
    EXPECT_EQ(audio_timeline_frame(2, 44100), 1);
    EXPECT_EQ(audio_timeline_frame(-1, 44100), -1);
    EXPECT_EQ(audio_offset_frame(1, 44100), 1);
    EXPECT_EQ(audio_offset_frame(-1, 44100), -1);
    const auto encoded = encode_timeline_wav(wave, 1, 5);
    ASSERT_TRUE(encoded);
    const auto decoded = decode_pcm_wav(*encoded);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->samples, (std::vector<std::int16_t>{0, 123, -456, 0}));
}

TEST(RigFormat, PcmWavWidthsStereoAndMalformedChunks) {
    const auto fixture = [](unsigned bits, unsigned channels, std::vector<unsigned> samples) {
        std::vector<std::byte> bytes;
        const auto append = [&](unsigned value, unsigned count) {
            for (unsigned i=0; i<count; ++i) bytes.push_back(static_cast<std::byte>((value >> (8*i)) & 255u));
        };
        const auto tag = [&](const char* value) {
            for (unsigned i=0; i<4; ++i) bytes.push_back(static_cast<std::byte>(value[i]));
        };
        const unsigned length = static_cast<unsigned>(samples.size())*bits/8;
        tag("RIFF"); append(36+length+(length&1),4); tag("WAVE");
        tag("fmt "); append(16,4); append(1,2); append(channels,2);
        append(8000,4); append(8000*channels*bits/8,4); append(channels*bits/8,2); append(bits,2);
        tag("data"); append(length,4);
        for (const auto sample : samples) append(sample,bits/8);
        if (length&1) append(0,1);
        return bytes;
    };
    const auto check = [&](unsigned bits, std::vector<unsigned> samples, std::vector<std::int16_t> expected) {
        const auto bytes = fixture(bits,1,std::move(samples));
        const auto decoded = decode_pcm_wav(bytes);
        ASSERT_TRUE(decoded);
        EXPECT_EQ(decoded->samples, expected);
    };
    check(8,{0,128,255},{-32768,0,32512});
    check(16,{0x8000,0,0x7fff},{-32768,0,32767});
    check(24,{0x800000,0x123456,0x7fffff},{-32768,0x1234,32767});
    check(32,{0x80000000,0x12345678,0x7fffffff},{-32768,0x1234,32767});
    auto stereo = fixture(16,2,{0,0x8000,0x4000,0});
    const auto decoded = decode_pcm_wav(stereo);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->waveform_peaks(2), (std::vector<double>{1,.5}));
    const auto negative = encode_timeline_wav(*decoded,-6,12);
    ASSERT_TRUE(negative);
    const auto trimmed = decode_pcm_wav(*negative);
    ASSERT_TRUE(trimmed);
    EXPECT_EQ(trimmed->samples, (std::vector<std::int16_t>{0x4000,0,0,0}));
    EXPECT_FALSE(decode_pcm_wav(fixture(16,3,{1,2,3})));
    EXPECT_FALSE(decode_pcm_wav(fixture(16,2,{1})));
    stereo[20]=std::byte{3}; // IEEE float instead of PCM.
    EXPECT_FALSE(decode_pcm_wav(stereo));
}

TEST(RigFormat, MergeRebasesAssetsAndRejectsMissingSequenceFrame) {
    Project source, destination;
    const auto root = std::filesystem::temp_directory_path() / ("dynamo-merge-" + id_string(source.id()));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); }
    } cleanup{root};
    const auto origin = root / "source", target = root / "destination";
    ASSERT_TRUE(std::filesystem::create_directories(origin));
    ASSERT_TRUE(std::filesystem::create_directories(target));
    std::ofstream(origin / "a.png").put('a');
    const auto assets = source.execute(std::vector<ProjectCommand>{
        RegisterAsset{"a.png", {}}, RegisterAsset{"b.png", {}}});
    ASSERT_TRUE(assets);
    RegionDefinition region;
    region.sequence.frames = assets->created_assets;
    const auto ref = rig_transaction_ref;
    const auto fixture = source.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"Slot", ref(1), {}, {}, SlotDefinition{0, "art"}},
        CreateObject{"Art", ref(2), {}, assets->created_assets.front(), region},
        CreateObject{"Skin", ref(0), {}, {}, SkinDefinition{true, {{ref(2), "art", ref(3)}}}},
        CreateObject{"Second Bone", ref(0), {}, {}, BoneDefinition{}}});
    ASSERT_TRUE(fixture) << fixture.error().detail;
    ASSERT_TRUE(source.execute(OrderObjects{{fixture->created_objects.back()},
                                           fixture->created_objects.front(), fixture->created_objects[1]}));
    const std::array rigs{fixture->created_objects.front()};
    EXPECT_FALSE(ProjectFormat::merge(destination, source, origin, target, rigs, {}));
    EXPECT_TRUE(destination.children().empty());
    EXPECT_TRUE(destination.asset_ids().empty());
    EXPECT_EQ(destination.history_usage().undo_entries, 0);
    std::ofstream(origin / "b.png").put('b');
    const auto merged = ProjectFormat::merge(destination, source, origin, target, rigs, {});
    ASSERT_TRUE(merged) << merged.error().detail;
    ASSERT_EQ(merged->created_assets.size(), 2);
    EXPECT_EQ(destination.asset(merged->created_assets[0])->path, "../source/a.png");
    EXPECT_EQ(destination.asset(merged->created_assets[1])->path, "../source/b.png");
    const auto ordered = destination.ordered_children(merged->created_objects.front());
    ASSERT_EQ(ordered.size(), 3);
    EXPECT_EQ(destination.object(ordered[0])->name, "Second Bone");
    EXPECT_EQ(destination.object(ordered[1])->name, "Bone");
    const auto skin = destination.object(ordered[2]);
    const auto attachment = destination.object(std::get<SkinDefinition>(skin->rig).entries.front().region);
    EXPECT_EQ(attachment->asset, merged->created_assets.front());
    EXPECT_EQ(std::get<RegionDefinition>(attachment->rig).sequence.frames, merged->created_assets);
    const auto duplicate = ProjectFormat::merge(destination, source, origin, target, rigs, {});
    ASSERT_TRUE(duplicate) << duplicate.error().detail;
    EXPECT_TRUE(duplicate->created_assets.empty());
    ASSERT_TRUE(destination.undo());
    EXPECT_EQ(destination.asset_ids(), merged->created_assets);
}

TEST(RigFormat, PhysicsConstraintPersistsAndRestoresExactly) {
    Project project;
    const auto rig_result = project.execute(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}});
    ASSERT_TRUE(rig_result);
    const auto rig = rig_result->created_objects.front();
    const auto bone_result = project.execute(CreateObject{"Bone", rig, {}, {}, BoneDefinition{}});
    ASSERT_TRUE(bone_result);
    ConstraintDefinition settings;
    settings.kind = ConstraintKind::physics;
    settings.bone = bone_result->created_objects.front();
    settings.physics_inertia = 2;
    settings.physics_damping = 3;
    settings.physics_strength = 4;
    settings.physics_force = {-12, 34};
    const auto created = project.execute(CreateObject{"Spring", rig, {}, {}, settings});
    ASSERT_TRUE(created);
    const auto id = created->created_objects.front();
    const AnimationDefinition clip{rig, 1600, 60, {},
        {{id, AnimationChannel::physics_inertia, {{1, 0, 2.}}},
         {id, AnimationChannel::physics_damping, {{2, 0, 3.}}},
         {id, AnimationChannel::physics_strength, {{3, 0, 4.}}},
         {id, AnimationChannel::physics_force_x, {{4, 0, -12.}}},
         {id, AnimationChannel::physics_force_y, {{5, 0, 34.}}},
         {id, AnimationChannel::physics_reset, {{6, 1200, 1., Interpolation::stepped}}}}};
    const auto created_clip = project.execute(CreateObject{"Clip", {}, {}, {}, clip});
    ASSERT_TRUE(created_clip);
    const auto clip_id = created_clip->created_objects.front();

    const auto first = ProjectFormat::encode(project);
    ASSERT_TRUE(first);
    const auto reopened = ProjectFormat::decode(*first);
    ASSERT_TRUE(reopened);
    EXPECT_EQ(std::get<ConstraintDefinition>((*reopened)->object(id)->rig), settings);
    EXPECT_EQ(std::get<AnimationDefinition>((*reopened)->object(clip_id)->rig),
              std::get<AnimationDefinition>(project.object(clip_id)->rig));
    const auto reopened_bytes = ProjectFormat::encode(**reopened);
    ASSERT_TRUE(reopened_bytes);
    EXPECT_EQ(*reopened_bytes, *first);
    const auto edited = settings;
    settings.physics_force.x = 99;
    ASSERT_TRUE(project.execute(UpdateRig{id, settings}));
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(std::get<ConstraintDefinition>(project.object(id)->rig), edited);
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(std::get<ConstraintDefinition>(project.object(id)->rig), settings);
}

struct BoundaryWeldFixture {
    Project project;
    std::vector<ObjectId> ids;
    const std::vector<MeshWeldPair> pairs{{{2, 2}, {2, 4}}, {{2, 3}, {2, 6}}};

    ProjectResult<EditReceipt> create() {
        const auto image = project.execute(RegisterAsset{"seam.png", {}});
        if (!image) return std::unexpected(image.error());
        const auto rig = rig_transaction_ref(0), bone = rig_transaction_ref(1), mesh = rig_transaction_ref(2);
        const auto slot = rig_transaction_ref(3), attachment = rig_transaction_ref(4);
        MeshDefinition geometry;
        geometry.bones = {{bone, {}}};
        for (const auto point : std::array<Vector2, 6>{{{0, 0}, {1, 0}, {1, 1}, {1, 0}, {2, 0}, {1, 1}}})
            geometry.vertices.push_back({{2, geometry.vertices.size() + 1}, point, {point.x / 2, point.y}, {{bone, 1}}});
        geometry.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}, {{3, 2}, {{{2, 4}, {2, 5}, {2, 6}}}}};
        const auto result = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Seam rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"Bone", rig, {}, {}, BoneDefinition{}},
            CreateObject{"Seam mesh", rig, {}, {}, geometry},
            CreateObject{"Slot", bone, {}, {}, SlotDefinition{0, "seam"}},
            CreateObject{"Seam attachment", slot, {}, image->created_assets.front(), MeshAttachmentDefinition{mesh}},
            CreateObject{"Skin", rig, {}, {}, SkinDefinition{true, {{slot, "seam", attachment}}}},
            CreateObject{"Embedded character", {}, {}, {}, CharacterDefinition{.skeleton = rig}}});
        if (result) ids = result->created_objects;
        return result;
    }

    WeldMeshBoundary command() const {
        return {ids[0], ids[2], std::get<MeshDefinition>(project.object(ids[2])->rig).topology_revision, pairs};
    }
};

TEST(RigFormat, BoundaryWeldHistoryInheritanceAndExternalPinsAcrossInMemoryReopen) {
    BoundaryWeldFixture fixture;
    const auto created = fixture.create();
    ASSERT_TRUE(created) << created.error().detail;
    auto& project = fixture.project;
    const auto& ids = fixture.ids;
    const auto command = fixture.command();
    const auto initial = ProjectFormat::encode(project);
    ASSERT_TRUE(initial);
    const auto original = ProjectFormat::decode(*initial);
    ASSERT_TRUE(original);
    const auto original_mesh = project.object(ids[2]);
    const auto attachment = project.object(ids[4]);
    const auto embedded = project.object(ids[6]);

    Project consumer;
    const auto asset = consumer.execute(RegisterAsset{"master.dynamo", {}});
    ASSERT_TRUE(asset);
    CharacterDefinition external{.skeleton = ids[0], .external = ExternalRigPin{project.id(), project.revision()}};
    auto sparse = external;
    sparse.mesh_weights[ids[2]] = {command.topology_revision, {{{2, 1}, {{ids[1], 1}}}}};
    const auto linked = consumer.execute(std::vector<ProjectCommand>{
        CreateObject{"Pinned", {}, {}, asset->created_assets.front(), external},
        CreateObject{"Pinned with sparse row", {}, {}, asset->created_assets.front(), sparse}});
    ASSERT_TRUE(linked);
    const auto pin = linked->created_objects[0], sparse_pin = linked->created_objects[1];
    CharacterRigCache cache;
    ASSERT_TRUE(cache.resolve(consumer, pin, original->get()));
    ASSERT_TRUE(cache.resolve(consumer, sparse_pin, original->get()));
    const auto consumer_bytes = ProjectFormat::encode(consumer);
    ASSERT_TRUE(consumer_bytes);

    const EditContext context{project.id(), project.revision()};
    const auto undo_depth = project.history_usage().undo_entries;
    ASSERT_TRUE(project.preview_mesh_weld(command, context));
    EXPECT_EQ(ProjectFormat::encode(project).value(), *initial);
    EXPECT_EQ(project.history_usage().undo_entries, undo_depth);
    ASSERT_TRUE(project.execute(command, context));
    EXPECT_EQ(project.revision(), *context.revision + 1);
    EXPECT_EQ(project.history_usage().undo_entries, undo_depth + 1);
    EXPECT_EQ(project.object(ids[4]), attachment);
    EXPECT_EQ(project.object(ids[6]), embedded);
    const auto welded = project.object(ids[2]);
    auto expected = *original_mesh;
    auto& expected_mesh = std::get<MeshDefinition>(expected.rig);
    expected_mesh.topology_revision = project.revision();
    expected_mesh.vertices.erase(expected_mesh.vertices.begin() + 5);
    expected_mesh.vertices.erase(expected_mesh.vertices.begin() + 3);
    expected_mesh.triangles[1].vertices = {{{2, 2}, {2, 5}, {2, 3}}};
    EXPECT_EQ(welded, expected);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.object(ids[2]), original_mesh);
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(project.object(ids[2]), welded);
    const auto encoded = ProjectFormat::encode(project);
    ASSERT_TRUE(encoded);
    const auto reopened = ProjectFormat::decode(*encoded);
    ASSERT_TRUE(reopened);
    EXPECT_EQ(ProjectFormat::encode(**reopened).value(), *encoded);
    EXPECT_EQ((*reopened)->object(ids[2]), welded);
    const auto inherited = cache.resolve(**reopened, ids[6]);
    ASSERT_TRUE(inherited);
    RigPose pose(inherited->definition);
    ASSERT_TRUE(pose.override_bone(ids[1], {{}, {0, 2}}));
    pose.evaluate();
    EXPECT_TRUE(std::ranges::equal(pose.mesh_positions(ids[4]), std::array<Vector2, 4>{{{0, 2}, {1, 2}, {1, 3}, {2, 2}}}));
    const auto stale = cache.resolve(consumer, pin, reopened->get());
    ASSERT_FALSE(stale);
    EXPECT_NE(stale.error().detail.find("external rig snapshot"), std::string::npos);
    ASSERT_FALSE(cache.resolve(consumer, pin));

    // Reproduce the refresh compatibility check in memory with a proposed new pin.
    const auto trial = ProjectFormat::decode(*consumer_bytes);
    ASSERT_TRUE(trial);
    sparse.external->revision = (*reopened)->revision();
    ASSERT_TRUE((*trial)->execute(UpdateRig{sparse_pin, sparse}));
    const auto incompatible = cache.resolve(**trial, sparse_pin, reopened->get());
    ASSERT_FALSE(incompatible);
    EXPECT_NE(incompatible.error().detail.find("topology revision"), std::string::npos);
    EXPECT_EQ(ProjectFormat::encode(consumer).value(), *consumer_bytes);
    EXPECT_EQ(consumer.history_usage().undo_entries, 2U);
    EXPECT_EQ(consumer.history_usage().redo_entries, 0U);
}

TEST(RigFormat, BoundaryWeldRejectsEitherEndpointFfdEvenAtZeroSetupOffset) {
    for (const auto endpoint : {MeshVertexId{2, 2}, MeshVertexId{2, 4}}) {
        SCOPED_TRACE(endpoint.sequence);
        BoundaryWeldFixture fixture;
        const auto created = fixture.create();
        ASSERT_TRUE(created) << created.error().detail;
        auto& project = fixture.project;
        const auto& ids = fixture.ids;
        const auto new_records = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Seam FFD", ids[2], {}, {}, FfdVertexDefinition{endpoint, {}}},
            CreateObject{"Non-bind sample", {}, {}, {}, AnimationDefinition{ids[0], 24, 24, {}, {
                {rig_transaction_ref(0), AnimationChannel::ffd_x, {{1, 0, 0.0}, {2, 24, 0.25}}}}}}});
        ASSERT_TRUE(new_records) << new_records.error().detail;
        const auto compiled = compile_rig(project, ids[0]);
        const auto clip = compile_animation(project, new_records->created_objects[1]);
        ASSERT_TRUE(compiled && clip);
        RigPose pose(*compiled);
        ASSERT_EQ(pose.mesh_positions(ids[4]).size(), 6U);
        EXPECT_EQ(pose.mesh_positions(ids[4])[1], (Vector2{1, 0}));
        EXPECT_EQ(pose.mesh_positions(ids[4])[3], (Vector2{1, 0}));
        ASSERT_TRUE(pose.override_bone(ids[1], {{}, {0, 2}}));
        AnimationMixer mixer;
        ASSERT_TRUE(mixer.sample(pose, std::array{AnimationLayer{clip->get(), 24}}));
        EXPECT_EQ(pose.mesh_positions(ids[4])[1], (Vector2{endpoint.sequence == 2 ? 1.25 : 1.0, 2}));
        EXPECT_EQ(pose.mesh_positions(ids[4])[3], (Vector2{endpoint.sequence == 4 ? 1.25 : 1.0, 2}));

        // Start from a clean decoded document to detect any unexpected dirty transition.
        const auto before = ProjectFormat::encode(project);
        ASSERT_TRUE(before);
        const auto clean = ProjectFormat::decode(*before);
        ASSERT_TRUE(clean);
        const auto context = EditContext{(*clean)->id(), (*clean)->revision()};
        const auto preview = (*clean)->preview_mesh_weld(fixture.command(), context);
        const auto commit = (*clean)->execute(fixture.command(), context);
        ASSERT_FALSE(preview);
        ASSERT_FALSE(commit);
        EXPECT_EQ(preview.error().detail, "A weld endpoint has an FFD binding");
        EXPECT_EQ(commit.error().detail, preview.error().detail);
        EXPECT_EQ(ProjectFormat::encode(**clean).value(), *before);
        EXPECT_EQ((*clean)->revision(), context.revision);
        EXPECT_FALSE((*clean)->dirty());
        EXPECT_EQ((*clean)->history_usage().undo_entries, 0U);
        EXPECT_EQ((*clean)->history_usage().redo_entries, 0U);
    }
}

TEST(RigFormat, BoundaryWeldKeepsPointwiseWarpAndAffineDeformation) {
    BoundaryWeldFixture fixture;
    const auto created = fixture.create();
    ASSERT_TRUE(created) << created.error().detail;
    auto& project = fixture.project;
    const auto& ids = fixture.ids;
    auto geometry = std::get<MeshDefinition>(project.object(ids[2])->rig);
    geometry.stack = {{1, DeformerKind::warp, true, 1, {}},
                      {2, DeformerKind::affine, true, 1, {{2, 0.5, 0, 1}, {1, 0}}},
                      {3, DeformerKind::skinning, true, 1, {}}};
    const auto warp = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Seam warp", ids[2], {}, {}, WarpDefinition{{{0, 0}, {2, 1}, 2, 2}}},
        CreateObject{"Warp control", rig_transaction_ref(0), {}, {}, WarpPointDefinition{1, 1, {0.5, 1}}},
        UpdateRig{ids[2], geometry}});
    ASSERT_TRUE(warp) << warp.error().detail;
    const auto evaluate = [&]() -> std::vector<Vector2> {
        const auto rig = compile_rig(project, ids[0]);
        if (!rig) return {};
        RigPose pose(*rig);
        if (!pose.override_bone(ids[1], {{}, {0, 2}})) return {};
        pose.evaluate();
        const auto positions = pose.mesh_positions(ids[4]);
        return {positions.begin(), positions.end()};
    };
    const auto before = evaluate();
    ASSERT_EQ(before.size(), 6U);
    EXPECT_EQ(before[1], before[3]);
    EXPECT_EQ(before[2], before[5]);
    EXPECT_EQ(before[2], (Vector2{4.25, 3.5}));
    ASSERT_TRUE(project.preview_mesh_weld(fixture.command()));
    ASSERT_TRUE(project.execute(fixture.command()));
    EXPECT_EQ(evaluate(), (std::vector{before[0], before[1], before[2], before[4]}));
}

TEST(RigFormat, BoundaryWeldRejectsSparseOverridesCharacterOwnersAndForeignMeshes) {
    BoundaryWeldFixture fixture;
    const auto created = fixture.create();
    ASSERT_TRUE(created) << created.error().detail;
    auto& project = fixture.project;
    const auto& ids = fixture.ids;
    const auto command = fixture.command();
    auto character = std::get<CharacterDefinition>(project.object(ids[6])->rig);
    // Even a row on an untouched vertex pins the entire mesh topology.
    character.mesh_weights[ids[2]] = {command.topology_revision, {{{2, 1}, {{ids[1], 1}}}}};
    ASSERT_TRUE(project.execute(UpdateRig{ids[6], character}));
    ASSERT_TRUE(project.execute(RenameObject{ids[6], "Temporary name"}));
    ASSERT_TRUE(project.undo());
    const auto before = ProjectFormat::encode(project);
    ASSERT_TRUE(before);
    const auto revision = project.revision();
    const auto dirty = project.dirty();
    const auto history = project.history_usage();
    const auto blocked = project.preview_mesh_weld(command);
    ASSERT_FALSE(blocked);
    EXPECT_NE(blocked.error().detail.find("sparse weights"), std::string::npos);
    EXPECT_FALSE(project.execute(command));
    auto character_write = command;
    character_write.owner = ids[6];
    EXPECT_FALSE(project.preview_mesh_weld(character_write));
    EXPECT_FALSE(project.execute(character_write));
    EXPECT_EQ(ProjectFormat::encode(project).value(), *before);
    EXPECT_EQ(project.revision(), revision);
    EXPECT_EQ(project.dirty(), dirty);
    EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
    EXPECT_EQ(project.history_usage().redo_entries, history.redo_entries);

    Project consumer;
    const auto asset = consumer.execute(RegisterAsset{"master.dynamo", {}});
    ASSERT_TRUE(asset);
    character.external = ExternalRigPin{project.id(), revision};
    const auto pinned = consumer.execute(CreateObject{"Pinned", {}, {}, asset->created_assets.front(), character});
    ASSERT_TRUE(pinned);
    const auto consumer_before = ProjectFormat::encode(consumer);
    ASSERT_TRUE(consumer_before);
    EXPECT_FALSE(consumer.preview_mesh_weld(command));
    EXPECT_FALSE(consumer.execute(command));
    character_write.owner = pinned->created_objects.front();
    EXPECT_FALSE(consumer.execute(character_write));
    EXPECT_EQ(ProjectFormat::encode(consumer).value(), *consumer_before);
    EXPECT_EQ(ProjectFormat::encode(project).value(), *before);
}

TEST(RigFormat, WeightCopyMasterHistoryPersistenceAndOldExternalPin) {
    Project project;
    const auto rig = rig_transaction_ref(0);
    const auto a = rig_transaction_ref(1);
    const auto b = rig_transaction_ref(2);
    const MeshVertexId s1{2, 1}, s2{2, 2}, s3{2, 3}, t1{3, 1}, t2{3, 2}, t3{3, 3};
    MeshDefinition source, target;
    source.bones = {{a, {}}, {b, {}}};
    target.bones = source.bones;
    source.vertices = {{s2, {2, 0}, {1, 0}, {{b, 1}}}, {s3, {0, 2}, {0, 1}, {}},
                       {s1, {0, 0}, {}, {{a, 0.25}, {b, 0.75}}}};
    target.vertices = {{t3, {0, 2}, {0, 1}, {{a, 0.5}, {b, 0.5}}},
                       {t1, {0, 0}, {}, {{a, 1}}}, {t2, {2, 0}, {1, 0}, {{a, 1}}}};
    source.triangles = {{{5, 1}, {s1, s2, s3}}};
    target.triangles = {{{5, 9}, {t1, t2, t3}}};
    const auto image = project.execute(RegisterAsset{"parts/weights.png", {}})->created_assets.front();
    const auto created = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"A", rig, {}, {}, BoneDefinition{}},
        CreateObject{"B", rig, {{}, {4, 0}}, {}, BoneDefinition{}},
        CreateObject{"Source Mesh", rig, {}, {}, source},
        CreateObject{"Target Mesh", rig, {}, {}, target},
        CreateObject{"Source Slot", a, {}, {}, SlotDefinition{0, "source"}},
        CreateObject{"Target Slot", a, {}, {}, SlotDefinition{1, "target"}},
        CreateObject{"Source Attachment", rig_transaction_ref(5), {}, image, MeshAttachmentDefinition{rig_transaction_ref(3)}},
        CreateObject{"Target Attachment", rig_transaction_ref(6), {}, image, MeshAttachmentDefinition{rig_transaction_ref(4)}},
        CreateObject{"Skin", rig, {}, {}, SkinDefinition{true, {
            {rig_transaction_ref(5), "source", rig_transaction_ref(7)},
            {rig_transaction_ref(6), "target", rig_transaction_ref(8)}}}},
        CreateObject{"Inheriting Character", {}, {}, {}, CharacterDefinition{rig, {}, {}}},
        CreateObject{"Overriding Character", {}, {}, {}, CharacterDefinition{rig, {}, {}}}});
    ASSERT_TRUE(created) << created.error().detail;
    const auto& ids = created->created_objects;
    auto overriding = std::get<CharacterDefinition>(project.object(ids[11])->rig);
    overriding.mesh_weights[ids[4]] = {0, {{t1, {{ids[1], 1}}}, {t2, {{ids[1], 1}}}}};
    ASSERT_TRUE(project.execute(UpdateRig{ids[11], overriding}));
    const auto inherited_record = project.object(ids[10]);
    const auto overriding_record = project.object(ids[11]);
    const auto source_record = project.object(ids[3]);
    const auto target_record = project.object(ids[4]);
    const auto& from = std::get<MeshDefinition>(source_record->rig);
    const auto& to = std::get<MeshDefinition>(target_record->rig);
    const auto initial_bytes = ProjectFormat::encode(project);
    ASSERT_TRUE(initial_bytes);
    const auto initial_source = ProjectFormat::decode(*initial_bytes);
    ASSERT_TRUE(initial_source);
    Project consumer;
    const auto external = CharacterDefinition{.skeleton = ids[0], .external = ExternalRigPin{project.id(), project.revision()}};
    const auto reference = consumer.execute(RegisterAsset{"master.dynamo", {}});
    ASSERT_TRUE(reference);
    const auto link = consumer.execute(CreateObject{"Pinned", {}, {}, reference->created_assets.front(), external});
    ASSERT_TRUE(link);
    const auto pinned = link->created_objects.front();
    CharacterRigCache cache;
    ASSERT_TRUE(cache.resolve(consumer, pinned, initial_source->get()));

    const auto revision = project.revision();
    const EditContext context{project.id(), revision};
    const auto undo = project.history_usage().undo_entries;
    const std::array selection{t1, t2};
    const std::array pairs{WeightCopyPair{s2, t2}, WeightCopyPair{s1, t1}};
    const auto planned = plan_weight_copy({ids[0], ids[7], ids[3], from}, {ids[0], ids[8], ids[4], to}, selection, pairs);
    ASSERT_TRUE(planned) << planned.error().detail;
    ASSERT_TRUE(project.execute(*planned, context));
    auto expected = *target_record;
    auto& expected_mesh = std::get<MeshDefinition>(expected.rig);
    expected_mesh.vertices[1].influences = {{ids[1], 0.25}, {ids[2], 0.75}};
    expected_mesh.vertices[2].influences = {{ids[2], 1}};
    EXPECT_EQ(project.revision(), revision + 1);
    EXPECT_EQ(project.history_usage().undo_entries, undo + 1);
    EXPECT_EQ(project.object(ids[4]), expected);
    EXPECT_EQ(project.object(ids[3]), source_record);
    EXPECT_EQ(project.object(ids[10]), inherited_record);
    EXPECT_EQ(project.object(ids[11]), overriding_record);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.object(ids[4]), target_record);
    const auto after_undo = project.revision();
    const auto dirty_after_undo = project.dirty();
    const auto history_after_undo = project.history_usage();
    EXPECT_FALSE(project.execute(*planned, context));
    auto stale_topology = *planned;
    ++stale_topology.topology_revision;
    EXPECT_FALSE(project.execute(stale_topology, {project.id(), after_undo}));
    EXPECT_EQ(project.revision(), after_undo);
    EXPECT_EQ(project.dirty(), dirty_after_undo);
    EXPECT_EQ(project.history_usage().undo_entries, history_after_undo.undo_entries);
    EXPECT_EQ(project.history_usage().redo_entries, history_after_undo.redo_entries);
    EXPECT_EQ(project.object(ids[4]), target_record);
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(project.object(ids[4]), expected);

    const auto encoded = ProjectFormat::encode(project);
    ASSERT_TRUE(encoded);
    const auto reopened = ProjectFormat::decode(*encoded);
    ASSERT_TRUE(reopened);
    EXPECT_EQ(ProjectFormat::encode(**reopened).value(), *encoded);
    EXPECT_EQ((*reopened)->object(ids[4]), expected);
    EXPECT_EQ((*reopened)->object(ids[3]), source_record);
    EXPECT_FALSE(cache.resolve(consumer, pinned, reopened->get()));
    const auto inherits = cache.resolve(**reopened, ids[10]);
    const auto replaces = cache.resolve(**reopened, ids[11]);
    ASSERT_TRUE(inherits && replaces);
    RigPose inherited(inherits->definition);
    RigPose overridden(replaces->definition, replaces->skin, replaces->regions, replaces->controls, replaces->mesh_weights);
    const auto inherited_positions = inherited.mesh_positions(ids[8]);
    const auto overridden_positions = overridden.mesh_positions(ids[8]);
    ASSERT_EQ(inherited_positions.size(), 3U);
    ASSERT_EQ(overridden_positions.size(), 3U);
    EXPECT_EQ(inherited_positions[1], (Vector2{3, 0}));
    EXPECT_EQ(inherited_positions[2], (Vector2{6, 0}));
    EXPECT_EQ(overridden_positions[1], (Vector2{0, 0}));
    EXPECT_EQ(overridden_positions[2], (Vector2{2, 0}));
}

struct WeightProjectionProject {
    Project project;
    const MeshVertexId s1{2, 1}, s2{2, 2}, s3{2, 3}, t1{3, 1}, t2{3, 2}, t3{3, 3};
    std::vector<ObjectId> ids;

    ProjectResult<EditReceipt> create() {
        return create([](MeshDefinition&, MeshDefinition&) {});
    }

    ProjectResult<EditReceipt> create(auto configure_geometry) {
        const auto skeleton = rig_transaction_ref(0);
        const auto a = rig_transaction_ref(1), b = rig_transaction_ref(2);
        MeshDefinition source, target;
        source.bones = {{a, {}}, {b, {}}};
        target.bones = source.bones;
        source.vertices = {{s1, {}, {}, {{a, 1}}}, {s2, {2, 0}, {1, 0}, {{b, 1}}},
                           {s3, {0, 2}, {0, 1}, {{a, 1}}}};
        target.vertices = {{t1, {}, {}, {{b, 1}}}, {t2, {1, 0}, {1, 0}, {{a, 1}}},
                           {t3, {0, 1}, {0, 1}, {{a, 1}}}};
        source.triangles = {{{4, 1}, {s1, s2, s3}}};
        target.triangles = {{{4, 2}, {t1, t2, t3}}};
        target.mesh_to_bind = {{2, 0, 0, 1}, {0.5, 0.5}};
        configure_geometry(source, target);
        const auto asset = project.execute(RegisterAsset{"texture.png", {}});
        if (!asset) return std::unexpected(asset.error());
        const auto image = asset->created_assets.front();
        auto result = project.execute(std::vector<ProjectCommand>{
            CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
            CreateObject{"A", skeleton, {}, {}, BoneDefinition{}},
            CreateObject{"B", skeleton, {{}, {4, 0}}, {}, BoneDefinition{}},
            CreateObject{"Source", skeleton, {}, {}, source},
            CreateObject{"Destination", skeleton, {}, {}, target},
            CreateObject{"Source slot", a, {}, {}, SlotDefinition{0, "source"}},
            CreateObject{"Target slot", a, {}, {}, SlotDefinition{1, "target"}},
            CreateObject{"Sibling slot", a, {}, {}, SlotDefinition{2, "sibling"}},
            CreateObject{"Source attachment", rig_transaction_ref(5), {}, image, MeshAttachmentDefinition{rig_transaction_ref(3)}},
            CreateObject{"Target attachment", rig_transaction_ref(6), {{}, {0.125, 0}}, image, MeshAttachmentDefinition{rig_transaction_ref(4)}},
            CreateObject{"Sibling attachment", rig_transaction_ref(7), {{}, {3, 0}}, image, MeshAttachmentDefinition{rig_transaction_ref(4)}},
            CreateObject{"Skin", skeleton, {}, {}, SkinDefinition{true, {
                {rig_transaction_ref(5), "source", rig_transaction_ref(8)},
                {rig_transaction_ref(6), "target", rig_transaction_ref(9)},
                {rig_transaction_ref(7), "sibling", rig_transaction_ref(10)}}}},
            CreateObject{"Actor", {}, {}, {}, CharacterDefinition{.skeleton = skeleton}},
            CreateObject{"Peer", {}, {}, {}, CharacterDefinition{.skeleton = skeleton}}});
        if (result) ids = result->created_objects;
        return result;
    }

    [[nodiscard]] auto plan(const MeshDefinition& source, const MeshDefinition& target,
                            WeightProjectionPlacement destination, WeightProjectionPlacement origin = {}) const {
        return plan_weight_projection({ids[0], ids[8], ids[3], source}, origin,
            {ids[0], ids[9], ids[4], target}, destination, std::array{t1});
    }
};

TEST(RigFormat, WeightProjectionMasterTransactionRollsBackAndReopensDeterministically) {
    WeightProjectionProject f;
    const auto created = f.create();
    ASSERT_TRUE(created) << created.error().detail;
    auto& project = f.project;
    const auto& ids = f.ids;
    const auto source = project.object(ids[3]), target = project.object(ids[4]);
    const auto actor = project.object(ids[12]), peer = project.object(ids[13]);
    const auto& from = std::get<MeshDefinition>(source->rig);
    const auto& to = std::get<MeshDefinition>(target->rig);
    const auto baseline = ProjectFormat::encode(project);
    ASSERT_TRUE(baseline);
    const auto old = ProjectFormat::decode(*baseline);
    ASSERT_TRUE(old);
    Project consumer;
    const auto asset = consumer.execute(RegisterAsset{"external.dynamo", {}});
    ASSERT_TRUE(asset);
    const auto external = consumer.execute(CreateObject{"Pinned", {}, {}, asset->created_assets.front(),
        CharacterDefinition{.skeleton = ids[0], .external = ExternalRigPin{project.id(), project.revision()}}});
    ASSERT_TRUE(external);
    const auto pinned = external->created_objects.front();
    CharacterRigCache cache;
    ASSERT_TRUE(cache.resolve(consumer, pinned, old->get()));

    const auto revision = project.revision();
    const auto history = project.history_usage();
    const auto dirty = project.dirty();
    const auto unchanged = [&] {
        EXPECT_EQ(ProjectFormat::encode(project).value(), *baseline);
        EXPECT_EQ(project.revision(), revision);
        EXPECT_EQ(project.dirty(), dirty);
        EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
        EXPECT_EQ(project.history_usage().redo_entries, history.redo_entries);
    };
    const auto plan = f.plan(from, to, {project.object(ids[9])->local, {}});
    ASSERT_TRUE(plan) << plan.error().detail;
    ASSERT_EQ(plan->edits.size(), 1U);
    const std::vector<MeshInfluence> row{{ids[1], 0.625}, {ids[2], 0.375}};
    EXPECT_EQ(*plan->edits.front().influences, row);
    unchanged();
    auto stale = *plan;
    ++stale.topology_revision;
    const EditContext guard{project.id(), revision};
    EXPECT_FALSE(project.execute(stale, guard));
    auto invalid = *plan;
    invalid.edits.push_back({{7, 7}, {}, {}, row});
    EXPECT_FALSE(project.execute(invalid, guard));
    unchanged();
    ASSERT_TRUE(project.execute(*plan, guard));
    auto committed = *target;
    std::get<MeshDefinition>(committed.rig).vertices[0].influences = row;
    EXPECT_EQ(project.object(ids[4]), committed);
    EXPECT_EQ(project.object(ids[3]), source);
    EXPECT_EQ(project.object(ids[12]), actor);
    EXPECT_EQ(project.object(ids[13]), peer);
    EXPECT_EQ(project.revision(), revision + 1);
    EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries + 1);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.object(ids[4]), target);
    EXPECT_EQ(project.history_usage().redo_entries, 1U);
    const auto undone = ProjectFormat::encode(project).value();
    EXPECT_FALSE(project.execute(*plan, guard));
    EXPECT_EQ(ProjectFormat::encode(project).value(), undone);
    EXPECT_EQ(project.history_usage().redo_entries, 1U);
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(project.object(ids[4]), committed);
    const auto bytes = ProjectFormat::encode(project);
    ASSERT_TRUE(bytes);
    const auto reopened = ProjectFormat::decode(*bytes);
    ASSERT_TRUE(reopened);
    EXPECT_EQ(ProjectFormat::encode(**reopened).value(), *bytes);
    EXPECT_EQ((*reopened)->object(ids[4]), committed);
    EXPECT_FALSE(cache.resolve(consumer, pinned, reopened->get()));
    EXPECT_TRUE(cache.resolve(consumer, pinned, old->get()));
}

TEST(RigFormat, WeightProjectionInvalidEndpointRecordsLeaveProjectAndHistoryExact) {
    for (const bool collapse : {false, true}) {
        for (const bool source_fails : {false, true}) {
            SCOPED_TRACE(testing::Message() << "collapse=" << collapse << " source=" << source_fails);
            WeightProjectionProject f;
            const double d = std::ldexp(1.0, -30), shift = std::ldexp(1.0, 54);
            const Transform2D local = collapse ? Transform2D{} : Transform2D{{1, 1, 0, d}, {}};
            ASSERT_TRUE(f.create([&](MeshDefinition& source, MeshDefinition& target) {
                source.vertices[1].position = {1, 0};
                source.vertices[2].position = {0, 1};
                source.mesh_to_bind = target.mesh_to_bind = collapse
                    ? Transform2D{{8, 0, 0, 8}, {shift, 0}} : Transform2D{};
                (source_fails ? source : target).mesh_to_bind = collapse
                    ? Transform2D{{}, {shift, 0}} : Transform2D{{1, 1, 1, 1 + d}, {}};
            }));
            auto& project = f.project;
            const auto& ids = f.ids;
            ASSERT_TRUE(project.execute(std::vector<ProjectCommand>{
                UpdateTransform{ids[8], source_fails ? local : Transform2D{}},
                UpdateTransform{ids[9], source_fails ? Transform2D{} : local}}));
            ASSERT_TRUE(project.execute(UpdateTransform{ids[10], {{}, {4, 0}}}));
            ASSERT_TRUE(project.undo());
            const auto source = project.object(ids[3]), target = project.object(ids[4]);
            const auto baseline = ProjectFormat::encode(project).value();
            const auto history = project.history_usage();
            const auto revision = project.revision();
            const auto dirty = project.dirty();
            ASSERT_GT(history.redo_entries, 0U);
            const auto rejected = f.plan(std::get<MeshDefinition>(source->rig), std::get<MeshDefinition>(target->rig),
                                         {project.object(ids[9])->local, {}}, {project.object(ids[8])->local, {}});
            ASSERT_FALSE(rejected);
            EXPECT_NE(rejected.error().detail.find(collapse ? "collapsed" : "composed transform"), std::string::npos);
            EXPECT_EQ(ProjectFormat::encode(project).value(), baseline);
            EXPECT_EQ(project.revision(), revision);
            EXPECT_EQ(project.dirty(), dirty);
            EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
            EXPECT_EQ(project.history_usage().redo_entries, history.redo_entries);
        }
    }
}

TEST(RigFormat, WeightProjectionLooseVertexIncidenceRejectsWithoutWrites) {
    const double shift = std::ldexp(1.0, 54);
    for (const bool on_source : {false, true}) {
        for (const double y : {7.0, 8.0}) {
            SCOPED_TRACE(testing::Message() << "source=" << on_source << " y=" << y);
            WeightProjectionProject f;
            ASSERT_TRUE(f.create([&](MeshDefinition& source, MeshDefinition& target) {
                source.vertices[1].position = target.vertices[1].position = {8, 0};
                source.vertices[2].position = target.vertices[2].position = {0, 8};
                source.mesh_to_bind = target.mesh_to_bind = {};
                (on_source ? source : target).vertices.push_back({{6, 1}, {1, y}, {}, {}});
            }));
            auto& project = f.project;
            const auto& ids = f.ids;
            const Transform2D translation{{}, {shift, 0}};
            ASSERT_TRUE(project.execute(std::vector<ProjectCommand>{
                UpdateTransform{ids[8], translation}, UpdateTransform{ids[9], translation}}));
            ASSERT_TRUE(project.execute(UpdateTransform{ids[10], {{}, {4, 0}}}));
            ASSERT_TRUE(project.undo());
            const auto source = project.object(ids[3]), target = project.object(ids[4]);
            const auto baseline = ProjectFormat::encode(project).value();
            const auto history = project.history_usage();
            const auto revision = project.revision();
            const auto dirty = project.dirty();
            ASSERT_GT(history.undo_entries, 0U);
            ASSERT_GT(history.redo_entries, 0U);
            const auto rejected = f.plan(std::get<MeshDefinition>(source->rig), std::get<MeshDefinition>(target->rig),
                                         {project.object(ids[9])->local, {}}, {project.object(ids[8])->local, {}});
            ASSERT_FALSE(rejected);
            EXPECT_NE(rejected.error().detail.find("overlap or incidence"), std::string::npos);
            EXPECT_EQ(project.object(ids[3]), source);
            EXPECT_EQ(project.object(ids[4]), target);
            EXPECT_EQ(ProjectFormat::encode(project).value(), baseline);
            EXPECT_EQ(project.revision(), revision);
            EXPECT_EQ(project.dirty(), dirty);
            EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
            EXPECT_EQ(project.history_usage().redo_entries, history.redo_entries);
        }
    }
}

TEST(RigFormat, WeightProjectionMinimumSubnormalCommitsAndReopensExactly) {
    WeightProjectionProject f;
    const double q = std::numeric_limits<double>::denorm_min();
    ASSERT_TRUE(f.create([&](MeshDefinition& source, MeshDefinition& target) {
        const auto a = rig_transaction_ref(1), b = rig_transaction_ref(2);
        source.vertices[1].influences = {{a, 1}, {b, q}};
        source.vertices[2].position = {-1, 2};
        target.vertices[0].position = {1, 4 * q};
        target.vertices[1].position = {2, 0};
        target.mesh_to_bind = {};
    }));
    auto& project = f.project;
    const auto& ids = f.ids;
    ASSERT_TRUE(project.execute(UpdateTransform{ids[9], {}}));
    const auto source = project.object(ids[3]), target = project.object(ids[4]);
    const auto baseline = ProjectFormat::encode(project).value();
    const auto history = project.history_usage();
    const auto revision = project.revision();
    const auto dirty = project.dirty();
    const auto plan = f.plan(std::get<MeshDefinition>(source->rig), std::get<MeshDefinition>(target->rig),
                             {project.object(ids[9])->local, {}});
    ASSERT_TRUE(plan) << plan.error().detail;
    ASSERT_EQ(plan->edits.size(), 1U);
    const std::vector<MeshInfluence> row{{ids[1], 1}, {ids[2], q}};
    EXPECT_EQ(plan->edits.front().influences, row);
    EXPECT_EQ(ProjectFormat::encode(project).value(), baseline);
    EXPECT_EQ(project.revision(), revision);
    EXPECT_EQ(project.dirty(), dirty);
    EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
    EXPECT_EQ(project.history_usage().redo_entries, history.redo_entries);
    ASSERT_TRUE(project.execute(*plan, EditContext{project.id(), revision}));
    auto committed = *target;
    std::get<MeshDefinition>(committed.rig).vertices[0].influences = row;
    EXPECT_EQ(project.object(ids[4]), committed);
    EXPECT_EQ(project.object(ids[3]), source);
    EXPECT_EQ(project.revision(), revision + 1);
    EXPECT_TRUE(project.dirty());
    EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries + 1);
    EXPECT_EQ(project.history_usage().redo_entries, 0U);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.object(ids[4]), target);
    EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
    EXPECT_EQ(project.history_usage().redo_entries, 1U);
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(project.object(ids[4]), committed);
    EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries + 1);
    EXPECT_EQ(project.history_usage().redo_entries, 0U);
    const auto encoded = ProjectFormat::encode(project);
    ASSERT_TRUE(encoded);
    const auto reopened = ProjectFormat::decode(*encoded);
    ASSERT_TRUE(reopened) << reopened.error().detail;
    EXPECT_EQ((*reopened)->object(ids[3]), source);
    EXPECT_EQ((*reopened)->object(ids[4]), committed);
    EXPECT_EQ(ProjectFormat::encode(**reopened).value(), *encoded);
}

TEST(RigFormat, WeightProjectionSubdivisionPersistsAndHoleRejectsWithoutWritesAtAllScales) {
    for (const int exponent : {-20, 0, 20}) {
        for (const bool hole : {false, true}) {
            SCOPED_TRACE(testing::Message() << "scale exponent=" << exponent << " hole=" << hole);
            WeightProjectionProject f;
            const double scale = std::ldexp(1.0, exponent), outer = (hole ? 4 : 2) * scale;
            const MeshVertexId h1{2, 4}, h2{2, 5}, h3{2, 6}, middle{3, 4};
            ASSERT_TRUE(f.create([&](MeshDefinition& source, MeshDefinition& target) {
                source.vertices[1].position = target.vertices[1].position = {outer, 0};
                source.vertices[2].position = target.vertices[2].position = {0, outer};
                target.mesh_to_bind = {};
                for (auto& vertex : target.vertices) vertex.influences.clear();
                if (hole) {
                    const auto a = source.bones.front().id;
                    source.vertices.insert(source.vertices.end(), {
                        {h1, {scale, scale}, {}, {{a, 1}}}, {h2, {2 * scale, scale}, {}, {{a, 1}}},
                        {h3, {scale, 2 * scale}, {}, {{a, 1}}}});
                    source.triangles = {{{4, 1}, {f.s1, f.s2, h2}}, {{4, 2}, {f.s1, h2, h1}},
                                        {{4, 3}, {f.s2, f.s3, h3}}, {{4, 4}, {f.s2, h3, h2}},
                                        {{4, 5}, {f.s3, f.s1, h1}}, {{4, 6}, {f.s3, h1, h3}}};
                } else {
                    target.vertices.push_back({middle, {0.5 * scale, 0.5 * scale}, {}, {}});
                    target.triangles = {{{5, 1}, {f.t1, f.t2, middle}}, {{5, 2}, {f.t2, f.t3, middle}},
                                        {{5, 3}, {f.t3, f.t1, middle}}};
                }
            }));
            auto& project = f.project;
            const auto& ids = f.ids;
            ASSERT_TRUE(project.execute(UpdateTransform{ids[9], {}}));
            const auto source = project.object(ids[3]), target = project.object(ids[4]);
            const auto& from = std::get<MeshDefinition>(source->rig);
            const auto& to = std::get<MeshDefinition>(target->rig);
            std::vector<MeshVertexId> selection{f.t1, f.t2, f.t3};
            if (!hole) selection.push_back(middle);
            const auto baseline = ProjectFormat::encode(project).value();
            const auto revision = project.revision();
            const auto history = project.history_usage();
            const auto dirty = project.dirty();
            const auto plan = plan_weight_projection({ids[0], ids[8], ids[3], from}, {},
                {ids[0], ids[9], ids[4], to}, {}, selection);
            EXPECT_EQ(ProjectFormat::encode(project).value(), baseline);
            EXPECT_EQ(project.revision(), revision);
            EXPECT_EQ(project.dirty(), dirty);
            EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
            EXPECT_EQ(project.history_usage().redo_entries, history.redo_entries);
            if (hole) {
                ASSERT_FALSE(plan);
                EXPECT_NE(plan.error().detail.find("selected face"), std::string::npos);
                continue;
            }
            ASSERT_TRUE(plan) << plan.error().detail;
            const auto a = ids[1], b = ids[2];
            auto expected = *target;
            auto& vertices = std::get<MeshDefinition>(expected.rig).vertices;
            vertices[0].influences = {{a, 1}};
            vertices[1].influences = {{b, 1}};
            vertices[2].influences = {{a, 1}};
            vertices[3].influences = {{a, 0.75}, {b, 0.25}};
            ASSERT_TRUE(project.execute(*plan, {project.id(), revision}));
            EXPECT_EQ(project.object(ids[4]), expected);
            EXPECT_EQ(project.object(ids[3]), source);
            EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries + 1);
            ASSERT_TRUE(project.undo());
            EXPECT_EQ(project.object(ids[4]), target);
            ASSERT_TRUE(project.redo());
            EXPECT_EQ(project.object(ids[4]), expected);
            const auto bytes = ProjectFormat::encode(project).value();
            const auto reopened = ProjectFormat::decode(bytes);
            ASSERT_TRUE(reopened);
            EXPECT_EQ(ProjectFormat::encode(**reopened).value(), bytes);
            EXPECT_EQ((*reopened)->object(ids[4]), expected);
        }
    }
}

TEST(RigFormat, WeightProjectionRoundedBoundaryPlansAndAppliesExactlyInBothVariants) {
    const double d = std::ldexp(1.0, -27);
    for (const bool composed : {false, true}) {
        SCOPED_TRACE(composed);
        WeightProjectionProject f;
        const auto created = f.create();
        ASSERT_TRUE(created) << created.error().detail;
        auto& project = f.project;
        const auto& ids = f.ids;
        auto from = std::get<MeshDefinition>(project.object(ids[3])->rig);
        auto to = std::get<MeshDefinition>(project.object(ids[4])->rig);
        from.vertices[1].position = {4, 0};
        from.vertices[2].position = {0, 4};
        from.vertices[1].influences = {{ids[1], 1}};
        to.mesh_to_bind = {{1 - d, 0, 0, 1}, {-1, 0}};
        to.vertices[0].position = {composed ? 0 : 1 + d, 0};
        to.vertices[1].position = {composed ? 1.0 : 2.0, 0};
        to.vertices[2].position = {composed ? 1.0 : 2.0, 1};
        const Transform2D local{{}, {composed ? 1 + d : 0, 0}};
        ASSERT_TRUE(project.execute(std::vector<ProjectCommand>{
            UpdateRig{ids[3], from}, UpdateRig{ids[4], to}, UpdateTransform{ids[9], local}}));
        const auto source_before = project.object(ids[3]);
        const auto target_before = project.object(ids[4]);
        const auto baseline = ProjectFormat::encode(project).value();
        const auto revision = project.revision();
        const auto history = project.history_usage();
        const auto planned = f.plan(from, to, {local, {}});
        ASSERT_TRUE(planned) << planned.error().detail;
        ASSERT_EQ(planned->edits.size(), 1U);
        const std::vector<MeshInfluence> row{{ids[1], 1}};
        EXPECT_EQ(planned->edits[0].vertex, f.t1);
        EXPECT_EQ(*planned->edits[0].influences, row);
        EXPECT_EQ(ProjectFormat::encode(project).value(), baseline);
        EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
        ASSERT_TRUE(project.execute(*planned, {project.id(), revision}));
        to.vertices[0].influences = row;
        auto expected = *target_before;
        expected.rig = to;
        EXPECT_EQ(project.object(ids[4]), expected);
        EXPECT_EQ(project.object(ids[3]), source_before);
        EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries + 1);
        const auto bytes = ProjectFormat::encode(project).value();
        const auto reopen = ProjectFormat::decode(bytes);
        ASSERT_TRUE(reopen);
        EXPECT_EQ((*reopen)->object(ids[4]), expected);
        EXPECT_EQ(ProjectFormat::encode(**reopen).value(), bytes);
    }
}

TEST(RigFormat, WeightProjectionCharacterAlignmentPreviewIsolationAndSparsePersistence) {
    for (const bool pinned : {false, true}) {
        SCOPED_TRACE(pinned);
        WeightProjectionProject f;
        const auto created = f.create();
        ASSERT_TRUE(created) << created.error().detail;
        const auto& ids = f.ids;
        Project consumer;
        auto& project = pinned ? consumer : f.project;
        auto actor = ids[12], peer = ids[13];
        CharacterDefinition link{.skeleton = ids[0]};
        link.regions[ids[9]].offset = Transform2D{{}, {0.125, 0}};
        if (pinned) {
            const auto asset = consumer.execute(RegisterAsset{"external.dynamo", {}});
            ASSERT_TRUE(asset);
            link.external = ExternalRigPin{f.project.id(), f.project.revision()};
            const auto owners = consumer.execute(std::vector<ProjectCommand>{
                CreateObject{"Actor", {}, {}, asset->created_assets.front(), link},
                CreateObject{"Peer", {}, {}, asset->created_assets.front(), link}});
            ASSERT_TRUE(owners) << owners.error().detail;
            actor = owners->created_objects[0];
            peer = owners->created_objects[1];
        } else {
            ASSERT_TRUE(project.execute(UpdateRig{actor, link}));
        }

        const auto source_bytes = ProjectFormat::encode(f.project).value();
        const auto actor_before = project.object(actor), peer_before = project.object(peer);
        const auto source = f.project.object(ids[3]), destination = f.project.object(ids[4]);
        const auto& original = std::get<MeshDefinition>(destination->rig);
        const auto& from = std::get<MeshDefinition>(source->rig);
        const auto local = f.project.object(ids[9])->local;
        const auto plan = f.plan(from, original, {local, link.regions.at(ids[9]).offset});
        ASSERT_TRUE(plan) << plan.error().detail;
        ASSERT_EQ(plan->edits.size(), 1U);
        const std::vector<MeshInfluence> row{{ids[1], 0.5}, {ids[2], 0.5}};
        EXPECT_EQ(*plan->edits[0].influences, row);
        const auto revision = project.revision();
        const auto history = project.history_usage();
        const auto before = ProjectFormat::encode(project).value();
        const EditContext guard{project.id(), revision};

        CharacterRigCache cache;
        const auto resolved = cache.resolve(project, actor, pinned ? &f.project : nullptr);
        ASSERT_TRUE(resolved) << resolved.error().detail;
        RigPose pose(resolved->definition, resolved->skin, resolved->regions, resolved->controls, resolved->mesh_weights);
        const auto attachments = pose.meshes();
        const auto attachment = std::ranges::find(attachments, ids[9], &EvaluatedMesh::id);
        ASSERT_NE(attachment, attachments.end());
        const auto preview = pose.sample_mesh_weight_preview(*attachment, 0, row);
        ASSERT_TRUE(preview);
        EXPECT_EQ(*preview, (Vector2{3, 0.5}));
        EXPECT_EQ(pose.mesh_positions(ids[9])[0], (Vector2{5, 0.5}));
        EXPECT_EQ(pose.mesh_positions(ids[10])[0], (Vector2{10.5, 0.5}));
        ASSERT_TRUE(pose.override_bone(ids[2], {{}, {12, 0}}));
        pose.evaluate();
        const auto posed = std::ranges::find(pose.meshes(), ids[9], &EvaluatedMesh::id);
        ASSERT_NE(posed, pose.meshes().end());
        EXPECT_EQ(pose.sample_mesh_weight_preview(*posed, 0, row), (Vector2{7, 0.5}));
        const auto posed_plan = f.plan(from, original, {local, link.regions.at(ids[9]).offset});
        ASSERT_TRUE(posed_plan && posed_plan->edits.size() == 1);
        EXPECT_EQ(*posed_plan->edits[0].influences, row);
        EXPECT_EQ(ProjectFormat::encode(project).value(), before);

        auto replacement = link;
        auto& override = replacement.mesh_weights[ids[4]];
        override = {plan->topology_revision, {{f.t1, *plan->edits[0].influences}}};
        auto invalid = replacement;
        ++invalid.mesh_weights.at(ids[4]).topology_revision;
        // For pinned writes the authoring client verifies source topology before UpdateRig.
        if (!pinned) EXPECT_FALSE(project.execute(UpdateRig{actor, invalid}, guard));
        EXPECT_EQ(ProjectFormat::encode(project).value(), before);
        EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries);
        ASSERT_TRUE(project.execute(UpdateRig{actor, replacement}, guard));
        auto expected = *actor_before;
        expected.rig = replacement;
        EXPECT_EQ(project.object(actor), expected);
        EXPECT_EQ(project.object(peer), peer_before);
        EXPECT_EQ(f.project.object(ids[3]), source);
        EXPECT_EQ(f.project.object(ids[4]), destination);
        EXPECT_EQ(project.history_usage().undo_entries, history.undo_entries + 1);
        if (pinned) EXPECT_EQ(ProjectFormat::encode(f.project).value(), source_bytes);

        const auto committed = cache.resolve(project, actor, pinned ? &f.project : nullptr);
        ASSERT_TRUE(committed) << committed.error().detail;
        RigPose after(committed->definition, committed->skin, committed->regions, committed->controls, committed->mesh_weights);
        EXPECT_EQ(after.mesh_positions(ids[9])[0], *preview);
        EXPECT_EQ(after.mesh_positions(ids[10])[0], (Vector2{8.5, 0.5}));
        ASSERT_TRUE(project.undo());
        EXPECT_EQ(project.object(actor), actor_before);
        EXPECT_EQ(project.object(peer), peer_before);
        const auto undone = ProjectFormat::encode(project).value();
        EXPECT_FALSE(project.execute(UpdateRig{actor, replacement}, guard));
        EXPECT_EQ(ProjectFormat::encode(project).value(), undone);
        EXPECT_EQ(project.history_usage().redo_entries, 1U);
        ASSERT_TRUE(project.redo());
        EXPECT_EQ(project.object(actor), expected);
        const auto bytes = ProjectFormat::encode(project).value();
        const auto reopened = ProjectFormat::decode(bytes);
        ASSERT_TRUE(reopened);
        EXPECT_EQ(ProjectFormat::encode(**reopened).value(), bytes);
        EXPECT_EQ((*reopened)->object(actor), expected);
        EXPECT_EQ((*reopened)->object(peer), peer_before);
        const auto cold = cache.resolve(**reopened, actor, pinned ? &f.project : nullptr);
        ASSERT_TRUE(cold) << cold.error().detail;
        EXPECT_EQ(cold->mesh_weights.at(ids[4]).vertices.at(f.t1), row);

        auto effective = original;
        effective.vertices[0].influences = row;
        std::ranges::reverse(effective.vertices[0].influences);
        const auto no_op = f.plan(from, effective, {local, link.regions.at(ids[9]).offset});
        ASSERT_TRUE(no_op);
        EXPECT_TRUE(no_op->edits.empty());
        EXPECT_EQ(ProjectFormat::encode(project).value(), bytes);
    }
}

TEST(RigFormat, NewMeshPointsKeepTheOwnWeightsOfLinkedCharacters) {
    Project project;
    const auto image = project.execute(RegisterAsset{"parts/weights.png", {}})->created_assets.front();
    const auto rig = rig_transaction_ref(0);
    const auto bone = rig_transaction_ref(1);
    const auto other = rig_transaction_ref(2);
    MeshDefinition mesh;
    mesh.vertices = {{{2, 1}, {0, 0}, {0, 0}, {{bone, 1}}},
                     {{2, 2}, {2, 0}, {1, 0}, {{bone, 1}}},
                     {{2, 3}, {0, 2}, {0, 1}, {{bone, 1}}}};
    mesh.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
    mesh.bones = {{bone, {}}, {other, {}}};
    const auto created = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", rig, {}, {}, BoneDefinition{}},
        CreateObject{"Other", rig, {{}, {4, 0}}, {}, BoneDefinition{}},
        CreateObject{"Slot", bone, {}, {}, SlotDefinition{0, "mesh"}},
        CreateObject{"Mesh", rig, {}, {}, mesh},
        CreateObject{"Attachment", rig_transaction_ref(3), {}, image, MeshAttachmentDefinition{rig_transaction_ref(4)}},
        CreateObject{"Skin", rig, {}, {}, SkinDefinition{true, {{rig_transaction_ref(3), "mesh", rig_transaction_ref(5)}}}},
        CreateObject{"First", {}, {}, {}, CharacterDefinition{rig, {}, {}}},
        CreateObject{"Second", {}, {}, {}, CharacterDefinition{rig, {}, {}}}});
    ASSERT_TRUE(created) << created.error().detail;
    const auto& ids = created->created_objects;
    auto linked = std::get<CharacterDefinition>(project.object(ids[7])->rig);
    linked.mesh_weights[ids[4]] = {0, {{{2, 1}, {{ids[2], 1}}}}};
    ASSERT_TRUE(project.execute(UpdateRig{ids[7], linked}));
    const auto peer = project.object(ids[8]);
    const auto undo_entries = project.history_usage().undo_entries;
    const auto rows = [&] { return std::get<CharacterDefinition>(project.object(ids[7])->rig).mesh_weights.at(ids[4]); };
    const auto geometry = [&] { return std::get<MeshDefinition>(project.object(ids[4])->rig); };
    const auto last_point = [&](ObjectId character) {
        CharacterRigCache cache;
        const auto resolved = cache.resolve(project, character);
        if (!resolved) return Vector2{-1, -1};
        RigPose pose(resolved->definition, resolved->skin, resolved->regions, resolved->controls, resolved->mesh_weights);
        return pose.mesh_positions(ids[5]).back();
    };

    // The new point takes its share of the weights that each character has at the corners.
    const auto inside = project.execute(SplitMeshFace{ids[4], 0, {3, 1}, {0.5, 0.5}});
    ASSERT_TRUE(inside) << inside.error().detail;
    const auto point = geometry().vertices.back().id;
    EXPECT_EQ(rows().topology_revision, geometry().topology_revision);
    EXPECT_EQ(rows().vertices.size(), 2U);
    EXPECT_EQ(rows().vertices.at({2, 1}), (std::vector<MeshInfluence>{{ids[2], 1}}));
    std::map<ObjectId, double> shares;
    for (const auto& influence : rows().vertices.at(point)) shares[influence.bone] = influence.weight;
    EXPECT_EQ(shares, (std::map<ObjectId, double>{{ids[1], 0.5}, {ids[2], 0.5}}));
    EXPECT_EQ(geometry().vertices.back().influences, (std::vector<MeshInfluence>{{ids[1], 1}}));
    // The corners of the first character are drawn at (4, 0), (2, 0) and (0, 2), and the point stays between them.
    EXPECT_EQ(last_point(ids[7]), (Vector2{2.5, 0.5}));
    EXPECT_EQ(last_point(ids[8]), (Vector2{0.5, 0.5}));
    EXPECT_EQ(project.object(ids[8]), peer);
    const auto after = ProjectFormat::encode(project).value();
    const auto reopened = ProjectFormat::decode(after);
    ASSERT_TRUE(reopened) << reopened.error().detail;
    EXPECT_EQ(ProjectFormat::encode(**reopened).value(), after);
    EXPECT_EQ(project.history_usage().undo_entries, undo_entries + 1);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(rows(), linked.mesh_weights.at(ids[4]));
    EXPECT_EQ(geometry().vertices.size(), 3U);
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(rows().vertices.size(), 2U);
    ASSERT_TRUE(project.undo());

    // Between corners without own weights the point follows the mesh, and an edge works like a face.
    ASSERT_TRUE(project.execute(SplitMeshEdge{ids[4], 0, {2, 2}, {2, 3}}));
    EXPECT_EQ(rows().vertices, linked.mesh_weights.at(ids[4]).vertices);
    EXPECT_EQ(rows().topology_revision, geometry().topology_revision);
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(project.execute(SplitMeshEdge{ids[4], 0, {2, 1}, {2, 2}, 0.25}));
    shares.clear();
    for (const auto& influence : rows().vertices.at(geometry().vertices.back().id)) shares[influence.bone] = influence.weight;
    EXPECT_EQ(shares, (std::map<ObjectId, double>{{ids[1], 0.25}, {ids[2], 0.75}}));
    EXPECT_EQ(last_point(ids[7]), (Vector2{3.5, 0}));
    ASSERT_TRUE(project.undo());
    // A corner without weights of the character cannot be mixed with weighted ones. The reason names the character.
    auto rigid = linked;
    rigid.mesh_weights[ids[4]].vertices[{2, 1}] = {};
    ASSERT_TRUE(project.execute(UpdateRig{ids[7], rigid}));
    const auto refused = project.execute(SplitMeshFace{ids[4], 0, {3, 1}, {0.5, 0.5}});
    ASSERT_FALSE(refused);
    EXPECT_NE(refused.error().detail.find("\"First\""), std::string::npos) << refused.error().detail;
    EXPECT_EQ(geometry().vertices.size(), 3U);
    ASSERT_TRUE(project.undo());
    // A refused point leaves the project as it was.
    EXPECT_FALSE(project.execute(SplitMeshFace{ids[4], 0, {3, 1}, {9, 9}}));
    EXPECT_EQ(rows(), linked.mesh_weights.at(ids[4]));
}

TEST(RigFormat, CharacterWeightsKeepSharedGeometryAndBakeWhenMadeUnique) {
    Project project;
    const auto image = project.execute(RegisterAsset{"parts/weights.png", {}})->created_assets.front();
    const auto rig = rig_transaction_ref(0);
    const auto bone = rig_transaction_ref(1);
    const auto other = rig_transaction_ref(2);
    MeshDefinition mesh;
    mesh.vertices = {{{2, 1}, {0, 0}, {0, 0}, {{bone, 1}}},
                     {{2, 2}, {2, 0}, {1, 0}, {{bone, 1}}},
                     {{2, 3}, {0, 2}, {0, 1}, {{bone, 1}}}};
    mesh.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
    mesh.bones = {{bone, {}}, {other, {}}};
    const auto created = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", rig, {}, {}, BoneDefinition{}},
        CreateObject{"Other", rig, {{}, {4, 0}}, {}, BoneDefinition{}},
        CreateObject{"Slot", bone, {}, {}, SlotDefinition{0, "mesh"}},
        CreateObject{"Mesh", rig, {}, {}, mesh},
        CreateObject{"Attachment", rig_transaction_ref(3), {}, image, MeshAttachmentDefinition{rig_transaction_ref(4)}},
        CreateObject{"Skin", rig, {}, {}, SkinDefinition{true, {{rig_transaction_ref(3), "mesh", rig_transaction_ref(5)}}}},
        CreateObject{"First", {}, {}, {}, CharacterDefinition{rig, {}, {}}},
        CreateObject{"Second", {}, {}, {}, CharacterDefinition{rig, {}, {}}}});
    ASSERT_TRUE(created) << created.error().detail;
    const auto& ids = created->created_objects;
    const auto master = project.object(ids[4]);
    const auto original = project.object(ids[7]);
    const auto peer = project.object(ids[8]);
    const EditContext captured{project.id(), project.revision()};
    auto linked = std::get<CharacterDefinition>(original->rig);
    linked.mesh_weights[ids[4]] = {0, {{{2, 1}, {{ids[2], 1}}}}};
    const auto original_history = project.history_usage();
    ASSERT_TRUE(project.execute(UpdateRig{ids[7], linked}, captured));
    EXPECT_EQ(project.history_usage().undo_entries, original_history.undo_entries + 1);
    const auto painted_record = project.object(ids[7]);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.object(ids[7]), original);
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(project.object(ids[7]), painted_record);
    const auto rejected_history = project.history_usage();
    const auto rejected_revision = project.revision();
    const auto rejected_stroke = project.execute(UpdateRig{ids[7], original->rig}, captured);
    ASSERT_FALSE(rejected_stroke);
    EXPECT_EQ(rejected_stroke.error().code, ProjectErrorCode::stale_revision);
    EXPECT_EQ(project.revision(), rejected_revision);
    EXPECT_EQ(project.history_usage().undo_entries, rejected_history.undo_entries);
    EXPECT_EQ(project.history_usage().redo_entries, rejected_history.redo_entries);
    EXPECT_EQ(project.object(ids[7]), painted_record);
    EXPECT_EQ(project.object(ids[8]), peer);
    EXPECT_EQ(project.object(ids[4]), master);
    auto stale = linked;
    stale.mesh_weights[ids[4]].topology_revision = 1;
    const auto revision = project.revision();
    EXPECT_FALSE(project.execute(UpdateRig{ids[7], stale}));
    EXPECT_EQ(project.revision(), revision);
    const auto encoded = ProjectFormat::encode(project).value();
    auto reopened = ProjectFormat::decode(encoded);
    ASSERT_TRUE(reopened) << reopened.error().detail;
    EXPECT_EQ(ProjectFormat::encode(**reopened).value(), encoded);
    CharacterRigCache cache;
    const auto first = cache.resolve(**reopened, ids[7]);
    const auto second = cache.resolve(**reopened, ids[8]);
    ASSERT_TRUE(first && second);
    EXPECT_EQ(first->definition, second->definition);
    RigPose painted(first->definition, first->skin, first->regions, first->controls, first->mesh_weights);
    RigPose inherited(second->definition);
    EXPECT_EQ(painted.mesh_positions(ids[5])[0], (Vector2{4, 0}));
    EXPECT_EQ(inherited.mesh_positions(ids[5])[0], (Vector2{0, 0}));
    auto reset = std::get<CharacterDefinition>((*reopened)->object(ids[7])->rig);
    reset.mesh_weights.erase(ids[4]);
    const auto sibling = (*reopened)->object(ids[8]);
    ASSERT_TRUE((*reopened)->execute(UpdateRig{ids[7], reset}));
    EXPECT_TRUE(cache.resolve(**reopened, ids[7]).value().mesh_weights.empty());
    EXPECT_EQ((*reopened)->object(ids[8]), sibling);
    EXPECT_EQ((*reopened)->object(ids[4]), master);
    ASSERT_TRUE((*reopened)->undo());
    EXPECT_EQ(cache.resolve(**reopened, ids[7]).value().mesh_weights, linked.mesh_weights);
    ASSERT_TRUE((*reopened)->redo());
    EXPECT_TRUE(cache.resolve(**reopened, ids[7]).value().mesh_weights.empty());
    ASSERT_TRUE(painted.override_bone(ids[2], {{}, {7, 0}}));
    painted.evaluate();
    EXPECT_EQ(painted.mesh_positions(ids[5])[0], (Vector2{7, 0}));
    EXPECT_EQ(painted.recomputed_meshes(), 1U);
    painted.evaluate();
    EXPECT_EQ(painted.recomputed_meshes(), 0U);
    auto full = painted;
    std::mt19937 random(61);
    for (int frame = 0; frame < 128; ++frame) {
        const auto edited = frame % 2 == 0 ? ids[1] : ids[2];
        const Vector2 offset{static_cast<double>(random() % 400) / 8,
                             -static_cast<double>(random() % 400) / 8};
        ASSERT_TRUE(painted.override_bone(edited, {{}, offset}));
        ASSERT_TRUE(full.override_bone(edited, {{}, offset}));
        painted.evaluate();
        full.reevaluate_full();
        EXPECT_TRUE(std::ranges::equal(painted.world(), full.world()));
        EXPECT_TRUE(std::ranges::equal(painted.mesh_positions(ids[5]), full.mesh_positions(ids[5])));
    }
    ASSERT_TRUE(project.execute(EditMeshVertices{ids[4], 0, {{{2, 1}, {}, Vector2{0.125, 0.25}, {}}}}));
    const auto updated_master = project.object(ids[4]);
    const auto after_update = cache.resolve(project, ids[7]);
    ASSERT_TRUE(after_update);
    EXPECT_EQ(after_update->mesh_weights, linked.mesh_weights);
    const auto duplicate = project.execute(DuplicateRig{ids[0], "Copy of master"});
    ASSERT_TRUE(duplicate) << duplicate.error().detail;
    const auto copied = compile_rig(project, duplicate->created_objects.front());
    ASSERT_TRUE(copied);
    RigPose copied_master(*copied);
    ASSERT_EQ(copied_master.meshes().size(), 1U);
    EXPECT_NE(copied_master.meshes().front().definition->id(), ids[4]);
    EXPECT_EQ(copied_master.mesh_positions(copied_master.meshes().front().id)[0], (Vector2{0, 0}));
    const auto unique = project.execute(MakeUnique{ids[7], "Unique"});
    ASSERT_TRUE(unique) << unique.error().detail;
    const auto detached = cache.resolve(project, ids[7]);
    ASSERT_TRUE(detached);
    EXPECT_TRUE(detached->mesh_weights.empty());
    RigPose baked(detached->definition);
    ASSERT_EQ(baked.meshes().size(), 1U);
    EXPECT_EQ(baked.mesh_positions(baked.meshes().front().id)[0], (Vector2{4, 0}));
    EXPECT_EQ(project.object(ids[4]), updated_master);
    const auto directory = std::filesystem::temp_directory_path() / ("dynamo-weights-" + id_string(project.id()));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove_all(path, ignored); }
    } cleanup{directory};
    ASSERT_TRUE(std::filesystem::create_directories(directory / "parts"));
    ASSERT_TRUE(std::filesystem::create_directories(directory / "relocated"));
    std::ofstream(directory / "parts" / "weights.png") << "asset fixture";
    const auto source_file = directory / "source.dynamo";
    ASSERT_TRUE(ProjectFormat::save(project, source_file));

    Project dependent;
    auto external = linked;
    external.external = ExternalRigPin{project.id(), project.revision()};
    auto stale_pin = *external.external;
    ++stale_pin.revision;
    EXPECT_FALSE(ProjectFormat::link_rig_dependency(
        dependent, directory / "relocated", source_file, stale_pin, ids[0], "Stale"));
    EXPECT_TRUE(dependent.asset_ids().empty());
    EXPECT_TRUE(dependent.traversal().empty());
    EXPECT_EQ(dependent.history_usage().undo_entries, 0U);
    const auto created_external = ProjectFormat::link_rig_dependency(
        dependent, directory / "relocated", source_file, *external.external, ids[0], "External");
    ASSERT_TRUE(created_external) << created_external.error().detail;
    const auto external_id = created_external->created_objects.front();
    const auto reference = dependent.object(external_id)->asset;
    EXPECT_EQ(dependent.asset(reference)->path, "../source.dynamo");
    ASSERT_TRUE(dependent.undo());
    EXPECT_FALSE(dependent.asset(reference));
    EXPECT_FALSE(dependent.object(external_id));
    ASSERT_TRUE(dependent.redo());
    EXPECT_EQ(dependent.object(external_id)->asset, reference);
    const auto another = ProjectFormat::link_rig_dependency(
        dependent, directory / "relocated", source_file, *external.external, ids[0], "Another");
    ASSERT_TRUE(another);
    EXPECT_TRUE(another->created_assets.empty());
    EXPECT_EQ(dependent.object(another->created_objects.front())->asset, reference);
    ASSERT_TRUE(dependent.undo());
    ASSERT_TRUE(dependent.execute(UpdateRig{external_id, external}));
    ASSERT_TRUE(ProjectFormat::load_rig_dependency(dependent, external_id, directory / "relocated"));
    const auto before_refresh = ProjectFormat::encode(dependent).value();
    ASSERT_TRUE(project.execute(RenameObject{ids[4], "Compatible source rename"}));
    ASSERT_TRUE(ProjectFormat::save(project, source_file));
    ASSERT_TRUE(ProjectFormat::refresh_rig_dependency(dependent, external_id, directory / "relocated"));
    ASSERT_TRUE(dependent.undo());
    EXPECT_EQ(std::get<CharacterDefinition>(dependent.object(external_id)->rig).external, external.external);
    ASSERT_TRUE(dependent.redo());
    EXPECT_NE(ProjectFormat::encode(dependent).value(), before_refresh);

    const auto relocated_file = directory / "relocated" / "dependent.dynamo";
    ASSERT_TRUE(ProjectFormat::save_as(dependent, directory / "relocated", relocated_file));
    const auto reopened_dependent = ProjectFormat::load(relocated_file);
    ASSERT_TRUE(reopened_dependent);
    auto source = ProjectFormat::load_rig_dependency(**reopened_dependent, external_id, relocated_file.parent_path());
    ASSERT_TRUE(source) << source.error().detail;
    const auto source_content = ProjectFormat::encode(**source).value();
    const auto external_pose = cache.resolve(**reopened_dependent, external_id, source->get());
    ASSERT_TRUE(external_pose);
    RigPose weighted_external(external_pose->definition, external_pose->skin, external_pose->regions,
                              external_pose->controls, external_pose->mesh_weights);
    const auto materialized = ProjectFormat::make_external_unique(
        **reopened_dependent, external_id, "External copy", relocated_file.parent_path());
    ASSERT_TRUE(materialized) << materialized.error().detail;
    const auto external_copy = cache.resolve(**reopened_dependent, external_id);
    ASSERT_TRUE(external_copy);
    RigPose baked_external(external_copy->definition);
    ASSERT_EQ(baked_external.meshes().size(), 1U);
    EXPECT_TRUE(std::ranges::equal(weighted_external.mesh_positions(ids[5]),
                                  baked_external.mesh_positions(baked_external.meshes().front().id)));
    EXPECT_EQ(ProjectFormat::encode(*ProjectFormat::load(source_file).value()).value(), source_content);
    ASSERT_TRUE((*reopened_dependent)->undo());
    EXPECT_TRUE(std::get<CharacterDefinition>((*reopened_dependent)->object(external_id)->rig).external.has_value());
    ASSERT_TRUE((*reopened_dependent)->redo());
    EXPECT_FALSE(std::get<CharacterDefinition>((*reopened_dependent)->object(external_id)->rig).external.has_value());
    ASSERT_TRUE((*reopened_dependent)->undo());
    ASSERT_TRUE(project.execute(SplitMeshEdge{ids[4], 0, {2, 1}, {2, 2}}));
    ASSERT_TRUE(ProjectFormat::save(project, source_file));
    const auto stale_owner = ProjectFormat::encode(**reopened_dependent).value();
    const auto rejected = ProjectFormat::refresh_rig_dependency(
        **reopened_dependent, external_id, relocated_file.parent_path());
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code, ProjectErrorCode::invalid_reference);
    EXPECT_EQ(ProjectFormat::encode(**reopened_dependent).value(), stale_owner);


}

TEST(RigFormat, RemovedAndMovedMeshPointsRefreshTheTriangles) {
    Project project;
    const auto image = project.execute(RegisterAsset{"parts/refresh.png", {}})->created_assets.front();
    const auto rig = rig_transaction_ref(0);
    const auto bone = rig_transaction_ref(1);
    MeshDefinition mesh;
    for (const auto place : std::array<Vector2, 5>{{{0, 0}, {4, 0}, {4, 4}, {0, 4}, {1, 2}}})
        mesh.vertices.push_back({{2, mesh.vertices.size() + 1}, place, place, {{bone, 1}}});
    for (std::uint64_t i = 1; i <= 4; ++i) mesh.triangles.push_back({{3, i}, {{{2, i}, {2, i % 4 + 1}, {2, 5}}}});
    mesh.bones = {{bone, {}}};
    AnimationDefinition clip;
    clip.rig = rig;
    clip.duration = 1;
    for (const std::uint32_t point : {5U, 6U}) {
        AnimationTrack track{rig_transaction_ref(point), AnimationChannel::ffd_x, {}};
        AnimationKey key;
        key.id = point;
        key.value = 1.0;
        track.keys.push_back(key);
        clip.tracks.push_back(std::move(track));
    }
    const auto created = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", rig, {}, {}, BoneDefinition{}},
        CreateObject{"Slot", bone, {}, {}, SlotDefinition{0, "mesh"}},
        CreateObject{"Mesh", rig, {}, {}, mesh},
        CreateObject{"Attachment", rig_transaction_ref(2), {}, image, MeshAttachmentDefinition{rig_transaction_ref(3)}},
        CreateObject{"Corner", rig_transaction_ref(3), {}, {}, FfdVertexDefinition{{2, 1}, {}}},
        CreateObject{"Middle", rig_transaction_ref(3), {}, {}, FfdVertexDefinition{{2, 5}, {}}},
        CreateObject{"Clip", {}, {}, {}, clip},
        CreateObject{"Linked", {}, {}, {}, CharacterDefinition{rig, {}, {}}}});
    ASSERT_TRUE(created) << created.error().detail;
    const auto& ids = created->created_objects;
    auto linked = std::get<CharacterDefinition>(project.object(ids[8])->rig);
    linked.mesh_weights[ids[3]] = {0, {{{2, 1}, {{ids[1], 1}}}, {{2, 5}, {{ids[1], 1}}}}};
    ASSERT_TRUE(project.execute(UpdateRig{ids[8], linked}));
    const auto geometry = [&] { return std::get<MeshDefinition>(project.object(ids[3])->rig); };
    const auto weights = [&] { return std::get<CharacterDefinition>(project.object(ids[8])->rig).mesh_weights.at(ids[3]); };
    const auto original = ProjectFormat::encode(project).value();
    const auto undo_entries = project.history_usage().undo_entries;

    // The point leaves with its FFD binding, its keys and the own weights of the linked character, in one step.
    const auto removal = project.execute(RemoveMeshElements{ids[3], 0, {{2, 5}}, {}, true});
    ASSERT_TRUE(removal) << removal.error().detail;
    EXPECT_EQ(geometry().vertices.size(), 4U);
    EXPECT_EQ(geometry().triangles.size(), 2U);
    EXPECT_FALSE(project.object(ids[6]));
    EXPECT_TRUE(project.object(ids[5]));
    const auto tracks = std::get<AnimationDefinition>(project.object(ids[7])->rig).tracks;
    ASSERT_EQ(tracks.size(), 1U);
    EXPECT_EQ(tracks.front().target, ids[5]);
    EXPECT_EQ(weights().topology_revision, geometry().topology_revision);
    EXPECT_EQ(weights().vertices.size(), 1U);
    EXPECT_EQ(project.history_usage().undo_entries, undo_entries + 1);
    const auto after = ProjectFormat::encode(project).value();
    ASSERT_TRUE(ProjectFormat::decode(after));
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(geometry().triangles, mesh.triangles);
    EXPECT_EQ(std::get<AnimationDefinition>(project.object(ids[7])->rig).tracks.size(), 2U);
    EXPECT_EQ(weights(), linked.mesh_weights.at(ids[3]));

    // A point may cross the triangles of the others. Faces that still fit keep their identity.
    EditMeshVertices move{ids[3], 0, {{{2, 1}, Vector2{2, 1}}}};
    move.edits.push_back({{2, 5}, Vector2{3, 2}});
    move.refresh = true;
    const auto moved = project.execute(move);
    ASSERT_TRUE(moved) << moved.error().detail;
    EXPECT_EQ(geometry().vertices[4].position, (Vector2{3, 2}));
    EXPECT_EQ(weights().topology_revision, geometry().topology_revision);
    EXPECT_EQ(weights().vertices.size(), 2U);
    ASSERT_TRUE(project.undo());
    const auto revision = project.revision();
    move.edits[1].position = Vector2{9, 2};
    const auto outside = project.execute(move);
    ASSERT_FALSE(outside);
    EXPECT_EQ(outside.error().detail, "A point would lie outside the outline");
    EXPECT_EQ(project.revision(), revision);
    EXPECT_FALSE(project.execute(RemoveMeshElements{ids[3], 0, {{2, 1}, {2, 2}}, {}, true}));
    EXPECT_FALSE(project.execute(RemoveMeshElements{ids[3], 0, {}, {{3, 1}}, true}));

    // A new point gets even triangles, and the numbers of points and faces fit together.
    SplitMeshEdge split{ids[3], 0, {2, 2}, {2, 3}, 0.5};
    split.refresh = true;
    ASSERT_TRUE(project.execute(split));
    EXPECT_EQ(geometry().vertices.size(), 6U);
    EXPECT_EQ(geometry().triangles.size(), 5U);
    EXPECT_EQ(weights().topology_revision, geometry().topology_revision);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(geometry().triangles, mesh.triangles);

    // Another shape keeps the named points. The new ones take texture place, weights and setup offset from the old mesh.
    auto offset = std::get<FfdVertexDefinition>(project.object(ids[5])->rig);
    offset.offset = {2, 0};
    ASSERT_TRUE(project.execute(UpdateRig{ids[5], offset}));
    const auto before_shape = geometry();
    const auto shape_entries = project.history_usage().undo_entries;
    const auto shaped = project.execute(ReshapeMesh{ids[3], 0,
        {{{2, 1}}, {{2, 2}}, {{2, 3}}, {{}, {0, 3}}, {{}, {2, 5}}}, {{0, 1, 2}, {0, 2, 3}, {3, 2, 4}}});
    ASSERT_TRUE(shaped) << shaped.error().detail;
    EXPECT_EQ(project.history_usage().undo_entries, shape_entries + 1);
    const auto shape = geometry();
    ASSERT_EQ(shape.vertices.size(), 5U);
    EXPECT_EQ(shape.triangles.size(), 3U);
    EXPECT_EQ(shape.vertices[2], before_shape.vertices[2]);
    EXPECT_EQ(shape.vertices[3].position, (Vector2{0, 3}));
    EXPECT_NEAR(shape.vertices[3].uv.y, 3, 1e-12);
    EXPECT_NEAR(shape.vertices[4].uv.y, 5, 1e-12); // Outside the old mesh the picture continues.
    EXPECT_EQ(shape.vertices[4].influences, before_shape.vertices[0].influences);
    EXPECT_FALSE(project.object(ids[6]));
    EXPECT_EQ(std::get<AnimationDefinition>(project.object(ids[7])->rig).tracks.size(), 1U);
    EXPECT_EQ(weights().topology_revision, shape.topology_revision);
    EXPECT_TRUE(weights().vertices.contains(shape.vertices[3].id));
    EXPECT_FALSE(weights().vertices.contains(MeshVertexId{2, 5}));
    double shared = 0;
    for (const auto child : project.children(ids[3])) {
        const auto record = project.object(child);
        if (const auto* point = std::get_if<FfdVertexDefinition>(&record->rig); point->vertex == shape.vertices[3].id)
            shared = point->offset.x;
    }
    EXPECT_NEAR(shared, 0.5, 1e-12);
    ASSERT_TRUE(ProjectFormat::decode(ProjectFormat::encode(project).value()));
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(geometry(), before_shape);
    EXPECT_FALSE(project.execute(ReshapeMesh{ids[3], 0, {{{2, 9}}, {{2, 2}}, {{2, 3}}}, {{0, 1, 2}}}));
    EXPECT_FALSE(project.execute(ReshapeMesh{ids[3], 0, {{{2, 1}}, {{2, 1}}, {{2, 3}}}, {{0, 1, 2}}}));
    EXPECT_FALSE(project.execute(ReshapeMesh{ids[3], 0, {{{2, 1}}, {{2, 2}}, {{2, 3}}}, {{0, 1, 3}}}));
    EXPECT_FALSE(project.execute(ReshapeMesh{ids[3], 0, {{{2, 1}}, {{2, 2}}, {{2, 3}}}, {}}));
    EXPECT_FALSE(project.execute(ReshapeMesh{ids[3], 7, {{{2, 1}}, {{2, 2}}, {{2, 3}}}, {{0, 1, 2}}}));
    EXPECT_EQ(geometry().topology_revision, 0U);
}

TEST(RigFormat, OwnMeshEdgesStayThroughEveryRebuild) {
    Project project;
    const auto skeleton = project.execute(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}}).value().created_objects.front();
    // A wide sheet: 1 2 3 above 4 5 6, so that the rebuild has no reason of its own to join 1 and 6.
    MeshDefinition sheet;
    for (std::uint64_t i = 0; i < 6; ++i) {
        const Vector2 place{static_cast<double>(i % 3) * 4, i < 3 ? 4.0 : 0.0};
        sheet.vertices.push_back({{2, i + 1}, place, place, {}});
    }
    const auto id = [](std::uint64_t i) { return MeshVertexId{2, i}; };
    sheet.triangles = {{{3, 1}, {id(1), id(4), id(5)}}, {{3, 2}, {id(1), id(5), id(2)}},
                       {{3, 3}, {id(2), id(5), id(6)}}, {{3, 4}, {id(2), id(6), id(3)}}};
    const auto mesh = project.execute(CreateObject{"Sheet", skeleton, {}, {}, sheet}).value().created_objects.front();
    const auto geometry = [&] { return std::get<MeshDefinition>(project.object(mesh)->rig); };
    const auto edit = [&](std::vector<std::array<MeshVertexId, 2>> add, std::vector<std::array<MeshVertexId, 2>> remove = {}) {
        return project.execute(EditMeshEdges{mesh, geometry().topology_revision, std::move(add), std::move(remove)});
    };
    const auto joined = [&](MeshVertexId a, MeshVertexId b) {
        return std::ranges::count_if(geometry().triangles, [&](const MeshTriangle& face) {
            return std::ranges::contains(face.vertices, a) && std::ranges::contains(face.vertices, b);
        }) == 2;
    };
    ASSERT_FALSE(joined(id(1), id(6)));
    const auto history = project.history_usage().undo_entries;
    const auto added = edit({{id(6), id(1)}});
    ASSERT_TRUE(added) << added.error().detail;
    EXPECT_TRUE(joined(id(1), id(6)));
    EXPECT_EQ(geometry().edges, (std::vector<std::array<MeshVertexId, 2>>{{id(1), id(6)}}));
    EXPECT_EQ(project.history_usage().undo_entries, history + 1);
    const auto saved = ProjectFormat::encode(project).value();
    const auto loaded = ProjectFormat::decode(saved);
    ASSERT_TRUE(loaded) << loaded.error().detail;
    EXPECT_EQ(std::get<MeshDefinition>((*loaded)->object(mesh)->rig), geometry());
    auto broken = saved;
    const auto at = broken.find("\"edges\"");
    ASSERT_NE(at, std::string::npos);
    const auto quote = broken.find('"', broken.find('[', broken.find('[', at) + 1));
    broken.replace(quote, broken.find('"', quote + 1) - quote + 1, broken.substr(broken.find('"', broken.find(',', quote)),
                   broken.find('"', quote + 1) - quote + 1)); // Both ends are the same vertex.
    EXPECT_FALSE(ProjectFormat::decode(broken));

    // The outline, a second time, a crossing edge, one through a point and unknown ends are refused.
    EXPECT_FALSE(edit({{id(1), id(2)}}));
    EXPECT_FALSE(edit({{id(1), id(6)}}));
    EXPECT_FALSE(edit({{id(4), id(3)}}));
    EXPECT_FALSE(edit({{id(1), id(3)}}));
    EXPECT_FALSE(edit({{id(1), id(1)}}));
    EXPECT_FALSE(edit({{id(1), id(9)}}));
    EXPECT_FALSE(edit({}, {{id(2), id(5)}}));
    EXPECT_FALSE(edit({}));

    // A new point beside the edge and a moved point keep it. A point on it gives two own edges.
    const auto shape = geometry();
    const auto above = std::ranges::find_if(shape.triangles, [&](const MeshTriangle& entry) {
        return std::ranges::contains(entry.vertices, id(1)) && std::ranges::contains(entry.vertices, id(6)) &&
            !std::ranges::contains(entry.vertices, id(5)) && !std::ranges::contains(entry.vertices, id(4));
    });
    ASSERT_NE(above, shape.triangles.end());
    Vector2 middle;
    for (const auto corner : above->vertices)
        middle = middle + std::ranges::find(shape.vertices, corner, &MeshVertex::id)->position * (1.0 / 3);
    ASSERT_TRUE(project.execute(SplitMeshFace{mesh, shape.topology_revision, above->id, middle, true}));
    EXPECT_TRUE(joined(id(1), id(6)));
    ASSERT_TRUE(project.execute(EditMeshVertices{mesh, geometry().topology_revision,
        {{id(2), Vector2{5, 6}, std::nullopt, {}}}, true}));
    EXPECT_TRUE(joined(id(1), id(6)));
    ASSERT_TRUE(project.execute(SplitMeshEdge{mesh, geometry().topology_revision, id(1), id(6), 0.5, true}));
    const auto half = geometry();
    ASSERT_EQ(half.edges.size(), 2U);
    for (const auto& edge : half.edges) EXPECT_TRUE(joined(edge[0], edge[1]));
    // A removed end takes its edges along, and a removed edge leaves the triangles to the rebuild.
    ASSERT_TRUE(project.execute(RemoveMeshElements{mesh, half.topology_revision, {id(6)}, {}, true}));
    EXPECT_LE(geometry().edges.size(), 1U);
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(edit({}, half.edges));
    EXPECT_TRUE(geometry().edges.empty());
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(geometry(), half);
    // Faces that go away take the edge along.
    std::vector<MeshFaceId> gone;
    for (const auto& entry : half.triangles)
        if (std::ranges::contains(entry.vertices, half.edges[0][0]) && std::ranges::contains(entry.vertices, half.edges[0][1])) {
            gone.push_back(entry.id);
            break;
        }
    ASSERT_TRUE(project.execute(RemoveMeshElements{mesh, half.topology_revision, {}, gone}));
    EXPECT_EQ(geometry().edges.size(), 1U);
    ASSERT_TRUE(ProjectFormat::decode(ProjectFormat::encode(project).value()));
}

TEST(RigFormat, OwnMeshEdgesFollowFlipTriangulateAndReshape) {
    Project project;
    const auto skeleton = project.execute(CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}}).value().created_objects.front();
    MeshDefinition square;
    for (const auto place : std::array<Vector2, 5>{{{0, 0}, {8, 0}, {8, 8}, {0, 8}, {6, 4}}})
        square.vertices.push_back({{2, square.vertices.size() + 1}, place, place, {}});
    const auto id = [](std::uint64_t i) { return MeshVertexId{2, i}; };
    square.triangles = {{{3, 1}, {id(1), id(2), id(5)}}, {{3, 2}, {id(2), id(3), id(5)}},
                        {{3, 3}, {id(3), id(4), id(5)}}, {{3, 4}, {id(4), id(1), id(5)}}};
    const auto mesh = project.execute(CreateObject{"Square", skeleton, {}, {}, square}).value().created_objects.front();
    const auto shape = [&] { return std::get<MeshDefinition>(project.object(mesh)->rig); };
    const auto inner = [&] {
        std::vector<std::array<MeshVertexId, 3>> corners;
        for (const auto& face : shape().triangles) corners.push_back(face.vertices);
        return inner_mesh_edges(corners, shape().edges) == shape().edges;
    };
    using Edges = std::vector<std::array<MeshVertexId, 2>>;
    ASSERT_TRUE(project.execute(EditMeshEdges{mesh, shape().topology_revision, {{id(1), id(3)}}}));
    const auto drawn = shape();

    // A flipped own edge stays one in its new direction.
    ASSERT_TRUE(project.execute(FlipMeshEdge{mesh, drawn.topology_revision, id(3), id(1)}));
    ASSERT_EQ(shape().edges.size(), 1U);
    EXPECT_NE(shape().edges, drawn.edges);
    EXPECT_TRUE(inner());
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(shape(), drawn);

    // Other triangles and another shape keep the edge while both ends stay.
    ASSERT_TRUE(project.execute(TriangulateMesh{mesh, drawn.topology_revision, {id(2), id(3), id(4), id(1)}}));
    EXPECT_EQ(shape().edges, drawn.edges);
    EXPECT_TRUE(inner());
    ASSERT_TRUE(project.undo());
    const std::vector<std::array<MeshVertexId, 3>> other{{id(1), id(2), id(4)}, {id(2), id(3), id(4)}};
    const auto fitted = fit_mesh_edges(drawn.vertices, other, {}, drawn.edges);
    EXPECT_EQ(inner_mesh_edges(fitted, drawn.edges), drawn.edges);
    EXPECT_EQ(fit_mesh_edges(drawn.vertices, other, Edges{{id(2), id(4)}}, drawn.edges), other);

    // Fill puts points on a long own edge, and every part stays an own edge.
    const auto points = mesh_fill_points(drawn.vertices, drawn.triangles, 4, drawn.edges);
    auto vertices = drawn.vertices;
    for (const auto point : points) vertices.push_back({{9, vertices.size() + 1}, point, {}, {}});
    const auto parts = split_mesh_edges(vertices, drawn.edges);
    ASSERT_GT(parts.size(), 2U);
    const auto faces = refresh_mesh_triangles(drawn.vertices, drawn.triangles, vertices, parts);
    ASSERT_TRUE(faces) << faces.error().detail;
    ReshapeMesh fill{mesh, drawn.topology_revision, {}, {}};
    for (const auto& vertex : vertices)
        fill.points.push_back(vertex.id.scope == 9 ? MeshShapePoint{{}, vertex.position} : MeshShapePoint{vertex.id, {}});
    for (const auto& face : *faces) {
        auto& corners = fill.triangles.emplace_back();
        for (std::size_t i = 0; i < 3; ++i)
            corners[i] = static_cast<std::size_t>(std::ranges::find(vertices, face[i], &MeshVertex::id) - vertices.begin());
    }
    ASSERT_TRUE(project.execute(fill));
    EXPECT_EQ(shape().edges.size(), parts.size());
    EXPECT_TRUE(inner());
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(shape(), drawn);

    // A file with an own edge on the outline loads without it, and the mesh stays editable.
    auto saved = ProjectFormat::encode(project).value();
    const auto entry = saved.find("\"edges\"");
    const auto first = saved.find('"', saved.find('[', saved.find('[', entry) + 1));
    const auto second = saved.find('"', saved.find(',', first));
    const auto from = saved.substr(first, saved.find('"', first + 1) - first + 1);
    auto to = from;
    to.replace(to.rfind('1'), 1, "2");
    saved.replace(second, saved.find('"', second + 1) - second + 1, to);
    const auto loaded = ProjectFormat::decode(saved);
    ASSERT_TRUE(loaded) << loaded.error().detail;
    const auto repaired = std::get<MeshDefinition>((*loaded)->object(mesh)->rig);
    EXPECT_TRUE(repaired.edges.empty());
    EXPECT_TRUE((*loaded)->execute(EditMeshVertices{mesh, repaired.topology_revision, {{id(5), Vector2{5, 4}, {}, {}}}}));

    // Own weights of a linked character that sit on removed points only go away with them.
    const auto bone = project.execute(CreateObject{"Bone", skeleton, {}, {}, BoneDefinition{}}).value().created_objects.front();
    auto bound = shape();
    bound.bones = {{bone, {}}};
    ASSERT_TRUE(project.execute(UpdateRig{mesh, bound}));
    CharacterDefinition character;
    character.skeleton = skeleton;
    character.mesh_weights[mesh] = {shape().topology_revision, {{id(5), {{bone, 1}}}}};
    const auto created = project.execute(CreateObject{"Linked", {}, {}, {}, character});
    ASSERT_TRUE(created) << created.error().detail;
    const auto linked = created->created_objects.front();
    const auto removed = project.execute(RemoveMeshElements{mesh, shape().topology_revision, {id(5)}, {}, true});
    ASSERT_TRUE(removed) << removed.error().detail;
    EXPECT_TRUE(std::get<CharacterDefinition>(project.object(linked)->rig).mesh_weights.empty());
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(std::get<CharacterDefinition>(project.object(linked)->rig).mesh_weights, character.mesh_weights);
}

TEST(RigFormat, RandomMeshPointEditsKeepValidTriangles) {
    Project project;
    MeshDefinition mesh;
    for (const auto place : std::array<Vector2, 4>{{{0, 0}, {8, 0}, {8, 8}, {0, 8}}})
        mesh.vertices.push_back({{2, mesh.vertices.size() + 1}, place, place, {}});
    mesh.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}, {{3, 2}, {{{2, 1}, {2, 3}, {2, 4}}}}};
    const auto created = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}}, CreateObject{"Mesh", rig_transaction_ref(0), {}, {}, mesh}});
    ASSERT_TRUE(created) << created.error().detail;
    const auto id = created->created_objects[1];
    std::uint32_t state = 11;
    // Whole and half steps make points on one line and on one circle common.
    const auto random = [&](std::uint32_t limit) {
        state = state * 1664525U + 1013904223U;
        return (state >> 9) % limit;
    };
    std::size_t accepted = 0, most_edges = 0;
    for (int step = 0; step < 1500; ++step) {
        const auto shape = std::get<MeshDefinition>(project.object(id)->rig);
        const auto topology = shape.topology_revision;
        const auto& vertex = shape.vertices[random(static_cast<std::uint32_t>(shape.vertices.size()))];
        const auto& face = shape.triangles[random(static_cast<std::uint32_t>(shape.triangles.size()))];
        const auto kind = random(5);
        ProjectCommand command;
        if (kind == 0 && shape.vertices.size() < 24) {
            Vector2 middle;
            for (const auto corner : face.vertices)
                middle = middle + std::ranges::find(shape.vertices, corner, &MeshVertex::id)->position * (1.0 / 3.0);
            command = SplitMeshFace{id, topology, face.id, middle, true};
        } else if (kind == 1 && shape.vertices.size() < 24) {
            command = SplitMeshEdge{id, topology, face.vertices[0], face.vertices[1], 0.5, true};
        } else if (kind == 2 && shape.vertices.size() > 12) {
            command = RemoveMeshElements{id, topology, {vertex.id}, {}, true};
        } else if (kind == 4) {
            const auto& other = shape.vertices[random(static_cast<std::uint32_t>(shape.vertices.size()))];
            if (shape.edges.size() > 6) command = EditMeshEdges{id, topology, {}, {shape.edges.front()}};
            else command = EditMeshEdges{id, topology, {{vertex.id, other.id}}};
        } else {
            command = EditMeshVertices{id, topology,
                {{vertex.id, Vector2{random(17) * 0.5, random(17) * 0.5}, {}, {}}}, true};
        }
        const auto result = project.execute(command);
        const auto after = std::get<MeshDefinition>(project.object(id)->rig);
        const auto split = std::holds_alternative<SplitMeshEdge>(command);
        for (const auto& edge : shape.edges) {
            const bool ends = std::ranges::all_of(edge, [&](MeshVertexId end) {
                return std::ranges::contains(after.vertices, end, &MeshVertex::id);
            });
            // Only a removed end, a removal, a split, or an outline that reaches the edge ends an own edge.
            const auto faces = std::ranges::count_if(after.triangles, [&](const MeshTriangle& entry) {
                return std::ranges::contains(entry.vertices, edge[0]) && std::ranges::contains(entry.vertices, edge[1]);
            });
            EXPECT_TRUE(!ends || split || faces < 2 || std::ranges::contains(after.edges, edge) ||
                        std::holds_alternative<EditMeshEdges>(command)) << step;
            EXPECT_TRUE(!ends || split || faces > 0 || std::holds_alternative<EditMeshEdges>(command)) << step;
        }
        most_edges = std::max(most_edges, after.edges.size());
        if (result) ++accepted;
        else EXPECT_FALSE(result.error().detail.contains("winding") || result.error().detail.contains("overlap") ||
                          result.error().detail.contains("repeat") || result.error().detail.contains("area")) <<
            step << " kind " << kind << ": " << result.error().detail;
    }
    EXPECT_GT(accepted, 400U);
    EXPECT_GT(most_edges, 3U);
}

TEST(RigFormat, MeshRoundTripRollbackAndActivePose) {
    Project project;
    const auto image = project.execute(RegisterAsset{"parts/mesh.png", {}})->created_assets.front();
    const auto bone = rig_transaction_ref(1);
    MeshDefinition mesh;
    mesh.metadata.emplace("author", "DynaMo");
    mesh.vertices = {{{2, 1}, {0, 0}, {0, 0}, {{bone, 1}}},
                     {{2, 2}, {2, 0}, {1, 0}, {{bone, 1}}},
                     {{2, 3}, {0, 2}, {0, 1}, {{bone, 1}}}};
    mesh.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
    mesh.bones = {{bone, {}}};
    const std::vector<ProjectCommand> commands{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"Slot", bone, {}, {}, SlotDefinition{0, "mesh"}},
        CreateObject{"Mesh", rig_transaction_ref(0), {}, {}, mesh},
        CreateObject{"Attachment", rig_transaction_ref(2), {{}, {1, 0}}, image,
                     MeshAttachmentDefinition{rig_transaction_ref(3)}},
        CreateObject{"Skin", rig_transaction_ref(0), {}, {},
                     SkinDefinition{true, {{rig_transaction_ref(2), "mesh", rig_transaction_ref(4)}}}},
        CreateObject{"FFD", rig_transaction_ref(3), {}, {}, FfdVertexDefinition{{2, 1}, {}}},
        CreateObject{"Clip", {}, {}, {}, AnimationDefinition{rig_transaction_ref(0), 48, 24, {},
            {{rig_transaction_ref(6), AnimationChannel::ffd_x,
              {{1, 0, 0.0}, {2, 48, 4.0}}}}}}};
    const auto created = project.execute(commands);
    ASSERT_TRUE(created) << created.error().detail;
    const auto& ids = created->created_objects;
    const auto initial = ProjectFormat::encode(project).value();
    EXPECT_NE(initial.find("\"version\": 5"), std::string::npos);
    const auto reopened = ProjectFormat::decode(initial);
    ASSERT_TRUE(reopened);
    EXPECT_EQ(ProjectFormat::encode(**reopened).value(), initial);

    const auto rig = compile_rig(**reopened, ids[0]);
    ASSERT_TRUE(rig);
    RigPose first(*rig);
    RigPose second = first;
    ASSERT_EQ(first.meshes().size(), 1U);
    EXPECT_EQ(first.meshes().front().definition, second.meshes().front().definition);
    EXPECT_EQ(first.mesh_positions(ids[4])[0], (Vector2{1, 0}));
    first.evaluate();
    EXPECT_EQ(first.recomputed_meshes(), 0U);
    ASSERT_TRUE(second.override_bone(ids[1], {{}, {4, 0}}));
    second.evaluate();
    EXPECT_EQ(second.recomputed_meshes(), 1U);
    EXPECT_EQ(second.mesh_positions(ids[4])[0], (Vector2{5, 0}));
    EXPECT_EQ(first.mesh_positions(ids[4])[0], (Vector2{1, 0}));
    const auto clip = compile_animation(**reopened, ids[7]);
    ASSERT_TRUE(clip);
    AnimationMixer mixer;
    const std::array layers{AnimationLayer{clip->get(), 24, 0.5}};
    ASSERT_TRUE(mixer.sample(first, layers));
    EXPECT_EQ(first.mesh_positions(ids[4])[0], (Vector2{2, 0}));
    EXPECT_EQ(second.mesh_positions(ids[4])[0], (Vector2{5, 0}));
    const auto& visible = second.meshes().front();
    EXPECT_EQ(second.sample_mesh_weight_preview(visible, 0, {}), (Vector2{1, 0}));
    const std::array active{MeshInfluence{ids[1], 0.35}};
    EXPECT_EQ(second.sample_mesh_weight_preview(visible, 0, active), (Vector2{5, 0}));
    const std::array invalid_influences{MeshInfluence{ids[3], 1}};
    EXPECT_FALSE(second.sample_mesh_weight_preview(visible, 0, invalid_influences));
    EXPECT_EQ(second.mesh_positions(ids[4])[0], (Vector2{5, 0}));
    ASSERT_TRUE(mixer.sample(first, {}));
    EXPECT_EQ(first.mesh_positions(ids[4])[0], (Vector2{1, 0}));
    EXPECT_FALSE(project.execute(DeleteObject{ids[6]}));


    const auto object = project.object(ids[3]);
    auto update = std::get<MeshDefinition>(object->rig);
    update.vertices[0].uv = {0.1, 0.2};
    ASSERT_TRUE(project.execute(EditMeshVertices{ids[3], 0, {{{2, 1}, {}, Vector2{0.1, 0.2}, {}}}}));
    EXPECT_EQ(std::get<MeshDefinition>(project.object(ids[3])->rig).topology_revision, 0U);
    EXPECT_GT(project.rig_revision(ids[0]).value(), created->revision);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.object(ids[3]), object);
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(std::get<MeshDefinition>(project.object(ids[3])->rig).vertices[0].uv, (Vector2{0.1, 0.2}));

    const auto before_failure = project.revision();
    update.triangles[0].vertices[0] = {2, 99};
    const std::array<ProjectCommand, 2> invalid{RenameObject{ids[3], "Rejected"}, UpdateRig{ids[3], update}};
    EXPECT_FALSE(project.execute(invalid));
    EXPECT_FALSE(project.execute(DeleteObject{ids[3]}));
    EXPECT_EQ(project.revision(), before_failure);
    EXPECT_EQ(project.object(ids[3])->name, "Mesh");

    const auto split = project.execute(SplitMeshEdge{ids[3], 0, {2, 1}, {2, 2}});
    ASSERT_TRUE(split) << split.error().detail;
    const auto split_geometry = std::get<MeshDefinition>(project.object(ids[3])->rig);
    EXPECT_EQ(split_geometry.triangles.size(), 2U);
    EXPECT_EQ(split_geometry.triangles[0].id, (MeshFaceId{3, 1}));
    EXPECT_EQ(split_geometry.vertices.back().position, (Vector2{1, 0}));
    EXPECT_EQ(split_geometry.vertices.back().uv, (Vector2{0.55, 0.1}));
    EXPECT_EQ(split_geometry.vertices.back().influences, (std::vector<MeshInfluence>{{ids[1], 1}}));
    EXPECT_FALSE(project.execute(EditMeshVertices{ids[3], 0, {{{2, 1}, {}, Vector2{}, {}}}}));
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(std::get<MeshDefinition>(project.object(ids[3])->rig), split_geometry);

    // A fraction places the new vertex along the edge.
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(project.execute(SplitMeshEdge{ids[3], 0, {2, 1}, {2, 2}, 0.25}));
    EXPECT_EQ(std::get<MeshDefinition>(project.object(ids[3])->rig).vertices.back().position, (Vector2{0.5, 0}));
    ASSERT_TRUE(project.undo());
    for (const double fraction : {0.0, 1.0, -0.5, std::numeric_limits<double>::quiet_NaN()})
        EXPECT_FALSE(project.execute(SplitMeshEdge{ids[3], 0, {2, 1}, {2, 2}, fraction}));

    // A point inside a face splits it in three and takes its UV and weights from the corners.
    const auto whole_face = std::get<MeshDefinition>(project.object(ids[3])->rig);
    ASSERT_EQ(whole_face.triangles.size(), 1U);
    const auto middle = (whole_face.vertices[0].position + whole_face.vertices[1].position + whole_face.vertices[2].position) *
                        (1.0 / 3.0);
    ASSERT_TRUE(project.execute(SplitMeshFace{ids[3], 0, whole_face.triangles[0].id, middle}));
    const auto split_face = std::get<MeshDefinition>(project.object(ids[3])->rig);
    ASSERT_EQ(split_face.vertices.size(), whole_face.vertices.size() + 1);
    ASSERT_EQ(split_face.triangles.size(), 3U);
    EXPECT_EQ(split_face.triangles[0].id, whole_face.triangles[0].id);
    const auto& inside = split_face.vertices.back();
    const auto uv = (whole_face.vertices[0].uv + whole_face.vertices[1].uv + whole_face.vertices[2].uv) * (1.0 / 3.0);
    EXPECT_EQ(inside.position, middle);
    EXPECT_NEAR(inside.uv.x, uv.x, 1e-12);
    EXPECT_NEAR(inside.uv.y, uv.y, 1e-12);
    double inside_weight = 0;
    for (const auto& influence : inside.influences) inside_weight += influence.weight;
    EXPECT_NEAR(inside_weight, 1, 1e-12);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(std::get<MeshDefinition>(project.object(ids[3])->rig), whole_face);
    EXPECT_FALSE(project.execute(SplitMeshFace{ids[3], 0, whole_face.triangles[0].id, {100, 100}}));
    EXPECT_FALSE(project.execute(SplitMeshFace{ids[3], 0, whole_face.triangles[0].id, whole_face.vertices[0].position}));
    EXPECT_FALSE(project.execute(SplitMeshFace{ids[3], 0, {2, 99}, middle}));
    EXPECT_FALSE(project.execute(SplitMeshFace{ids[3], 7, whole_face.triangles[0].id, middle}));
    // Setup offsets of the corners give the new vertex its share in the same step.
    ASSERT_TRUE(project.execute(UpdateRig{ids[6], FfdVertexDefinition{{2, 1}, {3, 6}}}));
    const auto offset_children = project.children(ids[3]).size();
    ASSERT_TRUE(project.execute(SplitMeshFace{ids[3], 0, whole_face.triangles[0].id, middle}));
    ASSERT_EQ(project.children(ids[3]).size(), offset_children + 1);
    const auto shared = std::get<FfdVertexDefinition>(project.object(project.children(ids[3]).back())->rig);
    EXPECT_EQ(shared.vertex, std::get<MeshDefinition>(project.object(ids[3])->rig).vertices.back().id);
    EXPECT_NEAR(shared.offset.x, 1, 1e-12);
    EXPECT_NEAR(shared.offset.y, 2, 1e-12);
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(project.children(ids[3]).size(), offset_children);
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(project.execute(SplitMeshEdge{ids[3], 0, {2, 1}, {2, 2}}));

    const WarpGrid grid{{0, 0}, {2, 2}, 2, 2};
    const std::vector<ProjectCommand> warps{
        CreateObject{"Outer Warp", ids[3], {}, {}, WarpDefinition{grid}},
        CreateObject{"Child Warp", rig_transaction_ref(0), {}, {}, WarpDefinition{grid}},
        CreateObject{"Outer bottom", rig_transaction_ref(0), {}, {}, WarpPointDefinition{1, 0, {2, 0}}},
        CreateObject{"Outer top", rig_transaction_ref(0), {}, {}, WarpPointDefinition{1, 1, {2, 0}}},
        CreateObject{"Child bottom left", rig_transaction_ref(1), {}, {}, WarpPointDefinition{0, 0, {1, 0}}},
        CreateObject{"Child bottom right", rig_transaction_ref(1), {}, {}, WarpPointDefinition{1, 0, {1, 0}}},
        CreateObject{"Child top left", rig_transaction_ref(1), {}, {}, WarpPointDefinition{0, 1, {1, 0}}},
        CreateObject{"Child top right", rig_transaction_ref(1), {}, {}, WarpPointDefinition{1, 1, {1, 0}}}};
    const auto warp_ids = project.execute(warps);
    ASSERT_TRUE(warp_ids) << warp_ids.error().detail;
    const auto& outer = warp_ids->created_objects[0];
    const auto& child = warp_ids->created_objects[1];
    EXPECT_FALSE(project.execute(ReparentObject{outer, child}));
    auto resized = WarpDefinition{grid};
    resized.grid.columns = 3;
    EXPECT_FALSE(project.execute(UpdateRig{outer, resized}));
    const auto warped = compile_rig(project, ids[0]);
    ASSERT_TRUE(warped);
    const RigPose warped_pose(*warped);
    ASSERT_EQ(warped_pose.meshes().size(), 1U);
    EXPECT_EQ(warped_pose.mesh_positions(ids[4])[0], (Vector2{3, 0}));
    auto incremental = warped_pose;
    auto exhaustive = warped_pose;
    std::mt19937 warp_random(191);
    std::map<ObjectId, Vector2> preview;
    for (int frame = 0; frame < 128; ++frame) {
        const bool child_changed = frame % 2 != 0;
        const auto point = warp_ids->created_objects[child_changed ? 4 : 2];
        preview[point] = {static_cast<double>(frame + 1) / 256, static_cast<double>(warp_random() % 64) / 256};
        incremental.preview_warp_points(preview);
        exhaustive.preview_warp_points(preview);
        incremental.evaluate();
        exhaustive.reevaluate_full();
        EXPECT_TRUE(std::ranges::equal(incremental.mesh_positions(ids[4]), exhaustive.mesh_positions(ids[4])));
        const auto stages = incremental.recomputed_warp_stages();
        ASSERT_EQ(stages.size(), child_changed ? 2U : 1U);
        EXPECT_EQ(stages.back(), (std::pair{ids[4], outer}));
        if (child_changed)
            EXPECT_EQ(stages.front(), (std::pair{ids[4], child}));
    }
    const RigPose::WarpCellPreview temporary_cell{{{outer, 0}, {2, 3}}};
    incremental.preview_warp_points(preview, temporary_cell);
    exhaustive.preview_warp_points(preview, temporary_cell);
    incremental.evaluate();
    exhaustive.reevaluate_full();
    EXPECT_TRUE(std::ranges::equal(incremental.mesh_positions(ids[4]), exhaustive.mesh_positions(ids[4])));
    ASSERT_EQ(incremental.recomputed_warp_stages().size(), 1U);
    EXPECT_EQ(incremental.recomputed_warp_stages().front(), (std::pair{ids[4], outer}));
    incremental.preview_warp_points(preview);
    incremental.evaluate();
    ASSERT_TRUE(incremental.override_bone(ids[1], {{}, {2, 0}}));
    incremental.evaluate();
    EXPECT_EQ(incremental.recomputed_meshes(), 1U);
    EXPECT_TRUE(incremental.recomputed_warp_stages().empty());
    ASSERT_EQ(incremental.recomputed_stack_stages().size(), 1U);
    EXPECT_EQ(incremental.recomputed_stack_stages().front().kind, DeformerKind::skinning);


    auto shared_skin = std::get<SkinDefinition>(project.object(ids[5])->rig);
    shared_skin.entries.push_back({rig_transaction_ref(1), "secondary", rig_transaction_ref(2)});
    const auto target_mesh = std::get<MeshDefinition>(project.object(ids[3])->rig);
    const std::vector<ProjectCommand> shared_warp{
        CreateObject{"Shared warp geometry", ids[0], {}, {}, target_mesh},
        CreateObject{"Second slot", ids[1], {}, {}, SlotDefinition{1, "secondary"}},
        CreateObject{"Second attachment", rig_transaction_ref(1), {}, image,
                     MeshAttachmentDefinition{rig_transaction_ref(0)}},
        UpdateRig{ids[5], shared_skin},
        UpdateRig{outer, WarpDefinition{grid, 1, true, {rig_transaction_ref(0)}}}};
    const auto shared_ids = project.execute(shared_warp);
    ASSERT_TRUE(shared_ids) << shared_ids.error().detail;
    const auto linked = compile_rig(project, ids[0]);
    ASSERT_TRUE(linked);
    const RigPose linked_pose(*linked);
    ASSERT_EQ(linked_pose.meshes().size(), 2U);
    EXPECT_EQ(linked_pose.mesh_positions(shared_ids->created_objects[2])[0], (Vector2{2, 0}));
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(project.execute(UpdateRig{outer, WarpDefinition{grid, 1, false}}));
    const auto disabled = compile_rig(project, ids[0]);
    ASSERT_TRUE(disabled);
    const RigPose child_only(*disabled);
    EXPECT_EQ(child_only.mesh_positions(ids[4])[0], (Vector2{2, 0}));

    auto stack_geometry = std::get<MeshDefinition>(project.object(ids[3])->rig);
    stack_geometry.stack = {{1, DeformerKind::skinning, true, 1, {}},
                            {2, DeformerKind::affine, true, 0.5, {{}, {0, 8}}}};
    EXPECT_FALSE(project.execute(UpdateRig{ids[3], stack_geometry}));
    std::ranges::reverse(stack_geometry.stack);
    ASSERT_TRUE(project.execute(UpdateRig{ids[3], stack_geometry}));
    const auto stacked = compile_rig(project, ids[0]);
    ASSERT_TRUE(stacked);
    const RigPose stack_pose(*stacked);
    EXPECT_EQ(stack_pose.mesh_positions(ids[4])[0], (Vector2{1, 4}));
    const auto stages = stack_pose.inspect_mesh_stages(ids[4]);
    ASSERT_TRUE(stages);
    ASSERT_EQ(stages->size(), 2U);
    EXPECT_EQ(stages->front().positions[0], (Vector2{0, 4}));
    EXPECT_FALSE(stages->front().posed_space);
    EXPECT_EQ(stages->back().positions[0], (Vector2{1, 4}));
    EXPECT_TRUE(stages->back().posed_space);

    EXPECT_EQ(std::get<MeshDefinition>(project.object(ids[3])->rig).vertices[0].position, Vector2{});
    const std::array<ProjectCommand, 2> animated_stack{
        CreateObject{"Affine influence", ids[3], {}, {}, StackStrengthDefinition{2}},
        CreateObject{"Stack Strength", {}, {}, {}, AnimationDefinition{ids[0], 48, 24, {},
            {{rig_transaction_ref(0), AnimationChannel::stack_strength, {{1, 0, 0.0}, {2, 48, 1.0}}}}}}};
    const auto stack_ids = project.execute(animated_stack);
    ASSERT_TRUE(stack_ids) << stack_ids.error().detail;
    const auto dynamic_rig = compile_rig(project, ids[0]);
    const auto dynamic_clip = compile_animation(project, stack_ids->created_objects[1]);
    ASSERT_TRUE(dynamic_rig && dynamic_clip);
    RigPose dynamic_pose(*dynamic_rig);
    ASSERT_TRUE(mixer.sample(dynamic_pose, std::array{AnimationLayer{dynamic_clip->get(), 0}}));
    EXPECT_EQ(dynamic_pose.mesh_positions(ids[4])[0], (Vector2{1, 0}));
    ASSERT_TRUE(mixer.sample(dynamic_pose, std::array{AnimationLayer{dynamic_clip->get(), 48}}));
    EXPECT_EQ(dynamic_pose.mesh_positions(ids[4])[0], (Vector2{1, 8}));
    stack_geometry.stack.erase(stack_geometry.stack.begin());
    EXPECT_FALSE(project.execute(UpdateRig{ids[3], stack_geometry}));

    const auto nonlinear_stack = std::get<MeshDefinition>(project.object(ids[3])->rig);
    auto preview_stack = nonlinear_stack;
    preview_stack.stack.insert(preview_stack.stack.begin(), {7, DeformerKind::ffd, true, 1, {}});
    preview_stack.stack.insert(preview_stack.stack.begin() + 1, {8, DeformerKind::warp, true, 0.7, {}});
    const auto reflected = Transform2D::from_components({3, 8}, 0.2, {-1.25, 2}, {0.3, 0});
    const std::vector<ProjectCommand> nonlinear_setup{
        UpdateRig{ids[3], preview_stack}, UpdateRig{outer, WarpDefinition{grid, 0.65, true}},
        UpdateRig{ids[6], FfdVertexDefinition{{2, 1}, {0.31, 0.19}}},
        UpdateTransform{ids[1], reflected}};
    ASSERT_TRUE(project.execute(nonlinear_setup));
    auto preview_definition = compile_rig(project, ids[0]);
    ASSERT_TRUE(preview_definition);
    RigPose gesture_pose(*preview_definition);
    const auto original_positions = std::vector<Vector2>(gesture_pose.mesh_positions(ids[4]).begin(),
                                                          gesture_pose.mesh_positions(ids[4]).end());
    const RigPose::RestPositions rest_changes{{{2, 1}, {-0.125, 0.1}}, {{2, 3}, {0.05, 2.125}}};
    const auto revision_before_preview = project.revision();
    gesture_pose.preview_mesh_rest(ids[3], rest_changes);
    gesture_pose.evaluate();
    EXPECT_EQ(project.revision(), revision_before_preview);
    EXPECT_FALSE(std::ranges::equal(gesture_pose.mesh_positions(ids[4]), original_positions));
    const auto positions_before_commit = std::vector<Vector2>(gesture_pose.mesh_positions(ids[4]).begin(),
                                                              gesture_pose.mesh_positions(ids[4]).end());
    gesture_pose.preview_mesh_rest({}, {});
    gesture_pose.evaluate();
    EXPECT_TRUE(std::ranges::equal(gesture_pose.mesh_positions(ids[4]), original_positions));
    // A previewed placement of the attachment equals the committed one.
    const auto placed = project.object(ids[4])->local * Transform2D::from_components({5, -3}, 0.4, {1.5, 0.75});
    gesture_pose.preview_mesh_placements({{ids[4], placed}});
    gesture_pose.evaluate();
    const auto placed_positions = std::vector<Vector2>(gesture_pose.mesh_positions(ids[4]).begin(),
                                                       gesture_pose.mesh_positions(ids[4]).end());
    gesture_pose.preview_mesh_placements({});
    gesture_pose.evaluate();
    EXPECT_TRUE(std::ranges::equal(gesture_pose.mesh_positions(ids[4]), original_positions));
    ASSERT_TRUE(project.execute(UpdateTransform{ids[4], placed}));
    const auto placed_definition = compile_rig(project, ids[0]);
    ASSERT_TRUE(placed_definition);
    EXPECT_TRUE(std::ranges::equal(RigPose(*placed_definition).mesh_positions(ids[4]), placed_positions));
    EXPECT_FALSE(std::ranges::equal(placed_positions, original_positions));
    ASSERT_TRUE(project.undo());
    const auto revision_before_edit = project.revision();
    EditMeshVertices rest_edit{ids[3], preview_stack.topology_revision, {}};
    for (const auto& [vertex, position] : rest_changes)
        rest_edit.edits.push_back({vertex, position, {}, {}});
    ASSERT_TRUE(project.execute(rest_edit));
    ASSERT_EQ(project.revision(), revision_before_edit + 1);
    auto committed_definition = compile_rig(project, ids[0]);
    ASSERT_TRUE(committed_definition);
    const RigPose committed_pose(*committed_definition);
    ASSERT_EQ(committed_pose.mesh_positions(ids[4]).size(), positions_before_commit.size());
    for (std::size_t vertex = 0; vertex < positions_before_commit.size(); ++vertex) {
        EXPECT_NEAR(committed_pose.mesh_positions(ids[4])[vertex].x, positions_before_commit[vertex].x, 1e-10);
        EXPECT_NEAR(committed_pose.mesh_positions(ids[4])[vertex].y, positions_before_commit[vertex].y, 1e-10);
    }
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(project.redo());
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(project.undo());

    const auto with_stack = ProjectFormat::encode(project).value();
    const auto restored = ProjectFormat::decode(with_stack);
    ASSERT_TRUE(restored);
    EXPECT_EQ(ProjectFormat::encode(**restored).value(), with_stack);

    const auto before_rejected_removal = project.revision();
    const auto editable = std::get<MeshDefinition>(project.object(ids[3])->rig);
    const auto incompatible = project.execute(RemoveMeshElements{ids[3], editable.topology_revision, {{2, 1}}, {}});
    ASSERT_FALSE(incompatible);
    EXPECT_EQ(incompatible.error().code, ProjectErrorCode::invalid_reference);
    EXPECT_EQ(project.revision(), before_rejected_removal);
    ASSERT_TRUE(project.execute(AddMeshVertex{ids[3], editable.topology_revision, {0.25, 0.5}, {0.1, 0.2}}));
    const auto added_geometry = std::get<MeshDefinition>(project.object(ids[3])->rig);
    const auto created_vertex = added_geometry.vertices.back().id;
    ASSERT_TRUE(project.undo());
    ASSERT_TRUE(project.execute(AddMeshVertex{ids[3], editable.topology_revision, {0.25, 0.5}, {0.1, 0.2}}));
    const auto branch = std::get<MeshDefinition>(project.object(ids[3])->rig);
    EXPECT_NE(branch.vertices.back().id, created_vertex);
    EXPECT_NE(branch.topology_revision, added_geometry.topology_revision);
    ASSERT_TRUE(project.execute(RemoveMeshElements{ids[3], branch.topology_revision, {branch.vertices.back().id}, {}}));

    const auto duplicate = project.execute(DuplicateRig{ids[0], "Duplicate"});
    ASSERT_TRUE(duplicate) << duplicate.error().detail;
    const auto copied = compile_rig(project, duplicate->created_objects.front());
    ASSERT_TRUE(copied);
    const RigPose duplicate_pose(*copied);
    ASSERT_EQ(duplicate_pose.meshes().size(), 1U);
    EXPECT_NE(duplicate_pose.meshes().front().definition, first.meshes().front().definition);
}

TEST(RigFormat, ControlsDriveIndependentPosesAndRejectCycles) {
    Project project;
    const auto image = project.execute(RegisterAsset{"parts/control.png", {}})->created_assets.front();
    const auto first = rig_transaction_ref(2);
    const auto second = rig_transaction_ref(3);
    const std::vector<ProjectCommand> commands{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"HeadTurn", rig_transaction_ref(0), {}, {},
                     ControlDefinition{ControlValueKind::scalar, 0.5, -1, 1, true, "Head turn", "", "Face", 1}},
        CreateObject{"Secondary", rig_transaction_ref(0), {}, {}, ControlDefinition{}},
        CreateObject{"Response", rig_transaction_ref(0), {}, {},
                     DriveDefinition{first, second, AnimationChannel::control_value,
                                     {{-1, -1}, {1, 1}}, DriveCombination::override_value, ResponseInterpolation::smooth}},
        CreateObject{"Move X", rig_transaction_ref(0), {}, {},
                     DriveDefinition{second, rig_transaction_ref(1), AnimationChannel::translation_x,
                                     {{-1, -10}, {1, 10}}}},
        CreateObject{"Move Y", rig_transaction_ref(0), {}, {},
                     DriveDefinition{first, rig_transaction_ref(1), AnimationChannel::translation_y,
                                     {{-1, -4}, {1, 4}}}},
        CreateObject{"Clip", {}, {}, {}, AnimationDefinition{rig_transaction_ref(0), 48, 24, {},
            {{first, AnimationChannel::control_value, {{1, 0, 0.0}, {2, 48, 1.0}}},
             {rig_transaction_ref(1), AnimationChannel::translation_x, {{3, 0, 0.0}, {4, 48, 2.0}}}}}},
        CreateObject{"Slot", rig_transaction_ref(1), {}, {}, SlotDefinition{0, "a"}},
        CreateObject{"Rest", rig_transaction_ref(8), {}, image, RegionDefinition{}},
        CreateObject{"Turn", rig_transaction_ref(8), {}, image, RegionDefinition{}},
        CreateObject{"Skin", rig_transaction_ref(0), {}, {},
                     SkinDefinition{true, {{rig_transaction_ref(8), "a", rig_transaction_ref(9)},
                                           {rig_transaction_ref(8), "b", rig_transaction_ref(10)}}}},
        CreateObject{"Constraint", rig_transaction_ref(0), {}, {},
                     ConstraintDefinition{.kind = ConstraintKind::aim, .bone = rig_transaction_ref(1), .mix = 0}},
        CreateObject{"Reinforce Y", rig_transaction_ref(0), {}, {},
                     DriveDefinition{second, rig_transaction_ref(1), AnimationChannel::translation_y,
                                     {{-1, -2}, {1, 2}}}},
        CreateObject{"Select attachment", rig_transaction_ref(0), {}, {},
                     DriveDefinition{first, rig_transaction_ref(8), AnimationChannel::attachment,
                       {{-1, 0}, {0, 1}}, DriveCombination::override_value, ResponseInterpolation::stepped,
                       1, 0, true, {"a", "b"}}},
        CreateObject{"Tint alpha", rig_transaction_ref(0), {}, {},
                     DriveDefinition{first, rig_transaction_ref(8), AnimationChannel::tint_a,
                                     {{-1, 0.25}, {1, 0.75}}, DriveCombination::override_value}},
        CreateObject{"Target X", rig_transaction_ref(0), {}, {},
                     DriveDefinition{first, rig_transaction_ref(12), AnimationChannel::constraint_x,
                                     {{-1, -5}, {1, 5}}, DriveCombination::override_value}}};
    const auto created = project.execute(commands);
    ASSERT_TRUE(created) << created.error().detail;
    const auto& ids = created->created_objects;
    const auto serialized = ProjectFormat::encode(project).value();
    const auto reopened = ProjectFormat::decode(serialized);
    ASSERT_TRUE(reopened);
    const auto rig = compile_rig(**reopened, ids[0]);
    ASSERT_TRUE(rig);
    RigPose pose(*rig), independent(*rig);
    EXPECT_EQ(pose.recomputed_drive_curves(), 7U);
    pose.evaluate();
    EXPECT_EQ(pose.recomputed_drive_curves(), 0U);
    EXPECT_EQ(pose.control_value(ids[2]), 0.5);
    EXPECT_EQ(pose.control_value(ids[3]), 0.6875);
    EXPECT_EQ(pose.world()[0].translation, (Vector2{6.875, 3.375}));
    ASSERT_TRUE(independent.override_control(ids[2], -1.0));
    independent.evaluate();
    EXPECT_EQ(independent.world()[0].translation, (Vector2{-10, -6}));
    EXPECT_EQ(pose.world()[0].translation, (Vector2{6.875, 3.375}));
    const auto clip = compile_animation(**reopened, ids[7]);
    ASSERT_TRUE(clip);
    AnimationMixer mixer;
    ASSERT_TRUE(mixer.sample(pose, std::array{AnimationLayer{clip->get(), 48}}));
    EXPECT_EQ(pose.world()[0].translation, (Vector2{12, 6}));

    ASSERT_EQ(pose.regions().size(), 1U);
    ASSERT_EQ(independent.regions().size(), 1U);
    EXPECT_EQ(pose.regions()[0].id, ids[10]);
    EXPECT_EQ(independent.regions()[0].id, ids[9]);
    EXPECT_EQ(pose.regions()[0].material.tint[3], 0.75);
    EXPECT_EQ(independent.regions()[0].material.tint[3], 0.25);
    EXPECT_EQ(pose.animated_position(ids[12]), (Vector2{5, 0}));

    RigPose randomized(*rig), reference(*rig);
    std::mt19937 control_random(261);
    for (unsigned frame = 0; frame < 128; ++frame) {
        const auto tick = static_cast<AnimationTick>(control_random() % 49);
        const auto value = static_cast<double>(control_random() % 256) / 128 - 1;
        const auto first_override = frame % 3 ? std::optional{value} : std::nullopt;
        const auto second_override = frame % 4 ? std::nullopt : std::optional{-value};
        ASSERT_TRUE(randomized.override_control(ids[2], first_override));
        ASSERT_TRUE(reference.override_control(ids[2], first_override));
        ASSERT_TRUE(randomized.override_control(ids[3], second_override));
        ASSERT_TRUE(reference.override_control(ids[3], second_override));
        const std::array layers{AnimationLayer{clip->get(), tick}};
        ASSERT_TRUE(mixer.sample(randomized, layers));
        ASSERT_TRUE(mixer.sample(reference, layers));
        reference.reevaluate_full();
        EXPECT_TRUE(std::ranges::equal(randomized.world(), reference.world()));
        EXPECT_EQ(randomized.control_value(ids[3]), reference.control_value(ids[3]));
        ASSERT_EQ(randomized.regions().size(), reference.regions().size());
        EXPECT_EQ(randomized.regions()[0].id, reference.regions()[0].id);
        EXPECT_EQ(randomized.regions()[0].material.tint, reference.regions()[0].material.tint);
    }
    randomized.evaluate();
    EXPECT_TRUE(randomized.recomputed_driven_properties().empty());
    const auto revision = project.revision();
    const auto rejected = project.execute(CreateObject{"Reverse", ids[0], {}, {},
        DriveDefinition{ids[3], ids[2], AnimationChannel::control_value, {{0, 0}}}});
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code, ProjectErrorCode::cycle);
    EXPECT_EQ(project.revision(), revision);
    ASSERT_TRUE(project.execute(RenameObject{ids[2], "Renamed"}));
    EXPECT_TRUE(compile_animation(project, ids[7]));
    EXPECT_EQ(ProjectFormat::encode(**reopened).value(), serialized);
}

TEST(RigFormat, VersionOneRemainsCompatibleAndVersionTwoRoundTrips) {
    Project p;
    const auto initial = ProjectFormat::encode(p).value();
    EXPECT_NE(initial.find("\"version\": 1"), std::string::npos);
    EXPECT_TRUE(ProjectFormat::decode(initial));
    const auto asset = p.execute(RegisterAsset{"parts/arm.png", {}})->created_assets.front();
    const std::vector<ProjectCommand> group{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone",
                     rig_transaction_ref(0),
                     {{}, {3, 9}},
                     {},
                     BoneDefinition{20, Inheritance::translation_only}},
        CreateObject{"Slot", rig_transaction_ref(1), {}, {}, SlotDefinition{7, "key"}},
        CreateObject{"Region", rig_transaction_ref(2), {}, {asset}, RegionDefinition{}},
        CreateObject{"Skin",
                     rig_transaction_ref(0),
                     {},
                     {},
                     SkinDefinition{true, {{rig_transaction_ref(2), "key", rig_transaction_ref(3)}}}}};
    const auto receipt = p.execute(group);
    ASSERT_TRUE(receipt);
    const auto ids = receipt->created_objects;
    const auto serialized = ProjectFormat::encode(p).value();
    EXPECT_NE(serialized.find("\"version\": 2"), std::string::npos);
    auto decoded = ProjectFormat::decode(serialized);
    ASSERT_TRUE(decoded);
    EXPECT_EQ((*decoded)->traversal(), p.traversal());
    EXPECT_EQ(ProjectFormat::encode(**decoded).value(), serialized);
    RigPose pose(compile_rig(**decoded, ids[0]).value());
    ASSERT_EQ(pose.regions().size(), 1U);
    EXPECT_EQ(pose.regions()[0].id, ids[3]);
    const auto conversion = mesh_from_region(p, ids[3]);
    ASSERT_TRUE(conversion);
    const auto replacement = p.execute(*conversion);
    ASSERT_TRUE(replacement) << replacement.error().detail;
    const auto mesh_id = replacement->created_objects.front();
    const auto attachment_id = replacement->created_objects.back();
    const auto converted = compile_rig(p, ids[0]);
    ASSERT_TRUE(converted);
    const RigPose mesh_pose(*converted);
    ASSERT_EQ(mesh_pose.meshes().size(), 1U);
    const auto original_point = pose.regions()[0].world.local_to_world({-32, -32});
    EXPECT_EQ(mesh_pose.mesh_positions(attachment_id)[0], original_point);
    const auto rest_revision = p.revision();
    const auto rest_mesh = p.object(mesh_id);
    const auto crossing = p.execute(EditMeshVertices{mesh_id, 0, {{{1, 4}, Vector2{16, -16}, {}, {}}}});
    EXPECT_FALSE(crossing);
    EXPECT_EQ(p.revision(), rest_revision);
    EXPECT_EQ(p.object(mesh_id), rest_mesh);
    const auto old_faces = std::get<MeshDefinition>(p.object(mesh_id)->rig).triangles;
    ASSERT_TRUE(p.execute(FlipMeshEdge{mesh_id, 0, {1, 1}, {1, 3}}));
    const auto new_geometry = std::get<MeshDefinition>(p.object(mesh_id)->rig);
    EXPECT_NE(new_geometry.triangles, old_faces);
    EXPECT_EQ(new_geometry.triangles[0].id, old_faces[0].id);
    EXPECT_FALSE(p.execute(FlipMeshEdge{mesh_id, 0, {1, 2}, {1, 4}}));
    ASSERT_TRUE(p.undo());
    EXPECT_EQ(std::get<MeshDefinition>(p.object(mesh_id)->rig).triangles, old_faces);
    auto malformed = serialized;
    const auto marker = malformed.find("\"length\": 20.0");
    ASSERT_NE(marker, std::string::npos);
    malformed.replace(marker, 14, "\"length\": -1.0");
    EXPECT_FALSE(ProjectFormat::decode(malformed));
}
} // namespace
} // namespace foundation

namespace foundation {
namespace {
TEST(SharedRig, HierarchyCopiesRemapSelectedRigLinksAndRetainExternalReferences) {
    Project project;
    const auto setup = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Root", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"Linked", {}, {}, {}, CharacterDefinition{rig_transaction_ref(0), {}, {}}},
        CreateObject{"Clip", {}, {}, {}, AnimationDefinition{
            .rig = rig_transaction_ref(0), .duration = 48000,
            .tracks = {{rig_transaction_ref(1), AnimationChannel::translation_x, {{1, 0, 0.0}}}}}},
    });
    ASSERT_TRUE(setup);
    const auto& ids = setup->created_objects;
    auto character = std::get<CharacterDefinition>(project.object(ids[2])->rig);
    character.bones[ids[1]].setup = Transform2D{{}, {3, 5}};
    ASSERT_TRUE(project.execute(UpdateRig{ids[2], character}));
    const auto linked = project.execute(DuplicateHierarchy{{ids[2]}});
    ASSERT_TRUE(linked);
    EXPECT_EQ(std::get<CharacterDefinition>(project.object(linked->created_objects[0])->rig), character);
    const auto revision = project.revision();
    EXPECT_FALSE(project.execute(DuplicateHierarchy{{ids[0], ids[1]}}));
    EXPECT_EQ(project.revision(), revision);
    const auto copied = project.execute(DuplicateHierarchy{{ids[0], ids[2], ids[3]}});
    ASSERT_TRUE(copied);
    ASSERT_EQ(copied->created_objects.size(), 4);
    const auto& created = copied->created_objects;
    const auto clone = std::get<CharacterDefinition>(project.object(created[1])->rig);
    EXPECT_EQ(clone.skeleton, created[0]);
    EXPECT_EQ(clone.bones.at(created[3]).setup, character.bones.at(ids[1]).setup);
    const auto animation = std::get<AnimationDefinition>(project.object(created[2])->rig);
    EXPECT_EQ(animation.rig, created[0]);
    EXPECT_EQ(animation.tracks[0].target, created[3]);
    EXPECT_EQ(project.object(created[3])->parent, created[0]);
    EXPECT_EQ(std::get<CharacterDefinition>(project.object(ids[2])->rig), character);
    EXPECT_FALSE(project.execute(DeleteObject{created[3]}));
    ASSERT_TRUE(project.undo());
    for (const auto id : created) EXPECT_FALSE(project.object(id));
    ASSERT_TRUE(project.redo());
    for (const auto id : created) EXPECT_TRUE(project.object(id));
    const auto encoded = ProjectFormat::encode(project);
    ASSERT_TRUE(encoded);
    const auto reopened = ProjectFormat::decode(*encoded);
    ASSERT_TRUE(reopened);
    EXPECT_EQ(ProjectFormat::encode(**reopened).value(), *encoded);
}

TEST(SharedRig, CopiedLimbsKeepTheirArtworkInEverySkin) {
    Project project;
    const auto setup = project.execute(std::vector<ProjectCommand>{
        RegisterAsset{"arm.png", {}},
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Arm", rig_transaction_ref(1), {}, {}, BoneDefinition{}},
        CreateObject{"Arm slot", rig_transaction_ref(2), {}, {}, SlotDefinition{.key = "arm"}},
    });
    ASSERT_TRUE(setup);
    const auto image = project.asset_ids().front();
    const auto rig = setup->created_objects[0], arm = setup->created_objects[1], slot = setup->created_objects[2];
    const auto region = project.execute(CreateObject{"Arm image", slot, {}, image, RegionDefinition{.dimensions = {4, 4}}});
    ASSERT_TRUE(region);
    const auto art = region->created_objects.front();
    const auto skins = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Default", rig, {}, {}, SkinDefinition{true, {{slot, "arm", art}}}},
        CreateObject{"Armor", rig, {}, {}, SkinDefinition{false, {{slot, "arm", art}}, {arm}}},
    });
    ASSERT_TRUE(skins);
    const auto shared = skins->created_objects[0], armor = skins->created_objects[1];
    const auto before = std::get<SkinDefinition>(project.object(armor)->rig);

    const auto copied = project.execute(DuplicateHierarchy{{arm}, "Arm Back"});
    ASSERT_TRUE(copied);
    const auto new_arm = copied->created_objects.front();
    const auto new_slot = project.children(new_arm).front();
    const auto new_art = project.children(new_slot).front();
    const SkinEntry entry{new_slot, "arm", new_art};
    const auto in = [&](ObjectId skin) { return std::get<SkinDefinition>(project.object(skin)->rig); };
    ASSERT_EQ(in(shared).entries.size(), 2);
    EXPECT_EQ(in(shared).entries.back(), entry);
    ASSERT_EQ(in(armor).entries.size(), 2);
    EXPECT_EQ(in(armor).entries.back(), entry);
    EXPECT_EQ(in(armor).bones, (std::vector{arm, new_arm}));
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(in(armor), before);
    EXPECT_EQ(in(shared).entries.size(), 1);
    ASSERT_TRUE(project.redo());
    EXPECT_EQ(in(shared).entries.back(), entry);
    // Copying artwork and its skin together leaves both skins complete.
    const auto both = project.execute(DuplicateHierarchy{{arm, armor}});
    ASSERT_TRUE(both);
    EXPECT_EQ(in(armor).entries.size(), 3);
    const auto encoded = ProjectFormat::encode(project);
    ASSERT_TRUE(encoded);
    ASSERT_TRUE(ProjectFormat::decode(*encoded));
}

TEST(SharedRig, CopiedBonesGetTheirOwnNames) {
    Project project;
    const auto setup = project.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Arm", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"Finger 2", rig_transaction_ref(1), {}, {}, BoneDefinition{}},
        CreateObject{"Hand", rig_transaction_ref(1), {}, {}, SlotDefinition{.key = "hand"}},
    });
    ASSERT_TRUE(setup);
    const auto arm = setup->created_objects[1];
    const auto names = [&](ObjectId bone) {
        std::vector<std::string> found{project.object(bone)->name};
        for (const auto id : project.children(bone)) found.push_back(project.object(id)->name);
        return found;
    };
    const auto copy = [&](std::optional<std::string> name) {
        const auto result = project.execute(DuplicateHierarchy{{arm}, std::move(name)});
        return result ? names(result->created_objects.front()) : std::vector<std::string>{};
    };
    EXPECT_EQ(copy({}), (std::vector<std::string>{"Arm Copy", "Finger 3", "Hand 2"}));
    EXPECT_EQ(copy({}), (std::vector<std::string>{"Arm Copy 2", "Finger 4", "Hand 3"}));
    // A name that the caller gives stays as it is.
    EXPECT_EQ(copy("Arm"), (std::vector<std::string>{"Arm", "Finger 5", "Hand 4"}));
    EXPECT_EQ(names(arm), (std::vector<std::string>{"Arm", "Finger 2", "Hand"}));
    ASSERT_TRUE(project.undo());
    EXPECT_EQ(copy({}), (std::vector<std::string>{"Arm Copy 3", "Finger 5", "Hand 4"}));
}

TEST(SharedRig, LinksShareDefinitionsAndMakeUniqueBakesOverrides) {
    Project project;
    const std::vector<ProjectCommand> edits{
        CreateObject{"Master", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Custom pivot", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"A", {}, {}, {}, CharacterDefinition{rig_transaction_ref(0), {}, {}}},
        CreateObject{"B", {}, {}, {}, CharacterDefinition{rig_transaction_ref(0), {}, {}}},
    };
    const auto created = project.execute(edits);
    ASSERT_TRUE(created);
    const auto& ids = created->created_objects;
    CharacterRigCache cache;
    const auto a = cache.resolve(project, ids[2]).value();
    const auto b = cache.resolve(project, ids[3]).value();
    EXPECT_EQ(a.definition, b.definition);
    RigPose first(a.definition), second(b.definition);
    ASSERT_TRUE(first.override_bone(ids[1], {{}, {3, 2}}));
    first.evaluate();
    EXPECT_NE(first.world().front(), second.world().front());

    EXPECT_FALSE(first.commit_overrides(project));
    EXPECT_EQ(project.rig_dependents(ids[0]), (std::vector{ids[2], ids[3]}));
    const auto source_stamp = project.rig_revision(ids[0]);
    ASSERT_TRUE(project.execute(RenameObject{ids[2], "Renamed character"}));
    EXPECT_EQ(project.rig_revision(ids[0]), source_stamp);
    EXPECT_EQ(cache.resolve(project, ids[2])->definition, a.definition);
    std::vector<ObjectId> changed_rigs;
    const auto subscription =
        project.subscribe([&](const ProjectChange& event) { changed_rigs = event.changed_rigs; });
    ASSERT_TRUE(project.execute(RenameObject{ids[1], "Renamed base pivot"}));
    EXPECT_EQ(changed_rigs, std::vector{ids[0]});
    EXPECT_NE(project.rig_revision(ids[0]), source_stamp);
    EXPECT_NE(cache.resolve(project, ids[2])->definition, a.definition);
    EXPECT_EQ(a.definition->bones().front().name, "Custom pivot");
    auto authoring = std::get<CharacterDefinition>(project.object(ids[2])->rig);
    authoring.bones[ids[1]] = {Transform2D{{}, {7, 8}}, 12};
    ASSERT_TRUE(project.execute(UpdateRig{ids[2], authoring}));
    const auto original_revision = project.revision();
    EXPECT_FALSE(project.execute(DeleteObject{ids[1]}));
    EXPECT_EQ(project.revision(), original_revision);
    const auto resolved = cache.resolve(project, ids[2]).value();
    EXPECT_EQ(resolved.definition->bones().front().definition.length, 12);
    EXPECT_EQ(resolved.definition->bones().front().setup.translation, (Vector2{7, 8}));
    EXPECT_EQ(a.definition->bones().front().definition.length, 40);
    ASSERT_TRUE(project.execute(MakeUnique{ids[2], "Unique"}));
    const auto unique = cache.resolve(project, ids[2]).value();
    EXPECT_NE(unique.definition->bones().front().id, ids[1]);
    EXPECT_EQ(unique.definition->bones().front().setup, resolved.definition->bones().front().setup);
    EXPECT_TRUE(project.undo());
    EXPECT_EQ(std::get<CharacterDefinition>(project.object(ids[2])->rig), authoring);
    EXPECT_TRUE(project.redo());
    EXPECT_EQ(cache.resolve(project, ids[2])->definition->bones().front().id,
              unique.definition->bones().front().id);
    const auto other = project.execute(DuplicateRig{ids[0], "Copied rig"});
    ASSERT_TRUE(other);
    const auto copy_root = other->created_objects.front();
    EXPECT_NE(copy_root, ids[0]);
    EXPECT_NE(compile_rig(project, copy_root).value()->bones().front().id, ids[1]);
    ASSERT_TRUE(project.execute(UpdateTransform{ids[1], {{}, {80, 90}}}));
    EXPECT_EQ(cache.resolve(project, ids[2])->definition->bones().front().setup,
              unique.definition->bones().front().setup);
    auto reset = std::get<CharacterDefinition>(project.object(ids[3])->rig);
    reset.bones[ids[1]] = {std::nullopt, 11};
    ASSERT_TRUE(project.execute(UpdateRig{ids[3], reset}));
    EXPECT_EQ(cache.resolve(project, ids[3])->definition->bones().front().definition.length, 11);
    reset.bones.clear();
    ASSERT_TRUE(project.execute(UpdateRig{ids[3], reset}));
    EXPECT_EQ(cache.resolve(project, ids[3])->definition->bones().front().definition.length, 40);
    const auto json = ProjectFormat::encode(project).value();
    EXPECT_NE(json.find("\"version\": 3"), std::string::npos);
    auto loaded = ProjectFormat::decode(json);
    ASSERT_TRUE(loaded);
    EXPECT_EQ(ProjectFormat::encode(**loaded).value(), json);
    EXPECT_TRUE((*loaded)->validate());
}
} // namespace
} // namespace foundation

namespace foundation {
namespace {
TEST(AnimationFormat, VersionFourRoundTrips) {
    Project project;
    AnimationDefinition clip{rig_transaction_ref(0), 12000, 24};
    clip.tracks = {{rig_transaction_ref(1), AnimationChannel::rotation, {{1, 0, 1.0}, {2, 12000, 2.0}}}};
    clip.events = {{3, 12000, "Contact", true}};
    ASSERT_TRUE(project.execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"Repeat", {}, {}, {}, clip},
    }));
    const auto json = ProjectFormat::encode(project).value();
    EXPECT_NE(json.find("\"version\": 4"), std::string::npos);
    const auto decoded = ProjectFormat::decode(json);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(ProjectFormat::encode(**decoded).value(), json);
}
} // namespace
} // namespace foundation

namespace foundation {
namespace {

TEST(RigFormat, FfdReflectedStackIndependentOracle) {
    Project project;
    const auto asset = project.execute(RegisterAsset{"parts/ffd.png", {}});
    ASSERT_TRUE(asset);
    const auto bone = rig_transaction_ref(1);
    MeshDefinition mesh;
    mesh.vertices = {{{2, 1}, {0, 0}, {0, 0}, {{bone, 1}}},
                     {{2, 2}, {8, 0}, {1, 0}, {{bone, 1}}},
                     {{2, 3}, {0, 8}, {0, 1}, {{bone, 1}}}};
    mesh.triangles = {{{3, 1}, {{{2, 1}, {2, 2}, {2, 3}}}}};
    mesh.bones = {{bone, {}}};
    mesh.stack = {{1, DeformerKind::ffd, true, 1, {}},
                  {2, DeformerKind::affine, true, 1, {{-2, 0, 0, 3}, {10, 20}}},
                  {3, DeformerKind::skinning, true, 1, {}}};
    const auto created = project.execute(std::vector<ProjectCommand>{
        CreateObject{"FFD Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Bone", rig_transaction_ref(0), {}, {}, BoneDefinition{}},
        CreateObject{"Slot", bone, {}, {}, SlotDefinition{0, "mesh"}},
        CreateObject{"Mesh", rig_transaction_ref(0), {}, {}, mesh},
        CreateObject{"Attachment", rig_transaction_ref(2), {}, asset->created_assets.front(),
                     MeshAttachmentDefinition{rig_transaction_ref(3)}},
        CreateObject{"Skin", rig_transaction_ref(0), {}, {},
                     SkinDefinition{true, {{rig_transaction_ref(2), "mesh", rig_transaction_ref(4)}}}},
        CreateObject{"First FFD", rig_transaction_ref(3), {}, {}, FfdVertexDefinition{{2, 1}, {1, 2}}},
        CreateObject{"Second FFD", rig_transaction_ref(3), {}, {}, FfdVertexDefinition{{2, 2}, {-1, 1}}},
        CreateObject{"FFD Clip", {}, {}, {}, AnimationDefinition{rig_transaction_ref(0), 48, 24, {},
            {{rig_transaction_ref(6), AnimationChannel::ffd_x, {{1, 0, 1.0}, {2, 48, 3.0}}},
             {rig_transaction_ref(6), AnimationChannel::ffd_y, {{3, 0, 2.0}, {4, 48, 1.0}}},
             {rig_transaction_ref(7), AnimationChannel::ffd_x, {{5, 0, -1.0}, {6, 48, 1.0}}},
             {rig_transaction_ref(7), AnimationChannel::ffd_y, {{7, 0, 1.0}, {8, 48, 0.0}}}}}}});
    ASSERT_TRUE(created) << created.error().detail;
    const auto& ids = created->created_objects;
    const auto definition = compile_rig(project, ids[0]);
    ASSERT_TRUE(definition);
    RigPose pose(*definition);
    const auto before = ProjectFormat::encode(project);
    ASSERT_TRUE(before);
    const auto stages = pose.inspect_mesh_stages(ids[4]);
    ASSERT_TRUE(stages);
    ASSERT_EQ(stages->size(), 3U);
    const std::array offset_positions{Vector2{1, 2}, Vector2{7, 1}, Vector2{0, 8}};
    const std::array final_positions{Vector2{8, 26}, Vector2{-4, 23}, Vector2{10, 44}};
    EXPECT_TRUE(std::ranges::equal(stages->at(0).positions, offset_positions));
    EXPECT_TRUE(std::ranges::equal(stages->at(1).positions, final_positions));
    EXPECT_TRUE(std::ranges::equal(pose.mesh_positions(ids[4]), final_positions));

    // An offset delta (2, -1) contributes (-4, -3) before identity skinning.
    pose.preview_ffd_points({{ids[6], {3, 1}}, {ids[7], {1, 0}}});
    pose.evaluate();
    const std::array preview_positions{Vector2{4, 23}, Vector2{-8, 20}, Vector2{10, 44}};
    EXPECT_TRUE(std::ranges::equal(pose.mesh_positions(ids[4]), preview_positions));
    pose.preview_ffd_points({});
    pose.evaluate();
    EXPECT_TRUE(std::ranges::equal(pose.mesh_positions(ids[4]), final_positions));
    // A vertex without a binding previews like one with a binding.
    pose.preview_ffd_vertices(ids[3], {{{2, 3}, {2, -1}}});
    pose.evaluate();
    const std::array loose_positions{Vector2{8, 26}, Vector2{-4, 23}, Vector2{6, 41}};
    EXPECT_TRUE(std::ranges::equal(pose.mesh_positions(ids[4]), loose_positions));
    {
        const auto copy = ProjectFormat::decode(*before);
        ASSERT_TRUE(copy);
        auto& bound = **copy;
        const auto history = bound.history_usage().undo_entries;
        // One transaction creates the binding and keys it, so one undo removes both.
        ASSERT_TRUE(bound.execute(std::vector<ProjectCommand>{
            CreateObject{"Third FFD", ids[3], {}, {}, FfdVertexDefinition{{2, 3}, {}}},
            EditAnimationKeys{ids[8], {{rig_transaction_ref(0), AnimationChannel::ffd_x, 9, AnimationKey{9, 0, 2.0}},
                                       {rig_transaction_ref(0), AnimationChannel::ffd_y, 10, AnimationKey{10, 0, -1.0}}}}}));
        EXPECT_EQ(bound.history_usage().undo_entries, history + 1);
        const auto rig = compile_rig(bound, ids[0]);
        const auto keyed = compile_animation(bound, ids[8]);
        ASSERT_TRUE(rig);
        ASSERT_TRUE(keyed);
        RigPose animated(*rig);
        AnimationMixer sampler;
        ASSERT_TRUE(sampler.sample(animated, std::array{AnimationLayer{keyed->get(), 0}}));
        EXPECT_TRUE(std::ranges::equal(animated.mesh_positions(ids[4]), loose_positions));
        ASSERT_TRUE(bound.undo());
        EXPECT_EQ(bound.children(ids[3]).size(), project.children(ids[3]).size());
        EXPECT_EQ(bound.object(ids[8]), project.object(ids[8]));
    }
    pose.preview_ffd_vertices({}, {});
    pose.evaluate();
    EXPECT_TRUE(std::ranges::equal(pose.mesh_positions(ids[4]), final_positions));
    const auto restored = ProjectFormat::decode(*before);
    ASSERT_TRUE(restored);
    EXPECT_EQ(ProjectFormat::encode(**restored).value(), *before);
    const auto clip = compile_animation(**restored, ids[8]);
    ASSERT_TRUE(clip);
    AnimationMixer mixer;
    ASSERT_TRUE(mixer.sample(pose, std::array{AnimationLayer{clip->get(), 0}}));
    EXPECT_TRUE(std::ranges::equal(pose.mesh_positions(ids[4]), final_positions));
    ASSERT_TRUE(mixer.sample(pose, std::array{AnimationLayer{clip->get(), 24}}));
    const std::array midpoint{Vector2{6, 24.5}, Vector2{-6, 21.5}, Vector2{10, 44}};
    EXPECT_TRUE(std::ranges::equal(pose.mesh_positions(ids[4]), midpoint));
    ASSERT_TRUE(mixer.sample(pose, std::array{AnimationLayer{clip->get(), 48}}));
    EXPECT_TRUE(std::ranges::equal(pose.mesh_positions(ids[4]), preview_positions));
    const auto after = ProjectFormat::encode(project);
    ASSERT_TRUE(after);
    EXPECT_EQ(*after, *before);
}

} // namespace
} // namespace foundation
