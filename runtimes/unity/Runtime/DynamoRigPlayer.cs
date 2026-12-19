using System;
using System.Collections.Generic;
using UnityEngine;
using Unity.Profiling;
using System.Runtime.InteropServices;

namespace DynaMo2D.Runtime
{
    [AddComponentMenu("DynaMo2D/Rig Player")]
    public sealed class DynamoRigPlayer : MonoBehaviour
    {
        private static readonly ProfilerMarker EvaluateMarker = new("DynaMo.Runtime.Evaluate");
        private static readonly ProfilerMarker UploadMarker = new("DynaMo.Runtime.Upload");

        /// Geometry submitted by the last successfully displayed pose on this player.
        public readonly struct FrameGeometry
        {
            public readonly int Drawables;
            public readonly long Vertices, Indices;

            internal FrameGeometry(int drawables, long vertices, long indices)
            {
                Drawables = drawables;
                Vertices = vertices;
                Indices = indices;
            }
        }

        /// Counts include clipping geometry. Empty until the first pose or after disable.
        public FrameGeometry LastFrameGeometry { get; private set; }

        public const long TicksPerSecond = 48000;
        [SerializeField] private DynamoRigAsset asset;
        [SerializeField] private int initialClip;
        [SerializeField] private bool playOnEnable = true;
        [SerializeField] private bool loopOnEnable;

        public enum BlendMode { Override, Additive }

        public readonly struct Layer
        {
            public readonly int Clip;
            public readonly long Tick;
            public readonly double Weight;
            public readonly BlendMode Blend;

            public Layer(int clip, long tick, double weight, BlendMode blend = BlendMode.Override)
            {
                Clip = clip;
                Tick = tick;
                Weight = weight;
                Blend = blend;
            }
        }

        public enum EventPayloadKind { None, Boolean, Number, Text }

        public readonly struct RuntimeEvent
        {
            public readonly int Clip;
            public readonly ulong Id;
            public readonly long Tick;
            public readonly string Name;
            public readonly EventPayloadKind PayloadKind;
            public readonly bool Boolean;
            public readonly double Number;
            public readonly string Text;

            internal RuntimeEvent(int clip, Native.EventView marker)
            {
                Clip = clip;
                Id = marker.Id;
                Tick = marker.Tick;
                Name = Marshal.PtrToStringUTF8(marker.Name, checked((int)marker.NameSize));
                PayloadKind = (EventPayloadKind)marker.Kind;
                Boolean = marker.Boolean != 0;
                Number = marker.Number;
                Text = marker.Text == IntPtr.Zero ? null :
                    Marshal.PtrToStringUTF8(marker.Text, checked((int)marker.TextSize));
            }
        }

        /// Delivered in playback order after the new pose and clock are committed.
        public event Action<RuntimeEvent> EventReceived;
        private readonly Queue<(RuntimeEvent[] Events, Delegate[] Listeners)> eventQueue = new();
        private bool dispatchingEvents;

        private sealed class Transition
        {
            internal int Target;
            internal long Duration, Elapsed;
            internal AnimationCurve Curve;
        }

        private Transition transition;
        private Layer[] overlays = Array.Empty<Layer>();
        private readonly Native.LayerInput[] mixBuffer = new Native.LayerInput[18];
        public bool IsTransitioning => transition != null;

        private readonly List<DrawableView> views = new List<DrawableView>();
        private NativeRig rig;
        private double clockStart;
        private long clockTicks;
        private bool playing;
        private bool repeating;
        public long CurrentTick { get; private set; }
        public int CurrentClip { get; private set; } = -1;
        public bool IsPlaying => playing;

        public DynamoRigAsset Asset
        {
            get => asset;
            set
            {
                if (asset == value) return;
                Release();
                asset = value;
                if (Application.isPlaying && isActiveAndEnabled) Begin();
            }
        }

        private void OnEnable() => Begin();

        private void Begin()
        {
            if (asset == null) return;
            try
            {
                if (playOnEnable && asset.ClipCount > 0) Play(initialClip, loopOnEnable);
                else ShowPose();
            }
            catch (Exception error)
            {
                Release();
                Debug.LogError($"DynaMo runtime: {error.Message}", this);
            }
        }

        public void ShowPose()
        {
            Present(-1, 0, discardTransition: true);
            Pause();
        }

        public void Seek(int clip, long tick)
        {
            Present(clip, tick, discardTransition: true);
            Pause();
        }

        public void Play(int clip) => Play(clip, false);

        /// Start the clip at zero, or at its authored start when looping.
        public void Play(int clip, bool loop)
        {
            if (asset == null || clip < 0 || clip >= asset.ClipCount)
                throw new ArgumentOutOfRangeException(nameof(clip));
            var range = asset.GetClip(clip);
            Present(clip, loop ? range.LoopStartTick : 0, discardTransition: true);
            repeating = loop && range.LoopEndTick > range.LoopStartTick;
            playing = range.DurationTicks > 0;
            ResetClock();
        }

        /// Replace the ordered overlays. Each layer has its own explicit sample tick.
        public void SetLayers(params Layer[] layers)
        {
            EnsureEnabled();
            if (layers == null || layers.Length > 16) throw new ArgumentOutOfRangeException(nameof(layers));
            var candidate = (Layer[])layers.Clone();
            foreach (var layer in candidate)
            {
                if (layer.Clip < 0 || layer.Clip >= asset.ClipCount ||
                    layer.Tick < 0 || layer.Tick > asset.GetClip(layer.Clip).DurationTicks ||
                    !double.IsFinite(layer.Weight) || layer.Weight < 0 || layer.Weight > 1 ||
                    (layer.Blend != BlendMode.Override && layer.Blend != BlendMode.Additive))
                    throw new ArgumentException("Invalid clip, tick, weight or blend mode.", nameof(layers));
            }
            Mix(CurrentClip, CurrentTick, candidate, transition, transition?.Elapsed ?? 0);
            overlays = candidate;
        }

        /// Fade from the current clip into the target at tick zero. Both clips advance during the fade.
        public void CrossFade(int clip, long durationTicks, AnimationCurve curve = null)
        {
            EnsureEnabled();
            if (CurrentClip < 0 || transition != null)
                throw new InvalidOperationException("Choose a source clip and finish or cancel the current fade first.");
            if (clip < 0 || clip >= asset.ClipCount || durationTicks <= 0 || durationTicks > (1L << 52))
                throw new ArgumentOutOfRangeException(nameof(durationTicks));
            var candidate = new Transition { Target = clip, Duration = durationTicks,
                Curve = curve == null ? null : new AnimationCurve(curve.keys) };
            if (candidate.Curve != null &&
                (candidate.Curve.length < 2 || candidate.Curve[0].time != 0 ||
                 candidate.Curve[candidate.Curve.length - 1].time != 1 ||
                 candidate.Curve.Evaluate(0) != 0 || candidate.Curve.Evaluate(1) != 1))
                throw new ArgumentException("Fade curve must run from (0, 0) to (1, 1).", nameof(curve));
            Mix(CurrentClip, CurrentTick, overlays, candidate, 0);
            transition = candidate;
            playing = true;
            ResetClock();
        }

        public void Pause() => playing = false;

        /// Advance active playback deterministically in 48 kHz ticks.
        public void AdvanceTicks(long elapsed)
        {
            if (elapsed < 0) throw new ArgumentOutOfRangeException(nameof(elapsed));
            var events = AdvancePlayback(elapsed);
            ResetClock();
            Dispatch(events);
        }

        private void ResetClock()
        {
            clockStart = Time.unscaledTimeAsDouble;
            clockTicks = 0;
        }

        private RuntimeEvent[] AdvancePlayback(long elapsed)
        {
            if (!playing || elapsed == 0) return null;
            if (transition != null)
            {
                var fade = transition;
                var endTick = asset.GetClip(fade.Target).DurationTicks;
                var previous = Math.Min(endTick, fade.Elapsed);
                var events = CollectEvents(fade.Target, previous, Math.Min(elapsed, endTick - previous), false);
                AdvanceTransition(elapsed);
                return events;
            }
            var crossed = CollectEvents(CurrentClip, CurrentTick, elapsed, repeating);
            var clip = asset.GetClip(CurrentClip);
            var end = repeating ? clip.LoopEndTick : clip.DurationTicks;
            var distance = end - CurrentTick;
            long tick;
            if (elapsed <= distance || !repeating) tick = CurrentTick + Math.Min(elapsed, distance);
            // Keep the exact end tick visible. Further ticks follow the same
            // inclusive-end wrapping convention as the native playback clock.
            else tick = clip.LoopStartTick + 1 + (elapsed - distance - 1) % (end - clip.LoopStartTick);
            if (tick != CurrentTick) Present(CurrentClip, tick);
            if (!repeating && tick == end) Pause();
            return crossed;
        }

        private RuntimeEvent[] CollectEvents(int clip, long from, long elapsed, bool repeat)
        {
            if (EventReceived == null || elapsed == 0) return null;
            int count = Native.dynamo_unity_events(rig, clip, from, elapsed, repeat ? 1 : 0);
            if (count < 0) throw new InvalidOperationException("Playback advance exceeds the runtime event budget.");
            if (count == 0) return null;
            var events = new RuntimeEvent[count];
            for (int index = 0; index < count; ++index)
            {
                if (Native.dynamo_unity_event(rig, (uint)index, out var marker) != 1)
                    throw new InvalidOperationException("Could not read a runtime event.");
                events[index] = new RuntimeEvent(clip, marker);
            }
            return events;
        }

        private void Dispatch(RuntimeEvent[] events)
        {
            if (events == null || EventReceived == null) return;
            eventQueue.Enqueue((events, EventReceived.GetInvocationList()));
            if (dispatchingEvents) return;
            dispatchingEvents = true;
            try
            {
                while (eventQueue.Count != 0)
                {
                    var batch = eventQueue.Dequeue();
                    foreach (var marker in batch.Events)
                        foreach (Action<RuntimeEvent> listener in batch.Listeners)
                            try { listener(marker); }
                            catch (Exception error) { Debug.LogException(error, this); }
                }
            }
            finally { dispatchingEvents = false; }
        }

        private void AdvanceTransition(long elapsed)
        {
            var fade = transition;
            long step = Math.Min(elapsed, fade.Duration - fade.Elapsed);
            long progress = fade.Elapsed + step;
            if (progress == fade.Duration)
            {
                var end = asset.GetClip(fade.Target).DurationTicks;
                long target = Math.Min(end, progress);
                target += Math.Min(elapsed - step, end - target);
                Present(fade.Target, target, discardTransition: true);
                repeating = false;
                if (target == end) Pause();
                return;
            }
            var clip = asset.GetClip(CurrentClip);
            var endTick = repeating ? clip.LoopEndTick : clip.DurationTicks;
            var distance = endTick - CurrentTick;
            long tick = step <= distance || !repeating ? CurrentTick + Math.Min(step, distance) :
                clip.LoopStartTick + 1 + (step - distance - 1) % (endTick - clip.LoopStartTick);
            Mix(CurrentClip, tick, overlays, fade, progress);
            CurrentTick = tick;
            fade.Elapsed = progress;
        }

        /// Replace a bone's parent-local affine matrix before constraint evaluation.
        public void SetBoneLocalOverride(string stableId, Matrix4x4 matrix)
        {
            var index = BoneIndex(stableId);
            if (matrix.m02 != 0 || matrix.m12 != 0 || matrix.m20 != 0 || matrix.m21 != 0 ||
                matrix.m22 != 1 || matrix.m23 != 0 || matrix.m30 != 0 || matrix.m31 != 0 ||
                matrix.m32 != 0 || matrix.m33 != 1 ||
                !float.IsFinite(matrix.m00) || !float.IsFinite(matrix.m01) ||
                !float.IsFinite(matrix.m10) || !float.IsFinite(matrix.m11) ||
                !float.IsFinite(matrix.m03) || !float.IsFinite(matrix.m13))
                throw new ArgumentException("Expected a finite 2D affine transform.", nameof(matrix));
            var local = new Native.LocalTransform { M00 = matrix.m00, M01 = matrix.m01,
                M10 = matrix.m10, M11 = matrix.m11, X = matrix.m03, Y = matrix.m13 };
            rig ??= asset.Open();
            Display(Native.dynamo_unity_bone_override(rig, index, in local, CurrentClip, CurrentTick));
        }

        public void ClearBoneLocalOverride(string stableId)
        {
            var index = BoneIndex(stableId);
            rig ??= asset.Open();
            Display(Native.dynamo_unity_clear_override(rig, index, IntPtr.Zero, CurrentClip, CurrentTick));
        }

        /// Select a skin by stable ID. Null restores the package fallback.
        public void SelectSkin(string stableId) => ApplyAppearance(0, stableId ?? "", null, -1);

        /// Select a slot placeholder. Empty hides the slot; null restores animation or Setup.
        public void SetAttachment(string slotId, string placeholder) =>
            ApplyAppearance(1, slotId, placeholder, -1);

        /// Hold an attachment on a sequence frame independently of the clip.
        public void SetSequenceFrame(string attachmentId, int frame)
        {
            if (frame < 0) throw new ArgumentOutOfRangeException(nameof(frame));
            ApplyAppearance(2, attachmentId, null, frame);
        }

        public void ClearSequenceFrame(string attachmentId) => ApplyAppearance(2, attachmentId, null, -1);

        private void ApplyAppearance(int operation, string id, string key, int frame)
        {
            EnsureEnabled();
            if (id == null || (id.Length != 32 && !(operation == 0 && id.Length == 0)) ||
                (key != null && key.IndexOf('\0') >= 0))
                throw new ArgumentException("Expected a stable object ID and a valid placeholder.", nameof(id));
            rig ??= asset.Open();
            int count = Native.dynamo_unity_appearance(rig, operation, id, key, frame, CurrentClip, CurrentTick);
            if (count < 0) throw new ArgumentException("Appearance selection is unavailable in this rig.", nameof(id));
            Display(count);
        }

        /// Copy the evaluated 2D affine matrix in rig space, before the Unity root transform.
        /// The array contains m00, m01, m10, m11, x, y.
        public void CopyBoneTransform(string stableId, double[] matrix)
        {
            var index = BoneIndex(stableId);
            if (matrix == null || matrix.Length != 6)
                throw new ArgumentException("Expected six affine matrix components.", nameof(matrix));
            if (rig == null || Native.dynamo_unity_bone_world(rig, index, matrix) != 1)
                throw new InvalidOperationException("The player has no evaluated pose.");
        }

        private uint BoneIndex(string stableId)
        {
            EnsureEnabled();
            for (int index = 0; index < asset.BoneCount; ++index)
                if (string.Equals(asset.GetBone(index).StableId, stableId, StringComparison.OrdinalIgnoreCase))
                    return (uint)index;
            throw new ArgumentException("Bone ID does not belong to this rig.", nameof(stableId));
        }

        private void Update()
        {
            if (!playing) return;
            var elapsed = (long)Math.Min(1L << 52,
                Math.Max(0, (Time.unscaledTimeAsDouble - clockStart) * TicksPerSecond));
            if (elapsed <= clockTicks) return;
            try
            {
                var events = AdvancePlayback(elapsed - clockTicks);
                clockTicks = elapsed;
                Dispatch(events);
            }
            catch (Exception error)
            {
                Release();
                Debug.LogError($"DynaMo runtime: {error.Message}", this);
            }
        }

        private void EnsureEnabled()
        {
            if (asset == null || !isActiveAndEnabled)
                throw new InvalidOperationException("Assign an imported rig to an enabled player.");
        }

        private void Present(int clip, long tick, bool discardTransition = false)
        {
            EnsureEnabled();
            if (clip < -1 || clip >= asset.ClipCount || tick < 0 ||
                (clip == -1 ? tick != 0 : tick > asset.GetClip(clip).DurationTicks))
                throw new ArgumentOutOfRangeException(nameof(tick), "Choose a valid clip and tick.");
            Mix(clip, tick, overlays, null, 0);
            if (discardTransition) transition = null;
            CurrentTick = tick;
            CurrentClip = clip;
        }

        private void Mix(int clip, long tick, Layer[] layers, Transition fade, long progress)
        {
            rig ??= asset.Open();
            int count = 0;
            if (clip >= 0) mixBuffer[count++] = new Native.LayerInput { Clip = clip, Tick = tick, Weight = 1 };
            if (fade != null)
            {
                var fraction = (float)((double)progress / fade.Duration);
                var weight = fade.Curve == null ? fraction : fade.Curve.Evaluate(fraction);
                if (!float.IsFinite(weight)) throw new InvalidOperationException("Fade curve produced an invalid weight.");
                weight = Mathf.Clamp01(weight);
                // Both contributions are relative to Setup. Applying a second
                // override would attenuate shared channels twice.
                mixBuffer[0].Weight = 1.0 - weight;
                mixBuffer[count++] = new Native.LayerInput { Clip = fade.Target,
                    Tick = Math.Min(progress, asset.GetClip(fade.Target).DurationTicks), Weight = weight, Additive = 1 };
            }
            foreach (var layer in layers)
                mixBuffer[count++] = new Native.LayerInput { Clip = layer.Clip, Tick = layer.Tick,
                    Weight = layer.Weight, Additive = layer.Blend == BlendMode.Additive ? 1 : 0 };
            int drawables;
            using (EvaluateMarker.Auto())
                drawables = Native.dynamo_unity_mix(rig, mixBuffer, (uint)count);
            Display(drawables);
        }

        private void Display(int count)
        {
            using var upload = UploadMarker.Auto();
            if (count < 0)
                throw new InvalidOperationException("Could not evaluate the runtime frame.");
            if (!TryGetComponent<UnityEngine.Rendering.SortingGroup>(out _))
                gameObject.AddComponent<UnityEngine.Rendering.SortingGroup>();
            while (views.Count < count) views.Add(new DrawableView(transform));
            long vertices = 0, indices = 0;
            for (int i = 0; i < count; ++i)
            {
                if (Native.dynamo_unity_draw(rig, (uint)i, out var region) != 1 ||
                    (region.Mask < 3 && region.Texture >= (uint)asset.MaterialCount))
                    throw new InvalidOperationException("The runtime frame has an invalid texture.");
                views[i].Apply(rig, region, region.Mask < 3 ? asset.MaterialAt((int)region.Texture) : null, asset.RegionShader, i);
                vertices += region.Vertices;
                indices += region.Indices;
            }
            for (int i = count; i < views.Count; ++i) views[i].Object.SetActive(false);
            LastFrameGeometry = new FrameGeometry(count, vertices, indices);
        }

        private void OnDisable() => Release();

        private void Release()
        {
            playing = false;
            transition = null;
            overlays = Array.Empty<Layer>();
            rig?.Dispose();
            rig = null;
            foreach (var view in views)
            {
                view.Object.SetActive(false);
                if (view.Material != null) Destroy(view.Material);
                Destroy(view.Mesh);
                Destroy(view.Object);
            }
            views.Clear();
            LastFrameGeometry = default;
            CurrentTick = 0;
            CurrentClip = -1;
        }

        private sealed class DrawableView
        {
            internal readonly GameObject Object;
            internal readonly Mesh Mesh;
            private readonly MeshRenderer renderer;
            internal Material Material { get; private set; }
            private readonly MaterialPropertyBlock properties = new MaterialPropertyBlock();
            private Native.DrawVertex[] data = Array.Empty<Native.DrawVertex>();
            private Vector3[] vertices = Array.Empty<Vector3>();
            private Vector2[] uv = Array.Empty<Vector2>();
            private Color[] tint = Array.Empty<Color>();
            private int[] indices = Array.Empty<int>();

            internal DrawableView(Transform parent)
            {
                Object = new GameObject("DynaMo Attachment");
                Object.transform.SetParent(parent, false);
                Object.layer = parent.gameObject.layer;
                Mesh = new Mesh { name = "DynaMo Attachment Geometry" };
                Mesh.MarkDynamic();
                Object.AddComponent<MeshFilter>().sharedMesh = Mesh;
                renderer = Object.AddComponent<MeshRenderer>();
            }

            internal void Apply(NativeRig rig, Native.DrawInfo draw, Material material, Shader shader, int order)
            {
                bool resized = data.Length != draw.Vertices || indices.Length != draw.Indices;
                if (resized)
                {
                    data = new Native.DrawVertex[checked((int)draw.Vertices)];
                    vertices = new Vector3[data.Length];
                    uv = new Vector2[data.Length];
                    tint = new Color[data.Length];
                    indices = new int[checked((int)draw.Indices)];
                }
                if (Native.dynamo_unity_geometry(rig, (uint)order, data, draw.Vertices, indices, draw.Indices) != 1)
                    throw new InvalidOperationException("The runtime geometry could not be read.");
                for (int i = 0; i < data.Length; ++i)
                {
                    vertices[i] = new Vector3(data[i].X, data[i].Y);
                    uv[i] = new Vector2(data[i].U, data[i].V);
                }
                Array.Fill(tint, new Color(draw.R, draw.G, draw.B, draw.A));
                if (resized)
                {
                    Mesh.Clear();
                    Mesh.indexFormat = draw.Vertices > 65535 ? UnityEngine.Rendering.IndexFormat.UInt32 :
                        UnityEngine.Rendering.IndexFormat.UInt16;
                }
                Mesh.vertices = vertices;
                Mesh.uv = uv;
                Mesh.colors = tint;
                Mesh.SetTriangles(indices, 0, true);
                if (Material == null) Material = new Material(shader);
                Material.mainTexture = material != null ? material.mainTexture : Texture2D.whiteTexture;
                Material.SetInt("_Src", (int)(draw.Blend == 2 ? UnityEngine.Rendering.BlendMode.DstColor : UnityEngine.Rendering.BlendMode.One));
                Material.SetInt("_Dst", (int)(draw.Blend == 1 ? UnityEngine.Rendering.BlendMode.One :
                    draw.Blend == 3 ? UnityEngine.Rendering.BlendMode.OneMinusSrcColor : UnityEngine.Rendering.BlendMode.OneMinusSrcAlpha));
                Material.SetInt("_Mask", draw.Mask >= 3 ? 0 : 15);
                Material.SetInt("_StencilRef", draw.Mask == 1 || draw.Mask == 3 ? 1 : 0);
                Material.SetInt("_StencilComp", draw.Mask == 1 || draw.Mask == 2 ? 3 : 8);
                Material.SetInt("_StencilWrite", draw.Mask >= 3 ? 1 : 0);
                Material.SetInt("_StencilPass", draw.Mask >= 3 ? 2 : 0);
                properties.SetVector("_Secondary", new Vector4(draw.Sr, draw.Sg, draw.Sb, 0));
                renderer.SetPropertyBlock(properties);
                renderer.sharedMaterial = Material;
                renderer.sortingOrder = order;
                Object.SetActive(true);
            }
        }
    }
}
