// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "ObjLoader.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <vector>

namespace wasp {
namespace {

struct Corner {
    i64 v = 0, vt = 0, vn = 0; // 1-based after resolution; 0 = absent
    bool operator==(const Corner&) const = default;
};

struct CornerHash {
    std::size_t operator()(const Corner& c) const noexcept {
        return std::hash<i64>{}(c.v) ^ (std::hash<i64>{}(c.vt) * 31u) ^ (std::hash<i64>{}(c.vn) * 131u);
    }
};

bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r'; }

std::string_view NextToken(std::string_view& rest) {
    usize i = 0;
    while (i < rest.size() && IsSpace(rest[i])) ++i;
    usize j = i;
    while (j < rest.size() && !IsSpace(rest[j])) ++j;
    const std::string_view token = rest.substr(i, j - i);
    rest.remove_prefix(j);
    return token;
}

bool ParseFloat(std::string_view token, f32& out) {
    // strtof needs a terminated string; tokens are short.
    char buffer[64];
    if (token.empty() || token.size() >= sizeof(buffer)) return false;
    token.copy(buffer, token.size());
    buffer[token.size()] = '\0';
    char* end = nullptr;
    out = std::strtof(buffer, &end);
    return end == buffer + token.size() && std::isfinite(out);
}

bool ParseIndex(std::string_view token, i64& out) {
    if (token.empty()) return out = 0, true;
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), out);
    return ec == std::errc() && ptr == token.data() + token.size() && out != 0;
}

// Resolves a 1-based or negative OBJ index against 'count' elements to 0-based; -1 if absent.
bool Resolve(i64 index, usize count, i64& out) {
    if (index == 0) return out = -1, true;
    const i64 resolved = index > 0 ? index - 1 : i64(count) + index;
    if (resolved < 0 || resolved >= i64(count)) return false;
    out = resolved;
    return true;
}

} // namespace

Result ParseObj(std::string_view text, MeshAsset& out, std::string& error) {
    out = {};
    std::vector<std::array<f32, 3>> positions, normals;
    std::vector<std::array<f32, 2>> uvs;
    std::unordered_map<Corner, u32, CornerHash> unique;
    std::vector<Corner> face;
    usize lineNumber = 0;

    auto fail = [&](const char* message) {
        error = "OBJ line " + std::to_string(lineNumber) + ": " + message;
        out = {};
        return Result{ErrorCode::InvalidArgument, error.c_str()};
    };

    while (!text.empty()) {
        ++lineNumber;
        const usize end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        if (const usize hash = line.find('#'); hash != std::string_view::npos) line = line.substr(0, hash);

        const std::string_view keyword = NextToken(line);
        if (keyword == "v" || keyword == "vn") {
            std::array<f32, 3> p{};
            for (f32& c : p)
                if (!ParseFloat(NextToken(line), c)) return fail("expected three numbers");
            (keyword == "v" ? positions : normals).push_back(p); // a 4th 'w' component is ignored
        } else if (keyword == "vt") {
            std::array<f32, 2> t{};
            if (!ParseFloat(NextToken(line), t[0])) return fail("expected a texture coordinate");
            const std::string_view v = NextToken(line);
            if (!v.empty() && !ParseFloat(v, t[1])) return fail("bad texture coordinate");
            uvs.push_back(t);
        } else if (keyword == "f") {
            face.clear();
            for (std::string_view token = NextToken(line); !token.empty(); token = NextToken(line)) {
                // v, v/vt, v//vn or v/vt/vn
                i64 raw[3] = {0, 0, 0};
                for (int part = 0; part < 3; ++part) {
                    const usize slash = token.find('/');
                    if (!ParseIndex(token.substr(0, slash), raw[part]) || (part == 0 && raw[0] == 0)) return fail("bad face index");
                    if (slash == std::string_view::npos) break;
                    token.remove_prefix(slash + 1);
                    if (part == 2) return fail("too many '/' in a face corner");
                }
                Corner c;
                if (!Resolve(raw[0], positions.size(), c.v) || !Resolve(raw[1], uvs.size(), c.vt) || !Resolve(raw[2], normals.size(), c.vn))
                    return fail("face index out of range");
                face.push_back(c);
            }
            if (face.size() < 3) return fail("a face needs at least three corners");

            // Flat normal for corners without one (Newell's method handles concave polygons).
            f32 flat[3] = {0, 0, 0};
            for (usize i = 0; i < face.size(); ++i) {
                const auto& a = positions[usize(face[i].v)];
                const auto& b = positions[usize(face[(i + 1) % face.size()].v)];
                flat[0] += (a[1] - b[1]) * (a[2] + b[2]);
                flat[1] += (a[2] - b[2]) * (a[0] + b[0]);
                flat[2] += (a[0] - b[0]) * (a[1] + b[1]);
            }
            const f32 length = std::sqrt(flat[0] * flat[0] + flat[1] * flat[1] + flat[2] * flat[2]);
            if (length > 0.f)
                for (f32& c : flat) c /= length;

            u32 corners[3] = {};
            for (usize i = 0; i < face.size(); ++i) {
                // Corners with their own normal are shared; flat-normal corners belong to this face only.
                const Corner key = face[i];
                u32 index;
                auto it = key.vn >= 0 ? unique.find(key) : unique.end();
                if (it != unique.end()) {
                    index = it->second;
                } else {
                    MeshVertex vert{};
                    const auto& p = positions[usize(face[i].v)];
                    for (int k = 0; k < 3; ++k) vert.position[k] = p[usize(k)];
                    if (face[i].vn >= 0) {
                        const auto& n = normals[usize(face[i].vn)];
                        for (int k = 0; k < 3; ++k) vert.normal[k] = n[usize(k)];
                    } else {
                        for (int k = 0; k < 3; ++k) vert.normal[k] = flat[k];
                    }
                    if (face[i].vt >= 0) {
                        vert.uv[0] = uvs[usize(face[i].vt)][0];
                        vert.uv[1] = 1.f - uvs[usize(face[i].vt)][1]; // OBJ is bottom-up, Wasp top-down
                    }
                    vert.uv1[0] = vert.uv[0], vert.uv1[1] = vert.uv[1];
                    if (out.vertices.size() >= 0xffffffffu) return fail("too many vertices");
                    index = u32(out.vertices.size());
                    out.vertices.push_back(vert);
                    if (face[i].vn >= 0) unique.emplace(key, index);
                }
                // Fan: (0, i-1, i)
                if (i == 0) corners[0] = index;
                else if (i == 1) corners[1] = index;
                else {
                    out.indices.insert(out.indices.end(), {corners[0], corners[1], index});
                    corners[1] = index;
                }
            }
        }
        // Everything else (o, g, s, usemtl, mtllib, l, p) is ignored.
    }
    if (out.indices.empty()) {
        error = "OBJ: no faces";
        out = {};
        return {ErrorCode::InvalidArgument, error.c_str()};
    }
    out.ComputeTangents();
    out.ComputeBounds();
    return Result::Ok();
}

} // namespace wasp
