# Dependencies and distribution

The manifest pins the vcpkg registry to c3867e714dd3a51c272826eea77267876517ed99. The registry resolves transitive versions and platform feature selections.

| Package | Pinned version | License |
| --- | --- | --- |
| Qt Base | 6.10.2 | Qt commercial or applicable open-source terms by component, including LGPLv3 for Qt Widgets |
| nlohmann JSON | 3.12.0#2 | MIT, linked only by JSON adapters |
| Dawn | 20260219.200501 | BSD 3-Clause and bundled third-party notices |
| GoogleTest | 1.17.0#2 | BSD 3-Clause |
| Google Benchmark | 1.9.5 | Apache 2.0 |
| CPython | 3.12.13 | Python Software Foundation license and third-party terms |
| pybind11 | 3.0.1 | BSD 3-Clause |
| Tracy | 0.13.1 | BSD 3-Clause |

For commercial distribution, inventory the artifacts shipped with the editor, preserve applicable notices, and review the Qt license route before packaging. If distributing under LGPLv3, review the applicable source, modification and relinking obligations, especially for static linking. Test and benchmark executables are developer tooling. Foundation does not define a distribution bundle or select a commercial license. [Qt licensing](https://doc.qt.io/qt-6/licensing.html) and [Qt's LGPL guide](https://www.qt.io/development/open-source-lgpl-obligations) describe the license choices.

## Canonical development strategy

Keep the pinned vcpkg manifest as the dependency source of truth. Build a package from source once per compatible vcpkg ABI, then restore the resulting packages from the vcpkg binary cache. CI caches per runner image, architecture and suite. Keep source builds available for cache misses and port or toolchain changes. macOS and Windows artifacts remain separate. Preserve the triplet, compiler, dependency features and debug/release runtime pairing. [vcpkg ABI and binary cache configuration](https://learn.microsoft.com/en-us/vcpkg/reference/binarycaching)

Pinned upstream Qt and Dawn binary packages shorten local graphics validation and avoid the first source build. They have different build flags, packaging, runtime requirements and, on macOS, Qt linkage from the canonical triplet. Keep these packages as a documented validation path. Compile-platform or toolchain coverage must come from the corresponding canonical build. Cold CI source-build times need measurement on GitHub runners. [Dawn releases](https://github.com/google/dawn/releases)

The pinned macOS ARM64 vcpkg triplet uses static libraries. Resolve the intended Qt license and packaging model before distributing the editor. A commercial Qt license or an LGPL-compliant distribution plan is a product release decision. Inspect both direct and transitive notices for the actual package contents. [Qt licensing](https://doc.qt.io/qt-6/licensing.html)

## Embedded CPython recommendation

Start with standard GIL-enabled **CPython 3.12.13** and **pybind11 3.0.1**, the versions resolved by the current manifest. Apply supported security patch releases as part of release maintenance and revisit the minor version before Python 3.12 reaches end of life in October 2028. The 3.13 and 3.14 branches offer longer support windows and can be reviewed with a registry update and native-module qualification. [CPython support schedule](https://devguide.python.org/versions/) · [pybind11 changelog](https://pybind11.readthedocs.io/en/stable/changelog.html)

| CPython | macOS ARM64 pybind11 3.0.1 probe | Manifest and packaging implications |
| --- | --- | --- |
| 3.12.13 | Compiled a C++23 embedded interpreter and evaluated Python code | Current pinned vcpkg port |
| 3.13.5 | Same probe passed | Adopt through an explicit dependency update and rebuild extensions for the new ABI |
| 3.14.2 | Same probe passed | Adopt through an explicit dependency update and verify native plug-ins and wheels on both desktop platforms |

The probes linked each interpreter separately and used its development installation for the standard library. A shipping build must package its own interpreter library, standard library and required modules, and use isolated `PyConfig` with a bundle-relative home and explicit search paths. Verify imports and extension loading on clean macOS and Windows machines, independently of installed Python and user site packages. The optional Foundation check resolves development dependencies only. [CPython isolated initialization](https://docs.python.org/3.12/c-api/init_config.html)

## Local storage audit

The Mac had 44 GiB free before stabilization and about 30 GiB after building and testing both editor configurations. Sizes are approximate. Nested rows are included in their parent totals.

| Item | Observed disk usage | Cleanup opportunity |
| --- | --- | --- |
| Active vcpkg buildtrees | 8.4 GiB, including Qt Base at 5.3 GiB and Dawn at 2.7 GiB | Preserve logs and the binary cache, then reclaim regenerated sources and objects if approved |
| Interrupted Phase 01 Dawn buildtree | 731 MiB | Preserved under `.tools/dawn-buildtree-phase-01` after the failed vcpkg extraction retry |
| vcpkg downloads | 216 MiB | Optional. Removing archives incurs network downloads on a clean rebuild |
| Project build outputs | About 4.6 GiB, including two 2.2 GiB editor trees | Keep the active configurations. An unused canonical editor preset can be re-created from cached packages |
| Debug dependency artifacts | About 2.0 GiB in each canonical editor tree | Included above. Treat these as part of the preset installation |
| Upstream validation SDKs | Qt 1.3 GiB and Dawn 37 MiB | Optional once canonical builds are sufficient for the required checks |
| Binary and download caches | vcpkg 515 MiB and uv 1.2 GiB | Retain vcpkg for repeat builds. The uv cache is shared across projects |
| Temporary tool and log files | Local Autotools 40 MiB, with logs substantially smaller | Keep the tools for cold builds and preserve diagnostics before cleanup |

Approximately **9.3 GiB** is recoverable from the active and interrupted buildtrees plus downloads. Reclaiming one inactive canonical build tree is a separate **2.2 GiB** opportunity. No manual cleanup was performed.

On this Mac, the cold Dawn package took about 2.6 minutes and the patched Qt Base package 4.6 minutes. The succeeding Release configure used the binary cache, restored all 17 packages and took 14.5 seconds. These local measurements exclude GitHub runner setup. CI shares one installed package tree between Debug and Release within each platform and suite job.

Phase 03 adds libpng 1.6.55 (libpng-2.0 license) to the pinned editor manifest. The current Qt Base build lacks its optional PNG handler. The standalone decoder leaves PNG and file access outside the standard-library-only project model.
