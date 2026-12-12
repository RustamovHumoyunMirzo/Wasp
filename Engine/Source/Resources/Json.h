// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Small JSON (RFC 8259) reader for engine file formats (glTF). Builds a DOM;
// strict (no comments, no trailing commas), UTF-8 in and out, nesting limited
// to 128 levels. Numbers are read independent of the C locale.
#include <Wasp3D/Core/Result.h>
#include <Wasp3D/Core/Types.h>

#include <string>
#include <string_view>
#include <vector>

namespace wasp {

struct JsonValue {
    enum class Type : u8 { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    f64 number = 0.0;
    std::string string;
    std::vector<JsonValue> items;  // array elements, or object member values
    std::vector<std::string> keys; // object member names (same order as items)

    bool IsNumber() const { return type == Type::Number; }
    bool IsString() const { return type == Type::String; }
    bool IsArray() const { return type == Type::Array; }
    bool IsObject() const { return type == Type::Object; }
    // Object member by name (the first, if repeated); nullptr if absent or not an object.
    const JsonValue* Find(std::string_view key) const;
};

// On error, 'error' holds "JSON line N: ..." and the Result points into it.
Result ParseJson(std::string_view text, JsonValue& out, std::string& error);

} // namespace wasp
