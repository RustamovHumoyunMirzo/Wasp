// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// Scene text format: see <Wasp3D/Serialization/SceneText.h> and ADR 0011.
// Everything here goes through reflection (TypeInfo fields, BehaviorInfo
// properties); there is no per-type code.
#include <Wasp3D/Serialization/SceneText.h>

#include <Wasp3D/Serialization/SceneBinary.h>

#include <Wasp3D/Core/Log.h>
#include <Wasp3D/Runtime/Engine.h>
#include <Wasp3D/Scene/Scene.h>
#include <Wasp3D/TBA/BehaviorRegistry.h>

#include "Platform/FileSystem.h"
#include "SerializationCommon.h"

#include <clocale>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace wasp {
namespace {

constexpr std::string_view kHeader = "wasp-scene";

using serialization::ComponentCount;
using serialization::IsSerializable;

// printf/strtod follow the C locale's decimal point, which a host may have
// changed; the file format always uses '.'.
char LocaleDecimalPoint() {
    const lconv* lc = std::localeconv();
    return (lc && lc->decimal_point && lc->decimal_point[0]) ? lc->decimal_point[0] : '.';
}

// Shortest text that reads back to the same value, so files stay readable
// ("0.1", not "0.100000001"). Fields are usually f32: compare at float
// precision when the value is exactly representable as a float.
void AppendNumber(std::string& out, double value) {
    if (std::isnan(value)) { out += "nan"; return; }
    if (std::isinf(value)) { out += value < 0 ? "-inf" : "inf"; return; }
    char buffer[64];
    if (value == std::floor(value) && std::fabs(value) < 1e15) { // whole numbers: "1000", not "1e+03"
        std::snprintf(buffer, sizeof(buffer), "%.0f", value);
        out += std::strcmp(buffer, "-0") == 0 ? "0" : buffer;
        return;
    }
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

// ---- saving ---------------------------------------------------------------

class Writer {
public:
    Writer(const Scene& scene, std::string& out) : m_scene(scene), m_out(out) {}

    Result Write() {
        m_out += "# Wasp scene, text format (Docs/Decisions/0011-scene-text-format.md)\n";
        m_out += kHeader;
        m_out += ' ';
        m_out += std::to_string(kSceneTextVersion);
        m_out += '\n';
        // Pass 1: only objects that something references get an id line.
        ForEachObject([&](ObjectId id) { CollectReferences(id); });
        ForEachObject([&](ObjectId id) {
            if (m_referenced.count(id)) m_ids.emplace(id, u32(m_ids.size() + 1));
        });
        for (ObjectId root = m_scene.FirstRoot(); root.IsValid(); root = Next(root)) WriteObject(root, 0);
        return Result::Ok();
    }

private:
    ObjectId Next(ObjectId id) const { return m_scene.Record(id)->nextSibling; }
    bool Skip(ObjectId id) const { return !serialization::IsSaved(m_scene, id); }
    template <class Fn>
    void ForEachObject(Fn fn) const { serialization::ForEachSavedObject(m_scene, fn); }

    void NoteReference(const Value& value) {
        ObjectId target;
        if (value.Get(target) && m_scene.IsAlive(target)) m_referenced.insert(target);
    }

    void CollectReferences(ObjectId id) {
        const ObjectRecord* rec = m_scene.Record(id);
        for (const FieldInfo* field : rec->type->Fields()) {
            Value value;
            if (field->type == ValueType::Object && IsSerializable(*field) && m_scene.GetField(id, *field, value).IsOk())
                NoteReference(value);
        }
        for (u32 b = 0; b < m_scene.BehaviorCount(id); ++b) {
            const BehaviorInfo* info = m_scene.BehaviorAt(id, b);
            for (const FieldInfo& prop : info->properties) {
                Value value;
                if (prop.type == ValueType::Object && IsSerializable(prop) &&
                    m_scene.GetBehaviorProperty(id, b, prop.name, value).IsOk())
                    NoteReference(value);
            }
        }
    }

    void Indent(int depth) { m_out.append(usize(depth) * 4, ' '); }

    void WriteValueLine(int depth, const FieldInfo& field, const Value& value) {
        Indent(depth);
        m_out += field.name;
        m_out += ' ';
        switch (value.Type()) {
        case ValueType::Bool: m_out += value.as.boolean ? "true" : "false"; break;
        case ValueType::Int: m_out += std::to_string(value.as.integer); break;
        case ValueType::Float: AppendNumber(m_out, value.as.number); break;
        case ValueType::Vec2:
        case ValueType::Vec3:
        case ValueType::Vec4:
        case ValueType::Quat:
        case ValueType::Color:
            for (int i = 0; i < ComponentCount(value.Type()); ++i) {
                if (i) m_out += ' ';
                AppendNumber(m_out, value.as.vec[i]);
            }
            break;
        case ValueType::String:
            AppendString(m_out, {value.as.string.data ? value.as.string.data : "", value.as.string.length});
            break;
        case ValueType::Object: {
            ObjectId target;
            value.Get(target);
            auto it = m_ids.find(target);
            if (it != m_ids.end()) {
                m_out += '@';
                m_out += std::to_string(it->second);
            } else {
                if (target.IsValid())
                    WASP_LOG_WARNING("scene save: field '%s' references an object outside the scene; saved as none", field.name.c_str());
                m_out += "none";
            }
            break;
        }
        case ValueType::None: m_out += "none"; break;
        }
        m_out += '\n';
    }

    void WriteObject(ObjectId id, int depth) {
        if (Skip(id)) return;
        const ObjectRecord* rec = m_scene.Record(id);
        Indent(depth);
        m_out += "object ";
        m_out += rec->type->Name();
        m_out += '\n';
        if (auto it = m_ids.find(id); it != m_ids.end()) {
            Indent(depth + 1);
            m_out += "id " + std::to_string(it->second) + '\n';
        }
        for (const FieldInfo* field : rec->type->Fields()) {
            Value value;
            if (!IsSerializable(*field)) continue;
            if (!m_scene.GetField(id, *field, value).IsOk()) {
                WASP_LOG_WARNING("scene save: cannot read %s.%s; skipped", rec->type->Name().c_str(), field->name.c_str());
                continue;
            }
            WriteValueLine(depth + 1, *field, value);
        }
        for (u32 b = 0; b < m_scene.BehaviorCount(id); ++b) {
            const BehaviorInfo* info = m_scene.BehaviorAt(id, b);
            Indent(depth + 1);
            m_out += "behavior " + info->name + '\n';
            for (const FieldInfo& prop : info->properties) {
                Value value;
                if (!IsSerializable(prop) || !m_scene.GetBehaviorProperty(id, b, prop.name, value).IsOk()) continue;
                WriteValueLine(depth + 2, prop, value);
            }
            Indent(depth + 1);
            m_out += "end\n";
        }
        for (ObjectId child = rec->firstChild; child.IsValid(); child = Next(child)) WriteObject(child, depth + 1);
        Indent(depth);
        m_out += "end\n";
    }

    const Scene& m_scene;
    std::string& m_out;
    std::unordered_set<ObjectId> m_referenced;
    std::unordered_map<ObjectId, u32> m_ids;
};

// ---- loading --------------------------------------------------------------

thread_local std::string t_loadError;

class Cursor {
public:
    explicit Cursor(std::string_view text) : m_text(text) {}

    void SkipSpace() {
        while (m_pos < m_text.size() && (m_text[m_pos] == ' ' || m_text[m_pos] == '\t')) ++m_pos;
    }
    // True when only whitespace or a comment is left.
    bool AtEnd() {
        SkipSpace();
        return m_pos >= m_text.size() || m_text[m_pos] == '#';
    }
    std::string_view Word() {
        SkipSpace();
        const usize start = m_pos;
        while (m_pos < m_text.size() && m_text[m_pos] != ' ' && m_text[m_pos] != '\t') ++m_pos;
        return m_text.substr(start, m_pos - start);
    }
    bool Number(double& out) {
        std::string word(Word());
        if (word.empty()) return false;
        const char point = LocaleDecimalPoint();
        for (char& c : word)
            if (c == '.') c = point;
        char* end = nullptr;
        out = std::strtod(word.c_str(), &end);
        return end && *end == '\0';
    }
    bool Integer(i64& out) {
        const std::string word(Word());
        if (word.empty()) return false;
        char* end = nullptr;
        out = std::strtoll(word.c_str(), &end, 10);
        return end && *end == '\0';
    }
    bool String(std::string& out) {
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

private:
    std::string_view m_text;
    usize m_pos = 0;
};

struct PendingReference {
    ObjectId object;
    const FieldInfo* field = nullptr;
    i64 behaviorIndex = -1; // -1: object field
    u32 fileId = 0;         // 0: none
    int line = 0;
};

class Loader {
public:
    Loader(Scene& scene, ObjectId parent) : m_scene(scene), m_parent(parent) {}

    Result Load(std::string_view text, std::vector<ObjectId>* outRoots) {
        Result r = Parse(text);
        if (r.IsOk()) r = ResolveReferences();
        if (!r.IsOk()) {
            for (ObjectId root : m_roots) m_scene.Destroy(root); // all or nothing
            return r;
        }
        if (outRoots) *outRoots = m_roots;
        return Result::Ok();
    }

private:
    struct Frame {
        ObjectId object;
        const BehaviorInfo* behavior = nullptr; // set for behavior blocks
        u32 behaviorIndex = 0;
    };

    Result Fail(ErrorCode code, const char* format, ...) {
        char message[512];
        va_list args;
        va_start(args, format);
        std::vsnprintf(message, sizeof(message), format, args);
        va_end(args);
        t_loadError = "scene text line " + std::to_string(m_line) + ": " + message;
        return {code, t_loadError.c_str()};
    }

    Result Parse(std::string_view text) {
        bool haveHeader = false;
        usize pos = 0;
        while (pos <= text.size()) {
            usize end = text.find('\n', pos);
            if (end == std::string_view::npos) end = text.size();
            std::string_view line = text.substr(pos, end - pos);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            pos = end + 1;
            ++m_line;

            Cursor cursor(line);
            if (cursor.AtEnd()) {
                if (end == text.size()) break;
                continue;
            }
            const std::string_view keyword = cursor.Word();
            if (!haveHeader) {
                if (keyword != kHeader) return Fail(ErrorCode::InvalidArgument, "expected '%s <version>' header", kHeader.data());
                i64 version = 0;
                if (!cursor.Integer(version) || !cursor.AtEnd()) return Fail(ErrorCode::InvalidArgument, "bad header version");
                if (version < 1 || version > kSceneTextVersion)
                    return Fail(ErrorCode::VersionMismatch, "format version %lld is not supported (this build reads 1..%d)",
                                static_cast<long long>(version), kSceneTextVersion);
                haveHeader = true;
            } else {
                WASP_TRY(Statement(keyword, cursor));
            }
            if (end == text.size()) break;
        }
        if (!haveHeader) return Fail(ErrorCode::InvalidArgument, "empty scene text (no '%s' header)", kHeader.data());
        if (!m_stack.empty()) return Fail(ErrorCode::InvalidArgument, "missing 'end' (%zu block(s) still open)", m_stack.size());
        return Result::Ok();
    }

    Result Statement(std::string_view keyword, Cursor& cursor) {
        if (keyword == "object") return BeginObject(cursor);
        if (keyword == "behavior") return BeginBehavior(cursor);
        if (keyword == "end") {
            if (!cursor.AtEnd()) return Fail(ErrorCode::InvalidArgument, "unexpected text after 'end'");
            if (m_stack.empty()) return Fail(ErrorCode::InvalidArgument, "'end' without an open block");
            m_stack.pop_back();
            return Result::Ok();
        }
        if (m_stack.empty()) return Fail(ErrorCode::InvalidArgument, "'%.*s' outside an object block", int(keyword.size()), keyword.data());
        if (keyword == "id" && !m_stack.back().behavior) return DeclareId(cursor);
        return Assign(keyword, cursor);
    }

    Result BeginObject(Cursor& cursor) {
        const std::string typeName(cursor.Word());
        if (typeName.empty() || !cursor.AtEnd()) return Fail(ErrorCode::InvalidArgument, "expected 'object <Type>'");
        if (!m_stack.empty() && m_stack.back().behavior) return Fail(ErrorCode::InvalidArgument, "objects cannot nest inside a behavior block");
        const TypeInfo* type = m_scene.GetEngine().Types().Find(typeName);
        if (!type) return Fail(ErrorCode::NotFound, "unknown object type '%s'", typeName.c_str());
        const ObjectId parent = m_stack.empty() ? m_parent : m_stack.back().object;
        ObjectId id;
        if (Result r = m_scene.Create(*type, "", parent, id); !r.IsOk())
            return Fail(r.Code(), "cannot create '%s': %s", typeName.c_str(), r.Message());
        if (m_stack.empty()) m_roots.push_back(id);
        m_stack.push_back({id});
        return Result::Ok();
    }

    Result BeginBehavior(Cursor& cursor) {
        const std::string name(cursor.Word());
        if (name.empty() || !cursor.AtEnd()) return Fail(ErrorCode::InvalidArgument, "expected 'behavior <Name>'");
        if (m_stack.empty() || m_stack.back().behavior) return Fail(ErrorCode::InvalidArgument, "a behavior block must be inside an object block");
        const BehaviorInfo* info = m_scene.GetEngine().Behaviors().Find(name);
        if (!info) return Fail(ErrorCode::NotFound, "unknown behavior '%s' (is its language plugin loaded?)", name.c_str());
        const ObjectId owner = m_stack.back().object;
        if (Result r = m_scene.AddBehavior(owner, *info); !r.IsOk())
            return Fail(r.Code(), "cannot add behavior '%s': %s", name.c_str(), r.Message());
        m_stack.push_back({owner, info, m_scene.BehaviorCount(owner) - 1});
        return Result::Ok();
    }

    Result DeclareId(Cursor& cursor) {
        i64 fileId = 0;
        if (!cursor.Integer(fileId) || fileId <= 0 || fileId > i64(UINT32_MAX) || !cursor.AtEnd())
            return Fail(ErrorCode::InvalidArgument, "expected 'id <positive integer>'");
        if (!m_ids.emplace(u32(fileId), m_stack.back().object).second)
            return Fail(ErrorCode::AlreadyExists, "id %lld is used twice", static_cast<long long>(fileId));
        return Result::Ok();
    }

    Result Assign(std::string_view name, Cursor& cursor) {
        const Frame& frame = m_stack.back();
        const FieldInfo* field = frame.behavior ? frame.behavior->FindProperty(name)
                                                : m_scene.Record(frame.object)->type->FindField(name);
        const char* owner = frame.behavior ? frame.behavior->name.c_str() : m_scene.Record(frame.object)->type->Name().c_str();
        if (!field) {
            WASP_LOG_WARNING("scene text line %d: %s has no field '%.*s'; skipped", m_line, owner, int(name.size()), name.data());
            return Result::Ok();
        }
        if (!IsSerializable(*field)) {
            WASP_LOG_WARNING("scene text line %d: %s.%s is not serializable (read-only or transient); skipped", m_line, owner,
                             field->name.c_str());
            return Result::Ok();
        }

        Value value = Value::Make(field->type);
        std::string text;
        switch (field->type) {
        case ValueType::Bool: {
            const std::string_view word = cursor.Word();
            if (word != "true" && word != "false") return Fail(ErrorCode::TypeMismatch, "%s.%s expects true or false", owner, field->name.c_str());
            value.as.boolean = word == "true" ? 1 : 0;
            break;
        }
        case ValueType::Int:
            if (!cursor.Integer(value.as.integer)) return Fail(ErrorCode::TypeMismatch, "%s.%s expects an integer", owner, field->name.c_str());
            break;
        case ValueType::Float:
            if (!cursor.Number(value.as.number)) return Fail(ErrorCode::TypeMismatch, "%s.%s expects a number", owner, field->name.c_str());
            break;
        case ValueType::Vec2:
        case ValueType::Vec3:
        case ValueType::Vec4:
        case ValueType::Quat:
        case ValueType::Color:
            for (int i = 0; i < ComponentCount(field->type); ++i) {
                double component = 0;
                if (!cursor.Number(component))
                    return Fail(ErrorCode::TypeMismatch, "%s.%s expects %d numbers", owner, field->name.c_str(), ComponentCount(field->type));
                value.as.vec[i] = float(component);
            }
            break;
        case ValueType::String:
            if (!cursor.String(text))
                return Fail(ErrorCode::TypeMismatch, "%s.%s expects a quoted string (escapes: \\\" \\\\ \\n \\t \\r)", owner, field->name.c_str());
            value.as.string = {text.data(), text.size()};
            break;
        case ValueType::Object: {
            const std::string_view word = cursor.Word();
            PendingReference ref{frame.object, field, frame.behavior ? i64(frame.behaviorIndex) : -1, 0, m_line};
            if (word != "none") {
                char* end = nullptr;
                const std::string digits(word.size() > 1 && word[0] == '@' ? word.substr(1) : std::string_view{});
                const unsigned long long fileId = digits.empty() ? 0 : std::strtoull(digits.c_str(), &end, 10);
                if (fileId == 0 || fileId > UINT32_MAX || !end || *end != '\0')
                    return Fail(ErrorCode::TypeMismatch, "%s.%s expects @<id> or none", owner, field->name.c_str());
                ref.fileId = u32(fileId);
            }
            if (!cursor.AtEnd()) return Fail(ErrorCode::InvalidArgument, "unexpected text after %s.%s", owner, field->name.c_str());
            m_references.push_back(ref); // set once every object exists
            return Result::Ok();
        }
        case ValueType::None: return Fail(ErrorCode::NotSupported, "%s.%s has no value type", owner, field->name.c_str());
        }
        if (!cursor.AtEnd()) return Fail(ErrorCode::InvalidArgument, "unexpected text after %s.%s", owner, field->name.c_str());

        const Result r = frame.behavior ? m_scene.SetBehaviorProperty(frame.object, frame.behaviorIndex, field->name, value)
                                        : m_scene.SetField(frame.object, *field, value);
        if (!r.IsOk()) return Fail(r.Code(), "cannot set %s.%s: %s", owner, field->name.c_str(), r.Message());
        return Result::Ok();
    }

    Result ResolveReferences() {
        for (const PendingReference& ref : m_references) {
            m_line = ref.line;
            ObjectId target;
            if (ref.fileId != 0) {
                auto it = m_ids.find(ref.fileId);
                if (it == m_ids.end()) return Fail(ErrorCode::NotFound, "no object has id %u", ref.fileId);
                target = it->second;
            }
            const Value value = Value::Of(target);
            const Result r = ref.behaviorIndex >= 0 ? m_scene.SetBehaviorProperty(ref.object, u32(ref.behaviorIndex), ref.field->name, value)
                                                    : m_scene.SetField(ref.object, *ref.field, value);
            if (!r.IsOk()) return Fail(r.Code(), "cannot set %s: %s", ref.field->name.c_str(), r.Message());
        }
        return Result::Ok();
    }

    Scene& m_scene;
    ObjectId m_parent;
    int m_line = 0;
    std::vector<Frame> m_stack;
    std::vector<ObjectId> m_roots;
    std::unordered_map<u32, ObjectId> m_ids;
    std::vector<PendingReference> m_references;
};

} // namespace

Result SaveSceneText(const Scene& scene, std::string& out) { return Writer(scene, out).Write(); }

Result LoadSceneText(Scene& scene, std::string_view text, ObjectId parent, std::vector<ObjectId>* outRoots) {
    if (parent.IsValid() && !scene.IsAlive(parent)) return {ErrorCode::InvalidHandle, "parent object is not alive"};
    return Loader(scene, parent).Load(text, outRoots);
}

Result SaveSceneFile(const Scene& scene, const char* utf8Path) {
    std::string text;
    WASP_TRY(SaveSceneText(scene, text));
    return WriteFileAtomic(utf8Path, text);
}

Result LoadSceneFile(Scene& scene, const char* utf8Path, ObjectId parent, std::vector<ObjectId>* outRoots) {
    std::string bytes;
    WASP_TRY(ReadFile(utf8Path, bytes));
    const std::span<const u8> data(reinterpret_cast<const u8*>(bytes.data()), bytes.size());
    if (IsSceneBinary(data)) return LoadSceneBinary(scene, data, parent, outRoots);
    return LoadSceneText(scene, bytes, parent, outRoots);
}

} // namespace wasp
