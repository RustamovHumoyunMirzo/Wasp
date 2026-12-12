// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "MaterialLoader.h"

#include <Wasp3D/Core/Log.h>

#include <cmath>
#include <cstdlib>

namespace wasp {
namespace {

bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r'; }

std::string_view Token(std::string_view& rest) {
    usize i = 0;
    while (i < rest.size() && IsSpace(rest[i])) ++i;
    usize j = i;
    while (j < rest.size() && !IsSpace(rest[j])) ++j;
    const std::string_view t = rest.substr(i, j - i);
    rest.remove_prefix(j);
    return t;
}

bool Number(std::string_view token, f32& out) {
    char buffer[64];
    if (token.empty() || token.size() >= sizeof(buffer)) return false;
    token.copy(buffer, token.size());
    buffer[token.size()] = '\0';
    char* end = nullptr;
    out = std::strtof(buffer, &end);
    return end == buffer + token.size() && std::isfinite(out);
}

} // namespace

bool MakeBuiltinMaterial(std::string_view name, MaterialAsset& out) {
    out = {};
    return name == "builtin:default";
}

Result ParseMaterial(std::string_view text, MaterialAsset& out, std::string& error) {
    out = {};
    usize lineNumber = 0;
    bool header = false;
    auto fail = [&](const char* message) {
        error = "material line " + std::to_string(lineNumber) + ": " + message;
        out = {};
        return Result{ErrorCode::InvalidArgument, error.c_str()};
    };
    while (!text.empty()) {
        ++lineNumber;
        const usize end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);

        // Strip comments outside quotes.
        bool quoted = false;
        for (usize i = 0; i < line.size(); ++i) {
            if (line[i] == '"') quoted = !quoted;
            if (line[i] == '#' && !quoted) {
                line = line.substr(0, i);
                break;
            }
        }
        std::string_view rest = line;
        const std::string_view key = Token(rest);
        if (key.empty()) continue;
        if (!header) {
            if (key != "wasp-material") return fail("expected 'wasp-material <version>' first");
            f32 version = 0;
            if (!Number(Token(rest), version) || version != std::floor(version)) return fail("bad version");
            if (int(version) < 1 || int(version) > kMaterialTextVersion) {
                error = "material format version " + std::to_string(int(version)) + " is not supported";
                return {ErrorCode::VersionMismatch, error.c_str()};
            }
            header = true;
            continue;
        }
        if (key == "baseColor") {
            f32 c[4];
            for (f32& v : c)
                if (!Number(Token(rest), v)) return fail("baseColor expects four numbers");
            out.baseColor = {c[0], c[1], c[2], c[3]};
        } else if (key == "baseTexture") {
            usize i = 0;
            while (i < rest.size() && IsSpace(rest[i])) ++i;
            rest.remove_prefix(i);
            if (rest.size() < 2 || rest.front() != '"') return fail("baseTexture expects a quoted path");
            const usize close = rest.find('"', 1);
            if (close == std::string_view::npos) return fail("unterminated string");
            out.baseTexture.assign(rest.substr(1, close - 1));
            rest.remove_prefix(close + 1);
        } else {
            WASP_LOG_WARNING("material line %u: unknown key '%.*s' skipped", unsigned(lineNumber), int(key.size()), key.data());
            continue;
        }
        if (!Token(rest).empty()) return fail("unexpected text after the value");
    }
    if (!header) {
        lineNumber = 1;
        return fail("empty material file");
    }
    return Result::Ok();
}

} // namespace wasp
