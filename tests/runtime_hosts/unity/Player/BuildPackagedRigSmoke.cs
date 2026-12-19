using System;
using System.IO;
using System.Linq;
using DynaMo2D.Runtime;
using UnityEditor;
using UnityEditor.Build;
using UnityEditor.Build.Reporting;
using UnityEditor.SceneManagement;
using UnityEngine;

public static class BuildPackagedRigSmoke
{
    private const string Json = "Assets/Fixture/rig-json.dynrt";
    private const string Binary = "Assets/Fixture/rig-binary.dynrt";
    private const string Page = "Assets/Fixture/page.png";

    public static void Run()
    {
        AssetDatabase.ImportAsset(Json, ImportAssetOptions.ForceUpdate | ImportAssetOptions.ForceSynchronousImport);
        AssetDatabase.ImportAsset(Binary, ImportAssetOptions.ForceUpdate | ImportAssetOptions.ForceSynchronousImport);
        foreach (var name in new[] { "rig-json.dynrt", "rig-binary.dynrt" })
            AssetDatabase.ImportAsset($"Assets/Mesh/{name}", ImportAssetOptions.ForceUpdate | ImportAssetOptions.ForceSynchronousImport);
        RequireRig(Json);
        RequireRig(Binary);
        var jsonId = AssetDatabase.AssetPathToGUID(Json);
        var binaryId = AssetDatabase.AssetPathToGUID(Binary);
        var original = File.ReadAllBytes(Page);
        var colored = new Texture2D(2, 2, TextureFormat.RGBA32, false);
        colored.SetPixels32(Enumerable.Repeat(new Color32(0, 255, 0, 255), 4).ToArray());
        colored.Apply();
        try
        {
            File.WriteAllBytes(Page, colored.EncodeToPNG());
            AssetDatabase.Refresh(ImportAssetOptions.ForceSynchronousImport);
            RequireColor(Json, Color.green);
            RequireColor(Binary, Color.green);
        }
        finally
        {
            File.WriteAllBytes(Page, original);
            AssetDatabase.Refresh(ImportAssetOptions.ForceSynchronousImport);
            UnityEngine.Object.DestroyImmediate(colored);
        }
        RequireColor(Json, Color.red);
        RequireColor(Binary, Color.red);
        if (jsonId != AssetDatabase.AssetPathToGUID(Json) || binaryId != AssetDatabase.AssetPathToGUID(Binary))
            throw new Exception("Reimport changed a package GUID.");
        Debug.Log("DYNAMO_UNITY_IMPORT_REIMPORT_PASS");

        var scene = EditorSceneManager.NewScene(NewSceneSetup.EmptyScene);
        var fixture = new GameObject("Runtime Fixture").AddComponent<PackagedRigSmoke>();
        fixture.json = AddPlayer("JSON", RequireRig(Json), 8);
        fixture.binary = AddPlayer("binary", RequireRig(Binary), 9);
        fixture.appearanceJson = AddPlayer("Appearance JSON", RequireRig("Assets/Appearance/rig-json.dynrt"), 10);
        fixture.appearanceBinary = AddPlayer("Appearance binary", RequireRig("Assets/Appearance/rig-binary.dynrt"), 11);
        fixture.appearanceJsonPeer = AddPlayer("Appearance JSON peer", fixture.appearanceJson.Asset, 12);
        fixture.appearanceBinaryPeer = AddPlayer("Appearance binary peer", fixture.appearanceBinary.Asset, 13);
        fixture.meshJson = AddPlayer("Mesh JSON", RequireRig("Assets/Mesh/rig-json.dynrt"), 14);
        fixture.meshBinary = AddPlayer("Mesh binary", RequireRig("Assets/Mesh/rig-binary.dynrt"), 15);
        fixture.meshPoses = Enumerable.Range(0, 3).Select(index =>
            AssetDatabase.LoadAssetAtPath<TextAsset>($"Assets/Mesh/pose-{index}.txt")).ToArray();
        fixture.meshFrames = Enumerable.Range(0, 3).Select(index => {
            var path = $"Assets/Mesh/frame-{index}.png";
            var importer = (TextureImporter)AssetImporter.GetAtPath(path);
            importer.isReadable = true;
            importer.textureCompression = TextureImporterCompression.Uncompressed;
            importer.mipmapEnabled = false;
            importer.SaveAndReimport();
            return AssetDatabase.LoadAssetAtPath<Texture2D>(path);
        }).ToArray();
        var variants = new[] { "json", "binary", "reversed" };
        fixture.constraintPlayers = variants.Select((name, index) => AddPlayer(name,
            RequireRig($"Assets/Constraints/{name}/rig.dynrt"), 16 + index)).ToArray();
        fixture.constraintPeers = variants.Take(2).Select((name, index) => AddPlayer(
            name + " peer", fixture.constraintPlayers[index].Asset, 16 + index)).ToArray();
        fixture.constraintPoses = variants.Select(name =>
            AssetDatabase.LoadAssetAtPath<TextAsset>($"Assets/Constraints/{name}/poses.txt")).ToArray();
        var renderVariants = new[] { "json", "binary", "inverse", "additive", "multiply", "screen" };
        fixture.renderPlayers = renderVariants.Select((name, index) => AddPlayer(name,
            RequireRig($"Assets/Render/{name}/rig.dynrt"), 20 + index)).ToArray();
        fixture.renderFrames = renderVariants.SelectMany(name => Enumerable.Range(0, 2).Select(index => {
            var path = $"Assets/Render/{name}/frame-{index}.png";
            var importer = (TextureImporter)AssetImporter.GetAtPath(path);
            importer.isReadable = true;
            importer.textureCompression = TextureImporterCompression.Uncompressed;
            importer.mipmapEnabled = false;
            importer.SaveAndReimport();
            return AssetDatabase.LoadAssetAtPath<Texture2D>(path);
        })).ToArray();
        var camera = new GameObject("Runtime Camera").AddComponent<Camera>();
        fixture.cameraUnderTest = camera;
        camera.transform.position = new Vector3(0, 0, -10);
        camera.orthographic = true;
        camera.orthographicSize = 2;
        camera.aspect = 2;
        camera.clearFlags = CameraClearFlags.SolidColor;
        camera.allowHDR = false;
        camera.allowMSAA = false;
        camera.backgroundColor = Color.black;
        const string scenePath = "Assets/RuntimeFixture.unity";
        if (!EditorSceneManager.SaveScene(scene, scenePath))
            throw new Exception("Could not save the fixture scene.");
        PlayerSettings.colorSpace = ColorSpace.Linear;
        PlayerSettings.SetArchitecture(NamedBuildTarget.Standalone, 1);
        var output = Environment.GetEnvironmentVariable("DYNAMO_UNITY_PLAYER_OUTPUT");
        if (string.IsNullOrEmpty(output)) throw new Exception("Missing disposable player output.");
        var report = BuildPipeline.BuildPlayer(new BuildPlayerOptions {
            scenes = new[] { scenePath },
            locationPathName = output,
            target = BuildTarget.StandaloneOSX,
            options = BuildOptions.None
        });
        if (report.summary.result != BuildResult.Succeeded)
            throw new Exception($"Packaged player build failed: {report.summary.result}.");
        Debug.Log("DYNAMO_UNITY_PLAYER_BUILD_PASS");
    }

    private static DynamoRigAsset RequireRig(string path)
    {
        var asset = AssetDatabase.LoadAssetAtPath<DynamoRigAsset>(path);
        if (asset == null || asset.ClipCount != (path.StartsWith("Assets/Appearance/") ? 3 : (path.StartsWith("Assets/Mesh/") || path.StartsWith("Assets/Constraints/") || path.StartsWith("Assets/Render/")) ? 1 : 4)) throw new Exception($"Rig import failed: {path}.");
        return asset;
    }

    private static void RequireColor(string path, Color expected)
    {
        var texture = AssetDatabase.LoadAllAssetsAtPath(path).OfType<Texture2D>().Single();
        if (texture.GetPixel(0, 0) != expected) throw new Exception($"Dependency reimport did not refresh {path}.");
    }

    private static DynamoRigPlayer AddPlayer(string name, DynamoRigAsset asset, int layer)
    {
        var root = new GameObject(name) { layer = layer };
        var player = root.AddComponent<DynamoRigPlayer>();
        var serialized = new SerializedObject(player);
        serialized.FindProperty("asset").objectReferenceValue = asset;
        serialized.ApplyModifiedPropertiesWithoutUndo();
        if (player.Asset != asset || player.Asset == null)
            throw new Exception($"Could not serialize the {name} rig reference.");
        return player;
    }
}
