// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "TextValue.h"

#include "SerializationCommon.h"

#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace wasp::text {
namespace {

// printf/strtod follow the C locale's decimal point, which a host may have
// changed; the file format always uses '.'.
char LocaleDecimalPoint() {
    const lconv* lc = std::localeconv();
    return (lc && lc->decimal_point && lc->decimal_point[0]) ? lc->decimal_point[0] : '.';
}

} // namespace

void AppendNumber(std::string& out, double value) {
    if (std::isnan(value)) { out += "nan"; return; }
    if (std::isinf(value)) { out += value < 0 ? "-inf" : "inf"; return; }
    char buffer[64];
    if (value == std::floor(value) && std::fabs(value) < 1e15) { // whole numbers: "1000", not "1e+03"
        std::snprintf(buffer, sizeof(buffer), "%.0f", value);
        out += std::strcmp(buffer, "-0") == 0 ? "0" : buffer;
        return;
    }
    // Fields are usually f32: compare at float precision when the value is exactly a float.
    const bool isFloat = double(float(value)) == value;
    for (int precision = 1; precision <= 17; ++precision) {
        std::snprintf(buffer, sizeof(buffer), "%.*g", precision, value);
        const double back = std::strtod(buffer, nullptr);
        if (isFloat ? float(back) == float(value) : back == value) break;
    }
    const char point = LocaleDecimalPoint();
    for (char* c = buffer; *c; ++c)
        if (*c == point) *c = '.';
    out += buffer;
}

void AppendString(std::string& out, std::string_view text) {
    out += '"';
    for (char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\t': out += "\\t"; break;
        case '\r': out += "\\r"; break;
        default: out += c;
        }
    }
    out += '"';
}

void AppendValue(std::string& out, const Value& value) {
    switch (value.Type()) {
    case ValueType::Bool: out += value.as.boolean ? "true" : "false"; break;
    case ValueType::Int: out += std::to_string(value.as.integer); break;
    case ValueType::Float: AppendNumber(out, value.as.number); break;
    case ValueType::Vec2:
    case ValueType::Vec3:
    case ValueType::Vec4:
    case ValueType::Quat:
    case ValueType::Color:
        for (int i = 0; i < serialization::ComponentCount(value.Type()); ++i) {
            if (i) out += ' ';
            AppendNumber(out, value.as.vec[i]);
        }
        break;
    case ValueType::String: AppendString(out, {value.as.string.data ? value.as.string.data : "", value.as.string.length}); break;
    case ValueType::Object:
    case ValueType::None: out += "none"; break;
    }
}

bool ParseValue(ValueType type, std::string_view text, Value& out, std::string& storage, std::string& error) {
    Cursor cursor(text);
    out = Value::Make(type);
    switch (type) {
    case ValueType::Bool: {
        const std::string_view word = cursor.Word();
        if (word != "true" && word != "false") return error = "true or false", false;
        out.as.boolean = word == "true" ? 1 : 0;
        break;
    }
    case ValueType::Int:
        if (!cursor.Integer(out.as.integer)) return error = "an integer", false;
        break;
    case ValueType::Float:
        if (!cursor.Number(out.as.number)) return error = "a number", false;
        break;
    case ValueType::Vec2:
    case ValueType::Vec3:
    case ValueType::Vec4:
    case ValueType::Quat:
    case ValueType::Color:
        for (int i = 0; i < serialization::ComponentCount(type); ++i) {
            double component = 0;
            if (!cursor.Number(component)) return error = std::to_string(serialization::ComponentCount(type)) + " numbers", false;
            out.as.vec[i] = float(component);
        }
        break;
    case ValueType::String:
        if (!cursor.String(storage)) return error = "a quoted string (escapes: \\\" \\\\ \\n \\t \\r)", false;
        out.as.string = {storage.data(), storage.size()};
        break;
    case ValueType::Object:
    case ValueType::None: return error = "a value of a supported type", false;
    }
    if (!cursor.AtEnd()) return error = "nothing after the value", false;
    return true;
}

bool ParseReference(std::string_view text, std::string_view& target) {
    target = {};
    if (text == "none") return true;
    if (text.size() < 2 || text[0] != '@') return false;
    target = text.substr(1);
    return target.find_first_of(" \t") == std::string_view::npos;
}

bool SameValue(const Value& a, const Value& b) {
    if (a.Type() != b.Type()) return false;
    switch (a.Type()) {
    case ValueType::None: return true;
    case ValueType::Bool: return (a.as.boolean != 0) == (b.as.boolean != 0);
    case ValueType::Int: return a.as.integer == b.as.integer;
    case ValueType::Float: return a.as.number == b.as.number || float(a.as.number) == float(b.as.number);
    case ValueType::Vec2:
    case ValueType::Vec3:
    case ValueType::Vec4:
    case ValueType::Quat:
    case ValueType::Color:
        for (int i = 0; i < serialization::ComponentCount(a.Type()); ++i)
            if (!(a.as.vec[i] == b.as.vec[i])) return false;
        return true;
    case ValueType::String:
        return std::string_view(a.as.string.data ? a.as.string.data : "", a.as.string.length) ==
               std::string_view(b.as.string.data ? b.as.string.data : "", b.as.string.length);
    case ValueType::Object: return a.as.object == b.as.object;
    }
    return false;
}

void Cursor::SkipSpace() {
    while (m_pos < m_text.size() && (m_text[m_pos] == ' ' || m_text[m_pos] == '\t')) ++m_pos;
}

bool Cursor::AtEnd() {
    SkipSpace();
    return m_pos >= m_text.size() || m_text[m_pos] == '#';
}

std::string_view Cursor::Word() {
    SkipSpace();
    const usize start = m_pos;
    while (m_pos < m_text.size() && m_text[m_pos] != ' ' && m_text[m_pos] != '\t') ++m_pos;
    return m_text.substr(start, m_pos - start);
}

bool Cursor::Number(double& out) {
    std::string word(Word());
    if (word.empty()) return false;
    const char point = LocaleDecimalPoint();
    for (char& c : word)
        if (c == '.') c = point;
    char* end = nullptr;
    out = std::strtod(word.c_str(), &end);
    return end && *end == '\0';
}

bool Cursor::Integer(i64& out) {
    const std::string word(Word());
    if (word.empty()) return false;
    char* end = nullptr;
    out = std::strtoll(word.c_str(), &end, 10);
    return end && *end == '\0';
}

bool Cursor::String(std::string& out) {
    SkipSpace();
    if (m_pos >= m_text.size() || m_text[m_pos] != '"') return false;
    ++m_pos;
    out.clear();
    while (m_pos < m_text.size()) {
        char c = m_text[m_pos++];
        if (c == '"') return true;
        if (c == '\\') {
            if (m_pos >= m_text.size()) return false;
            switch (m_text[m_pos++]) {
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            default: return false;
            }
        }
        out += c;
    }
    return false; // unterminated
}

std::string_view Cursor::Rest() {
    SkipSpace();
    const usize start = m_pos;
    usize end = start;
    bool inString = false;
    for (usize i = start; i < m_text.size(); ++i) {
        const char c = m_text[i];
        if (inString) {
            if (c == '\\') ++i;
            else if (c == '"') inString = false;
        } else if (c == '"') {
            inString = true;
        } else if (c == '#') {
            break;
        }
        end = i + 1;
    }
    m_pos = m_text.size();
    std::string_view rest = m_text.substr(start, std::min(end, m_text.size()) - start);
    while (!rest.empty() && (rest.back() == ' ' || rest.back() == '\t')) rest.remove_suffix(1);
    return rest;
}

} // namespace wasp::text
