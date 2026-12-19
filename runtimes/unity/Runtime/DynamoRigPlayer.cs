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

        private readonly List<RegionView> views = new List<RegionView>();
        private NativeRig rig;
        private int playingClip;
        private double playStarted;
        private bool playing;
        public long CurrentTick { get; private set; }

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
                if (playOnEnable && asset.ClipCount > 0) Play(initialClip);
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
            playing = false;
            Present(-1, 0);
        }

        public void Seek(int clip, long tick)
        {
            playing = false;
            Present(clip, tick);
        }

        public void Play(int clip)
        {
            if (clip < 0) throw new ArgumentOutOfRangeException(nameof(clip));
            Present(clip, 0);
            playingClip = clip;
            playStarted = Time.unscaledTimeAsDouble;
            playing = true;
        }

        private void Update()
        {
            if (!playing) return;
            long duration = asset.GetClip(playingClip).DurationTicks;
            long tick = (long)Math.Min(duration, Math.Max(0, (Time.unscaledTimeAsDouble - playStarted) * TicksPerSecond));
            if (tick != CurrentTick)
            {
                try { Present(playingClip, tick); }
                catch (Exception error)
                {
                    Release();
                    Debug.LogError($"DynaMo runtime: {error.Message}", this);
                    return;
                }
            }
            if (tick >= duration) playing = false;
        }

        private void Present(int clip, long tick)
        {
            if (asset == null || !isActiveAndEnabled)
                throw new InvalidOperationException("Assign an imported rig to an enabled player.");
            if (clip < -1 || clip >= asset.ClipCount || tick < 0 ||
                (clip == -1 ? tick != 0 : tick > asset.GetClip(clip).DurationTicks))
                throw new ArgumentOutOfRangeException(nameof(tick), "Choose a valid clip and tick.");
            rig ??= asset.Open();
            int count = Native.dynamo_unity_sample(rig, clip, tick);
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
            CurrentTick = tick;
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
