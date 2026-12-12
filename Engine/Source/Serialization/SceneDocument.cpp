// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#include "SceneDocument.h"

#include <Wasp3D/Serialization/SceneText.h>

#include "TextValue.h"

#include <cstdlib>

namespace wasp {
namespace {

constexpr std::string_view kHeader = "wasp-scene";
constexpr usize kMaxDepth = 256;

class Parser {
public:
    explicit Parser(SceneDocument& doc) : m_doc(doc) {}
    std::string error;

    bool Run(std::string_view text) {
        bool haveHeader = false;
        usize pos = 0;
        while (pos <= text.size()) {
            usize end = text.find('\n', pos);
            if (end == std::string_view::npos) end = text.size();
            std::string_view line = text.substr(pos, end - pos);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            pos = end + 1;
            ++m_line;
            text::Cursor cursor(line);
            if (!cursor.AtEnd()) {
                const std::string_view keyword = cursor.Word();
                if (!haveHeader) {
                    if (keyword != kHeader) return Fail("expected 'wasp-scene <version>' header");
                    i64 version = 0;
                    if (!cursor.Integer(version) || !cursor.AtEnd()) return Fail("bad header version");
                    if (version < 1 || version > kSceneTextVersion) {
                        m_code = ErrorCode::VersionMismatch;
                        return Fail("format version " + std::to_string(version) + " is not supported (this build reads 1.." +
                                    std::to_string(kSceneTextVersion) + ")");
                    }
                    m_doc.version = int(version);
                    haveHeader = true;
                } else if (!Statement(keyword, cursor)) {
                    return false;
                }
            }
            if (end == text.size()) break;
        }
        if (!haveHeader) return Fail("empty scene text (no 'wasp-scene' header)");
        if (!m_stack.empty()) return Fail("missing 'end' (" + std::to_string(m_stack.size()) + " block(s) still open)");
        return true;
    }

    ErrorCode Code() const { return m_code; }

private:
    enum class Kind { Object, Instance, Override, Behavior, BehaviorOverride };
    struct Frame {
        Kind kind;
        void* block; // DocObject*, DocOverride*, DocBehavior* or DocBehaviorOverride*
    };
    // Pointers into vectors stay valid: a block is only appended to while it is
    // the innermost open block, and blocks below it are never appended to then.
    // (Children are appended to the parent before the child frame is pushed.)

    bool Fail(std::string message) {
        if (error.empty()) error = "scene text line " + std::to_string(m_line) + ": " + message;
        return false;
    }

    bool Push(Kind kind, void* block) {
        if (m_stack.size() >= kMaxDepth) return Fail("blocks nested too deeply (limit " + std::to_string(kMaxDepth) + ")");
        m_stack.push_back({kind, block});
        return true;
    }

    // Where a child 'object'/'instance' block goes, or null if not allowed here.
    std::vector<DocObject>* ChildList() {
        if (m_stack.empty()) return m_doc.version >= 1 ? &m_doc.roots : nullptr;
        Frame& top = m_stack.back();
        switch (top.kind) {
        case Kind::Object: return &static_cast<DocObject*>(top.block)->children;
        case Kind::Instance: return &static_cast<DocObject*>(top.block)->overrides.front().children;
        case Kind::Override: return &static_cast<DocOverride*>(top.block)->children;
        default: return nullptr;
        }
    }

    // The override statements of the current instance root or override block.
    DocOverride* CurrentOverride() {
        if (m_stack.empty()) return nullptr;
        Frame& top = m_stack.back();
        if (top.kind == Kind::Instance) return &static_cast<DocObject*>(top.block)->overrides.front();
        if (top.kind == Kind::Override) return static_cast<DocOverride*>(top.block);
        return nullptr;
    }

    bool ReadIndex(text::Cursor& cursor, u32& out, const char* what) {
        i64 value = 0;
        if (!cursor.Integer(value) || value < 0 || value > i64(UINT32_MAX) || !cursor.AtEnd()) return Fail(std::string("expected '") + what + " <index>'");
        out = u32(value);
        return true;
    }

    bool ReadPath(text::Cursor& cursor, std::string& out, const char* what) {
        out = std::string(cursor.Word());
        if (out.empty() || !cursor.AtEnd() || out.find_first_not_of("0123456789/") != std::string::npos || out.front() == '/' ||
            out.back() == '/' || out.find("//") != std::string::npos)
            return Fail(std::string("expected '") + what + " <path>' (ids joined by '/')");
        return true;
    }

    bool Statement(std::string_view keyword, text::Cursor& cursor) {
        if (keyword == "object" || keyword == "instance") {
            std::vector<DocObject>* list = ChildList();
            if (!list) return Fail(std::string("'") + std::string(keyword) + "' is not allowed here");
            if (keyword == "instance" && m_doc.version < 2) return Fail("'instance' needs format version 2 ('wasp-scene 2')");
            DocObject object;
            object.line = m_line;
            if (keyword == "object") {
                object.type = std::string(cursor.Word());
                if (object.type.empty() || !cursor.AtEnd()) return Fail("expected 'object <Type>'");
            } else {
                if (!cursor.String(object.prefab) || object.prefab.empty() || !cursor.AtEnd())
                    return Fail("expected 'instance \"<prefab path>\"'");
                object.overrides.emplace_back();
                object.overrides.back().line = m_line;
            }
            list->push_back(std::move(object));
            return Push(keyword == "object" ? Kind::Object : Kind::Instance, &list->back());
        }
        if (keyword == "end") {
            if (!cursor.AtEnd()) return Fail("unexpected text after 'end'");
            if (m_stack.empty()) return Fail("'end' without an open block");
            m_stack.pop_back();
            return true;
        }
        if (m_stack.empty()) return Fail("'" + std::string(keyword) + "' outside an object block");
        Frame& top = m_stack.back();

        if (keyword == "behavior") {
            const std::string name(cursor.Word());
            if (name.empty() || !cursor.AtEnd()) return Fail("expected 'behavior <Name>'");
            std::vector<DocBehavior>* list = nullptr;
            if (top.kind == Kind::Object) list = &static_cast<DocObject*>(top.block)->behaviors;
            else if (DocOverride* o = CurrentOverride()) list = &o->addedBehaviors;
            if (!list) return Fail("a behavior block must be inside an object block");
            list->push_back({name, {}, m_line});
            return Push(Kind::Behavior, &list->back());
        }
        if (keyword == "behavior-override") {
            DocOverride* o = CurrentOverride();
            if (!o) return Fail("'behavior-override' belongs in an instance or override block");
            DocBehaviorOverride b;
            b.line = m_line;
            if (!ReadIndex(cursor, b.index, "behavior-override")) return false;
            o->behaviorOverrides.push_back(std::move(b));
            return Push(Kind::BehaviorOverride, &o->behaviorOverrides.back());
        }
        if (keyword == "remove-behavior") {
            DocOverride* o = CurrentOverride();
            if (!o) return Fail("'remove-behavior' belongs in an instance or override block");
            u32 index = 0;
            if (!ReadIndex(cursor, index, "remove-behavior")) return false;
            o->removedBehaviors.push_back(index);
            return true;
        }
        if (keyword == "override") {
            if (top.kind != Kind::Instance) return Fail("'override' belongs directly in an instance block");
            auto* instance = static_cast<DocObject*>(top.block);
            DocOverride o;
            o.line = m_line;
            if (!ReadPath(cursor, o.path, "override")) return false;
            instance->overrides.push_back(std::move(o));
            return Push(Kind::Override, &instance->overrides.back());
        }
        if (keyword == "remove") {
            if (top.kind != Kind::Instance) return Fail("'remove' belongs directly in an instance block");
            DocRemoved r;
            r.line = m_line;
            if (!ReadPath(cursor, r.path, "remove")) return false;
            static_cast<DocObject*>(top.block)->removed.push_back(std::move(r));
            return true;
        }
        if (keyword == "id" && top.kind != Kind::Behavior && top.kind != Kind::BehaviorOverride) {
            i64 id = 0;
            if (!cursor.Integer(id) || id <= 0 || id > i64(UINT32_MAX) || !cursor.AtEnd()) return Fail("expected 'id <positive integer>'");
            if (top.kind == Kind::Override) static_cast<DocOverride*>(top.block)->id = u32(id);
            else static_cast<DocObject*>(top.block)->id = u32(id);
            return true;
        }

        DocValue value{std::string(keyword), std::string(cursor.Rest()), m_line};
        if (value.text.empty()) return Fail("'" + value.name + "' has no value");
        switch (top.kind) {
        case Kind::Object: static_cast<DocObject*>(top.block)->fields.push_back(std::move(value)); break;
        case Kind::Instance: static_cast<DocObject*>(top.block)->overrides.front().fields.push_back(std::move(value)); break;
        case Kind::Override: static_cast<DocOverride*>(top.block)->fields.push_back(std::move(value)); break;
        case Kind::Behavior: static_cast<DocBehavior*>(top.block)->values.push_back(std::move(value)); break;
        case Kind::BehaviorOverride: static_cast<DocBehaviorOverride*>(top.block)->values.push_back(std::move(value)); break;
        }
        return true;
    }

    SceneDocument& m_doc;
    std::vector<Frame> m_stack;
    int m_line = 0;
    ErrorCode m_code = ErrorCode::InvalidArgument;
};

} // namespace

Result ParseSceneDocument(std::string_view text, SceneDocument& out, std::string& error) {
    out = {};
    Parser parser(out);
    if (!parser.Run(text)) {
        out = {};
        error = std::move(parser.error);
        return {parser.Code(), error.c_str()};
    }
    return Result::Ok();
}

} // namespace wasp
