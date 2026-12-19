using System;
using System.IO;
using System.Runtime.InteropServices;
using UnityEngine;
public static class RigSmoke {
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    delegate int PageSize(IntPtr page, out uint width, out uint height);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    delegate int BindRegion(IntPtr page, uint x, uint y, uint width, uint height, int rotated);
    [DllImport("dynamo_runtime_bridge", CallingConvention=CallingConvention.Cdecl)]
    static extern int dynamo_runtime_sample_bound_region_fixture(byte[] package, UIntPtr length, int binary,
        long tick, byte[] manifest, UIntPtr manifestLength, [Out] double[] xy, PageSize pageSize, BindRegion bind);
    public static void Run() {
        string root = Application.dataPath;
        var texture = new Texture2D(2, 2, TextureFormat.RGBA32, false);
        if (!texture.LoadImage(File.ReadAllBytes(Path.Combine(root,"page.png"))) ||
            texture.width != 2 || texture.height != 2) throw new Exception("Atlas PNG dimensions differ");
        PageSize pageSize = (IntPtr page, out uint width, out uint height) => {
            width = (uint)texture.width;
            height = (uint)texture.height;
            return Marshal.PtrToStringAnsi(page) == "page.png" ? 1 : 0;
        };
        var atlas = File.ReadAllBytes(Path.Combine(root,"atlas.json"));
        using (var cameraScope = new FixtureCamera()) {
            Rect? selected = null;
            BindRegion bind = (page, x, y, width, height, rotated) => {
                if (Marshal.PtrToStringAnsi(page) != "page.png" || x != 0 || y != 0 ||
                    width != 2 || height != 2 || rotated != 0) return 0;
                selected = new Rect(x, texture.height - y - height, width, height);
                return 1;
            };
            for (int binary=0; binary<2; binary++) {
                var bytes = File.ReadAllBytes(Path.Combine(root,binary==0?"fixture.json":"fixture.bytes"));
                foreach (long tick in new long[]{0,2400,4800}) {
                    var xy = new double[2];
                    int expected = (int)(tick/2400)-1;
                    selected = null;
                    if (dynamo_runtime_sample_bound_region_fixture(bytes,(UIntPtr)bytes.Length,binary,tick,atlas,(UIntPtr)atlas.Length,xy,pageSize,bind)!=1 || !selected.HasValue ||
                        Math.Abs(xy[0]-expected)>1e-9 || Math.Abs(xy[1])>1e-9) throw new Exception("Unexpected rig sample");
                    cameraScope.Check(texture, selected.Value, (float)xy[0],expected);
                    Debug.Log($"PRO-064 Unity {(binary == 0 ? "JSON" : "binary")} tick={tick} x={xy[0]} 64 pixels PASS");
                }
            }
        }
        Debug.Log("DYNAMO_UNITY_JSON_BINARY_ANIMATED_TEXTURE_PASS");
    }
    sealed class FixtureCamera : IDisposable {
        GameObject cameraObject = new GameObject("Camera");
        GameObject spriteObject = new GameObject("Rig region");
        Camera camera;
        RenderTexture target = new RenderTexture(64,32,24);
        Texture2D result = new Texture2D(64,32,TextureFormat.RGBA32,false);
        public FixtureCamera() {
            camera=cameraObject.AddComponent<Camera>();
            camera.transform.position=new Vector3(0,0,-10);
            camera.orthographic=true; camera.orthographicSize=1; camera.aspect=2;
            camera.clearFlags=CameraClearFlags.SolidColor; camera.backgroundColor=Color.black;
            camera.targetTexture=target;
            spriteObject.AddComponent<SpriteRenderer>();
        }
        public void Check(Texture2D texture, Rect region, float x,int expected) {
            var renderer = spriteObject.GetComponent<SpriteRenderer>();
            var previous = renderer.sprite;
            renderer.sprite = Sprite.Create(texture, region, new Vector2(.5f,.5f), 4);
            if (previous != null) UnityEngine.Object.DestroyImmediate(previous);
            spriteObject.transform.position=new Vector3(x,0,0);
            camera.Render();
            RenderTexture.active=target;
            result.ReadPixels(new Rect(0,0,64,32),0,0); result.Apply();
            RenderTexture.active=null;
            var pixels=result.GetPixels32();
            int cx=32+16*expected;
            int count=0;
            for(int i=0;i<pixels.Length;i++) {
                var c=pixels[i]; bool red=c.r==255 && c.g==0 && c.b==0;
                if(red) { count++; if(i%64<cx-4 || i%64>=cx+4 || i/64<12 || i/64>=20) throw new Exception("Texture outside expected bounds"); }
            }
            if(count!=64) throw new Exception("Unexpected red pixel count "+count);
        }
        public void Dispose() { UnityEngine.Object.DestroyImmediate(cameraObject); UnityEngine.Object.DestroyImmediate(spriteObject); target.Release(); }
    }
}
