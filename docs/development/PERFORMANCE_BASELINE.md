# Foundation performance baseline

Measured 5 December 2026 on a Mac16,7 with Apple M4 Pro, 14 CPU cores, 20 GPU cores, 24 GiB unified memory and a Retina display at 2× scaling. The OS was macOS 26.6.1 (25G76). Builds used Apple Clang 21 and CMake 4.2.3. Desktop measurements used the ARM64 Release editor with canonical vcpkg packages for patched Qt 6.10.2 and Dawn 20260219.200501 on Metal. Other local validation work and desktop applications were active. The results are a local baseline.

| Metric | Result | Method |
| --- | --- | --- |
| Editor startup | 189.339 ms median (181.583–282.149 ms) | Seven launches. C++ entry to successful return from initial presentation |
| Resize response | 4.824 ms median (3.568–6.876 ms) | Resize request to presentation at the new physical size |
| Restore response | 539.816 ms median (528.839–547.474 ms) | Restore request to resumed presentation, including the macOS restore animation |
| Editor teardown | 5.065 ms median (0.718–8.898 ms) | Qt about-to-quit notification through return from window, renderer, engine and application teardown |
| Headless process | 5.025 ms median (2.094–21.621 ms) | 25 warm invocations including process launch, logging and shutdown |
| Idle CPU | 0.10% of one logical CPU | 0.01 seconds of process CPU time over 10.12 seconds after a three-second settling period. Process CPU time is reported to hundredths of a second |
| Idle RSS | 114.17 MiB median (114.06–114.22 MiB) | 11 samples of process RSS. Shared memory and driver allocations may be counted differently by other tools |
| Stopwatch read | 13.1 ns median | Google Benchmark Release, five repetitions |
| Engine start and stop | 13.3 ns and 13.7 ns median | Manual elapsed timing of each transition with no log sink, five repetitions. The stopwatch itself accounts for most of these measurements |
| GPU frame time and frame pacing | Unmeasured | Presentation return measures CPU-observed submission and window response. The idle viewport draws on demand. GPU timestamps and a continuous pacing workload are absent |

At 2× scaling, the initial and resized frames were 1700 × 1066 and 2040 × 1226 pixels. The Metal adapter reported Apple M4 Pro. The native window capture showed the turquoise triangle against the dark clear color. Seven consecutive canonical launches, resizes, minimize/restore cycles and clean shutdowns passed after the GUI event loop change. GPU allocation accounting and leak profiling remain unmeasured.

## Reproduce

Build the two Release targets using the [build guide](BUILD_GUIDE.md). Run the measurement script in a logged-in macOS session.

```sh
python3 scripts/measure_foundation_macos.py \
  build/mac-arm64-editor-release/editor/foundation_editor.app/Contents/MacOS/foundation_editor \
  build/mac-arm64-release/foundation_headless

cmake --preset mac-arm64-release -DFOUNDATION_BENCHMARKS=ON
cmake --build --preset mac-arm64-release
build/mac-arm64-release/benchmarks/foundation_benchmarks \
  --benchmark_min_time=0.02s --benchmark_repetitions=5 --benchmark_report_aggregates_only=true
```

The script saves individual smoke logs under `build/stabilization-metrics`. The benchmark emitted macOS CPU frequency and affinity metadata warnings. Use a consistent power mode and background workload for comparisons. Report cold launches separately and keep build configuration and dependency packaging consistent.

## Phase 02 project-core workloads

Measured on the same Apple M4 Pro, macOS 26.6.1, Apple Clang 21, CMake 4.2.3 and canonical ARM64 Release configuration. Google Benchmark 1.9.5 reports median wall time over three repeats. Synthetic fixtures use short names and branches of roughly 100 nodes. The 100,000-object case was exercised for every operation.

| Operation | 100 objects | 1,000 objects | 10,000 objects | 100,000 objects |
| --- | ---: | ---: | ---: | ---: |
| Create all in one transaction | 21.0 µs | 309 µs | 4.55 ms | 79.4 ms |
| Lookup and copy one short-name record | 12.8 ns | 21.4 ns | 41.1 ns | 78.8 ns |
| Traverse hierarchy | 1.63 µs | 46.6 µs | 0.733 ms | 10.0 ms |
| Evaluate all worlds into a runtime snapshot | 7.90 µs | 142 µs | 2.34 ms | 35.7 ms |
| Edit and reevaluate one branch | 12.1 µs | 20.4 µs | 32.4 µs | 50.9 µs |
| Execute one rename | 221 ns | 259 ns | 290 ns | 304 ns |
| Execute 16 renames as one transaction | 2.77 µs | 3.20 µs | 3.65 µs | 4.49 µs |
| Undo and redo one rename | 183 ns | 203 ns | 218 ns | 224 ns |
| Encode authoring JSON | 139 µs | 1.36 ms | 13.6 ms | 136 ms |
| Decode and validate authoring JSON | 256 µs | 2.55 ms | 25.6 ms | 266 ms |
| Peak process RSS during an isolated create run | 2.11 MiB | 2.83 MiB | 9.92 MiB | 80.0 MiB |
| Estimated history bytes for the create group | 32.0 kB | 318 kB | 3.18 MB | 31.8 MB |

Creation excludes fixture preparation and project destruction from its timing. World evaluation invalidates all branches outside the timer and includes snapshot construction. The incremental workload includes the edit and recalculation of one branch. Rename timings use no retained history except for the undo/redo benchmark. Encode/decode measure in-memory bytes and include destruction of the returned value. The 100,000-object project encoded to 26.2 MB. Peak RSS comes from `/usr/bin/time -l` and includes the process, command fixture, staging and retained history. History byte counts estimate retained journal memory.

An earlier validated-parser implementation took 12.47 s to decode that 100,000-object fixture in this benchmark. A separate SAX validation pass and regular DOM parse reduced the measured median to 266 ms while retaining duplicate-key and depth checks. These results describe synthetic authoring data on this machine.

```sh
cmake --preset mac-arm64-release -DFOUNDATION_BENCHMARKS=ON
cmake --build --preset mac-arm64-release
runner=build/mac-arm64-release/benchmarks/foundation_benchmarks
"$runner" --benchmark_filter='^(Project|Stopwatch|Engine)' \
  --benchmark_min_time=0.01s --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
for count in 100 1000 10000 100000; do
  /usr/bin/time -l "$runner" --benchmark_filter="^ProjectCreate/$count$" --benchmark_min_time=1x
done
```

### Foundation comparison after Phase 02

The same canonical Release editor, headless process and sampling protocol were exercised after the Phase 02 changes. Seven consecutive desktop smoke runs passed. Idle figures are short observations of process CPU time and RSS.

| Metric | Phase 01.1 | Phase 02 |
| --- | ---: | ---: |
| First presentation, median | 189.339 ms | 218.568 ms |
| First presentation, range | 181.583–282.149 ms | 199.019–264.533 ms |
| Resize to presentation, median | 4.824 ms | 4.597 ms |
| Teardown, median | 5.065 ms | 3.794 ms |
| Headless invocation, median | 5.025 ms | 4.899 ms |
| Idle CPU, one logical CPU | 0.10% over 10.12 s | 0.10% over 10.15 s |
| Idle RSS, median | 114.17 MiB | 114.88 MiB |

The startup median was 29.2 ms higher in the final run, with overlapping ranges. Two earlier Phase 02 runs had medians of 187.8 and 183.4 ms. The core editor integration remains pending, and these samples do not isolate a cause for the run-to-run difference. The package, script and environment details above allow repeat comparisons.

## Phase 03 viewport

Measured on the Apple M4 Pro, macOS 26.6.1, Apple Clang 21, canonical ARM64 Release, Dawn Metal and the built-in Retina display. The editor's logical viewport was 850 × 533 with a 1700 × 1066 drawable at 2×. Presentation mode was FIFO. Each run discarded 12 warm-up frames and recorded 60 frames. Reported frame wall time spans CPU staging, acquisition, submission and presentation. CPU encode time measures shared-buffer writes and draw encoding. GPU pass timing comes from asynchronous timestamp queries and uses only samples that returned a result. Values are median / P95 / P99 in milliseconds.

| Sprite workload | Frame wall | CPU upload and encode | GPU pass | Draws | Upload per frame | Estimated live GPU resources |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 100 shared | 8.203/8.694/9.921 | 0.025/0.050/0.074 | 0.131/0.131/0.197 | 2 | 21.0 KiB | 0.07 MiB |
| 1,000 shared | 8.230/9.466/15.951 | 0.030/0.128/0.159 | 0.131/0.459/0.590 | 2 | 133.5 KiB | 0.32 MiB |
| 10,000 shared | 8.257/9.161/11.024 | 0.051/0.137/0.192 | 0.197/0.262/0.655 | 2 | 1258.5 KiB | 2.29 MiB |
| 100,000 shared | 8.221/8.741/11.278 | 0.968/1.036/1.099 | 1.114/1.507/1.573 | 2 | 12508.5 KiB | 20.04 MiB |
| 100 multi | 8.195/9.162/11.006 | 0.036/0.070/0.102 | 0.131/0.197/0.917 | 101 | 21.0 KiB | 0.14 MiB |
| 1,000 multi | 8.225/9.185/16.219 | 0.124/0.221/0.300 | 0.295/0.524/0.590 | 1,001 | 133.5 KiB | 0.39 MiB |
| 10,000 multi | 8.210/9.409/9.583 | 0.802/0.921/0.949 | 1.081/1.901/2.097 | 10,001 | 1258.5 KiB | 2.36 MiB |

The shared-texture case uses a sprite draw and a grid draw. The multiple-texture case deliberately interleaves three textures to preserve painter order and exposes the cost of material changes. CPU scene staging medians were 1.73 µs, 17.1 µs, 170 µs and 1.74 ms for 100 through 100,000 sprites. A worst-case picking miss took 2.35 µs, 23.6 µs, 238 µs and 2.40 ms. A pan plus two cursor-centered zooms took about 10 ns in the arithmetic benchmark. Dynamic indexed-mesh staging took 1.73 µs, 20.0 µs and 195 µs for 100, 1,000 and 10,000 quads in one mesh. Memory figures are live buffer capacities and texture bytes, excluding swapchain and driver allocations.

The measurements can be compared with 16.67 ms and 8.33 ms budgets. Wall-time tails cross the 120 Hz budget under FIFO. A single viewport workload on this display is insufficient to claim sustained refresh-rate support or performance parity.

| Foundation sample | Phase 01.1 | Phase 02 | Phase 03 |
| --- | ---: | ---: | ---: |
| Median startup to first presentation | 189 ms | 219 ms | 185 ms |
| Median resize response | 4.82 ms | 4.60 ms | 5.11 ms |
| Median teardown | 5.07 ms | 3.79 ms | 7.52 ms |
| Median headless invocation | 5.03 ms | 4.90 ms | 5.01 ms |
| Sampled idle CPU, one logical CPU | 0.10% | 0.10% | 1.08% |
| Median idle RSS | 114.17 MiB | 114.88 MiB | 122.03 MiB |

Startup and resize medians use seven launches. The idle figures are short, approximately 10-second observations. Background activity was not controlled. The Phase 03 viewport initializes its textured demo during startup.

```sh
cmake --preset mac-arm64-editor-release -DFOUNDATION_GPU_TESTS=ON
cmake --build --preset mac-arm64-editor-release
app=build/mac-arm64-editor-release/editor/foundation_editor.app/Contents/MacOS/foundation_editor
"$app" --benchmark-viewport 10000
"$app" --benchmark-viewport 10000 --multiple-textures

cmake --preset mac-arm64-release -DFOUNDATION_BENCHMARKS=ON
cmake --build --preset mac-arm64-release
build/mac-arm64-release/benchmarks/foundation_benchmarks \
  --benchmark_filter='^(Scene|DynamicMesh|CameraNavigation|ProjectIncrementalTransform)' \
  --benchmark_min_time=0.01s --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
python3 scripts/measure_foundation_macos.py "$app" build/mac-arm64-release/foundation_headless
```


## Phase 04 rigging

Measured locally on Apple M4 Pro (14 CPU cores, 20 GPU cores, 24 GiB), macOS 26.6.1 and Apple Clang 21, ARM64 Release. The CPU workload builds deterministic binary hierarchies. Each cell reports median / nearest-rank P95 / P99 of 20 Google Benchmark repetition averages in microseconds of CPU time. P99 is the maximum repetition average at this sample count. These are estimates of repetition variability. Interactive frame percentiles are reported separately.

| CPU workload (µs) | 32 bones | 128 bones | 512 bones | 1,024 bones | 10,000 bones |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Create rig group | 9.77 / 9.88 / 9.98 | 43.86 / 46.31 / 46.56 | 218.9 / 222.3 / 223.0 | 470.4 / 502.8 / 523.2 | 7,121.5 / 8,605.0 / 11,626.5 |
| Compile immutable rig | 3.12 / 3.22 / 3.25 | 15.46 / 15.97 / 15.98 | 77.89 / 80.24 / 81.70 | 175.3 / 205.6 / 226.4 | 2,742.8 / 2,948.8 / 3,126.7 |
| Full FK | 0.255 / 0.282 / 0.286 | 1.02 / 1.06 / 1.07 | 4.38 / 4.46 / 4.65 | 9.29 / 10.24 / 10.57 | 92.15 / 100.3 / 100.8 |
| Leaf edit + FK | 0.019 / 0.020 / 0.020 | 0.024 / 0.025 / 0.025 | 0.033 / 0.033 / 0.034 | 0.039 / 0.040 / 0.041 | 0.056 / 0.061 / 0.066 |
| Aim IK + FK | 0.553 / 0.595 / 0.624 | 1.92 / 2.11 / 2.24 | 8.01 / 8.83 / 9.24 | 16.69 / 16.84 / 16.97 | 165.2 / 167.3 / 167.8 |
| Two-bone IK + FK | 0.617 / 0.654 / 0.728 | 2.01 / 2.04 / 2.04 | 8.09 / 9.04 / 9.09 | 16.73 / 19.22 / 19.53 | 168.3 / 181.4 / 185.4 |
| Transform constraint + FK | 0.419 / 0.428 / 0.429 | 1.51 / 1.55 / 1.56 | 6.25 / 6.37 / 6.45 | 12.78 / 13.17 / 13.28 | 134.4 / 136.7 / 136.8 |
| Create eight pose instances | 2.82 / 3.16 / 3.22 | 10.53 / 12.47 / 12.66 | 41.05 / 46.82 / 47.08 | 90.93 / 99.63 / 143.5 | 837.0 / 967.1 / 991.6 |
| FK + region transforms | 1.01 / 1.19 / 1.21 | 5.16 / 5.53 / 5.83 | 30.22 / 31.39 / 32.23 | 69.24 / 71.48 / 72.48 | — |
| Encode JSON v2 | 88.51 / 92.69 / 93.34 | 332.4 / 355.2 / 364.2 | 1,310.3 / 1,335.2 / 1,345.2 | 2,617.0 / 2,736.2 / 2,766.6 | 26,199.0 / 26,866.0 / 27,103.0 |
| Decode JSON v2 | 150.9 / 157.6 / 164.5 | 582.3 / 612.5 / 619.9 | 2,320.3 / 2,381.8 / 2,386.2 | 4,615.8 / 4,716.7 / 4,848.7 | 46,427.0 / 48,132.0 / 48,872.0 |

The creation fixture excludes project construction and teardown. Full FK changes the root bone of the binary hierarchy. Leaf FK touches one leaf. IK alternates targets and includes setup FK and constraint evaluation. The region fixture includes one fallback skin, slot and region per bone and stops at 1,024 bones. The instance benchmark initializes eight independent poses sharing one compiled definition. JSON benchmarks include string serialization and parsing with validation, with filesystem I/O excluded.

At 10,000 bones, eight instances accounted for 12,160,000 bytes (11.60 MiB) of local/world transforms and optional overrides. The `/usr/bin/time -l` process peak RSS was 35,930,112 bytes (34.27 MiB), including the project, compiled definition, benchmark process and poses. The JSON payload was 4,150,566 bytes. Pose construction allocates its reusable contiguous arrays. Steady bone and target evaluation reuse those buffers and the pre-reserved region and diagnostic arrays. Slot-key overrides, project staging and viewport texture/geometry work have separate allocation behavior. The run measured buffer payload and process RSS. Allocator call counts were outside the measured instrumentation.

```sh
build/mac-arm64-release/benchmarks/foundation_benchmarks \
  --benchmark_filter='^BM_Rig' --benchmark_min_time=0.01s \
  --benchmark_repetitions=20 --benchmark_out=build/phase04/rig-release-final.json
/usr/bin/time -l build/mac-arm64-release/benchmarks/foundation_benchmarks \
  --benchmark_filter='^BM_RigInstances/10000$' --benchmark_min_time=1x
```

### Beacon viewport on Metal

The ARM64 Release app replayed an IK target drag on the 1700 × 1066 Retina viewport. The run discarded 12 warm-up frames and sampled 60. The rig update timing includes constraint evaluation and extracting bones, regions and draw items. Renderer encoding timings are CPU measurements. Metal timestamps measure GPU pass duration when the asynchronous timestamp result was available.

| Measurement (ms) | Samples | Median | P95 | P99 |
| --- | ---: | ---: | ---: | ---: |
| Draw callback through presentation return | 60 | 8.2285 | 9.2440 | 16.0870 |
| Rig update and render scene extraction | 60 | 0.0073 | 0.0105 | 0.0132 |
| CPU renderer encoding | 60 | 0.0285 | 0.0380 | 0.0420 |
| GPU pass | 31 | 0.1311 | 0.1311 | 0.1966 |

Each frame used 10 draws, 2,478 triangles and 158,608 bytes of uploads. The renderer estimated 383,852 bytes of GPU resources for the workload. 60/60 callbacks stayed within the 16.67 ms budget for 60 Hz and 46/60 within the 8.33 ms budget for 120 Hz. Callback duration includes submission and compositor waits. Display pacing and broader production scenes require separate measurements.

## Phase 04.1 linked characters

Measured on the same Apple M4 Pro with ARM64 Release, Apple Clang 21 and macOS 26.6.1. Each workload uses one 32-bone binary rig. The distinct fixture gives each character a different root translation override. The IK fixture uses one analytical two-bone constraint per instance. Every cell is median / nearest-rank P95 / P99 of 20 Google Benchmark repetition averages in microseconds of CPU time. At 20 samples P99 is the maximum repetition average. Other local verification and desktop work could run during measurement.

| CPU workload (µs) | 1 character | 10 characters | 100 characters | 1,000 characters |
| --- | ---: | ---: | ---: | ---: |
| Resolve identical setups | 4.25 / 4.61 / 5.07 | 4.69 / 4.86 / 4.9 | 9.66 / 10.7 / 11.8 | 72.4 / 78.9 / 79.2 |
| Resolve different setups | 4.35 / 4.69 / 5.35 | 15.1 / 15.9 / 15.9 | 131 / 143 / 146 | 2.43e+03 / 2.71e+03 / 2.89e+03 |
| Initialize poses | 0.382 / 0.431 / 0.435 | 3.62 / 3.79 / 3.84 | 38.8 / 44.4 / 45 | 398 / 415 / 415 |
| Evaluate FK | 0.26 / 0.266 / 0.266 | 2.55 / 2.65 / 2.76 | 27.5 / 28.6 / 29.1 | 276 / 298 / 304 |
| Evaluate two-bone IK | 0.672 / 0.697 / 0.699 | 6.61 / 6.71 / 6.71 | 68 / 74 / 85.3 | 684 / 706 / 770 |
| Edit rig and resolve linked characters | 8.67 / 8.93 / 8.94 | 9.84 / 9.98 / 9.99 | 22.4 / 22.9 / 23.1 | 170 / 180 / 184 |
| Make one character unique | 17.7 / 18 / 18 | 18.5 / 19.4 / 19.5 | 27.2 / 27.8 / 28.4 | 113 / 119 / 122 |
| Encode project JSON | 88.1 / 90.3 / 90.5 | 111 / 123 / 160 | 322 / 326 / 328 | 2.42e+03 / 2.47e+03 / 2.52e+03 |
| Decode project JSON | 160 / 164 / 165 | 198 / 202 / 203 | 577 / 587 / 594 | 4.48e+03 / 4.57e+03 / 4.57e+03 |

Shared resolution measures a cold cache per iteration. The variant path measures copying and retaining a compiled definition per distinct effective setup. Cached compiled definitions make per-frame evaluation independent of this cost. Make Unique measures one clone and link change against the specified document size. Undo resets the fixture outside timed work. JSON cases include schema and dependency-reference validation without filesystem reads. External rig loading and image decoding are host work and excluded.

One and 1,000 poses used 4,864 and 4,864,000 bytes of transform array payload, respectively. Whole-process peak RSS was 2.48 MiB and 14.62 MiB, an observed increase of 12.14 MiB. The fixture includes both the retained pose pool and the timed construction pool, plus authoring data, compile cache, allocator and process overhead.

The Phase 04 32-bone fixtures measured 0.255 µs full FK and 0.617 µs two-bone IK plus FK. The same benchmark entry points with the Phase 04.1 core have median / P95 / P99 of 0.28 / 0.312 / 0.318 µs and 0.645 / 0.688 / 0.706 µs, respectively. These figures measure the solver path and include no display or dependency loading.

A focused rerun of both 32-bone solver cases without a concurrent build used 20 repetitions and a 0.10 s minimum per repetition. Median CPU time was 0.264 µs for FK and 0.604 µs for two-bone IK plus FK. The larger differences seen in the first run did not persist in this rerun. This comparison does not establish a speedup.

## Phase 05 animation

Measured with Apple Clang 21, ARM64 Release, Apple M4 Pro and macOS 26.6.1. Fixtures use one 32-bone master rig and seven translation tracks. Every cell below is median / nearest-rank P95 / P99 of 20 Google Benchmark repetition-averaged CPU timings in microseconds. At this sample count the reported P99 is the maximum repetition average.

| Workload (µs) | 16 keys per track | 120 keys per track | 1,200 keys per track |
| --- | ---: | ---: | ---: |
| Compile clip | 5.95 / 6.17 / 6.199 | 15.85 / 16.1 / 16.22 | 133.2 / 140 / 140 |
| Random linear lookup | 0.005838 / 0.005912 / 0.006621 | 0.01223 / 0.0124 / 0.01246 | 0.02343 / 0.0242 / 0.02433 |
| Random Bézier lookup | 0.3027 / 0.3088 / 0.3089 | 0.301 / 0.3075 / 0.3237 | 0.3074 / 0.3113 / 0.3136 |
| Batch key edit | 12.97 / 13.18 / 13.28 | 84.54 / 86.78 / 86.86 | 1024 / 1112 / 1198 |
| Encode v4 JSON | 236.4 / 242.7 / 243.4 | 1156 / 1175 / 1191 | 1.089e+04 / 1.105e+04 / 1.107e+04 |
| Decode v4 JSON | 580.9 / 590.4 / 591.5 | 3162 / 3218 / 3224 | 2.995e+04 / 3.047e+04 / 3.158e+04 |

The instance workloads use 120 keys per track and one shared compiled clip.

| Workload (µs) | 1 pose | 10 poses | 100 poses | 1,000 poses |
| --- | ---: | ---: | ---: | ---: |
| Sequential sampling and FK | 1.808 / 1.854 / 1.863 | 17.9 / 18.37 / 18.77 | 184.2 / 187.3 / 187.6 | 2146 / 2181 / 2182 |
| Random seek sampling and FK | 2.526 / 2.565 / 2.576 | 25.11 / 25.35 / 25.48 | 255.9 / 260.4 / 262.5 | 2548 / 2576 / 2588 |
| Two-layer mixing and FK | 3.964 / 4.083 / 4.094 | 39.88 / 40.55 / 40.61 | 405.1 / 412.1 / 414.1 | 3771 / 4063 / 4110 |

A one-iteration sequential sample peaked at 3.08 MiB whole-process RSS for one pose and 9.83 MiB for 1,000. The increase was 6.75 MiB, approximately 6.92 KiB per additional instance in this fixture. RSS includes project, compiled rig, shared clip and evaluated poses.

Phase 04.1 measured 257 µs for FK across 1,000 32-bone poses in the consolidated acceptance run. Phase 05 adds seven animated channel lookups and interpolation, layer composition and pose evaluation. The two measurements describe different workloads. The headless sampling workloads exclude editor rendering and independent per-character clip copies. These results do not establish application frame rate.

### Animation constraint and Dopesheet measurements

The constraint fixture adds a two-bone point IK constraint and animates its target Y channel in addition to the original seven channels. Timings include sampling, FK and the active solver, with 20 repetitions.

| CPU workload (µs) | 1 pose | 10 poses | 100 poses | 1,000 poses |
| --- | ---: | ---: | ---: | ---: |
| Sequential sampling with two-bone IK | 2.126 / 2.18 / 2.219 | 21.01 / 21.58 / 21.65 | 210.3 / 216.1 / 216.6 | 2414 / 2479 / 2499 |

The Qt Dopesheet raster benchmark renders a 900 × 300 logical-pixel image with 32 authored lanes and the visible rows clipped to the raster bounds. Timings are median / P95 / P99 over 100 repeated paints. They exclude GPU rendering, window presentation, and playback evaluation.

| Keys per lane | Dopesheet paint median / P95 / P99 (ms) |
| ---: | ---: |
| 120 | 0.300 / 0.331 / 0.357 |
| 1,200 | 1.616 / 1.697 / 1.711 |

## Phase 05.1 animated Metal playback

Measured December 5, 2026 on Apple M4 Pro (14 CPU cores, 24 GiB RAM), macOS 26.6.1 (25G76), Apple Clang 21.0.0, native ARM64 Release, Dawn Metal backend. The fixture reuses the Beacon rig (16 bones, 14 slots, five constraints) and Signal and Locomotion clips with a 0.35 secondary blend, staggered instance times and switching sprite attachments. The source project registers 25 image assets across the demo characters. Draws use multiple textures, and active unique texture count per frame was not captured. Retina capture resolution is 1700 × 1066 pixels. At larger counts the grid extends beyond the viewport, while the workload still evaluates all poses and submits their draw lists.

Each standalone run collected 60 callback samples and advanced 800 animation ticks per rendered frame. Callback duration measures CPU wall time for evaluation through rendering and presentation submission. GPU time is an asynchronous Metal timestamp measurement of the render pass. The two timings can overlap. The table counts callbacks within 16.67 ms and 8.33 ms rather than measuring display cadence. Percentiles use nearest rank.

| Characters | Callback median / P95 / P99 (ms) | ≤16.67 ms | ≤8.33 ms | GPU pass median / P95 / P99 (ms) | GPU samples | Median draws | Median upload B | Estimated GPU resource B |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 8.239 / 13.500 / 15.766 | 60/60 | 40/60 | 0.131 / 0.131 / 0.131 | 30 | 9 | 9,744 | 129,220 |
| 10 | 8.226 / 9.395 / 16.065 | 60/60 | 44/60 | 0.131 / 0.131 / 0.131 | 30 | 81 | 26,000 | 149,700 |
| 100 | 8.242 / 9.223 / 12.094 | 60/60 | 40/60 | 0.262 / 0.590 / 0.590 | 33 | 801 | 186,896 | 436,420 |
| 1,000 | 8.246 / 9.003 / 16.516 | 60/60 | 43/60 | 0.852 / 1.049 / 1.376 | 60 | 8,001 | 1,799,056 | 2,730,180 |

| Characters | Channel sample and mix | Pose (FK, constraints and attachments) | Render item extraction | Encode and upload enqueue | CPU queue submit |
|---:|---:|---:|---:|---:|---:|
| 1 | 0.006 | 0.005 | 0.002 | 0.028 | 0.062 |
| 10 | 0.036 | 0.021 | 0.007 | 0.037 | 0.080 |
| 100 | 0.303 | 0.162 | 0.041 | 0.107 | 0.223 |
| 1,000 | 2.505 | 1.303 | 0.322 | 0.648 | 1.369 |

CPU stage values are medians in milliseconds. Render item extraction follows animation evaluation. Encode includes CPU scheduling of writes. GPU resource estimates count allocated vertex and index buffers and texture source sizes, excluding driver and compositor allocations. Independent GPU transfer duration, isolated FK vs. constraint duration, desktop playback process RSS, full device memory and actual 60/120 Hz presentation cadence are **NOT VERIFIED**. The prior Phase 05 CPU-only figures were taken with different workloads and cannot establish a speedup on this scene.

### Animation clip ownership

Native ARM64 Release Google Benchmark. Each clip has seven 120-key tracks (840 keys). Shared instances sample one immutable compiled clip and duplicate instances sample independent immutable clips. Both produce separate poses at independent sample times. CPU time is the median of ten benchmark repetitions. Peak RSS is a separate fresh-process evaluation run per cell. Key payload is the logical number of keys × sizeof(AnimationKey), separately for editable and compiled storage. It excludes non-key state and unused capacity. Pose bytes are an equal lower bound for both modes. Standalone playback-clock working set is **NOT VERIFIED**. The harness supplies independent sample times directly.

| Instances | Mode | Editable key B | Compiled key B | Pose lower bound B | Peak RSS B | Compile CPU µs | Evaluate CPU µs |
|---:|---|---:|---:|---:|---:|---:|---:|
| 1 | Shared | 73,920 | 73,920 | 6,736 | 3,211,264 | 13.564 | 0.351 |
| 1 | Duplicate | 73,920 | 73,920 | 6,736 | 3,244,032 | 13.340 | 0.353 |
| 10 | Shared | 73,920 | 73,920 | 67,360 | 3,309,568 | 13.542 | 20.527 |
| 10 | Duplicate | 739,200 | 739,200 | 67,360 | 6,111,232 | 132.830 | 22.538 |
| 100 | Shared | 73,920 | 73,920 | 673,600 | 3,932,160 | 13.409 | 227.183 |
| 100 | Duplicate | 7,392,000 | 7,392,000 | 673,600 | 32,800,768 | 1,352.350 | 256.927 |
| 1,000 | Shared | 73,920 | 73,920 | 6,736,000 | 10,371,072 | 13.464 | 2,324.917 |
| 1,000 | Duplicate | 73,920,000 | 73,920,000 | 6,736,000 | 206,192,640 | 16,094.000 | 5,599.000 |

The duplicate-clip regression edits the duplicate and verifies the source key time stays fixed. See [the verification report](PHASE_05_1_VERIFICATION.md) for exact commands and raw output locations.

## Phase 06 CPU deformation increment

Native ARM64 Release, Apple M4 Pro with 24 GiB RAM, macOS 26.6.1, Apple Clang 21.0.0. CPU-only single-instance microbenchmarks use precompiled point geometry, caller-owned output buffers, and no renderer or topology traversal. Percentiles use nearest rank over 20 benchmark repetition averages. These are aggregate repetition statistics, not individual frame percentiles. Skinning measures dense affine influences, and warp measures a sparse set of nonzero cubic controls with a precomputed mapping.

| Operation | Vertices | Influences or grid | CPU median / P95 / P99 (µs) |
|---|---:|---:|---:|
| Skinning | 100 | 1 influences | 0.182 / 0.185 / 0.185 |
| Skinning | 1,000 | 2 influences | 2.529 / 2.599 / 2.613 |
| Skinning | 5,000 | 4 influences | 20.369 / 20.608 / 20.739 |
| Skinning | 10,000 | 8 influences | 72.095 / 72.693 / 73.494 |
| Cubic warp | 100 | 3 × 3 | 0.612 / 0.643 / 0.656 |
| Cubic warp | 1,000 | 5 × 5 | 6.018 / 6.045 / 6.052 |
| Cubic warp | 5,000 | 9 × 9 | 30.093 / 30.551 / 30.618 |
| Cubic warp | 10,000 | 9 × 9 | 60.671 / 62.284 / 65.431 |

Fresh-process peak RSS for 10,000 vertices was 9,469,952 B for eight-influence skinning and 3,932,160 B for 9 × 9 cubic warp. It includes benchmark startup, input and compilation allocations. Shared-versus-duplicated geometry RSS, the render path for deformed meshes, GPU output comparison and physical refresh cadence are **NOT VERIFIED**.

### Existing animation workload regression

The Phase 05.1 Beacon workload was rerun with the same 1700 × 1066 Retina viewport, Signal and Locomotion clips, constraints and staggered starting times. It still uses region attachments. All configurations recorded 60 frame callbacks. Values are milliseconds and each GPU median uses only frames with an available timestamp.

| Characters | Phase 05.1 callback median / P95 / P99 | Phase 06 callback median / P95 / P99 | Phase 05.1 GPU median | Phase 06 GPU median |
|---:|---:|---:|---:|---:|
| 1 | 8.239 / 13.500 / 15.766 | 8.165 / 8.481 / 10.720 | 0.131 (30) | 0.066 (32) |
| 10 | 8.226 / 9.395 / 16.065 | 8.216 / 8.420 / 9.817 | 0.131 (30) | 0.131 (30) |
| 100 | 8.242 / 9.223 / 12.094 | 8.189 / 8.505 / 13.741 | 0.262 (33) | 0.197 (36) |
| 1,000 | 8.246 / 9.003 / 16.516 | 8.187 / 9.761 / 16.892 | 0.852 (60) | 0.786 (60) |

The GPU sample count is shown in parentheses. This comparison covers the existing renderer only. The point workload is evaluated and timed separately. These are single runs per size and the callback tail varies between runs.

### Phase 06 persistent deformation checkpoint

Native ARM64 Release on Apple M4 Pro. Benchmark times are nearest-rank percentiles over 20 Google Benchmark repetition averages. Each ownership case uses 100 immutable vertices and one influence per vertex. Every instance has a separate output slice. Shared mode compiles one definition. Duplicated mode compiles one per instance. Fresh-process peak RSS includes executable, transient inputs and benchmark overhead. The measured fixture keeps one editable source geometry in both modes.

| Instances | Mode | Compiled vertex count | Pose output B | Peak RSS B | Evaluation CPU median / P95 / P99 (µs) |
|---:|---|---:|---:|---:|---:|
| 1 | Shared | 100 | 1,600 | 2,392,064 | 0.210 / 0.214 / 0.215 |
| 1 | Duplicated | 100 | 1,600 | 2,408,448 | 0.208 / 0.214 / 0.214 |
| 10 | Shared | 100 | 16,000 | 2,424,832 | 2.090 / 2.134 / 2.135 |
| 10 | Duplicated | 1,000 | 16,000 | 2,703,360 | 2.121 / 2.201 / 2.236 |
| 100 | Shared | 100 | 160,000 | 2,572,288 | 20.557 / 20.964 / 21.294 |
| 100 | Duplicated | 10,000 | 160,000 | 3,719,168 | 21.369 / 21.752 / 22.030 |
| 1,000 | Shared | 100 | 1,600,000 | 3,997,696 | 208.609 / 216.040 / 216.792 |
| 1,000 | Duplicated | 100,000 | 1,600,000 | 13,942,784 | 218.353 / 220.095 / 220.221 |

- Current BM_MeshSkin/10000/8: 76.083 / 76.842 / 76.856 µs CPU median / P95 / P99.
- Current BM_MeshWarp/10000/9: 67.383 / 68.577 / 68.715 µs CPU median / P95 / P99.

The weighted Beacon torso playback fixture uses the existing original rig, an animated 15- or 24-vertex torso mesh depending on skin, two influences per vertex, sparse FFD, nested bilinear and cubic warps, and two driven controls. The measured Beacon view uses the skin selected by the demo. Native Metal displays the CPU-deformed geometry via the existing renderer on a 1700 × 1066 Retina viewport. The separate numeric compute test does not run in this viewport path. Each playback row is one 60-callback run. GPU time measures the native render pass, and the callback and GPU times may overlap. Callback intervals include display scheduling.

| Instances | Callback median / P95 / P99 (ms) | GPU pass median / P95 / P99 (ms) | GPU sample count | Median draws | Median upload B |
|---:|---:|---:|---:|---:|---:|
| 1 | 8.212 / 8.571 / 13.374 | 0.131 / 0.131 / 0.131 | 30 | 9 | 10,384 |
| 10 | 8.180 / 8.625 / 13.103 | 0.131 / 0.131 / 0.131 | 30 | 81 | 32,272 |
| 100 | 8.225 / 8.557 / 12.112 | 0.262 / 0.262 / 0.262 | 30 | 801 | 250,896 |
| 1,000 | 8.221 / 8.839 / 15.975 | 0.983 / 1.114 / 1.114 | 60 | 8,001 | 2,439,056 |

The Phase 05.1 sprite fixture is a separate equivalent regression workload. Direct GPU mesh compute timing, editor stroke latency, physical presentation cadence, and full device memory remain **NOT VERIFIED**.

## Phase 06 production viewport compute

Native Apple M4 Pro, macOS 26.6.1, 1700 × 1066 Retina viewport, ARM64 Release. The production benchmark uses the weighted Beacon torso and shared Torso Bend clip. It evaluates 24 torso vertices per instance with sparse FFD, a nested bilinear/cubic lattice pair, driven properties and skinning. Independent instance clocks sample different positions in the same clip. The forced CPU comparison uses the same fixture and render pipeline. Each row is 60 callbacks. Asynchronous GPU times use only available timestamp pairs. The observed timestamp quantization is approximately 0.0655 ms, so displayed zero samples mean below the timer granularity. Percentiles use nearest rank.

| Characters | Mode | CPU callback median / P95 / P99 (ms) | GPU compute median / P95 / P99 (ms) | GPU render median / P95 / P99 (ms) | GPU pairs | Median CPU compute preparation (ms) | Median dispatched vertices |
|---:|---|---:|---:|---:|---:|---:|---:|
| 1 | Production GPU | 8.2165 / 9.1460 / 15.7040 | 0.0000 / 0.1966 / 0.2621 | 0.1311 / 0.4588 / 0.5898 | 30/30 | 0.0214 | 24 |
| 1 | CPU forced | 8.2480 / 9.3630 / 15.4680 | — | 0.1311 / 0.1311 / 0.1311 | 0/31 | 0.0000 | 0 |
| 10 | Production GPU | 8.2125 / 9.5940 / 16.0390 | 0.0655 / 0.0655 / 0.0655 | 0.1311 / 0.1311 / 0.1311 | 31/31 | 0.0287 | 240 |
| 10 | CPU forced | 8.1995 / 9.3110 / 15.6710 | — | 0.1311 / 0.3277 / 0.6554 | 0/30 | 0.0000 | 0 |
| 100 | Production GPU | 8.1815 / 8.9650 / 12.0490 | 0.0000 / 0.0655 / 0.0655 | 0.2621 / 0.5898 / 0.5898 | 31/31 | 0.0750 | 2,400 |
| 100 | CPU forced | 8.2360 / 9.5360 / 15.2970 | — | 0.2621 / 0.6554 / 0.7209 | 0/33 | 0.0000 | 0 |
| 1,000 | Production GPU | 8.1570 / 9.0940 / 16.6230 | 0.0655 / 0.0655 / 0.0655 | 0.9830 / 1.3107 / 1.3107 | 60/60 | 0.3941 | 24,000 |
| 1,000 | CPU forced | 8.2165 / 9.1380 / 10.9660 | — | 0.9830 / 0.9830 / 1.7039 | 0/60 | 0.0000 | 0 |

The compute timestamp measures execution of the real draw-buffer deformation pass. CPU preparation measures staging and command encoding. The CPU reference still provides picking/fallback positions in the production path, so this comparison does not isolate a GPU-only engine or establish an end-to-end speedup. GPU pairs report compute/render counts. The per-stage GPU readback in the equivalence fixture is outside production timing. Render frame CPU times include presentation scheduling. Reported RSS from the previous ownership fixture still measures compiled definition sharing, not a full editor process. Standalone brush and lattice latency, inactive-deformer overhead and physical display cadence remain unverified.


### Final production fixture and inactive-cache overhead

The final fixture extends the earlier production workload with a driven attachment switch and opacity on the same control that drives bone orientation and lattice response. ARM64 Release, native Metal, 60 callbacks per run, same viewport and measurement protocol. CPU mode explicitly disables deformation dispatch.

| Characters | Mode | CPU callback median / P95 / P99 (ms) | Compute median / P95 / P99 (ms) | Render median / P95 / P99 (ms) | Timestamp count compute/render |
|---:|---|---:|---:|---:|---:|
| 1 | Production GPU | 8.1285 / 9.1150 / 12.3500 | 0.0000 / 0.0655 / 0.0655 | 0.1311 / 0.1311 / 0.1311 | 30/30 |
| 1 | CPU forced | 8.1955 / 8.8180 / 12.2800 | — | 0.1311 / 0.1966 / 0.2621 | 0/31 |
| 10 | Production GPU | 8.1970 / 8.9530 / 13.8000 | 0.0328 / 0.0655 / 0.1311 | 0.1311 / 0.1311 / 0.1311 | 30/30 |
| 10 | CPU forced | 8.2220 / 9.4120 / 15.7030 | — | 0.1311 / 0.1311 / 0.2621 | 0/30 |
| 100 | Production GPU | 8.2225 / 9.3780 / 15.8740 | 0.0000 / 0.0655 / 0.0655 | 0.2621 / 0.3932 / 0.4588 | 39/39 |
| 100 | CPU forced | 8.2195 / 9.6510 / 13.5760 | — | 0.2621 / 0.2621 / 0.3277 | 0/38 |
| 1,000 | Production GPU | 8.1705 / 9.2250 / 14.7790 | 0.0655 / 0.0655 / 0.0655 | 0.9830 / 1.1141 / 1.1141 | 60/60 |
| 1,000 | CPU forced | 8.1290 / 9.1000 / 10.9820 | — | 0.9830 / 0.9830 / 1.3107 | 0/60 |

The separate headless invalidation benchmark uses 100 mesh vertices per pose and shared compiled geometry. Each case ran 20 Release Google Benchmark repetitions. The inactive mode stores disabled FFD and warp operations and associated bindings. The one-change case uses this same inactive definition and alternates one bone on just one instance. Setup, compilation and allocation of the instances are outside the timed loop.

| Instances | State | CPU median / P95 / P99 (µs) | Meshes recomputed in final iteration |
|---:|---|---:|---:|
| 1 | Skinning only, unchanged | 0.0253 / 0.0265 / 0.0278 | 0 |
| 1 | Inactive stages, unchanged | 0.0304 / 0.0310 / 0.0311 | 0 |
| 1 | Inactive stages, one pose changed | 0.2876 / 0.2932 / 0.2970 | 1 |
| 10 | Skinning only, unchanged | 0.2603 / 0.2654 / 0.2673 | 0 |
| 10 | Inactive stages, unchanged | 0.3027 / 0.3122 / 0.3133 | 0 |
| 10 | Inactive stages, one pose changed | 0.5708 / 0.5861 / 0.5944 | 1 |
| 100 | Skinning only, unchanged | 2.6497 / 2.6936 / 2.7212 | 0 |
| 100 | Inactive stages, unchanged | 3.1177 / 3.2124 / 3.2241 | 0 |
| 100 | Inactive stages, one pose changed | 3.4078 / 3.4259 / 3.4485 | 1 |
| 1,000 | Skinning only, unchanged | 28.5828 / 30.0325 / 30.3229 | 0 |
| 1,000 | Inactive stages, unchanged | 35.2778 / 35.9232 / 36.7106 | 0 |
| 1,000 | Inactive stages, one pose changed | 35.8609 / 36.5045 / 36.7283 | 1 |

This benchmark isolates the CPU pose caching cost. It does not measure GPU upload savings or interaction latency.

### Phase 06 weight brush interaction checkpoint

Native macOS ARM64 Debug on Apple M4 Pro. The Beacon demo runs 100 synthetic Qt brush presses from the same initial pose and cancels each stroke. The timer starts just before synchronous Qt input delivery and ends when the input handler has prepared deformed viewport geometry and queued a draw. The production renderer selection and forced CPU run use the identical fixture, brush radius, strength and event sequence. An actively painted attachment uses CPU preview geometry in both runs.

| Renderer configuration | Median | P95 | P99 |
|---|---:|---:|---:|
| Production Dawn/Metal | 0.119 ms | 0.129 ms | 0.153 ms |
| Forced CPU deformation | 0.119 ms | 0.125 ms | 0.132 ms |

The Release smoke measured 0.007/0.008/0.011 ms with production enabled and 0.007/0.008/0.030 ms with forced CPU. Use the same CTest filter with `mac-arm64-editor-release` to reproduce. Reproduce with `ctest --preset mac-arm64-editor-debug -R editor.gpu-mesh-smoke -V`. GPU-skinned playback, GPU rendering and frame callback measurements remain in the earlier tables. This smoke measures geometry preparation on the UI thread. Physical presentation cadence is NOT VERIFIED. Main viewport vertex and warp lattice interaction percentiles and larger matched interaction workloads remain open.

The Release viewport benchmark was rerun on the same hardware with the nested Torso Bend fixture at 1 and 1,000 linked instances. Each row contains 60 callbacks. Values use nearest-rank median/P95/P99 in milliseconds. Compute and render timestamps include only available GPU queries. The CPU-forced benchmark retains native Metal rendering.

| Instances | Mode | Callback | Compute | Render | Compute/render samples |
|---:|---|---|---|---|---|
| 1 | GPU | 8.1470/8.3610/10.9490 | 0.0655/0.0655/0.0655 | 0.1311/0.1311/0.1311 | 30/30 |
| 1 | CPU | 8.2300/8.4000/12.6320 | Disabled | 0.1311/0.1311/0.1311 | 0/30 |
| 1000 | GPU | 8.1870/8.7370/12.8650 | 0.0655/0.0655/0.1311 | 0.9830/0.9830/1.2452 | 60/60 |
| 1000 | CPU | 8.2010/8.3960/10.3670 | Disabled | 0.9830/1.2452/1.9661 | 0/60 |

### Phase 06 full evaluation and Metal drawable presentation

The native Apple M4 Pro Release headless fixture alternates the same single bone override in each mode. Each row is the nearest-rank median/P95/P99 of 100 Google Benchmark repetition CPU-time estimates in microseconds. Each pose shares one 100-vertex mesh, a terminal skinning operation and disabled FFD and warp stages.

| Instances | Evaluation | Median / P95 / P99 (µs) | Meshes recomputed |
|---:|---|---|---:|
| 1 | Incremental | 0.303 / 0.313 / 0.327 | 1 |
| 1 | Forced full | 0.294 / 0.302 / 0.304 | 1 |
| 1,000 | Incremental | 35.061 / 35.800 / 45.117 | 1 |
| 1,000 | Forced full | 268.115 / 276.115 / 284.308 | 1,000 |

Run `foundation_benchmarks --benchmark_filter='^BM_MeshCache/(1|1000)/[23]$' --benchmark_min_time=0.01s --benchmark_repetitions=100` from the Release build. Mode 2 uses incremental evaluation. Mode 3 forces a full pose rebuild with the same inputs.

For the ARM64 Debug Beacon Torso Bend benchmark at one instance, `DYNAMO_METAL_PRESENTATION_TIMING=1` logged 72 drawable callbacks including startup and shutdown. Of these, 69 carried positive host timestamps. The 68 intervals between timestamp-sorted presented drawables measured **8.333 / 8.335 / 16.667 ms** median/P95/P99. This opt-in observer attaches to the same layer drawables acquired by Dawn and uses their [Metal presentation host timestamp](https://developer.apple.com/documentation/metal/mtldrawable/presentedtime?language=objc). Zero timestamps were excluded. This measures drawable presentation cadence in the test session. Physical panel scanout remains NOT VERIFIED.


The dense fixture uses 289 vertices per torso with FFD, nested bilinear and cubic warps, driven controls and terminal skinning. The same 100 linked instances and staggered clip inputs run in both Release renderer configurations. Each row is 60 frame callbacks. Values are median/P95/P99 in milliseconds. Native GPU pass timestamps use available pairs; zero denotes a sample below timer granularity.

| Mode | Frame callback | GPU compute | GPU render | Compute/render pairs |
|---|---|---|---|---|
| GPU | 8.1940/9.9320/16.3380 | 0.0655/0.0655/0.0655 | 0.3932/0.7209/0.7209 | 60/60 |
| CPU | 8.2240/8.7150/13.0820 | Disabled | 0.3277/0.6554/0.7209 | 0/60 |

Generate the fixture with `scripts/create_deformation_demo.py HEADLESS OUTPUT --dense-mesh`. Run the Release editor with the generated project and `--character Beacon --clip 'Torso Bend' --benchmark-animation 100`. Add `--cpu-deformation` for the paired CPU measurement. These are callback and pass timings. The CPU geometry remains available for picking in the production render path.

### Phase 06 direct viewport interaction checkpoint

Apple M4 Pro, macOS ARM64 Debug, native Beacon torso fixture. Each row measures 100 synthetic routed presses and moves. The test cancels after each sample. Input includes picking and gesture processing. Prepared preview also includes rebuilding the CPU-side geometry for the active viewport. The samples exclude submission, GPU execution, drawable presentation and scanout. Setup vertex and edge samples time the translated textured preview. Warp input includes the pose update.

| Tool | Renderer deformation | Input median / P95 / P99 (ms) | Input through prepared preview median / P95 / P99 (ms) |
|---|---|---|---|
| Vertex | Production Metal | 0.028 / 0.033 / 0.038 | 0.336 / 0.355 / 0.375 |
| Vertex | Forced CPU | 0.028 / 0.034 / 0.080 | 0.331 / 0.361 / 0.403 |
| Edge | Production Metal | 0.035 / 0.041 / 0.043 | 0.098 / 0.106 / 0.107 |
| Edge | Forced CPU | 0.036 / 0.039 / 0.042 | 0.098 / 0.103 / 0.108 |
| Warp point | Production Metal | 0.071 / 0.073 / 0.074 | 0.115 / 0.117 / 0.118 |
| Warp point | Forced CPU | 0.069 / 0.082 / 0.094 | 0.113 / 0.130 / 0.140 |

Run `ctest --preset mac-arm64-editor-debug -R editor.gpu-mesh-smoke -V`. The paired runs use the same document, gesture and geometry workload. The broader playback and Metal drawable measurements above use different clocks and remain separate.


The follow-up added empty-cell warp preview, direct Setup painting and the external numeric and brush workflow. On the standard Debug fixture, the paired 100-gesture run measured the following nearest-rank percentiles.

| Tool | Renderer deformation | Input median / P95 / P99 (ms) | Input through prepared preview median / P95 / P99 (ms) |
|---|---|---|---|
| Vertex | Production Metal | 0.029 / 0.037 / 0.078 | 0.342 / 0.368 / 0.420 |
| Vertex | Forced CPU | 0.028 / 0.041 / 0.064 | 0.323 / 0.364 / 0.442 |
| Edge | Production Metal | 0.035 / 0.037 / 0.046 | 0.097 / 0.101 / 0.112 |
| Edge | Forced CPU | 0.033 / 0.041 / 0.051 | 0.089 / 0.110 / 0.132 |
| Warp point | Production Metal | 0.075 / 0.088 / 0.106 | 0.214 / 0.241 / 0.257 |
| Warp point | Forced CPU | 0.073 / 0.083 / 0.094 | 0.207 / 0.236 / 0.243 |

The denser 289-vertex fixture also ran the same routed Setup interaction samples under both renderer modes. The initial dense replay recorded all direct interaction percentiles and passed the direct viewport assertions before the later auxiliary workflow reached its app-wide smoke timeout. The dedicated `--gpu-direct-mesh-smoke` switch isolates viewport interaction for dense reproductions.

| Tool | Renderer deformation | Input median / P95 / P99 (ms) | Input through prepared preview median / P95 / P99 (ms) |
|---|---|---|---|
| Vertex | Production Metal | 0.440 / 0.481 / 0.489 | 4.209 / 4.319 / 4.403 |
| Vertex | Forced CPU | 0.397 / 0.417 / 0.472 | 4.037 / 4.160 / 4.245 |
| Edge | Production Metal | 0.527 / 0.563 / 0.575 | 1.356 / 1.406 / 1.419 |
| Edge | Forced CPU | 0.502 / 0.532 / 0.546 | 1.303 / 1.370 / 1.394 |
| Warp point | Production Metal | 0.321 / 0.343 / 0.381 | 0.503 / 0.531 / 0.564 |
| Warp point | Forced CPU | 0.305 / 0.318 / 0.325 | 0.478 / 0.500 / 0.504 |

The isolated dense interaction rerun used ARM64 Release and the same 289-vertex torso in both renderer configurations. Both focused runs passed the direct viewport assertions, including empty warp-cell creation and a transient weight stroke.

| Tool | Renderer deformation | Input median / P95 / P99 (ms) | Input through prepared preview median / P95 / P99 (ms) |
|---|---|---|---|
| Vertex | Production Metal | 0.054 / 0.071 / 0.086 | 0.262 / 0.288 / 0.305 |
| Vertex | Forced CPU | 0.055 / 0.060 / 0.081 | 0.265 / 0.281 / 0.297 |
| Edge | Production Metal | 0.058 / 0.061 / 0.079 | 0.118 / 0.122 / 0.150 |
| Edge | Forced CPU | 0.056 / 0.061 / 0.068 | 0.115 / 0.123 / 0.131 |
| Warp point | Production Metal | 0.022 / 0.026 / 0.035 | 0.037 / 0.042 / 0.052 |
| Warp point | Forced CPU | 0.022 / 0.026 / 0.034 | 0.037 / 0.044 / 0.053 |

### Phase 06 nonlinear closeout

The Release dependency benchmark compiles a 24-component shared rig with driven controls, aim constraints, 24 weighted meshes, FFD, affine and nested warp. Each iteration changes one control in the first pose. It compares cached evaluation with `reevaluate_full` on the same sampled input. Percentiles are nearest-rank CPU-time estimates across 40 repetitions on Apple M4 Pro.

| Poses | Mode | Median / P95 / P99 (µs) | Constraint solves | Mesh solves | Warp solves |
|---:|---|---|---:|---:|---:|
| 1 | Incremental | 4.056 / 4.104 / 4.157 | 1 | 1 | 1 |
| 1 | Forced full | 27.353 / 27.797 / 27.993 | 24 | 24 | 48 |
| 32 | Incremental | 73.636 / 75.207 / 75.291 | 1 | 1 | 1 |
| 32 | Forced full | 984.136 / 1017.273 / 1145.864 | 768 | 768 | 1,536 |

Run `foundation_benchmarks --benchmark_filter='^BM_RigDependencies/' --benchmark_min_time=0.015s --benchmark_repetitions=40` from the ARM64 Release build. This fixture isolates independent root components. It does not represent the worst case of many intersecting constraint chains. Raw results are in `build/phase06/closeout-final/dependencies-final.json`.

The ARM64 Release interaction rerun uses one linked character with a 289-vertex torso and adds reflection and shear to its FFD, nested warp and skinning stack. The same 100 routed Setup gestures are sampled in each mode. Input timing includes the nonlinear solve and rest validation. Prepared-preview timing also includes main viewport geometry staging. Neither interval includes drawable presentation or physical display scanout.

| Tool | Renderer deformation | Input median / P95 / P99 (ms) | Input through prepared preview median / P95 / P99 (ms) |
|---|---|---|---|
| Vertex | Production Metal | 0.273 / 0.309 / 0.360 | 0.473 / 0.513 / 0.577 |
| Vertex | Forced CPU | 0.278 / 0.320 / 0.375 | 0.481 / 0.521 / 0.584 |
| Edge | Production Metal | 0.277 / 0.294 / 0.312 | 0.335 / 0.360 / 0.386 |
| Edge | Forced CPU | 0.278 / 0.296 / 0.311 | 0.336 / 0.354 / 0.375 |
| Warp point | Production Metal | 0.022 / 0.026 / 0.032 | 0.037 / 0.043 / 0.049 |
| Warp point | Forced CPU | 0.023 / 0.026 / 0.032 | 0.037 / 0.041 / 0.047 |

Reproduce with the demo generator options `--dense-mesh --nonlinear-closeout` and the Release editor option `--gpu-direct-mesh-smoke`. Repeat with `--cpu-deformation`. Both runs passed preview/commit and history assertions. The nonlinear rest preview uses CPU output on the edited attachment in either mode. Active GPU rendering and the previously measured drawable intervals remain separate. Physical panel scanout remains NOT VERIFIED.

### Phase 06 criterion 16 closure

The Apple M4 Pro ARM64 Release rerun uses the existing 32-pose shared rig with 24 constraint/mesh components per pose. Each changed iteration alternates a control value in pose one. The sequential reference evaluates the same inputs with caches disabled. The idle case reuses the same poses without changing inputs. Percentiles use the nearest rank across 40 Google Benchmark CPU-time repetition estimates. Measurements include dependency matching, queue work, trace reporting and normal pose output extraction.

| 32-pose workload | Median / P95 / P99 (µs) | FK versions run | FK versions skipped | Constraint / mesh / warp solves |
|---|---|---:|---:|---|
| One control changed, incremental | 80.949 / 82.315 / 84.105 | 1 | 767 | 1 / 1 / 1 |
| One control changed, sequential reference | 870.680 / 898.040 / 1357.000 | 1,536 | 0 | 768 / 768 / 1,536 |
| No input changes | 77.565 / 79.235 / 80.073 | 0 | 768 | 0 / 0 / 0 |

The median changed case is 3.384 µs above the idle median. The difference includes actual dirty-node computations and associated bookkeeping. The idle row also includes attachment traversal and tracing, so neither number isolates queue overhead. The earlier root-component implementation measured 73.636 µs median on this fixture. This separate run does not establish a speedup against that earlier incremental path. The targeted same-root regression measures the improvement in skipped work for branches the original fixture kept in different roots.

Reproduce with `foundation_benchmarks --benchmark_filter='^BM_RigDependencies/32/' --benchmark_min_time=0.015s --benchmark_repetitions=40` from the ARM64 Release build. Raw data is in `build/phase06/criterion16/dependencies.json`.

## Phase 07 workspace checkpoint

Native macOS ARM64 on Apple M4 Pro. The workspace smoke warms all six named presets, then runs 30 switches through the same layouts. Each sample measures from the action's workspace activation through Qt state restoration, toolbar visibility updates and status feedback. This synchronous measure excludes GPU presentation and physical display scanout. Percentiles use the nearest rank. The smoke runs in an isolated settings file.

| Configuration | Workspace switch median / P95 / P99 (ms) |
|---|---|
| Debug | 119.499 / 156.341 / 159.344 |
| Release | 11.896 / 18.730 / 25.842 |

Run `ctest --preset mac-arm64-editor-release -R editor.workspaces -V` to reproduce. No matched Phase 06 workspace baseline exists. Startup, idle CPU, memory and large interactive hierarchy or timeline measurements are still open.

### Phase 07 object selection and Inspector

macOS ARM64, Apple M4 Pro, existing desktop presets. The native editor smoke alternates a one-bone selection with a two-bone selection in a five-record fixture. Each sample covers assignment, selection history, hierarchy synchronization and synchronous Inspector refresh (60 samples after opening the workspace). It excludes event delivery, later painting and GPU presentation. This is a small-fixture latency measurement. Large projects and input-to-display latency remain open.

| Configuration | Median (ms) | P95 (ms) | P99 (ms) |
|---|---:|---:|---:|
| Debug | 0.298 | 0.442 | 0.466 |
| Release | 0.0645 | 0.076 | 0.147 |

Run `ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`. A matched pre-change selection benchmark is unavailable.

### Phase 07 shortcut and recovery checkpoint

The existing ARM64 Release workspace fixture on Apple M4 Pro measured 11.794 / 16.820 / 18.793 ms (median / P95 / P99) for 30 Qt layout switches. The same preset measured 0.0598 / 0.0656 / 0.0786 ms for 60 small-fixture selection and Inspector updates. The reproduction command and exclusions are unchanged. These runs are repeat observations. No causally attributable performance improvement is claimed.

Recovery encoding and writing occur on the editor thread only on the 30-second timer when a dirty revision changed. No encoding occurs in the draw loop. Recovery latency for large projects remains unmeasured.

The Metal readback correction polls only while a map is in flight on an unexposed viewport. It does not acquire another drawable. The hidden-readback regression uses the existing frame and byte tolerances. See the [reliability investigation](PHASE_07_VERIFICATION.md#metal-pixel-test-reliability).

### Phase 07 selection and group transform checkpoint

On Apple M4 Pro, ARM64 Release ran the same 30-switch native Qt workspace fixture at 11.642 / 16.713 / 17.397 ms (median / P95 / P99). The same 60-sample small-fixture selection and Inspector measurement was 0.0597 / 0.0703 / 0.1105 ms. Both measure synchronous editor work and exclude presentation. These are repeat measurements of the existing fixtures. Scaling of large groups and a matched end-to-end transform latency comparison remain unmeasured.

The native mesh smoke now measures face dragging with the same 100-event fixture used for vertices and edges. The capture log and geometry comparisons cover transient preparation and committed results on the same deformed attachment.

The ARM64 Release Beacon face test measured median / P95 / P99 of 0.027 / 0.030 / 0.036 ms for event handling and 0.029 / 0.033 / 0.040 ms through prepared preview. These timings exclude GPU presentation, physical scanout and time spent saving screenshots. Raw timings are in `build/phase07/selection-transform/mesh-capture.log`.

### Phase 07 typed selection and ordering checkpoint

Apple M4 Pro, macOS ARM64 Release. The native workspace smoke measured 13.714 / 17.756 / 17.880 ms for 30 Qt layout switches and 0.0691 / 0.0897 / 0.1645 ms for 60 synchronous selection and Inspector refreshes (median / P95 / P99). This fixture includes the new Rig Controls dock and additional numeric fields. Both measurements exclude GPU presentation. The older measurements provide context for the increment. Large sibling reorder and large mixed-selection latency remain unmeasured.

Same-parent ordering publishes presentation-only changes and preserves rig revision stamps. The verification fixture compares compiled slot ordering before and after presentation reorder. The hierarchy moves existing rows on order-only changes and uses the ordinary structural refresh for cross-parent moves.

### Phase 07 rigging and Inspector checkpoint

The same workspace fixture on macOS ARM64 (Apple M4 Pro) measured the following after Animate numeric editing, inherited transform reset and visual slot ordering were added. Values are median / P95 / P99 in milliseconds. Use the same workspace smoke command and measurement boundaries as above.

| Configuration | Workspace switch | Selection and Inspector refresh |
|---|---:|---:|
| Debug | 145.259 / 167.456 / 173.389 | 0.389 / 0.434 / 0.465 |
| Release | 14.081 / 19.465 / 20.478 | 0.0625 / 0.0695 / 0.0777 |

These measurements cover layout restoration and synchronous selection refresh on the existing small fixture. Operation-specific latency for rigging edits, large-project scaling and end-to-end rendering remain unmeasured.

### Phase 07 focused acceptance round

The final ARM64 Release native workspace run measured 13.290 / 16.850 / 18.544 ms for layout switches and 0.0732 / 0.0867 / 0.1058 ms for synchronous selection and Inspector updates (median / P95 / P99). The workspace fixture uses the same sampling boundaries as the previous checkpoint. These are repeat observations. They exclude GPU presentation and physical display scanout.

The separate ARM64 Release fixture adds 2,048 sibling rows under one group. One rename measured **0.220 ms** and one cross-parent move measured **21.220 ms**, each from command submission through synchronous hierarchy and Inspector refresh. Both operations preserved the unaffected persistent Qt index. These are single samples and include project transaction work. Run `DYNAMO_LARGE_HIERARCHY=1 ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`. Raw output is in `build/phase07/focused-closeout/large-hierarchy.log`. Structural insertion and deletion still use the rebuild path.

### Phase 07 Criterion 8

The macOS ARM64 Release workspace fixture measured 13.087 / 15.698 / 19.865 ms for layout switches and 0.0724 / 0.0815 / 0.0920 ms for synchronous selection and Inspector updates (median / P95 / P99). The configured bone-name overlay is off by default. These samples do not isolate overlay rasterization, GPU presentation or physical scanout. Reproduce with `ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`.


### Phase 07 Criterion 9

On macOS ARM64 Release (Apple M4 Pro), the final fixture with 2,048 sibling rows recorded **0.234 ms** for rename, **11.126 ms** for insertion, **20.765 ms** for removal and **21.560 ms** for cross-parent reparenting. These are individual samples from command submission through synchronous hierarchy and Inspector refresh. They include project transaction work. An unaffected Qt persistent index and nested expansion survived the tested edits, and save/reopen preserved parent IDs and sibling order. No physical presentation latency was measured.

Reproduce with `DYNAMO_LARGE_HIERARCHY=1 ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`. Raw output is in `build/phase07/criterion9/large-release.final.log`.

### Phase 07 Criterion 10

The final native ARM64 Release workspace fixture measured **16.648 / 21.251 / 21.575 ms** for layout switches and **0.1046 / 0.1227 / 0.2790 ms** for synchronous selection and Inspector refresh (median / P95 / P99). The selection sample includes the shared property-list and value-widget refresh. It uses the small workspace fixture and excludes GPU presentation and physical scanout. These measurements do not isolate color dialog latency or large-mesh Inspector refresh.

Run `ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`.

#### Criterion 10 final closeout

The final native Release run used Apple M4 Pro, macOS 26.6.1 and Apple Clang 21.0.0. The existing workspace fixture measured 30 layout switches and 60 synchronous selection and Inspector refreshes.

| Operation | Median | P95 | P99 |
|---|---:|---:|---:|
| Restore Qt workspace layout | 13.173 ms | 15.175 ms | 15.353 ms |
| Refresh selection and Inspector | 0.109 ms | 0.147 ms | 0.268 ms |

These are small-project UI timings. They exclude display scanout, GPU presentation, and the cost of continuous property previews in large projects. [Native Release log](../../build/phase07/criterion10-final/mac-arm64-editor-release-native-detail.log)

### Phase 07 Criterion 11

The native Release regression ran on Apple M4 Pro, macOS 26.6.1 and Apple Clang 21.0.0. The workspace fixture measured 30 layout switches and 60 selection and Inspector refreshes.

| Operation | Median | P95 | P99 |
|---|---:|---:|---:|
| Restore Qt workspace layout | 13.674 ms | 18.117 ms | 22.644 ms |
| Refresh selection and Inspector | 0.109 ms | 0.171 ms | 0.250 ms |

The constraint authoring integration test took 1.68 seconds end to end in the same Release suite. That time includes application startup, a Metal viewport, Qt dialog actions and file round trips. Constraint solve throughput and incremental dependency measurements remain in the Phase 06 baseline. [Native Release log](../../build/phase07/criterion11/mac-arm64-editor-release-native-detail.log)

### Phase 07 Criterion 12

The native ARM64 Release workspace run on Apple M4 Pro measured 30 layout switches and 60 synchronous selection and Inspector refreshes.

| Operation | Median | P95 | P99 |
|---|---:|---:|---:|
| Restore Qt workspace layout | 15.156 ms | 20.467 ms | 21.408 ms |
| Refresh selection and Inspector | 0.110 ms | 0.127 ms | 0.205 ms |

The attachment authoring integration fixture ran in 3.43 seconds end to end, including document recovery, dialog interactions, Metal framebuffer readback and project save and reopen. The workspace samples exclude framebuffer readback and physical display scanout. [Native Release details](../../build/phase07/criterion12/mac-arm64-editor-release-detail.log) · [Release suite](../../build/phase07/criterion12/mac-arm64-editor-release.log)

### Phase 07 attachment outlines

Apple M4 Pro, macOS 26.6.1, canonical ARM64 Release and Metal at 2× device scale. `DYNAMO_OUTLINE_BENCHMARK=legacy` and `current` with `--gpu-outline-smoke` select the old rectangle or new contour path in the same binary. Each run warmed ten frames and recorded 64 callbacks for two selected region attachments and one hovered concave mesh, with the same camera and assets.

| Metric (ms) | Legacy median / P95 / P99 | Outlines median / P95 / P99 |
|---|---|---|
| CPU outline preparation | 0.0004 / 0.0005 / 0.0006 | 0.0144 / 0.0168 / 0.0182 |
| Frame callback interval | 8.3340 / 9.1116 / 16.6180 | 8.3344 / 16.1671 / 16.6694 |
| GPU render pass | 0.1311 / 0.1966 / 0.1966 | 0.0655 / 1.0486 / 4.5790 |

GPU timestamps were available on 33 legacy and 34 current frames. Draw batches stayed at seven. Current staging had 3,855 vertices and 2,722 triangles versus 719 and 362 for legacy. Last sampled renderer-reported resource bytes were 410,644 versus 123,924, including shared buffers and textures. These are single-run distributions. GPU tail variance was greater in the outline run and the sample does not establish a GPU improvement. Callback timing measures software presentation cadence. Physical scanout, isolated hover transition and deformation GPU cost, and allocation counts remain unmeasured.

#### Attachment outline final measurements

Same ARM64 Metal Release setup. Each mode uses ten warmup frames and 64 timed callbacks. On the original overlapping fixture, the warm pair used two selected regions and a hovered mesh. The cold pair cleared the region cache before each frame with `DYNAMO_OUTLINE_COLD=1`. The transition pair alternated entry and exit with `DYNAMO_OUTLINE_TRANSITION=1`. The mesh pair used `DYNAMO_OUTLINE_DEFORMED=1` with the linked nonlinear fixture and the same sampled Torso Bend pose, selected attachment and GPU deformation path in both modes. GPU numbers are asynchronous render-pass timestamps for the matched scene, including outlines. They exclude deformation compute and physical display timing.

| Workload and metric (ms) | Legacy median / P95 / P99 | Outlines median / P95 / P99 |
|---|---|---|
| Warm multi-selection, CPU preparation | 0.00038 / 0.00071 / 0.00079 | 0.01550 / 0.01883 / 0.04629 |
| Warm multi-selection, GPU pass | 0.13110 / 0.19660 / 0.19660 | 0.13110 / 0.19660 / 0.19660 |
| Warm multi-selection, frame callback | 8.324 / 8.731 / 16.605 | 8.318 / 8.618 / 19.991 |
| Cold region contour, CPU preparation | 0.00042 / 0.00071 / 0.00079 | 0.21217 / 0.85262 / 1.30342 |
| Hover transition, CPU pointer handler | 0.00004 / 0.00008 / 0.00008 | 0.00321 / 0.00671 / 0.00850 |
| Hover transition, frame callback | 8.321 / 8.703 / 16.611 | 8.356 / 8.608 / 12.976 |
| Deformed mesh, CPU preparation | 0.00038 / 0.00112 / 0.00137 | 0.00117 / 0.00504 / 0.00554 |
| Deformed mesh, GPU pass | 0.13110 / 0.19660 / 0.91750 | 0.13110 / 0.45880 / 4.52200 |
| Deformed mesh, frame callback | 8.337 / 10.510 / 22.569 | 8.347 / 13.145 / 16.825 |

The warm multi-selection rerun did not reproduce the previous GPU tail, while the deformed pair did. The transition legacy run also produced a 5.1118 ms GPU P99. With 32–40 timestamp samples per run, P99 is the largest completed measurement. The results indicate an intermittent tail with no established cause. No rendering optimization was selected from these samples. Pointer-handler time excludes waiting for presentation. Physical scanout and allocator instrumentation were outside the measurement.

### Phase 07 Setup and Animate mode switching

The native Qt and Metal workspace fixture on Apple M4 Pro, macOS 26.6.1 ARM64 Release, took **29.786 / 35.424 / 37.549 ms** (median / P95 / P99) across 30 alternating Setup and Animate transitions. The test times synchronous action dispatch, cancellation and Qt layout restoration. It excludes submitted GPU presentation, physical display scanout and disk flushes. The earlier workspace preset benchmark has a different boundary and does not establish the incremental cost of mode switching. Reproduce with `DYNAMO_MEASURE_MODE_SWITCH=1 ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`.

Checkpoint 2 measured **16.076 / 19.100 / 19.208 ms** (median / P95 / P99) for 30 synchronous Setup/Animate transitions on the same Apple M4 Pro Release fixture. The previous opt-in verification run measured 22.559 / 26.555 / 27.284 ms. This checkpoint adds restart verification without changing the layout restoration path. The two runs showed no measured regression and do not establish a speedup. Both the preset-switch and mode-switch timing loops now use the same opt-in flag.

### Phase 07 mode action availability

On the Apple M4 Pro native Release workspace fixture, 30 Setup/Animate transitions measured **22.469 / 26.959 / 27.485 ms** (median / P95 / P99). This is higher than the preceding checkpoint's 16.076 / 19.100 / 19.208 ms and close to the earlier 22.559 / 26.555 / 27.284 ms observation. The measurement includes Qt docking and action refresh, excludes presentation, and does not isolate predicate cost. During ordinary rendering, action refresh is gated on selection, project revision, authoring context or mode changes. Reproduce with `DYNAMO_MEASURE_MODE_SWITCH=1 ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`.

### Phase 07 mode-aware Views

The Apple M4 Pro Release workspace fixture measured **15.460 / 17.972 / 20.624 ms** (median / P95 / P99) for 30 synchronous Setup/Animate switches. The prior observation was 22.469 / 26.959 / 27.485 ms. The two samples show no measured regression and do not isolate the Views menu's contribution. The test includes Qt layout restoration and excludes GPU presentation. Reproduce with `DYNAMO_MEASURE_MODE_SWITCH=1 ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`.

### Phase 07 mode-aware Tree

The Apple M4 Pro native Release fixture used 1,600 bones and 400 keyed tracks. Across 60 consecutive playhead steps, synchronous Tree key-state calculation and Qt item notifications measured **0.0068 / 0.0086 / 0.1941 ms** (median / P95 / P99). Every track started with a key at tick zero, so the first step clears 400 previous key states. Subsequent ticks contain six or seven keyed rows. The scope excludes clip compilation, index construction, animation sampling, Qt repaint and Metal presentation. Reproduce with `DYNAMO_MEASURE_TREE_KEYS=1 ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`.

### Phase 07 Contextual Inspector

The Apple M4 Pro native Release fixture switched from a rig control to 24 mixed-position bones and sent a Qt drag preview to the Local X scrub control. Sixty samples measured **0.5753 / 0.6856 / 0.7452 ms** for synchronous selection presentation and Inspector refresh, and **0.0287 / 0.0393 / 0.0794 ms** for the drag move and prepared preview (median / P95 / P99). The timer excludes repaint and Metal presentation. Each drag was cancelled and the document revision remained stable. Reproduce with `DYNAMO_MEASURE_CONTEXT_INSPECTOR=1 ctest --preset mac-arm64-editor-release -R '^editor.workspaces$' -V`.

The smaller existing selection fixture measured 0.2553 / 0.2936 / 0.4137 ms for synchronous Inspector refresh, compared with 0.1132 / 0.1330 / 0.2308 ms at the preceding checkpoint. The newer fixture includes contextual layout updates. These samples do not isolate the cost of individual controls.

## Phase 07 mode-aware mesh editing

Apple M4 Pro, macOS ARM64 Release, native Qt and Dawn Metal, using the Beacon deformation demo. The fixture sent 100 press/move samples per gesture and cancelled each sampled preview. Input handler includes the routed press and move. Prepared preview includes CPU evaluation and overlay preparation. Values are median / P95 / P99 in milliseconds.

| Gesture | Input handler | Prepared preview |
| --- | ---: | ---: |
| Vertex | 0.026 / 0.029 / 0.032 | 0.040 / 0.044 / 0.047 |
| Edge | 0.029 / 0.032 / 0.036 | 0.032 / 0.035 / 0.039 |
| Warp lattice | 0.005 / 0.006 / 0.012 | 0.011 / 0.018 / 0.025 |
| Weight stroke | — | 0.007 / 0.008 / 0.012 |

With CPU deformation forced, prepared vertex, edge and warp previews measured 0.041 / 0.042 / 0.047, 0.031 / 0.039 / 0.042 and 0.011 / 0.019 / 0.024 ms respectively. Reproduce with `ctest --preset mac-arm64-editor-release -R '^editor.gpu-mesh-smoke$' -V`.

Separately, the optional Metal drawable observer reported 59 intervals at 16.667 / 100.000 / 408.332 ms during the native capture workflow. These intervals include waits between gestures, image readback and dialog transitions. They describe drawable presentation cadence in that run. Input-to-presentation latency and physical display scanout remain unmeasured.

## Phase 07 mode-aware transform tools

The native Apple M4 Pro Release fixture sent a press and move on Surveyor's two-bone translate handle 100 times per case. The timer covers Qt pointer routing, transform preview and scene preparation. Each sampled gesture was cancelled and the document revision remained stable. Values are median / P95 / P99 in milliseconds.

| Context | Input through prepared preview |
| --- | ---: |
| Setup linked pose | 0.0021 / 0.0022 / 0.0045 |
| Animate, Auto Key enabled | 0.0022 / 0.0022 / 0.0031 |
| Animate, manual keying | 0.0022 / 0.0022 / 0.0026 |

Reproduce by setting `DYNAMO_MEASURE_TRANSFORM=1` when running the Release editor with the Surveyor shared rig fixture and `--gpu-character-pose-smoke`, or the Surveyor animation fixture and `--gpu-animation-smoke`. The timing excludes key commit, drawing and Metal presentation. This workload establishes a baseline without a matched pre-change timing run.

## Phase 07 mode-aware constraint Inspector

The native Apple M4 Pro, macOS ARM64 Release fixture alternated between Transform and two-bone IK in Animate and sent a Qt mix scrub to the IK constraint. Each of 60 scrubs was cancelled with no project revision change.

| Operation | Median / P95 / P99 (ms) |
| --- | ---: |
| Selection and synchronous grouped Inspector refresh | 0.1837 / 0.2442 / 0.2510 |
| Mix scrub input through evaluated preview | 0.0195 / 0.0399 / 0.2035 |

Reproduce with `DYNAMO_MEASURE_CONSTRAINT_INSPECTOR=1 ctest --preset mac-arm64-editor-release -R '^editor.constraint-authoring$' -V`. Timing excludes drawing and Metal presentation. There is no matched pre-change run for this workload.

### Constraint sections

Issue #314 replaced the field buttons with in-place rows. The same workload ran three times on each build, alternating the Slot checkpoint `fe5ee80` and the constraint candidate, on the same Mac. Values are median / P95 in milliseconds.

| Operation | `fe5ee80` | Candidate |
| --- | ---: | ---: |
| Selection and Inspector refresh | 0.206–0.214 / 0.266–0.277 | 0.285–0.306 / 0.369–0.413 |
| Mix scrub input through evaluated preview | 0.020–0.035 / 0.039–0.070 | 0.040–0.041 / 0.072–0.080 |

The candidate is slower because it refreshes every visible row instead of one shared editor. Other changes since `fe5ee80`, including the Bone section, are part of the difference. Timing excludes drawing and Metal presentation.

## Phase 07 mode-aware package integration

Apple M4 Pro, macOS ARM64 Release, native Qt and Dawn Metal. The integration fixture runs on the four-character deformation project. The workspace and constraint fixtures rerun their established workloads. Values are median / P95 / P99 in milliseconds.

| Operation | Scope | Median / P95 / P99 |
| --- | --- | ---: |
| Alternate restored custom workspaces, 30 switches | Synchronous mode dispatch and Qt layout restore after cold launch | 17.551 / 21.529 / 22.820 |
| Established mode switch, 30 switches | Synchronous mode dispatch and Qt layout restore | 21.964 / 26.221 / 27.545 |
| Tree keys, 60 ticks | CPU key-state update and Qt notifications, 1,600 bones and 400 tracks | 0.0068 / 0.0090 / 0.1923 |
| Contextual Inspector refresh, 60 switches | Synchronous selection and Inspector layout, 24 selected bones | 0.8831 / 0.9941 / 1.0855 |
| Constraint Inspector refresh, 60 switches | Synchronous selection and typed property refresh | 0.1716 / 0.2075 / 0.3422 |
| Constraint mix scrub, 60 samples | Qt input through evaluated CPU preview | 0.0194 / 0.0422 / 0.1896 |
| Translate, 100 samples per mode | Qt input through prepared CPU preview | Setup 0.0034 / 0.0035 / 0.0046, Animate 0.0025 / 0.0032 / 0.0033 |
| Vertex, edge, face and warp, 100 samples each | Qt input through prepared CPU preview | Vertex 0.042 / 0.051 / 0.075, edge 0.032 / 0.037 / 0.042, face 0.031 / 0.034 / 0.038, warp 0.012 / 0.014 / 0.015 |
| Metal drawable intervals, 16 samples | Host presentation callbacks during the integration writer | 16.667 / 108.333 / 108.333 |

Drawable intervals include gaps between interactions and dialog activity. They measure presentation cadence. CPU preparation, GPU execution time and physical scanout have separate measurement boundaries. Previous GPU timing remains in the deformation and outline baselines.

The matched Tree and constraint-preview medians were close to their earlier observations. Established mode-switch median was 21.964 ms versus 15.460 ms at the Views checkpoint. It is within the earlier observed range of mode-switch runs. The restored custom workspace path uses a different fixture. Its result cannot isolate a mode-switch regression.

Reproduce with `DYNAMO_MEASURE_MODE_INTEGRATION=1 DYNAMO_MEASURE_TRANSFORM=1 DYNAMO_METAL_PRESENTATION_TIMING=1 ctest --preset mac-arm64-editor-release -R '^editor.gpu-mode-integration$' -V`. Use the preceding workspace, Tree, Inspector and constraint commands for the component reruns.

The 24-bone contextual Inspector refresh was slower than the earlier 0.5753 ms median. With all other timing switches off, the matched rerun measured 0.8815 / 0.9844 / 1.0296 ms. The numeric drag preview measured 0.0333 / 0.0470 / 0.0622 ms. This confirms the refresh difference versus the earlier checkpoint and does not isolate a change to a particular commit. The integrated change did not alter the production Inspector refresh path.

### Inspector workload comparison

The 24-bone, 60-sample timing function is identical in the contextual Inspector and integration commits. Both measure a synchronous refresh after changing selection from the rig control to 24 bones in Setup, with linked preview and Pose Mode cleared. The workspace smoke uses isolated settings. The interval excludes selection dispatch, painting and presentation. The measured code and selection are comparable, but the earlier and later samples use different editor revisions and do not control the Qt cache state across processes.

Three isolated Release reruns gave Inspector refresh medians of 0.9148, 0.9272 and 0.9230 ms. The difference from the earlier 0.5753 ms observation persists on the matched fixture. The responsible change has not been isolated.

### Criterion 13 linked-rig checkpoint

Apple M4 Pro macOS ARM64 Release. The existing 32-bone fixture ran 20 repetitions per count. Values are CPU time in microseconds, median / P95 / P99 across repetition averages. This measures cache resolution and master edit plus resolution. A matched duplicated-rig memory comparison remains pending.

| Linked characters | Shared resolve | Master edit and resolve |
| --- | ---: | ---: |
| 10 | 4.84 / 4.92 / 4.96 | 10.07 / 10.34 / 10.49 |
| 100 | 10.90 / 11.19 / 11.49 | 24.30 / 24.63 / 24.92 |
| 1000 | 81.56 / 88.15 / 92.72 | 182.37 / 187.14 / 187.78 |

### Matched compiled-rig memory

Apple M4 Pro macOS ARM64 Release, one fresh process per cell. Each process retains the same authored 32-bone project and independently evaluates each instance with a transient root override. The duplicated case independently compiles an equivalent rig per pose. It does not duplicate serialized project records. Both cases have zero persistent editable override rows and zero render buffers. Bone and pose rows are counted payloads and exclude auxiliary containers, caches and allocator overhead. Peak RSS includes the whole process.

| Poses | Immutable bone rows, shared / duplicated (bytes) | Pose transform payload, either case (bytes) | Peak RSS, shared / duplicated (bytes) |
| ---: | ---: | ---: | ---: |
| 10 | 4,352 / 43,520 | 48,640 | 3,112,960 / 3,260,416 |
| 100 | 4,352 / 435,200 | 486,400 | 4,292,608 / 5,210,112 |
| 1,000 | 4,352 / 4,352,000 | 4,864,000 | 17,350,656 / 25,608,192 |

Use `/usr/bin/time -l foundation_benchmarks --benchmark_filter='^BM_LinkedMemory/Shared/1000/iterations:1$'` and repeat with Duplicated and the other counts. These are memory observations from one process per cell. The resolution latency distribution and Inspector slowdown are tracked above.

## Phase 11 window resize baseline

For [#236](https://github.com/aydinuzmez/DynaMo2D/issues/236), run the existing `foundation_editor --gpu-smoke` in an active graphical session. On source checkpoint `6fa271c`, use 30 independent launches per configuration on Apple M4 Pro, macOS 26.6.1 ARM64 and Metal at 2×. Release used the previously verified relocated app. Debug used a fresh local editor build of the same source. All 60 launches observed the initial, resized and restored presentation callbacks and exited successfully. The drawable changed from 1700 × 1066 to 2040 × 1226 pixels.

| Configuration | Samples | Minimum (ms) | Median (ms) | P95 (ms) | P99 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Release | 30 | 3.281 | 5.259 | 6.009 | 6.908 |
| Debug | 30 | 6.522 | 7.374 | 8.358 | 8.463 |

The interval starts before the Qt window resize call and ends at the first renderer presentation callback with the new drawable size. It includes intervening layout, event delivery and rendering work without attributing time to individual stages. P95 and P99 use nearest rank. P99 is the maximum of these 30 observations and is unsuitable as a general latency bound. Dock resize, separate Qt and surface-reconfiguration timing, GPU completion or scanout, and an alternate DPI remain open. The performance and stability release gate remains open.

### Alternate effective Qt scale

Repeat the same 30-launch protocol with `QT_SCALE_FACTOR=1.5` on the same physical 2× Retina screen. Qt rendered at an effective 3× scale, with the drawable changing from 2550 × 1599 to 3060 × 1839 at the same logical window sizes. Both binaries matched their prior measurements and all 60 runs presented the resized and restored frames and exited successfully.

| Configuration | Samples | Minimum (ms) | Median (ms) | P95 (ms) | P99 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Release | 30 | 6.287 | 6.828 | 8.159 | 8.374 |
| Debug | 30 | 8.725 | 10.055 | 11.015 | 12.416 |

The 3× drawable has 2.25 times as many pixels as the 2× drawable. Median resize-to-presentation-callback latency increased by 1.569 ms in Release and 2.681 ms in Debug in this fixture. The scale comparison uses one panel. Dock resize and separately attributed Qt, surface and GPU completion timings remain unverified. The existing renderer timestamp benchmark reports asynchronous render-pass samples without associating them with a specific resize, so those samples cannot establish resize-specific GPU latency.

### Window and Hierarchy dock resize timing

[#236](https://github.com/aydinuzmez/DynaMo2D/issues/236) was verified locally on Apple M4 Pro, macOS 26.6.1 ARM64 and Metal. The opt-in probe runs with `DYNAMO_RESIZE_PROBE=window foundation_editor --gpu-smoke` or `DYNAMO_RESIZE_PROBE=dock foundation_editor --gpu-smoke`. Repeat at `QT_SCALE_FACTOR=1` and `QT_SCALE_FACTOR=1.5` for effective 2× and 3× on the same Retina panel. The ordinary smoke is unchanged and passed in both builds.

Run 30 independent launches per configuration, scale and operation. All 240 probes exited successfully. Window resize changed the drawable from 1700 × 1066 to 2040 × 1226 at 2× and from 2550 × 1599 to 3060 × 1839 at 3×. Dock resize grew the production Hierarchy dock by 64 logical pixels with fixed host size. The viewport shrank from 1138 × 1066 to 1010 × 1066 at 2× and from 1707 × 1599 to 1515 × 1599 at 3×. The fixture checks both host and dock geometry again at the changed presentation.

Values are median / nearest-rank P95 / nearest-rank P99 in milliseconds. With 30 observations, P99 is the sample maximum.

| Build | Scale | Resize | Qt synchronous | Request to changed draw | Surface reconfiguration | Submit to GPU completion notification | Request to presentation callback |
| --- | ---: | --- | ---: | ---: | ---: | ---: | ---: |
| Release | 2× | window | 1.469/1.789/1.865 | 4.691/5.290/5.399 | 0.091/0.209/0.237 | 2.366/4.639/5.081 | 5.438/6.071/6.209 |
| Release | 2× | dock | 2.694/2.950/3.108 | 9.462/10.264/10.446 | 0.090/0.108/0.113 | 1.747/2.830/2.901 | 10.547/11.582/11.788 |
| Release | 3× | window | 1.494/1.758/1.771 | 6.737/7.674/7.795 | 0.088/0.237/0.244 | 3.676/4.625/5.267 | 7.494/8.440/8.514 |
| Release | 3× | dock | 2.819/3.050/3.108 | 10.913/12.286/12.655 | 0.076/0.096/0.108 | 3.407/6.522/6.772 | 12.097/13.929/14.038 |
| Debug | 2× | window | 1.940/2.431/2.686 | 6.429/8.015/8.484 | 0.135/0.166/0.188 | 3.057/5.914/7.247 | 7.717/9.530/10.307 |
| Debug | 2× | dock | 26.003/29.080/29.758 | 47.011/50.782/51.923 | 0.126/0.149/0.152 | 3.253/4.270/5.619 | 48.637/53.120/54.164 |
| Debug | 3× | window | 1.925/2.263/2.341 | 9.115/10.603/11.192 | 0.137/0.188/0.229 | 5.348/7.894/8.736 | 10.427/12.307/13.086 |
| Debug | 3× | dock | 25.414/29.805/30.305 | 48.509/54.925/55.424 | 0.136/0.157/0.161 | 4.749/5.678/6.133 | 50.576/56.182/56.940 |

Qt synchronous timing covers the resize API call and layout activation. Request to changed draw additionally includes queued Qt delivery and scheduling before the first changed-size viewport draw. Surface timing covers the CPU calls to configure the surface and recreate its stencil attachment. The GPU sample is tied to the submitted changed-size frame through Dawn's queue completion callback. It includes submission overhead, queued work and notification polling, so it measures synchronization as observed by the CPU. Hardware render-pass duration and display scanout are outside this sample. The intervals overlap.

Debug dock resize spent a median 25–26 ms in synchronous Qt work, compared with about 3 ms in Release. Debug request-to-draw medians were 47–49 ms for the dock. Surface reconfiguration stayed below 0.25 ms in every observed probe. This locates the largest measured Debug dock cost before the first changed-size draw. Broader performance and stability release acceptance remains separate.

## Phase 07 Criterion 37 focused reconciliation

Release macOS ARM64, Apple M4 Pro Metal. The existing workspace fixture passed with the 2,048-row hierarchy, 1,600-bone Tree and 400 keyed tracks, 24-bone Inspector and Setup/Animate switching enabled. The hierarchy preserved the unaffected index, selection, expansion, parent IDs and sibling order after reopen. One rename/reparent/insert/remove sequence measured 0.191/22.625/11.516/22.857 ms. Workspace switches measured 33.488/46.523/47.091 ms and Inspector refresh measured 0.664/0.750/0.895 ms (median/P95/P99). These are current observations. The slower workspace-switch sample requires a controlled comparison before attribution.

`foundation_editor --measure-timeline` ran after Metal initialization and passed 100 scroll and Graph zoom samples per key count. Timing covers synchronous scrollbar movement or wheel dispatch plus Qt raster paint in the fixture. It excludes physical input, asynchronous display and concurrent playback.

| Keys per lane | Dopesheet scroll and paint (ms) | Graph zoom and paint (ms) |
| ---: | ---: | ---: |
| 120 | 0.373 / 0.424 / 0.479 | 0.153 / 0.176 / 0.216 |
| 1,200 | 1.857 / 2.042 / 2.061 | 0.526 / 0.585 / 0.602 |

The existing dense Beacon fixture with `--character Beacon --clip 'Torso Bend' --benchmark-animation` returned 60 samples at 10 and 100 instances. Callback medians/P95/P99 were 8.217/8.474/8.931 ms and 8.217/8.910/16.427 ms. The corresponding process peak RSS was 143,687,680 and 180,584,448 bytes. The one-instance attempt timed out after Metal initialization and remains unresolved. This workload does not measure long-session allocation growth.

[#236](https://github.com/aydinuzmez/DynaMo2D/issues/236) covers 2×/3× window and dock resize, Qt layout and scheduling, surface reconfiguration and queue completion notification. The existing deformation, linked-rig and native editing baselines cover representative complex mesh, nested warp, viewport manipulation and linked poses. Criterion 37 remains PARTIAL. Open evidence includes idle CPU, timed hierarchy expansion, simultaneous timeline and viewport interaction under playback, controlled baseline comparisons and stability follow-up.

### Criterion 37 hierarchy expansion and live Timeline

The opt-in `DYNAMO_LARGE_HIERARCHY=1 DYNAMO_MEASURE_HIERARCHY_EXPANSION=1 foundation_editor --workspace-smoke` ran three times on ARM64 Release Metal. Each run measured 60 synchronous expansions and Qt layout passes for 2,048 rows while preserving item identity, index and nested expansion. Median/P95/P99 in ms were 17.449/18.107/18.483, 17.310/18.535/19.881 and 17.144/17.660/17.811. Workspace-switch medians were 33.332, 32.852 and 34.381 ms. These observations do not isolate the difference from earlier checkpoints.

Run `DYNAMO_MEASURE_LIVE_TIMELINE=1 foundation_editor --project PATH --measure-timeline` with the dense Beacon deformation project. The fixture dispatched 20 alternating Timeline zoom gestures at advancing Metal viewport callbacks and preserved document revision and undo/redo. Dispatch measured 2.104/2.625/4.250 µs (median/P95/P99). This interval excludes raster paint and display latency.

On the previous verified binary, 11 single-instance playback reruns passed with 60 samples each. The original timeout before the first logged sample remains unexplained. A 20-sample idle observation measured 0.6–3.1% process CPU and 184,864–184,976 KiB RSS. This short sample does not establish long-session stability. Criterion 37 remains PARTIAL pending controlled baseline comparison and broader stability evidence.
