using System;
using System.Collections.Generic;
using UnityEngine;

namespace DynaMo2D.Runtime
{
    [AddComponentMenu("DynaMo2D/Rig Player")]
    public sealed class DynamoRigPlayer : MonoBehaviour
    {
        public const long TicksPerSecond = 48000;
        [SerializeField] private DynamoRigAsset asset;
        [SerializeField] private int initialClip;
        [SerializeField] private bool playOnEnable = true;
        [SerializeField] private bool loopOnEnable;

        private readonly List<RegionView> views = new List<RegionView>();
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
            Present(-1, 0);
            Pause();
        }

        public void Seek(int clip, long tick)
        {
            Present(clip, tick);
            Pause();
        }

        public void Play(int clip) => Play(clip, false);

        /// Start the clip at zero, or at its authored start when looping.
        public void Play(int clip, bool loop)
        {
            if (asset == null || clip < 0 || clip >= asset.ClipCount)
                throw new ArgumentOutOfRangeException(nameof(clip));
            var range = asset.GetClip(clip);
            Present(clip, loop ? range.LoopStartTick : 0);
            repeating = loop && range.LoopEndTick > range.LoopStartTick;
            playing = range.DurationTicks > 0;
            ResetClock();
        }

        public void Pause() => playing = false;

        /// Advance active playback deterministically in 48 kHz ticks.
        public void AdvanceTicks(long elapsed)
        {
            if (elapsed < 0) throw new ArgumentOutOfRangeException(nameof(elapsed));
            AdvancePlayback(elapsed);
            ResetClock();
        }

        private void ResetClock()
        {
            clockStart = Time.unscaledTimeAsDouble;
            clockTicks = 0;
        }

        private void AdvancePlayback(long elapsed)
        {
            if (!playing || elapsed == 0) return;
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
                AdvancePlayback(elapsed - clockTicks);
                clockTicks = elapsed;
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

        private void Present(int clip, long tick)
        {
            EnsureEnabled();
            if (clip < -1 || clip >= asset.ClipCount || tick < 0 ||
                (clip == -1 ? tick != 0 : tick > asset.GetClip(clip).DurationTicks))
                throw new ArgumentOutOfRangeException(nameof(tick), "Choose a valid clip and tick.");
            rig ??= asset.Open();
            Display(Native.dynamo_unity_sample(rig, clip, tick));
            CurrentTick = tick;
            CurrentClip = clip;
        }

        private void Display(int count)
        {
            if (count < 0)
                throw new InvalidOperationException("Could not evaluate the runtime frame.");
            while (views.Count < count) views.Add(new RegionView(transform));
            for (int i = 0; i < count; ++i)
            {
                if (Native.dynamo_unity_region(rig, (uint)i, out var region) != 1 ||
                    region.Texture >= (uint)asset.MaterialCount)
                    throw new InvalidOperationException("The runtime frame has an invalid texture.");
                views[i].Apply(region, asset.MaterialAt((int)region.Texture), i);
            }
            for (int i = count; i < views.Count; ++i) views[i].Object.SetActive(false);
        }

        private void OnDisable() => Release();

        private void Release()
        {
            playing = false;
            rig?.Dispose();
            rig = null;
            foreach (var view in views)
            {
                view.Object.SetActive(false);
                Destroy(view.Mesh);
                Destroy(view.Object);
            }
            views.Clear();
            CurrentTick = 0;
            CurrentClip = -1;
        }

        private sealed class RegionView
        {
            internal readonly GameObject Object;
            internal readonly Mesh Mesh;
            private readonly MeshRenderer renderer;
            private readonly Vector3[] vertices = new Vector3[4];
            private readonly Vector2[] uv = new Vector2[4];
            private readonly Color[] tint = new Color[4];

            internal RegionView(Transform parent)
            {
                Object = new GameObject("DynaMo Region");
                Object.transform.SetParent(parent, false);
                Object.layer = parent.gameObject.layer;
                Mesh = new Mesh { name = "DynaMo Region Geometry", vertices = vertices };
                Mesh.MarkDynamic();
                Mesh.triangles = new[] { 0, 1, 2, 0, 2, 3 };
                Object.AddComponent<MeshFilter>().sharedMesh = Mesh;
                renderer = Object.AddComponent<MeshRenderer>();
            }

            internal void Apply(Native.Region region, Material material, int order)
            {
                vertices[0] = new Vector3(region.X0, region.Y0);
                vertices[1] = new Vector3(region.X1, region.Y1);
                vertices[2] = new Vector3(region.X2, region.Y2);
                vertices[3] = new Vector3(region.X3, region.Y3);
                uv[0] = new Vector2(region.U0, region.V1);
                uv[1] = new Vector2(region.U1, region.V1);
                uv[2] = new Vector2(region.U1, region.V0);
                uv[3] = new Vector2(region.U0, region.V0);
                Array.Fill(tint, new Color(region.R, region.G, region.B, region.A));
                Mesh.vertices = vertices;
                Mesh.uv = uv;
                Mesh.colors = tint;
                Mesh.RecalculateBounds();
                renderer.sharedMaterial = material;
                renderer.sortingOrder = order;
                Object.SetActive(true);
            }
        }
    }
}
