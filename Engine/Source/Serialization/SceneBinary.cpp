// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// Scene binary format: see <Wasp3D/Serialization/SceneBinary.h> and ADR 0012.
#include <Wasp3D/Serialization/SceneBinary.h>

#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>
#include <Wasp3D/TBA/BehaviorRegistry.h>

#include "Platform/FileSystem.h"
#include "SerializationCommon.h"

#include <bit>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>

namespace wasp {
namespace {

static_assert(std::endian::native == std::endian::little, "the binary scene format is written in host order: little-endian only");

using serialization::ComponentCount;
using serialization::IsSerializable;

constexpr u8 kMagic[4] = {'W', 'S', 'C', 'B'};

// ---- saving ---------------------------------------------------------------

class BinaryWriter {
public:
    BinaryWriter(const Scene& scene, std::vector<u8>& out) : m_scene(scene), m_out(out) {}

    Result Write() {
        serialization::ForEachSavedObject(m_scene, [&](ObjectId id) {
            m_index.emplace(id, u32(m_order.size() + 1));
            m_order.push_back(id);
        });

        // Body first (it fills the string table), then header + strings + body.
        std::vector<u8> body;
        m_body = &body;
        for (ObjectId id : m_order) WriteObject(id);
        m_body = nullptr;

        m_out.insert(m_out.end(), std::begin(kMagic), std::end(kMagic));
        m_body = &m_out;
        Put<u32>(kSceneBinaryVersion);
        Put<u32>(u32(m_strings.size()));
        Put<u32>(u32(m_order.size()));
        for (const std::string& s : m_strings) {
            Put<u32>(u32(s.size()));
            m_out.insert(m_out.end(), s.begin(), s.end());
        }
        m_out.insert(m_out.end(), body.begin(), body.end());
        m_body = nullptr;
        return Result::Ok();
    }

private:
    template <class T>
    void Put(T value) {
        u8 bytes[sizeof(T)];
        std::memcpy(bytes, &value, sizeof(T));
        m_body->insert(m_body->end(), bytes, bytes + sizeof(T));
    }

    u32 String(const std::string& s) {
        auto [it, added] = m_stringIndex.emplace(s, u32(m_strings.size()));
        if (added) m_strings.push_back(s);
        return it->second;
    }

    u32 ObjectIndex(ObjectId id) const {
        auto it = m_index.find(id);
        return it == m_index.end() ? 0 : it->second;
    }

    void WriteValue(const FieldInfo& field, const Value& value) {
        Put<u32>(String(field.name));
        Put<u8>(u8(value.type));
        switch (value.Type()) {
        case ValueType::Bool: Put<u8>(value.as.boolean ? 1 : 0); break;
        case ValueType::Int: Put<i64>(value.as.integer); break;
        case ValueType::Float: Put<f64>(value.as.number); break;
        case ValueType::Vec2:
        case ValueType::Vec3:
        case ValueType::Vec4:
        case ValueType::Quat:
        case ValueType::Color:
            for (int i = 0; i < ComponentCount(value.Type()); ++i) Put<f32>(value.as.vec[i]);
            break;
        case ValueType::String: {
            const char* data = value.as.string.data ? value.as.string.data : "";
            Put<u32>(u32(value.as.string.length));
            m_body->insert(m_body->end(), data, data + value.as.string.length);
            break;
        }
        case ValueType::Object: {
            ObjectId target;
            value.Get(target);
            const u32 index = ObjectIndex(target);
            if (index == 0 && target.IsValid())
                WASP_LOG_WARNING("scene save: field '%s' references an object outside the scene; saved as none", field.name.c_str());
            Put<u32>(index);
            break;
        }
        case ValueType::None: break;
        }
    }

    // Collects the values first so the count prefix is exact.
    template <class Getter>
    void WriteFields(std::span<const FieldInfo* const> fields, Getter get) {
        std::vector<std::pair<const FieldInfo*, Value>> values;
        for (const FieldInfo* field : fields) {
            Value value;
            if (IsSerializable(*field) && get(*field, value)) values.emplace_back(field, value);
        }
        Put<u16>(u16(values.size()));
        for (auto& [field, value] : values) WriteValue(*field, value);
    }

    void WriteObject(ObjectId id) {
        const ObjectRecord* rec = m_scene.Record(id);
        Put<u32>(String(rec->type->Name()));
        Put<u32>(ObjectIndex(rec->parent));
        WriteFields(rec->type->Fields(), [&](const FieldInfo& f, Value& v) { return m_scene.GetField(id, f, v).IsOk(); });
        const u32 behaviorCount = m_scene.BehaviorCount(id);
        Put<u16>(u16(behaviorCount));
        for (u32 b = 0; b < behaviorCount; ++b) {
            const BehaviorInfo* info = m_scene.BehaviorAt(id, b);
            Put<u32>(String(info->name));
            std::vector<const FieldInfo*> props;
            for (const FieldInfo& p : info->properties) props.push_back(&p);
            WriteFields(props, [&](const FieldInfo& f, Value& v) { return m_scene.GetBehaviorProperty(id, b, f.name, v).IsOk(); });
        }
    }

    const Scene& m_scene;
    std::vector<u8>& m_out;
    std::vector<u8>* m_body = nullptr;
    std::vector<ObjectId> m_order;
    std::unordered_map<ObjectId, u32> m_index; // ObjectId -> file index + 1
    std::vector<std::string> m_strings;
    std::unordered_map<std::string, u32> m_stringIndex;
};

// ---- loading --------------------------------------------------------------

thread_local std::string t_binaryError;

class BinaryLoader {
public:
    BinaryLoader(Scene& scene, std::span<const u8> data, ObjectId parent) : m_scene(scene), m_data(data), m_parent(parent) {}

    Result Load(std::vector<ObjectId>* outRoots) {
        Result r = Parse();
        if (r.IsOk()) r = ResolveReferences();
        if (!r.IsOk()) {
            for (ObjectId id : m_objects)
                if (id.IsValid() && m_scene.IsAlive(id) && IsRoot(id)) m_scene.Destroy(id);
            return r;
        }
        if (outRoots)
            for (ObjectId id : m_objects)
                if (IsRoot(id)) outRoots->push_back(id);
        return Result::Ok();
    }

private:
    struct PendingReference {
        ObjectId object;
        std::string field;
        i64 behaviorIndex = -1;
        u32 target = 0; // file index + 1
        usize offset = 0;
    };

    bool IsRoot(ObjectId id) const { return m_scene.Record(id)->parent == m_parent; }

    Result Fail(ErrorCode code, const char* format, ...) {
        char message[512];
        va_list args;
        va_start(args, format);
        std::vsnprintf(message, sizeof(message), format, args);
        va_end(args);
        t_binaryError = "binary scene at byte " + std::to_string(m_errorOffset) + ": " + message;
        return {code, t_binaryError.c_str()};
    }

    template <class T>
    bool Get(T& out) {
        if (m_data.size() - m_pos < sizeof(T)) return false;
        std::memcpy(&out, m_data.data() + m_pos, sizeof(T));
        m_pos += sizeof(T);
        return true;
    }

    bool GetBytes(u32 length, std::string_view& out) {
        if (m_data.size() - m_pos < length) return false;
        out = {reinterpret_cast<const char*>(m_data.data() + m_pos), length};
        m_pos += length;
        return true;
    }

    Result Truncated() {
        m_errorOffset = m_pos;
        return Fail(ErrorCode::InvalidArgument, "data ends early (truncated or corrupt file)");
    }

    bool StringAt(u32 index, std::string_view& out) {
        if (index >= m_strings.size()) return false;
        out = m_strings[index];
        return true;
    }

    Result Parse() {
        if (!IsSceneBinary(m_data)) return Fail(ErrorCode::InvalidArgument, "not a binary scene (missing WSCB magic)");
        m_pos = sizeof(kMagic);
        u32 version = 0, stringCount = 0, objectCount = 0;
        if (!Get(version) || !Get(stringCount) || !Get(objectCount)) return Truncated();
        if (version < 1 || version > kSceneBinaryVersion)
            return Fail(ErrorCode::VersionMismatch, "format version %u is not supported (this build reads 1..%u)", version, kSceneBinaryVersion);
        // Every string and object needs at least 4 bytes: reject absurd counts before allocating.
        if (stringCount > m_data.size() / 4 || objectCount > m_data.size() / 4) return Truncated();
        m_strings.reserve(stringCount);
        for (u32 i = 0; i < stringCount; ++i) {
            u32 length = 0;
            std::string_view s;
            if (!Get(length) || !GetBytes(length, s)) return Truncated();
            m_strings.push_back(s);
        }
        m_objects.reserve(objectCount);
        for (u32 i = 0; i < objectCount; ++i) WASP_TRY(ReadObject(i));
        if (m_pos != m_data.size()) {
            m_errorOffset = m_pos;
            return Fail(ErrorCode::InvalidArgument, "%zu unexpected trailing byte(s)", m_data.size() - m_pos);
        }
        return Result::Ok();
    }

    Result ReadObject(u32 index) {
        m_errorOffset = m_pos;
        u32 typeName = 0, parent = 0;
        if (!Get(typeName) || !Get(parent)) return Truncated();
        std::string_view name;
        if (!StringAt(typeName, name)) return Fail(ErrorCode::InvalidArgument, "bad type name index %u", typeName);
        const TypeInfo* type = m_scene.GetEngine().Types().Find(name);
        if (!type) return Fail(ErrorCode::NotFound, "unknown object type '%.*s'", int(name.size()), name.data());
        if (parent > index) return Fail(ErrorCode::InvalidArgument, "object %u names a later object as parent", index);
        const ObjectId parentId = parent == 0 ? m_parent : m_objects[parent - 1];
        ObjectId id;
        if (Result r = m_scene.Create(*type, "", parentId, id); !r.IsOk())
            return Fail(r.Code(), "cannot create '%.*s': %s", int(name.size()), name.data(), r.Message());
        m_objects.push_back(id);

        WASP_TRY(ReadFields(id, -1, type, nullptr));
        u16 behaviorCount = 0;
        if (!Get(behaviorCount)) return Truncated();
        for (u16 b = 0; b < behaviorCount; ++b) {
            m_errorOffset = m_pos;
            u32 behaviorName = 0;
            if (!Get(behaviorName)) return Truncated();
            std::string_view bname;
            if (!StringAt(behaviorName, bname)) return Fail(ErrorCode::InvalidArgument, "bad behavior name index %u", behaviorName);
            const BehaviorInfo* info = m_scene.GetEngine().Behaviors().Find(bname);
            if (!info) return Fail(ErrorCode::NotFound, "unknown behavior '%.*s' (is its language plugin loaded?)", int(bname.size()), bname.data());
            if (Result r = m_scene.AddBehavior(id, *info); !r.IsOk())
                return Fail(r.Code(), "cannot add behavior '%s': %s", info->name.c_str(), r.Message());
            WASP_TRY(ReadFields(id, i64(m_scene.BehaviorCount(id) - 1), nullptr, info));
        }
        return Result::Ok();
    }

    // Reads one field block; 'type' for object fields, 'behavior' for properties.
    Result ReadFields(ObjectId id, i64 behaviorIndex, const TypeInfo* type, const BehaviorInfo* behavior) {
        u16 count = 0;
        if (!Get(count)) return Truncated();
        for (u16 f = 0; f < count; ++f) {
            m_errorOffset = m_pos;
            u32 nameIndex = 0;
            u8 rawType = 0;
            if (!Get(nameIndex) || !Get(rawType)) return Truncated();
            std::string_view fname;
            if (!StringAt(nameIndex, fname)) return Fail(ErrorCode::InvalidArgument, "bad field name index %u", nameIndex);
            if (rawType > u8(WASP_VALUE_OBJECT)) return Fail(ErrorCode::InvalidArgument, "bad value type %u", rawType);

            // The payload describes itself, so unknown fields can be skipped.
            Value value = Value::Make(ValueType(rawType));
            std::string_view text;
            u32 target = 0;
            switch (value.Type()) {
            case ValueType::Bool: {
                u8 b = 0;
                if (!Get(b)) return Truncated();
                value.as.boolean = b ? 1 : 0;
                break;
            }
            case ValueType::Int:
                if (!Get(value.as.integer)) return Truncated();
                break;
            case ValueType::Float:
                if (!Get(value.as.number)) return Truncated();
                break;
            case ValueType::Vec2:
            case ValueType::Vec3:
            case ValueType::Vec4:
            case ValueType::Quat:
            case ValueType::Color:
                for (int i = 0; i < ComponentCount(value.Type()); ++i)
                    if (!Get(value.as.vec[i])) return Truncated();
                break;
            case ValueType::String: {
                u32 length = 0;
                if (!Get(length) || !GetBytes(length, text)) return Truncated();
                value.as.string = {text.data(), text.size()};
                break;
            }
            case ValueType::Object:
                if (!Get(target)) return Truncated();
                break;
            case ValueType::None: break;
            }

            const FieldInfo* field = behavior ? behavior->FindProperty(fname) : type->FindField(fname);
            const char* owner = behavior ? behavior->name.c_str() : type->Name().c_str();
            if (!field || !IsSerializable(*field)) {
                WASP_LOG_WARNING("binary scene: %s.%.*s is unknown or not serializable; skipped", owner, int(fname.size()), fname.data());
                continue;
            }
            if (value.Type() == ValueType::Object) {
                if (field->type != ValueType::Object)
                    return Fail(ErrorCode::TypeMismatch, "%s.%s: saved as an object reference", owner, field->name.c_str());
                m_references.push_back({id, field->name, behaviorIndex, target, m_errorOffset});
                continue;
            }
            const Result r = behavior ? m_scene.SetBehaviorProperty(id, u32(behaviorIndex), field->name, value)
                                      : m_scene.SetField(id, *field, value);
            if (!r.IsOk()) return Fail(r.Code(), "cannot set %s.%s: %s", owner, field->name.c_str(), r.Message());
        }
        return Result::Ok();
    }

    Result ResolveReferences() {
        for (const PendingReference& ref : m_references) {
            m_errorOffset = ref.offset;
            ObjectId target;
            if (ref.target != 0) {
                if (ref.target > m_objects.size()) return Fail(ErrorCode::NotFound, "%s references object %u, which does not exist", ref.field.c_str(), ref.target);
                target = m_objects[ref.target - 1];
            }
            const Value value = Value::Of(target);
            Result r;
            if (ref.behaviorIndex >= 0) {
                r = m_scene.SetBehaviorProperty(ref.object, u32(ref.behaviorIndex), ref.field, value);
            } else {
                const FieldInfo* field = m_scene.Record(ref.object)->type->FindField(ref.field);
                r = field ? m_scene.SetField(ref.object, *field, value) : Result{ErrorCode::NotFound, "field vanished"};
            }
            if (!r.IsOk()) return Fail(r.Code(), "cannot set %s: %s", ref.field.c_str(), r.Message());
        }
        return Result::Ok();
    }

    Scene& m_scene;
    std::span<const u8> m_data;
    ObjectId m_parent;
    usize m_pos = 0;
    usize m_errorOffset = 0;
    std::vector<std::string_view> m_strings;
    std::vector<ObjectId> m_objects; // file index -> created object
    std::vector<PendingReference> m_references;
};

} // namespace

bool IsSceneBinary(std::span<const u8> data) { return data.size() >= sizeof(kMagic) && std::memcmp(data.data(), kMagic, sizeof(kMagic)) == 0; }

Result SaveSceneBinary(const Scene& scene, std::vector<u8>& out) { return BinaryWriter(scene, out).Write(); }

Result LoadSceneBinary(Scene& scene, std::span<const u8> data, ObjectId parent, std::vector<ObjectId>* outRoots) {
    if (parent.IsValid() && !scene.IsAlive(parent)) return {ErrorCode::InvalidHandle, "parent object is not alive"};
    return BinaryLoader(scene, data, parent).Load(outRoots);
}

Result SaveSceneBinaryFile(const Scene& scene, const char* utf8Path) {
    std::vector<u8> data;
    WASP_TRY(SaveSceneBinary(scene, data));
    return WriteFileAtomic(utf8Path, std::string_view(reinterpret_cast<const char*>(data.data()), data.size()));
}

} // namespace wasp
