using System;
using System.Collections;
using DynaMo2D.Runtime;
using UnityEngine;

public sealed class PackagedRigSmoke : MonoBehaviour
{
    public DynamoRigPlayer json;
    public DynamoRigPlayer binary;
    public Camera cameraUnderTest;

    private IEnumerator Start()
    {
        yield return null;
        var target = new RenderTexture(64, 32, 24, RenderTextureFormat.ARGB32);
        var pixels = new Texture2D(64, 32, TextureFormat.RGBA32, false);
        cameraUnderTest.targetTexture = target;
        try
        {
            if (json.Asset.ClipCount != 1 || binary.Asset.ClipCount != 1 ||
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
            json.Play(0);
            binary.Play(0);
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
            if (json.CurrentTick != 4800 || binary.CurrentTick != 4800)
                throw new Exception("Packaged playback did not reach the final key.");
            cameraUnderTest.cullingMask = 1 << json.gameObject.layer;
            CheckFrame(pixels, 40);
            cameraUnderTest.cullingMask = 1 << binary.gameObject.layer;
            CheckFrame(pixels, 40);
            Debug.Log("DYNAMO_UNITY_PACKAGED_RUNTIME_PASS");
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

    private void CheckFrame(Texture2D pixels, int center)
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
            bool expected = index % 64 >= center - 8 && index % 64 < center + 8 &&
                            index / 64 >= 8 && index / 64 < 24;
            var red = c.r == 255 && c.g == 0 && c.b == 0;
            if (red != expected || (!expected && (c.r != 0 || c.g != 0 || c.b != 0)))
                throw new Exception($"Texture oracle at center={center}, ({index % 64},{index / 64}): {c}.");
        }
    }
}
