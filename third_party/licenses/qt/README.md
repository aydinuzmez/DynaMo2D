# Qt ARM64 yield backport

The files in this directory accompany the Qt excerpts and modifications in the [ARM64 yield patch](../../../cmake/qt-arm-yield.patch). The original Qt Base 6.10.2 header carries these notices.

- Copyright (C) 2023 The Qt Company Ltd.
- Copyright (C) 2023 Intel Corporation.
- Upstream SPDX identifier: `LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`.

The DynaMo source distribution conveys this backport under LGPL-3.0-only. The accompanying [LGPLv3](LGPL-3.0-only.txt) incorporates the terms of [GPLv3](GPL-3.0-only.txt). The project-level Apache-2.0 license covers project-owned code and excludes the Qt patch.

DynaMo adapts Paul Wicking's upstream fix for QTBUG-145239 to the pinned 6.10.2 context and applies it in the macOS ARM64 dependency overlay. The modification moves the ARM yield builtin check ahead of the generic intrinsic check. The upstream fix is dated March 26, 2026. The links provide the original source and change. [Qt Base 6.10.2 header](https://github.com/qt/qtbase/blob/v6.10.2/src/corelib/thread/qyieldcpu.h) · [Upstream fix](https://github.com/qt/qtbase/commit/a76004f16fdc43e1b7af83bfdf3f1a613491b234)

This source tree contains the patch and dependency recipe. Compiled Qt distribution requires its own compliance and packaging review.
