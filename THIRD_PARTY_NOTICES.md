# Third-party notices and provenance

This inventory records third-party components used by the current development builds. The vcpkg baseline is `c3867e714dd3a51c272826eea77267876517ed99`. The owner-approved project source license is [Apache-2.0](LICENSE). This inventory documents components and assets with separate terms. Packaged releases still require their platform-specific notices.

## Resolved libraries

| Component | Resolved version | License evidence and role |
| --- | --- | --- |
| Qt Base, Qt Core, GUI and Widgets | 6.10.2 | Qt Base licensing is component-specific. The used modules offer LGPLv3, GPL or commercial routes where applicable. Preserve the complete package license files, including third-party Qt notices. |
| Dawn and included WebGPU headers and vendored sources | 20260219.200501 | Dawn is BSD-3-Clause. Its installed copyright file includes license material from bundled dependencies. Audit the actual compiled component manifest for each backend before distribution. |
| DirectX Shader Compiler | v1.9.2602, vcpkg 2026-02-20 | Windows plan only. The pinned release notice includes the University of Illinois/NCSA license and bundled components. [DXC release notice](https://raw.githubusercontent.com/microsoft/DirectXShaderCompiler/v1.9.2602/LICENSE.TXT) |
| Abseil | 20260107.1 | Apache-2.0. Resolved as a Dawn dependency. |
| Double Conversion | 3.4.0 | BSD-3-Clause. Resolved by Qt Base. |
| MD4C | 0.5.2 | MIT. Resolved by Qt Base. |
| PCRE2 | 10.47 | BSD-3-Clause, with component-specific notices. Resolved by Qt Base. |
| libb2 | 0.98.1 | Installed vcpkg notice uses CC0 1.0. Preserve its notice and verify release-specific packaging. |
| libpng | 1.6.55 | libpng-2.0. Used for editor image and capture support and for pictures of the MCP server. |
| zlib | 1.3.1 | Zlib. Resolved by the desktop graph. |
| EGL Registry and OpenGL Registry | 2025-05-27 and 2026-01-26 | Registry/header obligations are file-specific. The EGL port declares Apache-2.0. Preserve Khronos notices in shipped headers. |
| OpenGL port | 2022-12-04 | vcpkg system OpenGL integration. OS frameworks are platform-provided. |
| nlohmann JSON | 3.12.0#2 | MIT. Optional project format adapter. |
| GoogleTest | 1.17.0#2 | BSD-3-Clause. Tests only. |
| Google Benchmark | 1.9.5 | Apache-2.0. Optional developer benchmark target. |
| CPython, pybind11 and Tracy | 3.12.13, 3.0.1 and 0.13.1 | Optional probes or future integration. CPython has PSF and bundled third-party terms. pybind11 and Tracy use BSD-3-Clause. |
| vcpkg tooling, GitHub Actions and Pillow | Pinned registry and action SHAs, Pillow 12.0.0 for logo generation | Build-time tooling. Preserve upstream notices if packaged separately. The dependency graph also resolves vcpkg CMake helpers, vcpkg Make and Python package helpers. |

The canonical macOS ARM64 editor is statically linked to Qt, as confirmed by its link dependencies. The alternate upstream Qt SDK uses different packaging. Before shipping binaries, select a compliant Qt route, collect corresponding sources and local modifications, supply required notices and verify users can replace or relink modified LGPL components where applicable. The ARM64 Qt patch is an upstream backport distributed under LGPL-3.0-only with original attribution and accompanying license texts. A project-source publication requires its own license and provenance review even when no dependency binaries are shipped. [Qt licensing](https://doc.qt.io/qt-6/licensing.html) · [Qt LGPL obligations](https://www.qt.io/development/open-source-lgpl-obligations) · [Pinned dependency data](docs/development/DEPENDENCIES.md)

## Artwork, references and authored material

| Material | Evidence | Disposition |
| --- | --- | --- |
| DynaMo logo and derived exports | Approved user-supplied AI-generated art, named and hashed in the [branding report](docs/development/BRANDING_INTEGRATION.md) | Aydin Uzmez authorizes redistribution of the approved ChatGPT-generated logo and its derivatives as part of DynaMo. No additional owner attribution is required. Apache-2.0 does not grant trademark rights in the DynaMo name or logo. |
| DynaMo shortcut configuration | Project defaults cover live registered action aliases. External settings and media are kept in private records. | DynaMo supports local user imports. The bundled profile is DynaMo Default. |
| External workflow references and captures | Documentation links and local behavior comparisons. No third-party reference media is in the current candidate asset directory. | Use references for development. Exclude external captures and redistributed reference documents unless separately cleared. No affiliation or certification is claimed. |
| Demonstration characters, shader code and test images | The rig, shared-rig, animation and deformation generators create procedural fixtures. Editor and renderer source contain shader strings. The recovery smoke generates its 1×1 white PNG with the existing encoder. | Confirm project-authored provenance and contributor rights. Review assets generated by each release pipeline. |
| Fonts | The editor uses Qt and platform fonts. The candidate tree contains no distributed standalone font files. | Review any font embedded by future packaging. |
| External dependency patch | `cmake/qt-arm-yield.patch`, generated overlay from the upstream Qt port | Source attribution and applicable license texts accompany the patch. Include the modification in any binary compliance review. [Qt patch notices](third_party/licenses/qt/README.md) |

Release verification must reconcile each shipped platform's vcpkg status, port SPDX metadata, actual links, dependency source notices, and bundle contents. The installed macOS graph is evidence for local builds. The pinned Windows port graph was resolved with both host and target set to x64-windows. It adds DXC for Dawn D3D12. A Windows install, shipped binary manifests and legal clearance remain pending.
