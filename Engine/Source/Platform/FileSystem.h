// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Whole-file read/write with UTF-8 paths on every platform (Windows converts to
// UTF-16 internally). Android APK assets are not files: the M2 resource system
// adds an asset layer on top of this.
#include <Wasp3D/Core/Result.h>

#include <string>
#include <string_view>

namespace wasp {

Result ReadFile(const char* utf8Path, std::string& out);

// Writes to "<path>.tmp" and then replaces <path>, so a crash or full disk never
// leaves a half-written file behind.
Result WriteFileAtomic(const char* utf8Path, std::string_view contents);

} // namespace wasp
