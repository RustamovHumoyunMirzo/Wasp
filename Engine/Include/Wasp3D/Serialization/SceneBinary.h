// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Scene binary format (".wsceneb"): the runtime twin of the text format (ADR
// 0012). Same data, same reflection walk, same rules (Transient and read-only
// fields are skipped; unknown fields are skipped; unknown types and behaviors
// are errors; loading is all or nothing), but no text parsing: a game ships
// binary scenes, the editor keeps text ones in version control.
//
// Layout (little-endian):
//   "WSCB" u32 version  u32 stringCount  u32 objectCount
//   strings:  { u32 length, bytes }                      type/field/behavior names
//   objects (pre-order):
//     u32 typeName  u32 parent (0 = root, else index + 1 of an earlier object)
//     u16 fieldCount    { field }
//     u16 behaviorCount { u32 behaviorName, u16 propertyCount, { field } }
//   field: u32 name, u8 WaspValueType, payload
//     bool u8 | int i64 | float f64 | vecN/quat/color N x f32 |
//     string u32 length + bytes | object u32 (0 = none, else index + 1)
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Handle.h>
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Core/Types.h>

#include <span>
#include <vector>

namespace wasp {

class Scene;

constexpr u32 kSceneBinaryVersion = 1;

// True if 'data' starts with the binary scene magic ("WSCB").
WASP_API bool IsSceneBinary(std::span<const u8> data);

// Appends the scene to 'out'.
WASP_API Result SaveSceneBinary(const Scene& scene, std::vector<u8>& out);

// Same contract as LoadSceneText (parent, outRoots, all or nothing). Error
// messages name the byte offset and stay valid until the next load on this thread.
WASP_API Result LoadSceneBinary(Scene& scene, std::span<const u8> data, ObjectId parent = {},
                                std::vector<ObjectId>* outRoots = nullptr);

WASP_API Result SaveSceneBinaryFile(const Scene& scene, const char* utf8Path);

} // namespace wasp
