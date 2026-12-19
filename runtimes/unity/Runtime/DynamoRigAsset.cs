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
        }

        [SerializeField, HideInInspector] private byte[] package;
        [SerializeField, HideInInspector] private byte[] manifest;
        [SerializeField, HideInInspector] private Material[] materials;
        [SerializeField, HideInInspector] private Clip[] clips = Array.Empty<Clip>();

        public int ClipCount => clips.Length;
        public Clip GetClip(int index) => clips[index];

        internal int MaterialCount => materials.Length;
        internal Material MaterialAt(int index) => materials[index];

        internal void SetImportedData(byte[] payload, byte[] atlas, Material[] textures, Clip[] animations)
        {
            package = payload;
            manifest = atlas;
            materials = textures;
            clips = animations;
        }

        internal NativeRig Open()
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
