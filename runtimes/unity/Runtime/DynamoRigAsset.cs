using System;
using UnityEngine;

namespace DynaMo2D.Runtime
{
    public sealed class DynamoRigAsset : ScriptableObject
    {
        [Serializable]
        public struct Clip
        {
            public string Name;
            public long DurationTicks;
            public long LoopStartTick;
            public long LoopEndTick;
        }

        [Serializable]
        public struct Bone
        {
            public string StableId;
            public string Name;
        }

        [SerializeField, HideInInspector] private byte[] package;
        [SerializeField, HideInInspector] private byte[] manifest;
        [SerializeField, HideInInspector] private Material[] materials;
        [SerializeField, HideInInspector] private Clip[] clips = Array.Empty<Clip>();

        [SerializeField, HideInInspector] private Bone[] bones = Array.Empty<Bone>();

        [NonSerialized] private NativeRig template;

        public int BoneCount => bones.Length;
        public Bone GetBone(int index) => bones[index];

        [SerializeField, HideInInspector] internal Shader RegionShader;

        public int ClipCount => clips.Length;
        public Clip GetClip(int index) => clips[index];

        internal int MaterialCount => materials.Length;
        internal Material MaterialAt(int index) => materials[index];

        internal void SetImportedData(byte[] payload, byte[] atlas, Material[] textures, Clip[] animations, Bone[] bindings)
        {
            OnDisable();
            package = payload;
            manifest = atlas;
            materials = textures;
            clips = animations;
            bones = bindings;
        }

        internal NativeRig Open() => (template ??= OpenTemplate()).Instantiate();

        private void OnDisable()
        {
            template?.Dispose();
            template = null;
        }

        private NativeRig OpenTemplate()
        {
            var rig = NativeRig.Open(package);
            try
            {
                if (rig.Bind(manifest) != materials.Length)
                    throw new InvalidOperationException("Imported materials do not match the package atlas.");
                return rig;
            }
            catch
            {
                rig.Dispose();
                throw;
            }
        }
    }
}
