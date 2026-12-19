using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using UnityEditor;
using UnityEditor.AssetImporters;
using UnityEngine;

namespace DynaMo2D.Runtime.Editor
{
    [ScriptedImporter(4, "dynrt")]
    public sealed class DynamoRigImporter : ScriptedImporter
    {
        private const int FileLimit = 64 * 1024 * 1024;
        private const long TextureBudget = 128L * 1024 * 1024;

        public override void OnImportAsset(AssetImportContext context)
        {
            var created = new List<UnityEngine.Object>();
            var pages = new Dictionary<string, Texture2D>(StringComparer.Ordinal);
            try
            {
                var payload = ReadLocal(context.assetPath);
                using var native = NativeRig.Open(payload);
                var name = Marshal.PtrToStringUTF8(Native.dynamo_unity_atlas(native));
                var directory = DirectoryOf(context.assetPath);
                var atlasPath = string.IsNullOrEmpty(name) ? null : $"{directory}/{name}";
                var manifest = Array.Empty<byte>();
                if (atlasPath != null)
                {
                    context.DependsOnSourceAsset(atlasPath);
                    manifest = ReadLocal(atlasPath);
                }
                var count = native.Bind(manifest);
                var materials = new Material[count];
                const string shaderPath = "Packages/org.dynamo2d.runtime/Runtime/DynamoRegion.shader";
                context.DependsOnArtifact(shaderPath);
                var shader = AssetDatabase.LoadAssetAtPath<Shader>(shaderPath);
                if (shader == null) throw new InvalidDataException("The DynaMo2D region shader is missing.");
                var atlasDirectory = atlasPath == null ? directory : DirectoryOf(atlasPath);
                long imageBytes = 0;
                for (int index = 0; index < count; ++index)
                {
                    if (Native.dynamo_unity_texture(native, (uint)index, out var region) != 1)
                        throw new InvalidDataException("The atlas texture binding is missing.");
                    var pagePath = $"{atlasDirectory}/{Marshal.PtrToStringUTF8(region.Page)}";
                    if (!pages.TryGetValue(pagePath, out var page))
                    {
                        context.DependsOnSourceAsset(pagePath);
                        var png = ReadLocal(pagePath);
                        var (pageWidth, pageHeight) = PngSize(png);
                        Reserve(ref imageBytes, pageWidth, pageHeight);
                        page = new Texture2D(2, 2, TextureFormat.RGBA32, false);
                        pages.Add(pagePath, page);
                        if (!ImageConversion.LoadImage(page, png) || page.width != pageWidth || page.height != pageHeight)
                            throw new InvalidDataException($"Cannot decode atlas page {pagePath}.");
                    }
                    Reserve(ref imageBytes, region.SourceWidth, region.SourceHeight);
                    var texture = Reconstruct(page, region);
                    created.Add(texture);
                    var material = new Material(shader) { name = $"Region {index + 1}", mainTexture = texture };
                    created.Add(material);
                    materials[index] = material;
                }
                var clips = new DynamoRigAsset.Clip[Native.dynamo_unity_clip_count(native)];
                for (int index = 0; index < clips.Length; ++index)
                {
                    var clip = Native.dynamo_unity_clip(native, (uint)index, out long duration);
                    if (Native.dynamo_unity_clip_loop(native, (uint)index, out long start, out long end) != 1)
                        throw new InvalidDataException("The package clip loop range is missing.");
                    clips[index] = new DynamoRigAsset.Clip { Name = Marshal.PtrToStringUTF8(clip),
                        DurationTicks = duration, LoopStartTick = start, LoopEndTick = end };
                }
                var bones = new DynamoRigAsset.Bone[Native.dynamo_unity_bone_count(native)];
                for (int index = 0; index < bones.Length; ++index)
                {
                    var id = Native.dynamo_unity_bone(native, (uint)index, out var boneName);
                    if (id == IntPtr.Zero) throw new InvalidDataException("The package bone identity is missing.");
                    bones[index] = new DynamoRigAsset.Bone { StableId = Marshal.PtrToStringUTF8(id),
                        Name = Marshal.PtrToStringUTF8(boneName) };
                }
                if (Native.dynamo_unity_sample(native, -1, 0) < 0)
                    throw new InvalidDataException("The package Setup pose cannot be rendered.");
                var asset = ScriptableObject.CreateInstance<DynamoRigAsset>();
                created.Add(asset);
                asset.name = Path.GetFileNameWithoutExtension(context.assetPath);
                asset.RegionShader = shader;
                asset.SetImportedData(payload, manifest, materials, clips, bones);
                for (int index = 0; index < materials.Length; ++index)
                {
                    context.AddObjectToAsset($"texture-{index}", materials[index].mainTexture);
                    context.AddObjectToAsset($"material-{index}", materials[index]);
                }
                context.AddObjectToAsset("rig", asset);
                context.SetMainObject(asset);
                created.Clear();
            }
            catch (Exception error)
            {
                context.LogImportError($"DynaMo package import failed: {error.Message}");
            }
            finally
            {
                foreach (var page in pages.Values) DestroyImmediate(page);
                foreach (var item in created) DestroyImmediate(item);
            }
        }

        private static string DirectoryOf(string path) => Path.GetDirectoryName(path).Replace('\\', '/');

        private static byte[] ReadLocal(string assetPath)
        {
            if (!assetPath.StartsWith("Assets/", StringComparison.Ordinal))
                throw new InvalidDataException("Import the package under the Unity Assets directory.");
            var full = Path.GetFullPath(assetPath);
            var root = Path.GetFullPath("Assets");
            if (!full.StartsWith(root + Path.DirectorySeparatorChar, StringComparison.Ordinal))
                throw new InvalidDataException("Package input escapes the Unity Assets directory.");
            for (string path = full; ; path = Path.GetDirectoryName(path))
            {
                if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
                    throw new InvalidDataException($"Symbolic links are not supported in package dependencies: {assetPath}.");
                if (path == root) break;
            }
            using var file = new FileStream(full, FileMode.Open, FileAccess.Read, FileShare.Read);
            if (file.Length <= 0 || file.Length > FileLimit)
                throw new InvalidDataException($"Invalid input size: {assetPath}.");
            var bytes = new byte[(int)file.Length];
            for (int offset = 0; offset < bytes.Length;)
            {
                int count = file.Read(bytes, offset, bytes.Length - offset);
                if (count == 0) throw new EndOfStreamException(assetPath);
                offset += count;
            }
            if (file.ReadByte() != -1) throw new InvalidDataException($"Input changed: {assetPath}.");
            return bytes;
        }

        private static (int, int) PngSize(byte[] png)
        {
            if (png.Length < 24 || BinaryPrimitives.ReadUInt64BigEndian(png.AsSpan(0, 8)) != 0x89504e470d0a1a0aUL ||
                BinaryPrimitives.ReadUInt32BigEndian(png.AsSpan(12, 4)) != 0x49484452)
                throw new InvalidDataException("Expected a PNG atlas page.");
            int width = BinaryPrimitives.ReadInt32BigEndian(png.AsSpan(16, 4));
            int height = BinaryPrimitives.ReadInt32BigEndian(png.AsSpan(20, 4));
            if (width < 1 || height < 1 || width > 4096 || height > 4096)
                throw new InvalidDataException("Atlas page dimensions exceed the import limit.");
            return (width, height);
        }

        private static void Reserve(ref long bytes, long width, long height)
        {
            if (width < 1 || height < 1 || width > 4096 || height > 4096)
                throw new InvalidDataException("Texture dimensions exceed the import limit.");
            bytes += width * height * 4;
            if (bytes > TextureBudget)
                throw new InvalidDataException("Decoded textures exceed the import budget.");
        }

        private static Texture2D Reconstruct(Texture2D page, Native.TextureBinding region)
        {
            if ((ulong)region.X + region.Width > (uint)page.width ||
                (ulong)region.Y + region.Height > (uint)page.height)
                throw new InvalidDataException("An atlas rectangle exceeds its decoded page.");
            int width = (int)region.SourceWidth, height = (int)region.SourceHeight;
            var source = page.GetPixels32();
            var pixels = new Color32[width * height];
            for (int y = 0; y < region.TrimHeight; ++y)
            {
                for (int x = 0; x < region.TrimWidth; ++x)
                {
                    int px = (int)region.X + (region.Rotated == 0 ? x : (int)region.TrimHeight - 1 - y);
                    int py = (int)region.Y + (region.Rotated == 0 ? y : x);
                    int tx = (int)region.TrimX + x, ty = (int)region.TrimY + y;
                    var rgba = source[(page.height - 1 - py) * page.width + px];
                    if (rgba.a != 255)
                    {
                        byte Premultiply(byte channel) => (byte)Mathf.RoundToInt(255 *
                            Mathf.LinearToGammaSpace(Mathf.GammaToLinearSpace(channel / 255f) * (rgba.a / 255f)));
                        rgba = new Color32(Premultiply(rgba.r), Premultiply(rgba.g), Premultiply(rgba.b), rgba.a);
                    }
                    pixels[(height - 1 - ty) * width + tx] = rgba;
                }
            }
            var texture = new Texture2D(width, height, TextureFormat.RGBA32, false) {
                name = "DynaMo Texture", wrapMode = TextureWrapMode.Clamp, filterMode = FilterMode.Bilinear
            };
            texture.SetPixels32(pixels);
            texture.Apply();
            return texture;
        }
    }
}
