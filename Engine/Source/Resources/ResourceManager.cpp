// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include <Wasp3D/Resources/ResourceManager.h>

#include <Wasp3D/Core/Log.h>

#include "AudioLoader.h"
#include "BuiltinMeshes.h"
#include "FontLoader.h"
#include "GltfLoader.h"
#include "MaterialLoader.h"
#include "ObjLoader.h"
#include "Platform/FileSystem.h"
#include "TextureLoader.h"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <limits>
#include <mutex>
#include <span>
#include <thread>
#include <utility>

namespace wasp {

void MeshAsset::ComputeBounds() {
    if (vertices.empty()) {
        for (int i = 0; i < 3; ++i) boundsMin[i] = boundsMax[i] = 0.f;
        return;
    }
    for (int i = 0; i < 3; ++i) {
        boundsMin[i] = std::numeric_limits<f32>::max();
        boundsMax[i] = std::numeric_limits<f32>::lowest();
    }
    for (const MeshVertex& v : vertices)
        for (int i = 0; i < 3; ++i) {
            boundsMin[i] = std::min(boundsMin[i], v.position[i]);
            boundsMax[i] = std::max(boundsMax[i], v.position[i]);
        }
}

namespace {

constexpr std::string_view kBuiltinPrefix = "builtin:";
constexpr const char* kKindNames[] = {"mesh", "texture", "material", "audio clip", "font"};
constexpr const char* kKindTitles[] = {"Mesh", "Texture", "Material", "Audio clip", "Font"};
// What an empty path means per kind (empty: no default, the request fails).
constexpr std::string_view kDefaults[] = {"builtin:cube", "builtin:white", "builtin:default", "builtin:silence", ""};
static_assert(std::size(kKindNames) == usize(ResourceKind::Count) && std::size(kDefaults) == usize(ResourceKind::Count));

bool EndsWithNoCase(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    for (usize i = 0; i < suffix.size(); ++i) {
        char c = s[s.size() - suffix.size() + i];
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (c != suffix[i]) return false;
    }
    return true;
}

// Outcome of one load; built on any thread, installed on the engine thread.
struct LoadOutput {
    std::shared_ptr<void> data;
    ErrorCode code = ErrorCode::Ok;
    std::string error;
};

template <class A>
LoadOutput Finish(std::shared_ptr<A> asset, Result r, const std::string& error) {
    LoadOutput out;
    if (r.IsOk()) out.data = std::move(asset);
    else {
        out.code = r.Code();
        out.error = error.empty() ? std::string(r.Message()) : error;
    }
    return out;
}

LoadOutput Fail(ErrorCode code, std::string message) {
    LoadOutput out;
    out.code = code;
    out.error = std::move(message);
    return out;
}

// Per kind: built-in names, file extensions (lower case) and the decoder.
bool MakeBuiltin(std::string_view n, MeshAsset& a) { return MakeBuiltinMesh(n, a); }
bool MakeBuiltin(std::string_view n, TextureAsset& a) { return MakeBuiltinTexture(n, a); }
bool MakeBuiltin(std::string_view n, MaterialAsset& a) { return MakeBuiltinMaterial(n, a); }
bool MakeBuiltin(std::string_view n, AudioClipAsset& a) { return MakeBuiltinAudioClip(n, a); }
bool MakeBuiltin(std::string_view, FontAsset&) { return false; } // none yet (needs a font licensed for embedding)

// 'path' is normalized and relative to the content directory; fullPath = content directory + path.
Result Parse(const std::string& path, const std::string& fullPath, std::string_view b, MeshAsset& a, std::string& e) {
    if (EndsWithNoCase(path, ".obj")) return ParseObj(b, a, e);
    // glTF buffers resolve next to the .gltf file and must stay inside the content directory.
    const std::string root = fullPath.substr(0, fullPath.size() - path.size());
    const usize slash = path.rfind('/');
    const std::string folder = slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
    const GltfFileReader reader = [&](std::string_view uri, std::string& out) -> Result {
        std::string normalized;
        if (uri.starts_with(kBuiltinPrefix) || !ResourceManager::NormalizePath(folder + std::string(uri), normalized))
            return {ErrorCode::InvalidArgument, "buffer URI must be a relative path inside the content directory"};
        return ReadFile((root + normalized).c_str(), out);
    };
    return ParseGltf(b, reader, a, e);
}
Result Parse(const std::string& path, const std::string&, std::string_view b, TextureAsset& a, std::string& e) {
    return EndsWithNoCase(path, ".tga") ? ParseTga(b, a, e) : ParseImage(b, a, e);
}
Result Parse(const std::string&, const std::string&, std::string_view b, MaterialAsset& a, std::string& e) { return ParseMaterial(b, a, e); }
Result Parse(const std::string&, const std::string&, std::string_view b, AudioClipAsset& a, std::string& e) { return ParseWav(b, a, e); }
Result Parse(const std::string&, const std::string&, std::string_view b, FontAsset& a, std::string& e) { return ParseFont(b, a, e); }

constexpr std::string_view kMeshExtensions[] = {".obj", ".gltf", ".glb"};
constexpr std::string_view kTextureExtensions[] = {".tga", ".png", ".jpg", ".jpeg"};
constexpr std::string_view kMaterialExtensions[] = {".wmat"};
constexpr std::string_view kAudioExtensions[] = {".wav"};
constexpr std::string_view kFontExtensions[] = {".ttf", ".otf", ".ttc"};
constexpr std::span<const std::string_view> kExtensions[] = {kMeshExtensions, kTextureExtensions, kMaterialExtensions, kAudioExtensions,
                                                             kFontExtensions};
static_assert(std::size(kExtensions) == usize(ResourceKind::Count));

template <class A>
LoadOutput LoadTyped(const std::string& path, const std::string& fullPath) {
    constexpr ResourceKind kind = ResourceKindOf<A>::kKind;
    auto asset = std::make_shared<A>();
    if (path.starts_with(kBuiltinPrefix)) {
        if (!MakeBuiltin(path, *asset)) return Fail(ErrorCode::NotFound, "unknown built-in " + std::string(kKindNames[usize(kind)]) + " '" + path + "'");
        LoadOutput out;
        out.data = std::move(asset);
        return out;
    }
    const auto& extensions = kExtensions[usize(kind)];
    if (std::none_of(extensions.begin(), extensions.end(), [&](std::string_view e) { return EndsWithNoCase(path, e); })) {
        std::string list;
        for (std::string_view e : extensions) list += (list.empty() ? "" : ", ") + std::string(e);
        return Fail(ErrorCode::NotSupported, "'" + path + "': unsupported " + kKindNames[usize(kind)] + " format (supported: " + list + ")");
    }
    std::string bytes;
    if (Result r = ReadFile(fullPath.c_str(), bytes); !r.IsOk()) return Fail(r.Code(), "'" + fullPath + "': " + r.Message());
    std::string error;
    const Result r = Parse(path, fullPath, bytes, *asset, error);
    if (!r.IsOk()) error = "'" + path + "': " + (error.empty() ? std::string(r.Message()) : error);
    return Finish(std::move(asset), r, error);
}

// Pure: reads and decodes. Safe on the loader thread (touches no shared state).
LoadOutput LoadAsset(ResourceKind kind, const std::string& path, const std::string& fullPath) {
    switch (kind) {
    case ResourceKind::Mesh: return LoadTyped<MeshAsset>(path, fullPath);
    case ResourceKind::Texture: return LoadTyped<TextureAsset>(path, fullPath);
    case ResourceKind::Material: return LoadTyped<MaterialAsset>(path, fullPath);
    case ResourceKind::AudioClip: return LoadTyped<AudioClipAsset>(path, fullPath);
    case ResourceKind::Font: return LoadTyped<FontAsset>(path, fullPath);
    case ResourceKind::Count: break;
    }
    return Fail(ErrorCode::Internal, "bad resource kind");
}

} // namespace

struct ResourceManager::Slot {
    std::shared_ptr<void> data;
    std::string path;
    u32 generation = 1;
    u32 revision = 0;
    LoadState state = LoadState::None;
    u64 ticket = 0; // load in flight; results for other tickets are stale
};

struct ResourceManager::Pool {
    std::vector<Slot> slots;
    std::vector<u32> free;
    std::unordered_map<std::string, u32> byPath;
};

// One background thread, FIFO. Jobs carry everything they need (no shared state).
struct ResourceManager::Loader {
    struct Job {
        ResourceKind kind;
        u32 index;
        u32 generation;
        u64 ticket;
        std::string path, fullPath;
    };
    struct Done {
        Job job;
        LoadOutput output;
    };

    std::mutex mutex;
    std::condition_variable wake, idle;
    std::deque<Job> jobs;
    std::vector<Done> done;
    usize busy = 0; // jobs taken but not finished
    bool stop = false;
    std::thread thread;

    Loader() : thread([this] { Run(); }) {}
    ~Loader() {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        wake.notify_all();
        thread.join();
    }

    void Push(Job job) {
        {
            std::lock_guard lock(mutex);
            jobs.push_back(std::move(job));
        }
        wake.notify_one();
    }

    void Run() {
        std::unique_lock lock(mutex);
        for (;;) {
            wake.wait(lock, [&] { return stop || !jobs.empty(); });
            if (stop) return;
            Job job = std::move(jobs.front());
            jobs.pop_front();
            ++busy;
            lock.unlock();
            LoadOutput output = LoadAsset(job.kind, job.path, job.fullPath);
            lock.lock();
            done.push_back({std::move(job), std::move(output)});
            --busy;
            if (jobs.empty() && busy == 0) idle.notify_all();
        }
    }

    void WaitIdle() {
        std::unique_lock lock(mutex);
        idle.wait(lock, [&] { return jobs.empty() && busy == 0; });
    }

    std::vector<Done> Take() {
        std::lock_guard lock(mutex);
        return std::exchange(done, {});
    }

    usize Pending() {
        std::lock_guard lock(mutex);
        return jobs.size() + busy + done.size();
    }
};

ResourceManager::ResourceManager() : m_pools(new Pool[usize(ResourceKind::Count)]) {}
ResourceManager::~ResourceManager() { m_loader.reset(); } // joins before the pools go

ResourceManager::Pool& ResourceManager::PoolOf(ResourceKind kind) { return m_pools[usize(kind)]; }
const ResourceManager::Pool& ResourceManager::PoolOf(ResourceKind kind) const { return m_pools[usize(kind)]; }

const ResourceManager::Slot* ResourceManager::Find(ResourceKind kind, RawHandle h) const {
    const Pool& pool = PoolOf(kind);
    if (h.generation == 0 || h.index >= pool.slots.size()) return nullptr;
    const Slot& slot = pool.slots[h.index];
    return slot.generation == h.generation && slot.state != LoadState::None ? &slot : nullptr;
}

void ResourceManager::SetContentDirectory(std::string_view utf8Directory) {
    m_contentDirectory.assign(utf8Directory);
    std::replace(m_contentDirectory.begin(), m_contentDirectory.end(), '\\', '/');
    if (!m_contentDirectory.empty() && m_contentDirectory.back() != '/') m_contentDirectory.push_back('/');
}

bool ResourceManager::NormalizePath(std::string_view path, std::string& out) {
    out.clear();
    if (path.starts_with(kBuiltinPrefix)) {
        out.assign(path);
        return true;
    }
    if (path.empty() || path[0] == '/' || path[0] == '\\' || path.find(':') != std::string_view::npos) return false; // absolute / drive / scheme
    std::vector<std::string_view> parts;
    usize start = 0;
    while (start <= path.size()) {
        usize end = path.find_first_of("/\\", start);
        if (end == std::string_view::npos) end = path.size();
        const std::string_view part = path.substr(start, end - start);
        if (part == "..") {
            if (parts.empty()) return false; // leaves the content directory
            parts.pop_back();
        } else if (!part.empty() && part != ".") {
            parts.push_back(part);
        }
        start = end + 1;
    }
    if (parts.empty()) return false;
    for (usize i = 0; i < parts.size(); ++i) {
        if (i) out.push_back('/');
        out.append(parts[i]);
    }
    return true;
}

ResourceManager::RawHandle ResourceManager::RequestRaw(ResourceKind kind, std::string_view rawPath, bool wait, Result* result) {
    if (result) *result = Result::Ok();
    std::string path;
    if (rawPath.empty() && kDefaults[usize(kind)].empty()) {
        m_error = std::string("a ") + kKindNames[usize(kind)] + " path is required (there is no default " + kKindNames[usize(kind)] + ")";
        if (result) *result = {ErrorCode::InvalidArgument, m_error.c_str()};
        return {};
    }
    if (!NormalizePath(rawPath.empty() ? kDefaults[usize(kind)] : rawPath, path)) {
        m_error = std::string(kKindNames[usize(kind)]) + " path '" + std::string(rawPath) +
                  "' must be relative to the content directory (no drive, no leading '/', no '..' above it)";
        if (result) *result = {ErrorCode::InvalidArgument, m_error.c_str()};
        return {};
    }
    Pool& pool = PoolOf(kind);
    u32 index;
    if (auto it = pool.byPath.find(path); it != pool.byPath.end()) {
        index = it->second;
    } else {
        if (!pool.free.empty()) {
            index = pool.free.back();
            pool.free.pop_back();
        } else {
            index = u32(pool.slots.size());
            pool.slots.emplace_back();
        }
        Slot& slot = pool.slots[index];
        slot.path = path;
        slot.state = LoadState::Loading;
        slot.ticket = m_nextTicket++;
        pool.byPath.emplace(path, index);
        if (m_async && !wait) {
            if (!m_loader) m_loader = std::make_unique<Loader>();
            m_loader->Push({kind, index, slot.generation, slot.ticket, path, m_contentDirectory + path});
        } else {
            LoadOutput output = LoadAsset(kind, path, m_contentDirectory + path);
            Slot& s = pool.slots[index];
            if (output.data) {
                s.data = std::move(output.data);
                s.state = LoadState::Ready;
                ++s.revision;
            } else {
                s.state = LoadState::Failed;
                m_error = std::move(output.error);
                WASP_LOG_ERROR("%s not loaded: %s", kKindTitles[usize(kind)], m_error.c_str());
                if (result) *result = {output.code, m_error.c_str()};
            }
            s.ticket = 0;
        }
    }
    Slot& slot = pool.slots[index];
    if (wait && slot.state == LoadState::Loading) {
        WaitForAll();
    }
    const Slot& s = pool.slots[index];
    if (result && result->IsOk() && s.state == LoadState::Failed) {
        m_error = "'" + path + "' failed to load earlier (see log); call Reload to retry";
        *result = {ErrorCode::NotFound, m_error.c_str()};
    }
    return {index, slot.generation};
}

void ResourceManager::Update() {
    if (!m_loader) return;
    for (Loader::Done& done : m_loader->Take()) {
        Pool& pool = PoolOf(done.job.kind);
        if (done.job.index >= pool.slots.size()) continue;
        Slot& slot = pool.slots[done.job.index];
        if (slot.generation != done.job.generation || slot.ticket != done.job.ticket) continue; // unloaded or superseded
        slot.ticket = 0;
        if (done.output.data) {
            slot.data = std::move(done.output.data);
            slot.state = LoadState::Ready;
            ++slot.revision;
        } else {
            slot.state = LoadState::Failed;
            WASP_LOG_ERROR("%s not loaded: %s", kKindTitles[usize(done.job.kind)], done.output.error.c_str());
        }
    }
}

void ResourceManager::WaitForAll() {
    if (!m_loader) return;
    m_loader->WaitIdle();
    Update();
}

u32 ResourceManager::PendingCount() const { return m_loader ? u32(m_loader->Pending()) : 0; }

const void* ResourceManager::GetRaw(ResourceKind kind, RawHandle h) const {
    const Slot* slot = Find(kind, h);
    return slot && slot->state == LoadState::Ready ? slot->data.get() : nullptr;
}

LoadState ResourceManager::StateRaw(ResourceKind kind, RawHandle h) const {
    const Slot* slot = Find(kind, h);
    return slot ? slot->state : LoadState::None;
}

u32 ResourceManager::RevisionRaw(ResourceKind kind, RawHandle h) const {
    const Slot* slot = Find(kind, h);
    return slot ? slot->revision : 0;
}

void ResourceManager::UnloadRaw(ResourceKind kind, RawHandle h) {
    if (!Find(kind, h)) return;
    Pool& pool = PoolOf(kind);
    Slot& slot = pool.slots[h.index];
    pool.byPath.erase(slot.path);
    const u32 generation = slot.generation + 1 == 0 ? 1 : slot.generation + 1;
    slot = {};
    slot.generation = generation; // a pending load for the old generation is discarded in Update
    pool.free.push_back(h.index);
}

u32 ResourceManager::CountRaw(ResourceKind kind) const {
    u32 count = 0;
    for (const Slot& slot : PoolOf(kind).slots)
        if (slot.state == LoadState::Ready) ++count;
    return count;
}

Result ResourceManager::Reload(std::string_view rawPath) {
    std::string path;
    if (!NormalizePath(rawPath, path)) {
        m_error = "invalid resource path '" + std::string(rawPath) + "'";
        return {ErrorCode::InvalidArgument, m_error.c_str()};
    }
    bool found = false;
    Result result;
    for (usize k = 0; k < usize(ResourceKind::Count); ++k) {
        const auto kind = ResourceKind(k);
        Pool& pool = PoolOf(kind);
        auto it = pool.byPath.find(path);
        if (it == pool.byPath.end()) continue;
        found = true;
        LoadOutput output = LoadAsset(kind, path, m_contentDirectory + path);
        Slot& slot = pool.slots[it->second];
        slot.ticket = 0; // a background load still running is now stale
        if (output.data) {
            slot.data = std::move(output.data);
            slot.state = LoadState::Ready;
            ++slot.revision;
            WASP_LOG_INFO("Reloaded %s '%s'", kKindNames[k], path.c_str());
        } else {
            if (!slot.data) slot.state = LoadState::Failed; // otherwise the old data stays in use
            m_error = std::move(output.error);
            result = {output.code, m_error.c_str()};
        }
    }
    if (!found) {
        m_error = "'" + path + "' is not loaded";
        return {ErrorCode::NotFound, m_error.c_str()};
    }
    return result;
}

} // namespace wasp
