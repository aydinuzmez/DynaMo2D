using System;
using System.IO;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

[assembly: InternalsVisibleTo("DynaMo2D.Runtime.Editor")]

namespace DynaMo2D.Runtime
{
    internal sealed class NativeRig : SafeHandleZeroOrMinusOneIsInvalid
    {
        internal NativeRig() : base(true) {}
        protected override bool ReleaseHandle()
        {
            Native.dynamo_unity_destroy(handle);
            return true;
        }

        internal static NativeRig Open(byte[] bytes)
        {
            var error = new byte[1024];
            var rig = Native.dynamo_unity_create(bytes, (UIntPtr)bytes.Length, error, (UIntPtr)error.Length);
            if (!rig.IsInvalid) return rig;
            rig.Dispose();
            throw new InvalidDataException(Message(error));
        }

        internal NativeRig Instantiate()
        {
            var rig = Native.dynamo_unity_instantiate(this);
            if (!rig.IsInvalid) return rig;
            rig.Dispose();
            throw new InvalidOperationException("Cannot instantiate the Unity runtime package.");
        }

        internal int Bind(byte[] manifest)
        {
            var error = new byte[1024];
            var count = Native.dynamo_unity_bind_atlas(this, manifest, (UIntPtr)manifest.Length,
                                                     error, (UIntPtr)error.Length);
            if (count < 0) throw new InvalidDataException(Message(error));
            return count;
        }

        private static string Message(byte[] bytes)
        {
            int end = Array.IndexOf(bytes, (byte)0);
            return Encoding.UTF8.GetString(bytes, 0, end < 0 ? bytes.Length : end);
        }
    }

    internal static class Native
    {
        private const string Library = "dynamo_runtime_bridge";

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern NativeRig dynamo_unity_instantiate(NativeRig source);

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_bone_world(NativeRig rig, uint index, [Out] double[] matrix);

        [StructLayout(LayoutKind.Sequential)]
        internal struct EventView
        {
            internal ulong Id;
            internal long Tick;
            internal double Number;
            internal IntPtr Name, Text;
            internal uint NameSize, TextSize, Kind, Boolean;
        }

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_events(NativeRig rig, int clip, long from, long elapsed, int repeat);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_event(NativeRig rig, uint index, out EventView marker);

        [StructLayout(LayoutKind.Sequential)]
        internal struct LayerInput
        {
            internal long Tick;
            internal double Weight;
            internal int Clip, Additive;
        }

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_mix(NativeRig rig, [In] LayerInput[] layers, uint count);

        [StructLayout(LayoutKind.Sequential)]
        internal struct TextureBinding
        {
            internal IntPtr Page;
            internal uint X, Y, Width, Height;
            internal uint SourceWidth, SourceHeight, TrimX, TrimY, TrimWidth, TrimHeight, Rotated;
        }

        [StructLayout(LayoutKind.Sequential)]
        internal struct LocalTransform
        {
            internal float M00, M01, M10, M11, X, Y;
        }

        [StructLayout(LayoutKind.Sequential)]
        internal struct DrawInfo
        {
            internal uint Texture, Vertices, Indices;
            internal float R, G, B, A, Sr, Sg, Sb;
            internal uint Blend, Mask;
        }

        [StructLayout(LayoutKind.Sequential)]
        internal struct DrawVertex
        {
            internal float X, Y, U, V;
        }

        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern NativeRig dynamo_unity_create(byte[] data, UIntPtr length, [Out] byte[] error, UIntPtr capacity);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern void dynamo_unity_destroy(IntPtr rig);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern IntPtr dynamo_unity_atlas(NativeRig rig);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_bind_atlas(NativeRig rig, byte[] data, UIntPtr length, [Out] byte[] error, UIntPtr capacity);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_texture(NativeRig rig, uint index, out TextureBinding texture);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_clip_count(NativeRig rig);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern IntPtr dynamo_unity_clip(NativeRig rig, uint index, out long duration);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_sample(NativeRig rig, int clip, long tick);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_clip_loop(NativeRig rig, uint index, out long start, out long end);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_bone_count(NativeRig rig);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern IntPtr dynamo_unity_bone(NativeRig rig, uint index, out IntPtr name);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_bone_override(NativeRig rig, uint index, in LocalTransform local, int clip, long tick);
        [DllImport(Library, EntryPoint = "dynamo_unity_bone_override", CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_clear_override(NativeRig rig, uint index, IntPtr noTransform, int clip, long tick);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_appearance(NativeRig rig, int operation,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string id, [MarshalAs(UnmanagedType.LPUTF8Str)] string key,
            int frame, int clip, long tick);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_draw(NativeRig rig, uint index, out DrawInfo draw);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        internal static extern int dynamo_unity_geometry(NativeRig rig, uint index, [Out] DrawVertex[] vertices,
            uint vertexCount, [Out] int[] indices, uint indexCount);
    }
}
