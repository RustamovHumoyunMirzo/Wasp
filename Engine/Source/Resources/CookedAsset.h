// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Cooked resources (ADR 0023): the binary form of every resource kind, ready to
// use without decoding. Little-endian on disk.
//
//   "WCKA" u32 version u32 kind u32 dependencyCount { string } payload
//   string: u32 length + bytes
//
// Payload per kind (f32 stored as its IEEE bits):
//   mesh:     u32 vertexCount { 14 x f32 } u32 indexCount { u32 } 6 x f32 bounds
//   texture:  u32 width u32 height u8 srgb u32 mipCount { u32 size bytes }
//   material: every MaterialAsset field in declaration order (enums as u8;
//             transforms: 5 x f32 + u8 uvSet)
//   audio:    u32 sampleRate u32 channels u32 count { f32 }
//   font:     u32 size bytes i32 ascent i32 descent i32 lineGap
//   prefab:   u32 nodeCount { string path, type; i32 parent; values; u32 n { name, values }; string nestedPrefab }
//             values: u32 n { string name, string text, u8 fileReference }
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Resources/ResourceManager.h>

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace wasp {

constexpr u32 kCookedAssetVersion = 2;

// The manifest in a cooked content directory:
//   wasp-cooked 1
//   <kind> <blob path> <resource path>      (one line per resource; the resource path runs to the end of the line)
constexpr const char* kCookedManifestName = "cooked.manifest";
constexpr const char* kCookedFolder = "Cooked";

// "mesh", "texture", "material", "audio", "font", "prefab".
const char* CookedKindName(ResourceKind kind);
// Fills "<kind>:<resource path>" -> blob path.
bool ParseCookedManifest(std::string_view text, std::unordered_map<std::string, std::string>& out, std::string& error);

// Appends the cooked form of 'asset' (the kind's asset struct) to 'out'.
void WriteCookedAsset(ResourceKind kind, const void* asset, std::span<const std::string> dependencies, std::string& out);

// Validates and decodes a cooked blob of 'kind'. On error, 'error' holds the reason.
Result ReadCookedAsset(ResourceKind kind, std::string_view bytes, std::shared_ptr<void>& asset,
                       std::vector<std::string>& dependencies, std::string& error);

} // namespace wasp
