// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// C++ API export macro. The C++ API (namespace wasp) is for code built with the same
// toolchain as Wasp3D: the editor and native game modules. Everything that must cross
// compiler/language boundaries goes through the C ABI in <wasp/wasp.h>.
#include <wasp/wasp_export.h>

#define WASP_API WASP_EXPORT
