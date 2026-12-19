# Batch pipeline

Use the desktop build's command-line entry point to run a versioned JSON settings file without opening a window:

```text
foundation_editor --batch settings.json new-output-directory [absolute-ffmpeg-path]
```

On macOS, use the executable inside the editor app bundle. The standalone `foundation_headless` executable still provides the project CLI and single-package `export-runtime` command. Batch media rendering requires a supported hardware graphics device. APNG and WebM require an explicit trusted FFmpeg executable with the relevant encoders. The settings file cannot choose the executable.

Use either `project` to read an existing project or `importPSD` to import one to 32 supported layered PSD files into a new project. Paths in the settings are relative to the settings file or absolute. Imports use the native PSD importer and save a portable `imported.dynamo` with its artwork. The source files remain unchanged. For example:

```json
{"version":1,"importPSD":["character.psd","props.psd"],"atlas":{"size":1024}}
```

Each export object is optional. For an existing project, specify at least one:

```json
{
  "version": 1,
  "project": "character.dynamo",
  "atlas": {"size": 1024, "padding": 2, "maxPages": 8, "trim": true, "rotate": false},
  "runtime": {},
  "media": {"format": "png", "width": 512, "height": 512, "fps": 24,
            "first": 0, "last": 0, "transparent": true, "centerX": 0, "centerY": 0, "zoom": 1}
}
```

- `atlas` packs project textures into `atlas/atlas.json` and PNG pages. Default page size is 2048 pixels.
- `runtime` writes `runtime.json` and `runtime.bytes`. Set `rig` to the 32-digit hexadecimal object ID for a multi-rig project. Include `atlas` for textured runtime exports.
- `media` supports `png` frames, `ora` layered stills, `apng` and `webm` with VP9 and optional Opus audio from the clip. Set `clip` to its 32-digit hexadecimal object ID for animated output. Without a clip, use frame zero for PNG or OpenRaster. OpenRaster uses one frame. Frame ranges are inclusive. The camera center is in world units and zoom is pixels per world unit. The default settings are shown above.

The output directory must be new, with an existing parent directory. A successful run publishes the entire directory after every requested operation succeeds. The CLI emits a JSON result with `ok`, `code` and `message`. Exit status is 0 on success, 2 for invalid invocation, settings or destination, and 1 for an operation failure. GPU diagnostics may appear separately on stderr.

The focused integration test is `python3 tests/batch_pipeline.py EDITOR FFMPEG`. It requires a supported GPU and an installed FFmpeg, and uses disposable files.
