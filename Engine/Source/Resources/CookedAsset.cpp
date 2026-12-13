// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "CookedAsset.h"

#include <Wasp3D/Resources/MeshAsset.h>
#include <Wasp3D/Resources/PrefabAsset.h>

#include <algorithm>
#include <cstring>
#include <iterator>

namespace wasp {
namespace {

constexpr char kMagic[4] = {'W', 'C', 'K', 'A'};
constexpr u32 kMaxTextureSize = 16384;

struct Writer {
    std::string& out;
    void U8(u8 v) { out.push_back(char(v)); }
    void U32(u32 v) {
        for (int i = 0; i < 4; ++i) out.push_back(char((v >> (8 * i)) & 0xFF));
    }
    void I32(i32 v) { U32(u32(v)); }
    void F32(f32 v) {
        u32 bits;
        std::memcpy(&bits, &v, 4);
        U32(bits);
    }
    void Bytes(const void* data, usize size) {
        U32(u32(size));
        out.append(static_cast<const char*>(data), size);
    }
    void Str(std::string_view s) { Bytes(s.data(), s.size()); }
    void ColorValue(const Color& c) {
        F32(c.r), F32(c.g), F32(c.b), F32(c.a);
    }
};

struct Reader {
    std::string_view in;
    usize at = 0;
    bool ok = true;

    bool Need(usize n) {
        if (!ok || in.size() - at < n) ok = false;
        return ok;
    }
    u8 U8() { return Need(1) ? u8(in[at++]) : 0; }
    u32 U32() {
        if (!Need(4)) return 0;
        const auto* b = reinterpret_cast<const u8*>(in.data() + at);
        at += 4;
        return u32(b[0]) | (u32(b[1]) << 8) | (u32(b[2]) << 16) | (u32(b[3]) << 24);
    }
    i32 I32() { return i32(U32()); }
    f32 F32() {
        const u32 bits = U32();
        f32 v;
        std::memcpy(&v, &bits, 4);
        return v;
    }
    // A count of items that each take at least 'itemSize' bytes: refuses counts the data cannot hold.
    u32 Count(usize itemSize) {
        const u32 n = U32();
        if (ok && itemSize && n > (in.size() - at) / itemSize) ok = false;
        return ok ? n : 0;
    }
    std::string Str() {
        const u32 n = Count(1);
        if (!Need(n)) return {};
        std::string s(in.substr(at, n));
        at += n;
        return s;
    }
    Color ColorValue() {
        Color c;
        c.r = F32(), c.g = F32(), c.b = F32(), c.a = F32();
        return c;
    }
};

void WriteValues(Writer& w, const std::vector<PrefabValue>& values) {
    w.U32(u32(values.size()));
    for (const PrefabValue& v : values) {
        w.Str(v.name);
        w.Str(v.text);
        w.U8(v.fileReference ? 1 : 0);
    }
}

void ReadValues(Reader& r, std::vector<PrefabValue>& values) {
    values.resize(r.Count(9));
    for (PrefabValue& v : values) {
        v.name = r.Str();
        v.text = r.Str();
        v.fileReference = r.U8() != 0;
    }
}

void WriteSampler(Writer& w, const SamplerSettings& s) {
    w.U8(u8(s.magFilter)), w.U8(u8(s.minFilter)), w.U8(u8(s.mipFilter)), w.U8(u8(s.wrapU)), w.U8(u8(s.wrapV));
}

bool ReadSampler(Reader& r, SamplerSettings& s) {
    const u8 v[5] = {r.U8(), r.U8(), r.U8(), r.U8(), r.U8()};
    if (v[0] > 1 || v[1] > 1 || v[2] > 1 || v[3] > 2 || v[4] > 2) return false;
    s.magFilter = TextureFilter(v[0]), s.minFilter = TextureFilter(v[1]), s.mipFilter = TextureFilter(v[2]);
    s.wrapU = TextureWrap(v[3]), s.wrapV = TextureWrap(v[4]);
    return true;
}

Result Fail(std::string& error, std::string message) {
    error = "cooked data: " + std::move(message);
    return {ErrorCode::InvalidArgument, error.c_str()};
}

constexpr const char* kKindNames[] = {"mesh", "texture", "material", "audio", "font", "prefab"};
static_assert(std::size(kKindNames) == usize(ResourceKind::Count));

} // namespace

const char* CookedKindName(ResourceKind kind) { return kind < ResourceKind::Count ? kKindNames[usize(kind)] : "?"; }

bool ParseCookedManifest(std::string_view text, std::unordered_map<std::string, std::string>& out, std::string& error) {
    out.clear();
    usize lineNumber = 0;
    bool header = false;
    while (!text.empty()) {
        const usize end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty() || line.front() == '#') continue;
        if (!header) {
            if (line != "wasp-cooked 1") {
                error = "line " + std::to_string(lineNumber) + ": expected 'wasp-cooked 1'";
                return false;
            }
            header = true;
            continue;
        }
        const usize a = line.find(' ');
        const usize b = a == std::string_view::npos ? a : line.find(' ', a + 1);
        if (b == std::string_view::npos || b + 1 >= line.size()) {
            error = "line " + std::to_string(lineNumber) + ": expected '<kind> <blob> <path>'";
            return false;
        }
        const std::string_view kind = line.substr(0, a), blob = line.substr(a + 1, b - a - 1), path = line.substr(b + 1);
        if (std::find(std::begin(kKindNames), std::end(kKindNames), kind) == std::end(kKindNames)) {
            error = "line " + std::to_string(lineNumber) + ": unknown kind '" + std::string(kind) + "'";
            return false;
        }
        out[std::string(kind) + ":" + std::string(path)] = std::string(blob);
    }
    if (!header) {
        error = "empty manifest";
        return false;
    }
    return true;
}

void WriteCookedAsset(ResourceKind kind, const void* asset, std::span<const std::string> dependencies, std::string& out) {
    Writer w{out};
    out.append(kMagic, 4);
    w.U32(kCookedAssetVersion);
    w.U32(u32(kind));
    w.U32(u32(dependencies.size()));
    for (const std::string& d : dependencies) w.Str(d);
    switch (kind) {
    case ResourceKind::Mesh: {
        const auto& m = *static_cast<const MeshAsset*>(asset);
        w.U32(u32(m.vertices.size()));
        for (const MeshVertex& v : m.vertices) {
            for (f32 f : v.position) w.F32(f);
            for (f32 f : v.normal) w.F32(f);
            for (f32 f : v.uv) w.F32(f);
            for (f32 f : v.tangent) w.F32(f);
            for (f32 f : v.uv1) w.F32(f);
        }
        w.U32(u32(m.indices.size()));
        for (u32 i : m.indices) w.U32(i);
        for (f32 f : m.boundsMin) w.F32(f);
        for (f32 f : m.boundsMax) w.F32(f);
        break;
    }
    case ResourceKind::Texture: {
        const auto& t = *static_cast<const TextureAsset*>(asset);
        w.U32(t.width), w.U32(t.height), w.U8(t.srgb ? 1 : 0), w.U8(u8(t.format));
        w.U32(u32(t.mips.size()));
        for (const auto& mip : t.mips) w.Bytes(mip.data(), mip.size());
        break;
    }
    case ResourceKind::Material: {
        const auto& m = *static_cast<const MaterialAsset*>(asset);
        w.ColorValue(m.baseColor), w.Str(m.baseTexture);
        w.F32(m.metallic), w.F32(m.roughness), w.Str(m.metallicRoughnessTexture);
        w.Str(m.normalTexture), w.F32(m.normalScale);
        w.Str(m.occlusionTexture), w.F32(m.occlusionStrength);
        w.ColorValue(m.emissive), w.Str(m.emissiveTexture);
        w.U8(u8(m.alphaMode)), w.F32(m.alphaCutoff), w.U8(m.doubleSided ? 1 : 0);
        WriteSampler(w, m.sampler);
        for (const TextureTransform* t : {&m.baseTransform, &m.metallicRoughnessTransform, &m.normalTransform, &m.occlusionTransform, &m.emissiveTransform}) {
            w.F32(t->offset[0]), w.F32(t->offset[1]), w.F32(t->scale[0]), w.F32(t->scale[1]), w.F32(t->rotation);
            w.U8(t->uvSet);
        }
        break;
    }
    case ResourceKind::AudioClip: {
        const auto& a = *static_cast<const AudioClipAsset*>(asset);
        w.U32(a.sampleRate), w.U32(a.channels), w.U32(u32(a.samples.size()));
        for (f32 s : a.samples) w.F32(s);
        break;
    }
    case ResourceKind::Font: {
        const auto& f = *static_cast<const FontAsset*>(asset);
        w.Bytes(f.data.data(), f.data.size());
        w.I32(f.ascent), w.I32(f.descent), w.I32(f.lineGap);
        break;
    }
    case ResourceKind::Prefab: {
        const auto& p = *static_cast<const PrefabAsset*>(asset);
        w.U32(u32(p.nodes.size()));
        for (const PrefabNode& n : p.nodes) {
            w.Str(n.path), w.Str(n.type), w.I32(n.parent);
            WriteValues(w, n.fields);
            w.U32(u32(n.behaviors.size()));
            for (const PrefabBehavior& b : n.behaviors) {
                w.Str(b.name);
                WriteValues(w, b.properties);
            }
            w.Str(n.nestedPrefab);
        }
        break;
    }
    case ResourceKind::Count: break;
    }
}

Result ReadCookedAsset(ResourceKind kind, std::string_view bytes, std::shared_ptr<void>& asset, std::vector<std::string>& dependencies,
                       std::string& error) {
    if (bytes.size() < 16 || std::memcmp(bytes.data(), kMagic, 4) != 0) return Fail(error, "not a cooked asset");
    Reader r{bytes, 4};
    if (const u32 version = r.U32(); version != kCookedAssetVersion)
        return Fail(error, "version " + std::to_string(version) + " (this build reads " + std::to_string(kCookedAssetVersion) + "): cook again");
    if (r.U32() != u32(kind)) return Fail(error, "the blob holds another kind of resource");
    dependencies.resize(r.Count(4));
    for (std::string& d : dependencies) d = r.Str();

    switch (kind) {
    case ResourceKind::Mesh: {
        auto m = std::make_shared<MeshAsset>();
        m->vertices.resize(r.Count(56));
        for (MeshVertex& v : m->vertices) {
            for (f32& f : v.position) f = r.F32();
            for (f32& f : v.normal) f = r.F32();
            for (f32& f : v.uv) f = r.F32();
            for (f32& f : v.tangent) f = r.F32();
            for (f32& f : v.uv1) f = r.F32();
        }
        m->indices.resize(r.Count(4));
        for (u32& i : m->indices) {
            i = r.U32();
            if (i >= m->vertices.size()) r.ok = false;
        }
        if (m->indices.size() % 3) r.ok = false;
        for (f32& f : m->boundsMin) f = r.F32();
        for (f32& f : m->boundsMax) f = r.F32();
        asset = std::move(m);
        break;
    }
    case ResourceKind::Texture: {
        auto t = std::make_shared<TextureAsset>();
        t->width = r.U32(), t->height = r.U32(), t->srgb = r.U8() != 0;
        const u8 format = r.U8();
        if (format >= u8(TextureFormat::Count)) return Fail(error, "bad texture format");
        t->format = TextureFormat(format);
        if (t->width == 0 || t->height == 0 || t->width > kMaxTextureSize || t->height > kMaxTextureSize) return Fail(error, "bad texture size");
        t->mips.resize(r.Count(4));
        if (t->mips.empty() || (t->format == TextureFormat::Ktx2Encoded && t->mips.size() != 1)) r.ok = false;
        for (usize level = 0; level < t->mips.size() && r.ok; ++level) {
            const u32 w = std::max(1u, t->width >> level), h = std::max(1u, t->height >> level);
            const u32 size = r.Count(1);
            const bool sized = t->format == TextureFormat::Ktx2Encoded ? size > 0 : size == TextureLevelSize(t->format, w, h);
            if (!sized || !r.Need(size)) return Fail(error, "texture level " + std::to_string(level) + " has the wrong size");
            t->mips[level].assign(bytes.data() + r.at, bytes.data() + r.at + size);
            r.at += size;
            if (w == 1 && h == 1 && level + 1 < t->mips.size()) return Fail(error, "too many texture levels");
        }
        asset = std::move(t);
        break;
    }
    case ResourceKind::Material: {
        auto m = std::make_shared<MaterialAsset>();
        m->baseColor = r.ColorValue(), m->baseTexture = r.Str();
        m->metallic = r.F32(), m->roughness = r.F32(), m->metallicRoughnessTexture = r.Str();
        m->normalTexture = r.Str(), m->normalScale = r.F32();
        m->occlusionTexture = r.Str(), m->occlusionStrength = r.F32();
        m->emissive = r.ColorValue(), m->emissiveTexture = r.Str();
        const u8 alpha = r.U8();
        if (alpha > u8(AlphaMode::Blend)) r.ok = false;
        m->alphaMode = AlphaMode(alpha);
        m->alphaCutoff = r.F32(), m->doubleSided = r.U8() != 0;
        if (!ReadSampler(r, m->sampler)) r.ok = false;
        for (TextureTransform* t : {&m->baseTransform, &m->metallicRoughnessTransform, &m->normalTransform, &m->occlusionTransform, &m->emissiveTransform}) {
            t->offset[0] = r.F32(), t->offset[1] = r.F32(), t->scale[0] = r.F32(), t->scale[1] = r.F32(), t->rotation = r.F32();
            t->uvSet = r.U8();
            if (t->uvSet > 1) r.ok = false;
        }
        asset = std::move(m);
        break;
    }
    case ResourceKind::AudioClip: {
        auto a = std::make_shared<AudioClipAsset>();
        a->sampleRate = r.U32(), a->channels = r.U32();
        a->samples.resize(r.Count(4));
        for (f32& s : a->samples) s = r.F32();
        if (a->channels == 0 || a->samples.size() % a->channels) r.ok = false;
        asset = std::move(a);
        break;
    }
    case ResourceKind::Font: {
        auto f = std::make_shared<FontAsset>();
        const u32 size = r.Count(1);
        if (r.Need(size)) {
            f->data.assign(bytes.data() + r.at, bytes.data() + r.at + size);
            r.at += size;
        }
        f->ascent = r.I32(), f->descent = r.I32(), f->lineGap = r.I32();
        asset = std::move(f);
        break;
    }
    case ResourceKind::Prefab: {
        auto p = std::make_shared<PrefabAsset>();
        p->nodes.resize(r.Count(24));
        for (usize i = 0; i < p->nodes.size() && r.ok; ++i) {
            PrefabNode& n = p->nodes[i];
            n.path = r.Str(), n.type = r.Str(), n.parent = r.I32();
            if (i == 0 ? n.parent != -1 : (n.parent < 0 || usize(n.parent) >= i)) r.ok = false; // parents first
            ReadValues(r, n.fields);
            n.behaviors.resize(r.Count(8));
            for (PrefabBehavior& b : n.behaviors) {
                b.name = r.Str();
                ReadValues(r, b.properties);
            }
            n.nestedPrefab = r.Str();
        }
        if (p->nodes.empty()) r.ok = false;
        asset = std::move(p);
        break;
    }
    case ResourceKind::Count: return Fail(error, "bad kind");
    }
    if (!r.ok) {
        asset.reset();
        return Fail(error, "truncated or corrupt");
    }
    if (r.at != bytes.size()) {
        asset.reset();
        return Fail(error, "unexpected bytes after the data");
    }
    return Result::Ok();
}

} // namespace wasp
