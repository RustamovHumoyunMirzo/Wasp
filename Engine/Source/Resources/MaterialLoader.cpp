// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "MaterialLoader.h"

#include <Wasp3D/Core/Log.h>

#include <cmath>
#include <cstdlib>
#include <utility>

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
        auto quotedPath = [&](std::string& target) {
            usize i = 0;
            while (i < rest.size() && IsSpace(rest[i])) ++i;
            rest.remove_prefix(i);
            if (rest.size() < 2 || rest.front() != '"') return false;
            const usize close = rest.find('"', 1);
            if (close == std::string_view::npos) return false;
            target.assign(rest.substr(1, close - 1));
            rest.remove_prefix(close + 1);
            return true;
        };
        auto number = [&](f32& target, f32 lo, f32 hi) {
            f32 v = 0;
            if (!Number(Token(rest), v) || v < lo || v > hi) return false;
            target = v;
            return true;
        };
        auto choice = [&](std::initializer_list<std::string_view> names, int& index) {
            const std::string_view word = Token(rest);
            index = 0;
            for (std::string_view n : names) {
                if (word == n) return true;
                ++index;
            }
            return false;
        };
        constexpr f32 kBig = 1e6f;
        int pick = 0;
        std::string* texture = key == "baseTexture"               ? &out.baseTexture
                               : key == "metallicRoughnessTexture" ? &out.metallicRoughnessTexture
                               : key == "normalTexture"            ? &out.normalTexture
                               : key == "occlusionTexture"         ? &out.occlusionTexture
                               : key == "emissiveTexture"          ? &out.emissiveTexture
                                                                   : nullptr;
        // "<map>Transform offsetU offsetV scaleU scaleV rotationDegrees", "<map>UvSet 0|1".
        TextureTransform* transform = nullptr;
        bool uvSet = false;
        for (auto [name, t] : {std::pair{std::string_view("base"), &out.baseTransform},
                               std::pair{std::string_view("metallicRoughness"), &out.metallicRoughnessTransform},
                               std::pair{std::string_view("normal"), &out.normalTransform},
                               std::pair{std::string_view("occlusion"), &out.occlusionTransform},
                               std::pair{std::string_view("emissive"), &out.emissiveTransform}}) {
            if (!key.starts_with(name) || !key.substr(name.size()).starts_with("Texture")) continue;
            const std::string_view suffix = key.substr(name.size() + 7);
            if (suffix == "Transform") transform = t;
            else if (suffix == "UvSet") transform = t, uvSet = true;
        }
        if (transform && uvSet) {
            f32 set = 0;
            if (!Number(Token(rest), set) || (set != 0.f && set != 1.f)) return fail("expected UV set 0 or 1");
            transform->uvSet = u8(set);
        } else if (transform) {
            f32 v[5];
            for (f32& x : v)
                if (!Number(Token(rest), x) || std::fabs(x) > kBig) return fail("expected offsetU offsetV scaleU scaleV rotation (degrees)");
            transform->offset[0] = v[0], transform->offset[1] = v[1], transform->scale[0] = v[2], transform->scale[1] = v[3];
            transform->rotation = v[4] * 0.017453292519943295f;
        } else if (key == "baseColor") {
            f32 c[4];
            for (f32& v : c)
                if (!Number(Token(rest), v)) return fail("baseColor expects four numbers");
            out.baseColor = {c[0], c[1], c[2], c[3]};
        } else if (texture) {
            if (!quotedPath(*texture)) return fail("expected a quoted texture path");
        } else if (key == "metallic") {
            if (!number(out.metallic, 0.f, 1.f)) return fail("metallic expects a number in 0..1");
        } else if (key == "roughness") {
            if (!number(out.roughness, 0.f, 1.f)) return fail("roughness expects a number in 0..1");
        } else if (key == "normalScale") {
            if (!number(out.normalScale, -kBig, kBig)) return fail("normalScale expects a number");
        } else if (key == "occlusionStrength") {
            if (!number(out.occlusionStrength, 0.f, 1.f)) return fail("occlusionStrength expects a number in 0..1");
        } else if (key == "emissive") {
            f32 c[3];
            for (f32& v : c)
                if (!Number(Token(rest), v) || v < 0.f) return fail("emissive expects three non-negative numbers");
            out.emissive = {c[0], c[1], c[2], 1.f};
        } else if (key == "alphaMode") {
            if (!choice({"opaque", "mask", "blend"}, pick)) return fail("alphaMode expects opaque, mask or blend");
            out.alphaMode = AlphaMode(pick);
        } else if (key == "alphaCutoff") {
            if (!number(out.alphaCutoff, 0.f, 1.f)) return fail("alphaCutoff expects a number in 0..1");
        } else if (key == "doubleSided") {
            if (!choice({"false", "true"}, pick)) return fail("doubleSided expects true or false");
            out.doubleSided = pick == 1;
        } else if (key == "filter" || key == "mipFilter") {
            if (!choice({"linear", "nearest"}, pick)) return fail("expected linear or nearest");
            if (key == "filter") out.sampler.magFilter = out.sampler.minFilter = TextureFilter(pick);
            else out.sampler.mipFilter = TextureFilter(pick);
        } else if (key == "wrap" || key == "wrapU" || key == "wrapV") {
            if (!choice({"repeat", "clamp", "mirror"}, pick)) return fail("expected repeat, clamp or mirror");
            if (key != "wrapV") out.sampler.wrapU = TextureWrap(pick);
            if (key != "wrapU") out.sampler.wrapV = TextureWrap(pick);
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
