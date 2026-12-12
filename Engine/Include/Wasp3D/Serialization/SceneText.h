// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Scene text format (".wscene"): reflection-driven, line based, made for diffs
// and merges (ADR 0011). Every serializable field of every object type and every
// behavior property is discovered from reflection, so a field added in
// BuiltinTypes.cpp, or a property registered by a script behavior, is saved and
// loaded with no serializer change.
//
//   wasp-scene 1
//   object Camera
//       name "Main Camera"
//       position 0 2 -6
//       fov 60
//       behavior Spinner
//           speed 45
//       end
//       object MeshObject          # children nest inside their parent
//           id 2                   # only objects that are referenced get an id
//           ...
//       end
//   end
//
// Values by type: bool true/false; int 42; float 0.25; vectors, quaternions and
// colors as space-separated floats; strings in double quotes with \" \\ \n \t \r
// escapes; object references @<id> or none. Lines starting with '#' are comments.
// Indentation is cosmetic. Floats use the C locale ('.' as decimal separator).
//
// What is saved: every field without the Transient flag and with a setter
// (read-only fields cannot be restored), in reflection order; behaviors in
// attach order with their properties. Unknown fields and behavior properties
// are skipped with a warning (files from newer builds still load); unknown
// object types and behaviors are errors.
#include <Wasp3D/Core/Export.h>
#include <Wasp3D/Core/Handle.h>
#include <Wasp3D/Core/Result.h>

#include <string>
#include <string_view>
#include <vector>

namespace wasp {

class Scene;

constexpr int kSceneTextVersion = 2; // 2 adds prefab instances (ADR 0019); 1 is still read

// Appends the scene (all live objects, hierarchy, behaviors) to 'out'.
WASP_API Result SaveSceneText(const Scene& scene, std::string& out);

// Creates the objects described by 'text' in 'scene'. Root objects of the text
// become children of 'parent' (or scene roots when it is null), so the same call
// loads a whole scene or instantiates a saved hierarchy. All or nothing: on error
// every object created by this call is destroyed again. Error messages carry the
// line number; they stay valid until the next load on the same thread.
WASP_API Result LoadSceneText(Scene& scene, std::string_view text, ObjectId parent = {},
                              std::vector<ObjectId>* outRoots = nullptr);

// Writes the text format. (SaveSceneBinaryFile writes the binary one.)
WASP_API Result SaveSceneFile(const Scene& scene, const char* utf8Path);
// Reads either format: binary files are recognized by their magic bytes.
WASP_API Result LoadSceneFile(Scene& scene, const char* utf8Path, ObjectId parent = {},
                              std::vector<ObjectId>* outRoots = nullptr);

} // namespace wasp
