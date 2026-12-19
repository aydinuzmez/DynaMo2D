using System.Collections.Generic;
using System;
using System.Collections;
using DynaMo2D.Runtime;
using UnityEngine;

public sealed class PackagedRigSmoke : MonoBehaviour
{
    public DynamoRigPlayer json;
    public DynamoRigPlayer binary;
    public Camera cameraUnderTest;
    public DynamoRigPlayer[] renderPlayers;
    public Texture2D[] renderFrames;
    public DynamoRigPlayer[] constraintPlayers;
    public DynamoRigPlayer[] constraintPeers;
    public TextAsset[] constraintPoses;
    public DynamoRigPlayer meshJson, meshBinary;
    public DynamoRigPlayer appearanceJson, appearanceBinary, appearanceJsonPeer, appearanceBinaryPeer;
    public TextAsset[] meshPoses;
    public Texture2D[] meshFrames;

    private IEnumerator Start()
    {
        yield return null;
        var target = new RenderTexture(64, 32, 24, RenderTextureFormat.ARGB32);
        var pixels = new Texture2D(64, 32, TextureFormat.RGBA32, false);
        cameraUnderTest.targetTexture = target;
        var timedJson = new List<DynamoRigPlayer.RuntimeEvent>();
        var timedBinary = new List<DynamoRigPlayer.RuntimeEvent>();
        try
        {
            if (json.Asset.ClipCount != 4 || binary.Asset.ClipCount != 4 ||
                json.Asset.GetClip(0).Name != "Motion" || binary.Asset.GetClip(0).DurationTicks != 4800)
                throw new Exception("Unexpected imported clip records.");
            foreach (var rig in new[] { json, binary })
            {
                cameraUnderTest.cullingMask = 1 << rig.gameObject.layer;
                rig.ShowPose();
                CheckFrame(pixels, 32);
                for (int i = 0; i < 3; ++i)
                {
                    rig.Seek(0, i * 2400);
                    CheckFrame(pixels, 24 + 8 * i);
                    Debug.Log($"PRO-070 packaged {rig.name} tick={i * 2400} 256 textured pixels PASS");
                }
                try { rig.Play(-1); throw new Exception("Invalid playback clip was accepted."); }
                catch (ArgumentOutOfRangeException) {}
                if (rig.CurrentTick != 4800) throw new Exception("Invalid playback changed the tick.");
                rig.enabled = false;
                rig.enabled = true;
                rig.Seek(0, 2400);
                CheckFrame(pixels, 32);
            }
            json.Seek(0, 0);
            binary.Seek(0, 4800);
            cameraUnderTest.cullingMask = 1 << json.gameObject.layer;
            CheckFrame(pixels, 24);
            cameraUnderTest.cullingMask = 1 << binary.gameObject.layer;
            CheckFrame(pixels, 40);
            CheckAppearance(appearanceJson, appearanceJsonPeer, pixels);
            CheckAppearance(appearanceBinary, appearanceBinaryPeer, pixels);
            CheckControls(json, binary, pixels);
            CheckControls(binary, json, pixels);
            CheckMix(json, binary, pixels);
            CheckMix(binary, json, pixels);
            CheckRender(pixels);
            CheckConstraints();
            CheckInstanceIsolation();
            CheckMesh(meshJson, pixels);
            CheckMesh(meshBinary, pixels);
            CheckEvents(json, binary);
            CheckEvents(binary, json);
            CheckRuntimeScaling(meshJson.Asset);
            json.Play(0, true);
            binary.Play(1, true);
        }
        catch (Exception error)
        {
            Debug.LogException(error);
            Application.Quit(1);
            yield break;
        }
        yield return new WaitForSecondsRealtime(.2f);
        try
        {
            if (!json.IsPlaying || !binary.IsPlaying || json.CurrentTick < 0 || json.CurrentTick > 4800 ||
                binary.CurrentTick < 1200 || binary.CurrentTick > 3600)
                throw new Exception("Unity Update did not maintain the active loop ranges.");
            json.EventReceived += timedJson.Add;
            binary.EventReceived += timedBinary.Add;
            json.CrossFade(1, 2400);
            binary.CrossFade(1, 2400);
        }
        catch (Exception error)
        {
            Debug.LogException(error);
            Application.Quit(1);
            yield break;
        }
        yield return new WaitForSecondsRealtime(.2f);
        try
        {
            if (json.IsTransitioning || binary.IsTransitioning || json.CurrentClip != 1 || binary.CurrentClip != 1 ||
                json.CurrentTick != 4800 || binary.CurrentTick != 4800)
                throw new Exception("Packaged playback did not reach the final key.");
            cameraUnderTest.cullingMask = 1 << json.gameObject.layer;
            CheckFrame(pixels, 40);
            cameraUnderTest.cullingMask = 1 << binary.gameObject.layer;
            CheckFrame(pixels, 40);
            ExpectEvents(timedJson, 21, 22, 23, 24);
            ExpectEvents(timedBinary, 21, 22, 23, 24);
            Debug.Log("DYNAMO_UNITY_RUNTIME_EVENTS_PASS");
            Debug.Log("DYNAMO_UNITY_PACKAGED_RUNTIME_PASS");
            Debug.Log("DYNAMO_UNITY_SEEK_LOOP_OVERRIDE_PASS");
            Application.Quit(0);
        }
        catch (Exception error)
        {
            Debug.LogException(error);
            Application.Quit(1);
        }
        finally
        {
            cameraUnderTest.targetTexture = null;
            target.Release();
            Destroy(target);
            Destroy(pixels);
        }
    }

    private static void CheckRuntimeScaling(DynamoRigAsset sharedAsset)
    {
        const int warmup = 32, samples = 128;
        const long step = 10;
        var clip = sharedAsset.GetClip(0);
        var expectedTick = clip.LoopStartTick + (warmup + samples) * step;
        if (expectedTick >= clip.LoopEndTick) throw new Exception("Benchmark must fit within the authored loop.");
        var players = new DynamoRigPlayer[32];
        var timings = new long[samples];
        var clock = System.Diagnostics.Stopwatch.StartNew();
        var baseUnity = UnityEngine.Profiling.Profiler.GetTotalAllocatedMemoryLong();
        var baseManaged = GC.GetTotalMemory(false);
        if (baseUnity <= 0 || baseManaged <= 0)
            throw new Exception("Runtime memory counters unavailable.");
        int created = 0;
        try
        {
            foreach (int count in new[] { 1, 8, 32 })
            {
                for (; created < count; ++created)
                {
                    var root = new GameObject($"Benchmark rig {created}") { layer = 31 };
                    players[created] = root.AddComponent<DynamoRigPlayer>();
                    players[created].Asset = sharedAsset;
                }
                for (int index = 0; index < count; ++index) players[index].Play(0, true);
                for (int frame = 0; frame < warmup; ++frame)
                    for (int index = 0; index < count; ++index) players[index].AdvanceTicks(step);
                var before = GC.GetAllocatedBytesForCurrentThread();
                for (int frame = 0; frame < samples; ++frame)
                {
                    var start = clock.ElapsedTicks;
                    for (int index = 0; index < count; ++index) players[index].AdvanceTicks(step);
                    timings[frame] = clock.ElapsedTicks - start;
                }
                var allocated = GC.GetAllocatedBytesForCurrentThread() - before;
                var unityMemory = UnityEngine.Profiling.Profiler.GetTotalAllocatedMemoryLong();
                var managedMemory = GC.GetTotalMemory(false);
                Array.Sort(timings);
                double median = timings[samples / 2] * 1000.0 / System.Diagnostics.Stopwatch.Frequency;
                double p95 = timings[(int)Math.Ceiling(samples * .95) - 1] * 1000.0 / System.Diagnostics.Stopwatch.Frequency;
                if (median <= 0 || p95 < median || unityMemory <= 0 || managedMemory <= 0 || allocated < 0)
                    throw new Exception("Invalid runtime benchmark sample.");

                for (int index = 0; index < count; ++index)
                {
                    var player = players[index];
                    var geometry = player.LastFrameGeometry;
                    if (!player.IsPlaying || player.CurrentTick != expectedTick || geometry.Drawables != 1 ||
                        geometry.Vertices != 4 || geometry.Indices != 6)
                        throw new Exception($"Unexpected benchmark workload at {count} players, instance {index}.");
                }
                Debug.Log(FormattableString.Invariant(
                    $"PRO-080 instances={count} warmup={warmup} samples={samples} median_ms={median:F6} p95_ms={p95:F6} unity_bytes={unityMemory} unity_delta_bytes={unityMemory - baseUnity} managed_bytes={managedMemory} managed_delta_bytes={managedMemory - baseManaged} thread_alloc_bytes={allocated} PASS"));
            }
        }
        finally
        {
            for (int index = 0; index < created; ++index)
            {
                players[index].enabled = false;
                Destroy(players[index].gameObject);
            }
        }
        foreach (var player in players)
        {
            var geometry = player.LastFrameGeometry;
            if (geometry.Drawables != 0 || geometry.Vertices != 0 || geometry.Indices != 0)
                throw new Exception("Disabled player retained diagnostic geometry.");
        }
        Debug.Log("DYNAMO_UNITY_RUNTIME_DIAGNOSTICS_PASS");
    }

    private void CheckRender(Texture2D pixels)
    {
        Color32[] normal = null;
        for (int variant = 0; variant < renderPlayers.Length; ++variant)
        {
            var player = renderPlayers[variant];
            var samples = new Color32[2][];
            cameraUnderTest.cullingMask = 1 << player.gameObject.layer;
            for (int step = 0; step < 2; ++step)
            {
                player.Seek(0, step * 4800);
                cameraUnderTest.Render();
                var previous = RenderTexture.active;
                RenderTexture.active = cameraUnderTest.targetTexture;
                pixels.ReadPixels(new Rect(0, 0, 64, 32), 0, 0);
                pixels.Apply();
                RenderTexture.active = previous;
                var actual = pixels.GetPixels32();
                var expected = renderFrames[variant * 2 + step].GetPixels32();
                samples[step] = actual;
                for (int i = 0; i < actual.Length; ++i)
                {
                    var e = expected[i];
                    var a = actual[i];
                    if (Math.Abs(a.r - e.r) > 2 || Math.Abs(a.g - e.g) > 2 || Math.Abs(a.b - e.b) > 2)
                        throw new Exception($"{player.name} at {step * 4800}, pixel ({i % 64},{i / 64}): Unity {a}, native {e}.");
                }
            }
            if (variant == 0) normal = samples[0];
            if (variant == 2)
            {
                // Outside the foreground, inverse must swap which side reaches the backing layer.
                const int left = 16 * 64 + 25, right = 16 * 64 + 38;
                if (normal[left].Equals(samples[0][left]) || normal[right].Equals(samples[0][right]) ||
                    !normal[right].Equals(samples[0][left]))
                    throw new Exception("Inverse mask did not invert visible coverage.");
            }
            if (System.Linq.Enumerable.SequenceEqual(samples[0], samples[1]))
                throw new Exception("Draw-order key did not visibly change the render.");
            Debug.Log($"PRO-078 {player.name} clipping/tint/order native framebuffer parity PASS");
        }
    }

    private void CheckConstraints()
    {
        var ids = new[] { 2, 9, 16, 18, 20, 21 };
        // Aim, transform-after-aim, two-bone IK elbow and 25% path sample.
        double[][] known = { new[] { 0d, 1 }, new[] { Math.Sqrt(.5), Math.Sqrt(.5) },
                             new[] { 0d, 30 }, new[] { 0d, 25 } };
        long[] ticks = { 0, 800, 1200, 1600 };
        for (int variant = 0; variant < constraintPlayers.Length; ++variant)
        {
            var player = constraintPlayers[variant];
            var rows = constraintPoses[variant].text.Split('\n');
            var matrix = new double[6];
            void Check(int checkpoint)
            {
                var expected = Array.ConvertAll(rows[checkpoint].Split(','),
                    value => double.Parse(value, System.Globalization.CultureInfo.InvariantCulture));
                for (int bone = 0; bone < ids.Length; ++bone)
                {
                    player.CopyBoneTransform($"bf29d7e4632e16f0{ids[bone]:x16}", matrix);
                    for (int part = 0; part < 6; ++part)
                        if (Math.Abs(expected[bone * 6 + part] - matrix[part]) > 1e-9)
                            throw new Exception($"{player.name}, tick {player.CurrentTick}, bone {bone}, component {part}: {matrix[part]} vs native {expected[bone * 6 + part]}.");
                    if (bone < 2 && checkpoint == 1 && Math.Abs(matrix[4] - (bone == 0 ? 1 : variant == 2 ? 3 : 2.2)) > 1e-9)
                        throw new Exception("Independent order/force oracle mismatch.");
                    if (bone == 0 && checkpoint == 2 && matrix[4] != 0)
                        throw new Exception("Keyed reset did not restore the driver at the exact tick.");
                    if (bone == 0 && checkpoint == 3 && Math.Abs(matrix[4] - .25) > 1e-9)
                        throw new Exception("Secondary motion did not restart after reset.");
                    if (bone >= 2)
                    {
                        var component = bone < 4 ? 0 : 4;
                        var second = bone < 4 ? 2 : 5;
                        if (Math.Abs(matrix[component] - known[bone - 2][0]) > 1e-8 ||
                            Math.Abs(matrix[second] - known[bone - 2][1]) > 1e-8)
                            throw new Exception($"Independent constraint oracle for bone {ids[bone]}: {string.Join(",", matrix)}.");
                    }
                }
            }

            player.Play(0);
            for (int step = 0; step < ticks.Length; ++step)
            {
                if (step != 0) player.AdvanceTicks(ticks[step] - ticks[step - 1]);
                Check(step);
            }
            for (int step = ticks.Length - 1; step >= 0; --step)
            {
                player.Seek(0, ticks[step]);
                Check(step);
            }
            player.Seek(0, 1600);
            player.ShowPose();
            Check(0);
            player.Seek(0, 1600);
            Check(3);
            Debug.Log($"PRO-077 {player.name} ordered native affine parity, secondary motion and keyed reset PASS");
        }
    }

    private void CheckInstanceIsolation()
    {
        const string driver = "bf29d7e4632e16f00000000000000002";
        const string follower = "bf29d7e4632e16f00000000000000009";
        const string anchor = "bf29d7e4632e16f00000000000000016";
        if (constraintPeers.Length != 2) throw new Exception("Expected JSON and binary peers.");
        for (int variant = 0; variant < constraintPeers.Length; ++variant)
        {
            var first = constraintPlayers[variant];
            var second = constraintPeers[variant];
            if (first == second || first.Asset != second.Asset)
                throw new Exception("Expected distinct players sharing one imported rig.");

            var matrix = new double[6];
            void Check(DynamoRigPlayer player, long tick, string bone, double x)
            {
                player.CopyBoneTransform(bone, matrix);
                if (player.CurrentTick != tick || !double.IsFinite(matrix[4]) || Math.Abs(matrix[4] - x) > 1e-9)
                    throw new Exception($"{player.name}: tick {player.CurrentTick} vs {tick}, {bone} X={matrix[4]} vs {x}.");
            }

            first.Seek(0, 800);
            second.Play(0);
            second.AdvanceTicks(800);
            Check(first, 800, follower, 2.2);
            Check(second, 800, follower, 2.2);
            first.SetBoneLocalOverride(anchor, Matrix4x4.Translate(new Vector3(10, 0, 0)));
            Check(first, 800, anchor, 10);
            Check(second, 800, anchor, 0);
            first.Seek(0, 1200);
            Check(first, 1200, driver, 0);
            Check(first, 1200, anchor, 10);
            Check(second, 800, driver, 1);
            second.AdvanceTicks(400);
            Check(second, 1200, driver, 0);
            second.AdvanceTicks(400);
            Check(second, 1600, driver, .25);
            first.ClearBoneLocalOverride(anchor);
            Check(first, 1200, anchor, 0);
            Check(first, 1200, driver, 0);
            first.enabled = false;
            Check(second, 1600, driver, .25);
            first.enabled = true;
            first.Seek(0, 800);
            Check(first, 800, follower, 2.2);
            Check(second, 1600, driver, .25);
            Debug.Log($"PRO-079 {first.name} shared asset and isolated clocks, overrides and physics PASS");
        }
    }

    private void CheckMesh(DynamoRigPlayer rig, Texture2D pixels)
    {
        cameraUnderTest.cullingMask = 1 << rig.gameObject.layer;
        for (int index = 0; index < 3; ++index)
        {
            rig.Seek(0, index * 2400);
            var mesh = rig.GetComponentInChildren<MeshFilter>().sharedMesh;
            var actual = mesh.vertices;
            var expected = meshPoses[index].text.Split('\n');
            var reference = meshFrames[index];
            if (!System.Linq.Enumerable.SequenceEqual(mesh.triangles, new[] { 0, 1, 2, 0, 2, 3 }) ||
                actual.Length != 4 || expected.Length != 4)
                throw new Exception("Mesh topology or vertex count differs.");
            for (int vertex = 0; vertex < actual.Length; ++vertex)
            {
                var point = Array.ConvertAll(expected[vertex].Split(','),
                    value => double.Parse(value, System.Globalization.CultureInfo.InvariantCulture));
                // Independent fixture oracle: two bone translations with different
                // weights and an FFD X offset only on the upper-right vertex.
                double t = index * .5;
                double x = (vertex == 0 || vertex == 3 ? -1 : 1) +
                    t * (vertex == 0 || vertex == 3 ? .5 : .25) + (vertex == 2 ? t * .5 : 0);
                double y = (vertex < 2 ? -1 : 1) + t * (vertex == 0 || vertex == 3 ? .25 : .375);
                if (Math.Abs(point[0] - x) > 1e-9 || Math.Abs(point[1] - y) > 1e-9 ||
                    Math.Abs(actual[vertex].x - point[0]) > 1e-6 ||
                    Math.Abs(actual[vertex].y - point[1]) > 1e-6 || actual[vertex].z != 0)
                    throw new Exception($"Vertex {vertex} at tick {index * 2400}: {actual[vertex]}, native {point[0]},{point[1]}, oracle {x},{y}.");
            }
            if (reference == null || reference.width != 64 || reference.height != 32)
                throw new Exception("Native mesh framebuffer is absent or invalid.");
            cameraUnderTest.Render();
            var previous = RenderTexture.active;
            RenderTexture.active = cameraUnderTest.targetTexture;
            pixels.ReadPixels(new Rect(0, 0, 64, 32), 0, 0);
            pixels.Apply();
            RenderTexture.active = previous;
            var native = reference.GetPixels32();
            var unity = pixels.GetPixels32();
            int mismatched = 0, pure = 0, interpolated = 0;
            for (int i = 0; i < native.Length; ++i)
            {
                bool colored = unity[i].r > 0 || unity[i].g > 0 || unity[i].b > 0;
                if (colored != (native[i].a != 0)) ++mismatched;
                var n = native[i];
                if (n.a != 255 || !colored) continue;
                if ((n.r == 255 || n.r == 0) && (n.g == 255 || n.g == 0) && (n.b == 255 || n.b == 0))
                    ++pure;
                else ++interpolated;
                var u = unity[i];
                if (Math.Abs(n.r-u.r) > 2 || Math.Abs(n.g-u.g) > 2 || Math.Abs(n.b-u.b) > 2)
                    throw new Exception($"Mesh texture at tick {index * 2400}, pixel {i}: native {n}, Unity {u}.");
            }
            if (pure < 16 || interpolated < 16 || mismatched > 4)
                throw new Exception($"Mesh texture/coverage oracle: {pure} stable pixels, {mismatched} edge differences.");
            Debug.Log($"PRO-076 {rig.name} tick={index * 2400}: 4 vertices, {pure} solid and {interpolated} interpolated pixels, {mismatched} coverage differences PASS");
        }
    }

    private static void ExpectEvents(List<DynamoRigPlayer.RuntimeEvent> events, params ulong[] expected)
    {
        var actual = events.ConvertAll(marker => marker.Id);
        if (actual.Count != expected.Length || !System.Linq.Enumerable.SequenceEqual(actual, expected))
            throw new Exception($"Events expected [{string.Join(",", expected)}], got [{string.Join(",", actual)}].");
        events.Clear();
    }

    private static void CheckEvents(DynamoRigPlayer rig, DynamoRigPlayer peer)
    {
        var events = new List<DynamoRigPlayer.RuntimeEvent>();
        var peerEvents = new List<DynamoRigPlayer.RuntimeEvent>();
        rig.EventReceived += events.Add;
        peer.EventReceived += peerEvents.Add;
        try
        {
            rig.Seek(0, 4800);
            rig.Seek(0, 1200);
            rig.ShowPose();
            rig.SetLayers(new DynamoRigPlayer.Layer(0, 1200, 1));
            rig.SetLayers();
            ExpectEvents(events);
            rig.Play(0);
            rig.AdvanceTicks(1199);
            ExpectEvents(events);
            rig.AdvanceTicks(1);
            if (events.Count != 2 || events[0].Clip != 0 || events[0].Tick != 1200 ||
                events[0].Name != "Cue" || events[0].PayloadKind != DynamoRigPlayer.EventPayloadKind.Boolean ||
                !events[0].Boolean || events[1].PayloadKind != DynamoRigPlayer.EventPayloadKind.Number ||
                events[1].Number != 3.25) throw new Exception("Typed event payload mismatch.");
            ExpectEvents(events, 11, 12);
            rig.AdvanceTicks(0);
            ExpectEvents(events);
            rig.AdvanceTicks(3600);
            if (events.Count != 1 || events[0].PayloadKind != DynamoRigPlayer.EventPayloadKind.Text ||
                events[0].Text != "fin ✓") throw new Exception("UTF-8 event payload mismatch.");
            ExpectEvents(events, 13);
            rig.AdvanceTicks(1);
            ExpectEvents(events);

            rig.Play(0, true);
            rig.AdvanceTicks(4800);
            ExpectEvents(events, 11, 12, 13);
            rig.AdvanceTicks(1);
            if (events.Count != 1 || events[0].PayloadKind != DynamoRigPlayer.EventPayloadKind.None ||
                events[0].Tick != 0) throw new Exception("Loop-start event payload mismatch.");
            ExpectEvents(events, 10);
            rig.Play(1, true);
            rig.AdvanceTicks(2400);
            ExpectEvents(events, 22, 23);
            rig.AdvanceTicks(4801);
            ExpectEvents(events, 21, 22, 23, 21, 22, 23, 21);
            var tick = rig.CurrentTick;
            try { rig.AdvanceTicks(2400 * 2000); throw new Exception("Event overflow accepted."); }
            catch (InvalidOperationException) {}
            if (!rig.IsPlaying || rig.CurrentTick != tick) throw new Exception("Event overflow advanced playback.");
            ExpectEvents(events);
            rig.AdvanceTicks(1199);
            ExpectEvents(events, 22);
            rig.Play(2, true);
            rig.AdvanceTicks(1);
            ExpectEvents(events);
            ExpectEvents(peerEvents);
            Debug.Log($"PRO-075 packaged {rig.name} seek silence, ordered typed playback and loop events PASS");
        }
        finally
        {
            rig.EventReceived -= events.Add;
            peer.EventReceived -= peerEvents.Add;
        }
    }

    private void CheckMix(DynamoRigPlayer rig, DynamoRigPlayer peer, Texture2D pixels)
    {
        void Frame(int center)
        {
            cameraUnderTest.cullingMask = 1 << rig.gameObject.layer;
            CheckFrame(pixels, center);
        }
        rig.Seek(0, 2400);
        peer.Seek(0, 4800);
        var replace = new DynamoRigPlayer.Layer(0, 0, .25);
        var additive = new DynamoRigPlayer.Layer(0, 4800, .5, DynamoRigPlayer.BlendMode.Additive);
        rig.SetLayers(replace, additive);
        Frame(34);
        rig.SetLayers(additive, replace);
        Frame(33);
        cameraUnderTest.cullingMask = 1 << peer.gameObject.layer;
        CheckFrame(pixels, 40);
        try {
            rig.SetLayers(new DynamoRigPlayer.Layer(0, 0, double.NaN));
            throw new Exception("Invalid mix weight accepted.");
        }
        catch (ArgumentException) {}
        Frame(33);
        rig.SetLayers();
        Frame(32);

        rig.CrossFade(1, 2400);
        rig.AdvanceTicks(1200);
        Frame(32);
        rig.AdvanceTicks(1800);
        if (rig.IsTransitioning || rig.CurrentClip != 1 || rig.CurrentTick != 3000)
            throw new Exception("Fade completion did not carry excess ticks into the target.");
        Frame(34);

        rig.Seek(0, 2400);
        cameraUnderTest.cullingMask = 1 << rig.gameObject.layer;
        rig.CrossFade(3, 2400);
        rig.AdvanceTicks(1200);
        CheckFrame(pixels, 34, centerY: 20);
        rig.AdvanceTicks(1200);
        CheckFrame(pixels, 32, centerY: 24);
        if (rig.IsTransitioning || rig.IsPlaying) throw new Exception("Fade to a static pose did not complete.");

        rig.Seek(0, 2400);
        var curve = new AnimationCurve(new Keyframe(0, 0), new Keyframe(.5f, .25f), new Keyframe(1, 1));
        rig.CrossFade(1, 2400, curve);
        curve.MoveKey(1, new Keyframe(.5f, .75f));
        rig.AdvanceTicks(1200);
        Frame(34);
        rig.SetLayers(additive);
        Frame(38);
        rig.SetBoneLocalOverride("bf29d7e4632e16f00000000000000002",
            Matrix4x4.Translate(new Vector3(-.5f, 0, 0)));
        Frame(28);
        rig.ClearBoneLocalOverride("bf29d7e4632e16f00000000000000002");
        Frame(38);
        rig.Pause();
        rig.AdvanceTicks(1000);
        Frame(38);
        rig.SetLayers();
        rig.Seek(0, 0);
        if (rig.IsTransitioning || rig.IsPlaying) throw new Exception("Seek failed to cancel the transition.");
        Frame(24);
        Debug.Log($"PRO-074 packaged {rig.name} ordered layers, additive, curved fade and isolation PASS");
    }

    private void CheckAppearance(DynamoRigPlayer rig, DynamoRigPlayer peer, Texture2D pixels)
    {
        if (rig.Asset != peer.Asset) throw new Exception("Expected both players to share an imported asset.");
        const string prefix = "bf29d7e4632e16f0" + "00000000000000";
        string slot = prefix + "03", sequence = prefix + "04", skin = prefix + "0f";
        void ColorAt(DynamoRigPlayer player, Color32 expected, int center = 32)
        {
            cameraUnderTest.cullingMask = 1 << player.gameObject.layer;
            cameraUnderTest.Render();
            var previous = RenderTexture.active;
            RenderTexture.active = cameraUnderTest.targetTexture;
            pixels.ReadPixels(new Rect(0, 0, 64, 32), 0, 0);
            pixels.Apply();
            RenderTexture.active = previous;
            var frame = pixels.GetPixels32();
            for (int i = 0; i < frame.Length; ++i)
            {
                bool inside = i % 64 >= center - 8 && i % 64 < center + 8 &&
                              i / 64 >= 8 && i / 64 < 24;
                var target = inside ? expected : new Color32(0, 0, 0, 255);
                if (!frame[i].Equals(target)) throw new Exception($"Appearance pixel {i} on {player.name}: {frame[i]} vs {target}");
            }
        }
        Color32 red = new Color32(255, 0, 0, 255), green = new Color32(0, 255, 0, 255),
                blue = new Color32(0, 0, 255, 255), yellow = new Color32(255, 255, 0, 255),
                black = new Color32(0, 0, 0, 255);
        rig.ShowPose();
        peer.ShowPose();
        ColorAt(rig, red);
        rig.SelectSkin(skin);
        ColorAt(rig, yellow);
        ColorAt(peer, red);
        rig.SetAttachment(slot, "Alternate");
        ColorAt(rig, blue);
        rig.SetAttachment(slot, "");
        ColorAt(rig, black);
        rig.SetAttachment(slot, null);
        ColorAt(rig, yellow);
        rig.SelectSkin(null);
        rig.Seek(0, 2400);
        ColorAt(rig, green);
        rig.SetSequenceFrame(sequence, 0);
        ColorAt(rig, red);
        rig.Seek(0, 4800);
        ColorAt(rig, red, 40);
        rig.SetSequenceFrame(sequence, 1);
        ColorAt(rig, green, 40);
        try { rig.SetSequenceFrame(sequence, 2); throw new Exception("Invalid sequence frame accepted."); }
        catch (ArgumentException) {}
        try { rig.SetAttachment(slot, "unknown"); throw new Exception("Invalid placeholder accepted."); }
        catch (ArgumentException) {}
        try { rig.SelectSkin(sequence); throw new Exception("Invalid skin accepted."); }
        catch (ArgumentException) {}
        if (rig.CurrentTick != 4800) throw new Exception("Rejected operation changed the tick.");
        ColorAt(rig, green, 40);
        ColorAt(peer, red);
        rig.ClearSequenceFrame(sequence);
        ColorAt(rig, red, 40);
        rig.SetSequenceFrame(sequence, 1);
        rig.enabled = false;
        rig.enabled = true;
        rig.ShowPose();
        ColorAt(rig, red);
        Debug.Log($"PRO-073 packaged {rig.name} skin, placeholder, sequence and instance isolation PASS");
    }

    private void CheckControls(DynamoRigPlayer rig, DynamoRigPlayer peer, Texture2D pixels)
    {
        void ExpectTick(int clip, long tick, int center)
        {
            if (rig.CurrentClip != clip || rig.CurrentTick != tick)
                throw new Exception($"{rig.name}: expected clip {clip} tick {tick}, got {rig.CurrentClip}/{rig.CurrentTick}.");
            cameraUnderTest.cullingMask = 1 << rig.gameObject.layer;
            CheckFrame(pixels, center);
        }

        rig.Seek(0, 4800);
        ExpectTick(0, 4800, 40);
        rig.Seek(0, 1200);
        ExpectTick(0, 1200, 28);
        rig.Play(0, true);
        ExpectTick(0, 0, 24);
        rig.AdvanceTicks(4800);
        ExpectTick(0, 4800, 40);
        rig.AdvanceTicks(6000);
        ExpectTick(0, 1200, 28);

        rig.Play(1, true);
        ExpectTick(1, 1200, 28);
        rig.AdvanceTicks(2400);
        ExpectTick(1, 3600, 36);
        rig.AdvanceTicks(24000002400L);
        ExpectTick(1, 3600, 36);
        rig.AdvanceTicks(1200);
        ExpectTick(1, 2400, 32);
        try { rig.Seek(1, 4801); throw new Exception("Out-of-range seek was accepted."); }
        catch (ArgumentOutOfRangeException) {}
        if (!rig.IsPlaying) throw new Exception("Rejected seek stopped playback.");
        ExpectTick(1, 2400, 32);
        rig.Pause();
        rig.AdvanceTicks(1200);
        ExpectTick(1, 2400, 32);
        rig.Play(2, true);
        if (rig.IsPlaying) throw new Exception("Zero-duration loop kept playing.");
        ExpectTick(2, 0, 32);

        const string BoneId = "bf29d7e4632e16f00000000000000002";
        if (rig.Asset.BoneCount != 1 || rig.Asset.GetBone(0).StableId != BoneId ||
            rig.Asset.GetBone(0).Name != "Bone")
            throw new Exception("Stable bone metadata did not survive import.");
        rig.Seek(0, 0);
        peer.Seek(0, 4800);
        var pose = Matrix4x4.TRS(new Vector3(.5f, 0, 0), Quaternion.identity, new Vector3(.5f, 1.5f, 1));
        rig.SetBoneLocalOverride(BoneId, pose);
        CheckOverride(rig, pixels);
        cameraUnderTest.cullingMask = 1 << peer.gameObject.layer;
        CheckFrame(pixels, 40);
        rig.Seek(0, 4800);
        CheckOverride(rig, pixels);
        rig.ShowPose();
        CheckOverride(rig, pixels);
        rig.Play(1, true);
        rig.AdvanceTicks(7200);
        CheckOverride(rig, pixels);

        var invalid = pose;
        invalid.m03 = float.NaN;
        try { rig.SetBoneLocalOverride(BoneId, invalid); throw new Exception("Non-finite override was accepted."); }
        catch (ArgumentException) {}
        try { rig.SetBoneLocalOverride("missing", pose); throw new Exception("Unresolved bone was accepted."); }
        catch (ArgumentException) {}
        invalid = pose;
        invalid.m00 = invalid.m03 = float.MaxValue;
        try { rig.SetBoneLocalOverride(BoneId, invalid); throw new Exception("Overflowing evaluated pose was accepted."); }
        catch (InvalidOperationException) {}
        rig.AdvanceTicks(1);
        CheckOverride(rig, pixels);

        rig.Seek(0, 2400);
        rig.ClearBoneLocalOverride(BoneId);
        ExpectTick(0, 2400, 32);
        rig.SetBoneLocalOverride(BoneId, pose);
        rig.enabled = false;
        rig.enabled = true;
        rig.Seek(0, 2400);
        ExpectTick(0, 2400, 32);
        Debug.Log($"PRO-072 packaged {rig.name} reverse seek, full and authored loop, invalid input and isolated override PASS");
    }

    private void CheckOverride(DynamoRigPlayer rig, Texture2D pixels)
    {
        cameraUnderTest.cullingMask = 1 << rig.gameObject.layer;
        CheckFrame(pixels, 36, 4, 12);
    }

    private void CheckFrame(Texture2D pixels, int center, int halfWidth = 8, int halfHeight = 8, int centerY = 16)
    {
        cameraUnderTest.Render();
        var previous = RenderTexture.active;
        RenderTexture.active = cameraUnderTest.targetTexture;
        pixels.ReadPixels(new Rect(0, 0, 64, 32), 0, 0);
        pixels.Apply();
        RenderTexture.active = previous;
        var frame = pixels.GetPixels32();
        for (int index = 0; index < frame.Length; ++index)
        {
            var c = frame[index];
            bool expected = index % 64 >= center - halfWidth && index % 64 < center + halfWidth &&
                            index / 64 >= centerY - halfHeight && index / 64 < centerY + halfHeight;
            var red = c.r == 255 && c.g == 0 && c.b == 0;
            if (red != expected || (!expected && (c.r != 0 || c.g != 0 || c.b != 0)))
                throw new Exception($"Texture oracle at center={center}, ({index % 64},{index / 64}): {c}.");
        }
    }
}
