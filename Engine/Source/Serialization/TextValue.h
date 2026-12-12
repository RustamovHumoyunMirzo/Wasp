// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
// Values in the scene text syntax (ADR 0011), shared by scene files, prefab
// files and prefab overrides. Independent of the C locale.
#include <Wasp3D/Reflection/Value.h>

#include <string>
#include <string_view>

namespace wasp::text {

// Shortest text that reads back to the same value ("0.1", "1000", "nan").
void AppendNumber(std::string& out, double value);
// "text" with \" \\ \n \t \r escapes.
void AppendString(std::string& out, std::string_view text);
// Any non-object value ("1 0 0", "true", "\"x\""). Object values are written by the caller.
void AppendValue(std::string& out, const Value& value);

// Parses 'text' as a value of 'type' (not Object). String data is stored in
// 'storage', which must outlive 'out'. On failure 'error' says what was expected.
bool ParseValue(ValueType type, std::string_view text, Value& out, std::string& storage, std::string& error);

// Object reference text: "none", "@<id>" (scene file) or "@<node path>" (prefab).
// Returns false if 'text' is neither "none" nor '@' followed by something.
bool ParseReference(std::string_view text, std::string_view& target);

// Equal as stored: floats compare at float precision, strings by content.
bool SameValue(const Value& a, const Value& b);

// Words and strings on one line.
class Cursor {
public:
    explicit Cursor(std::string_view text) : m_text(text) {}
    void SkipSpace();
    bool AtEnd(); // only whitespace or a comment left
    std::string_view Word();
    bool Number(double& out);
    bool Integer(i64& out);
    bool String(std::string& out);
    // The rest of the line without a trailing comment ('#' outside a string)
    // and surrounding spaces.
    std::string_view Rest();

private:
    std::string_view m_text;
    usize m_pos = 0;
};

} // namespace wasp::text
