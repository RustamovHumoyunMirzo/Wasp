// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "Json.h"

#include <clocale>
#include <cmath>
#include <cstdlib>

namespace wasp {
namespace {

constexpr int kMaxDepth = 128;

class Parser {
public:
    explicit Parser(std::string_view text) : m_text(text) {}

    bool Document(JsonValue& out) {
        SkipSpace();
        if (!Value(out, 0)) return false;
        SkipSpace();
        if (m_pos != m_text.size()) return Fail("unexpected text after the value");
        return true;
    }

    std::string error;

private:
    bool Fail(const char* message) {
        if (error.empty()) {
            usize line = 1;
            for (usize i = 0; i < m_pos && i < m_text.size(); ++i) line += m_text[i] == '\n';
            error = "JSON line " + std::to_string(line) + ": " + message;
        }
        return false;
    }

    void SkipSpace() {
        while (m_pos < m_text.size() && (m_text[m_pos] == ' ' || m_text[m_pos] == '\t' || m_text[m_pos] == '\n' || m_text[m_pos] == '\r'))
            ++m_pos;
    }

    bool Literal(std::string_view word) {
        if (m_text.substr(m_pos, word.size()) != word) return Fail("invalid value");
        m_pos += word.size();
        return true;
    }

    bool Value(JsonValue& out, int depth) {
        if (depth > kMaxDepth) return Fail("nested too deeply");
        if (m_pos >= m_text.size()) return Fail("unexpected end of text");
        switch (m_text[m_pos]) {
        case '{': return Object(out, depth);
        case '[': return Array(out, depth);
        case '"': out.type = JsonValue::Type::String; return String(out.string);
        case 't': out.type = JsonValue::Type::Bool; out.boolean = true; return Literal("true");
        case 'f': out.type = JsonValue::Type::Bool; out.boolean = false; return Literal("false");
        case 'n': out.type = JsonValue::Type::Null; return Literal("null");
        default: return Number(out);
        }
    }

    bool Object(JsonValue& out, int depth) {
        out.type = JsonValue::Type::Object;
        ++m_pos; // {
        SkipSpace();
        if (m_pos < m_text.size() && m_text[m_pos] == '}') return ++m_pos, true;
        for (;;) {
            SkipSpace();
            if (m_pos >= m_text.size() || m_text[m_pos] != '"') return Fail("expected a member name");
            out.keys.emplace_back();
            if (!String(out.keys.back())) return false;
            SkipSpace();
            if (m_pos >= m_text.size() || m_text[m_pos] != ':') return Fail("expected ':'");
            ++m_pos;
            SkipSpace();
            out.items.emplace_back();
            if (!Value(out.items.back(), depth + 1)) return false;
            SkipSpace();
            if (m_pos < m_text.size() && m_text[m_pos] == ',') { ++m_pos; continue; }
            if (m_pos < m_text.size() && m_text[m_pos] == '}') return ++m_pos, true;
            return Fail("expected ',' or '}'");
        }
    }

    bool Array(JsonValue& out, int depth) {
        out.type = JsonValue::Type::Array;
        ++m_pos; // [
        SkipSpace();
        if (m_pos < m_text.size() && m_text[m_pos] == ']') return ++m_pos, true;
        for (;;) {
            SkipSpace();
            out.items.emplace_back();
            if (!Value(out.items.back(), depth + 1)) return false;
            SkipSpace();
            if (m_pos < m_text.size() && m_text[m_pos] == ',') { ++m_pos; continue; }
            if (m_pos < m_text.size() && m_text[m_pos] == ']') return ++m_pos, true;
            return Fail("expected ',' or ']'");
        }
    }

    bool Hex4(u32& out) {
        if (m_text.size() - m_pos < 4) return Fail("bad \\u escape");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = m_text[m_pos++];
            const u32 digit = c >= '0' && c <= '9' ? u32(c - '0') : c >= 'a' && c <= 'f' ? u32(c - 'a' + 10) : c >= 'A' && c <= 'F' ? u32(c - 'A' + 10) : 99u;
            if (digit > 15) return Fail("bad \\u escape");
            out = out * 16 + digit;
        }
        return true;
    }

    static void AppendUtf8(std::string& s, u32 cp) {
        if (cp < 0x80) {
            s.push_back(char(cp));
        } else if (cp < 0x800) {
            s.push_back(char(0xC0 | (cp >> 6)));
            s.push_back(char(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            s.push_back(char(0xE0 | (cp >> 12)));
            s.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
            s.push_back(char(0x80 | (cp & 0x3F)));
        } else {
            s.push_back(char(0xF0 | (cp >> 18)));
            s.push_back(char(0x80 | ((cp >> 12) & 0x3F)));
            s.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
            s.push_back(char(0x80 | (cp & 0x3F)));
        }
    }

    bool String(std::string& out) {
        ++m_pos; // opening quote
        for (;;) {
            if (m_pos >= m_text.size()) return Fail("unterminated string");
            const char c = m_text[m_pos++];
            if (c == '"') return true;
            if (u8(c) < 0x20) return Fail("control character in string");
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (m_pos >= m_text.size()) return Fail("unterminated string");
            switch (m_text[m_pos++]) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                u32 cp = 0;
                if (!Hex4(cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF) { // surrogate pair
                    u32 low = 0;
                    if (m_text.substr(m_pos, 2) != "\\u") return Fail("unpaired surrogate");
                    m_pos += 2;
                    if (!Hex4(low)) return false;
                    if (low < 0xDC00 || low > 0xDFFF) return Fail("unpaired surrogate");
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    return Fail("unpaired surrogate");
                }
                AppendUtf8(out, cp);
                break;
            }
            default: return Fail("bad escape");
            }
        }
    }

    bool Number(JsonValue& out) {
        const usize start = m_pos;
        auto digits = [&] {
            const usize from = m_pos;
            while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') ++m_pos;
            return m_pos > from;
        };
        if (m_pos < m_text.size() && m_text[m_pos] == '-') ++m_pos;
        if (m_pos < m_text.size() && m_text[m_pos] == '0') ++m_pos;
        else if (!digits()) return Fail("invalid value");
        if (m_pos < m_text.size() && m_text[m_pos] == '.') {
            ++m_pos;
            if (!digits()) return Fail("invalid number");
        }
        if (m_pos < m_text.size() && (m_text[m_pos] == 'e' || m_text[m_pos] == 'E')) {
            ++m_pos;
            if (m_pos < m_text.size() && (m_text[m_pos] == '+' || m_text[m_pos] == '-')) ++m_pos;
            if (!digits()) return Fail("invalid number");
        }
        // strtod follows the C locale's decimal point, which a host may have changed.
        std::string number(m_text.substr(start, m_pos - start));
        const lconv* lc = std::localeconv();
        const char point = (lc && lc->decimal_point && lc->decimal_point[0]) ? lc->decimal_point[0] : '.';
        for (char& c : number)
            if (c == '.') c = point;
        out.type = JsonValue::Type::Number;
        out.number = std::strtod(number.c_str(), nullptr);
        if (!std::isfinite(out.number)) return Fail("number out of range");
        return true;
    }

    std::string_view m_text;
    usize m_pos = 0;
};

} // namespace

const JsonValue* JsonValue::Find(std::string_view key) const {
    if (type != Type::Object) return nullptr;
    for (usize i = 0; i < keys.size(); ++i)
        if (keys[i] == key) return &items[i];
    return nullptr;
}

Result ParseJson(std::string_view text, JsonValue& out, std::string& error) {
    out = {};
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3); // BOM
    Parser parser(text);
    if (!parser.Document(out)) {
        out = {};
        error = std::move(parser.error);
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    return Result::Ok();
}

} // namespace wasp
