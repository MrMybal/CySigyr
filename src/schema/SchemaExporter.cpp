// CySigyr - SchemaExporter.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/schema/SchemaExporter.h"

#include "cysokl/hash/Hash.h"

#include "../core/Trace.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <unordered_map>

namespace cysigyr {

namespace {

[[nodiscard]] std::string hexU64(u64 v) {
    char buf[20]{};
    std::snprintf(buf, sizeof(buf), "0x%016llx", static_cast<unsigned long long>(v));
    return std::string(buf);
}

/// Appends `text` as a quoted, escaped JSON string (no temporary allocation).
void appendEscapedJson(std::string& out, std::string_view text) {
    out.reserve(out.size() + text.size() + 2);
    out.push_back('"');
    for (const char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20u) {
                char esc[8]{};
                std::snprintf(esc, sizeof(esc), "\\u%04x", static_cast<unsigned int>(static_cast<unsigned char>(c)));
                out += esc;
            } else {
                out.push_back(c);
            }
            break;
        }
    }
    out.push_back('"');
}

class JsonWriter {
public:
    JsonWriter(bool pretty, u32 indentSpaces, u32 initialDepth = 0)
        : pretty_(pretty), indentStep_(indentSpaces), depth_(initialDepth) {}

    void nl() {
        if (pretty_) {
            out_.push_back('\n');
            out_.append(depth_ * indentStep_, ' ');
        }
    }

    void beginObject() {
        out_.push_back('{');
        ++depth_;
    }

    void endObject(bool empty = false) {
        --depth_;
        if (!empty) {
            nl();
        }
        out_.push_back('}');
    }

    void beginArray() {
        out_.push_back('[');
        ++depth_;
    }

    void endArray(bool empty = false) {
        --depth_;
        if (!empty) {
            nl();
        }
        out_.push_back(']');
    }

    void key(std::string_view k, bool& first) {
        if (!first) {
            out_.push_back(',');
        }
        first = false;
        nl();
        appendEscapedJson(out_, k);
        out_ += pretty_ ? ": " : ":";
    }

    void arrayItem(bool& first) {
        if (!first) {
            out_.push_back(',');
        }
        first = false;
        nl();
    }

    void stringVal(std::string_view s) { appendEscapedJson(out_, s); }
    void boolVal(bool v) { out_ += v ? "true" : "false"; }
    void i64Val(i64 v) { appendChars(v); }
    void u64Val(u64 v) { appendChars(v); }

    /// Locale-independent shortest round-trip formatting (std::to_chars never uses the C locale's decimal
    /// separator, unlike printf "%g"). NaN / Inf have no JSON representation and are written as null.
    void f64Val(f64 v) {
        if (!std::isfinite(v)) {
            out_ += "null";
            return;
        }
        appendChars(v);
    }

    void raw(std::string_view s) { out_ += s; }

    [[nodiscard]] std::string take() { return std::move(out_); }

private:
    template <typename T>
    void appendChars(T v) {
        char buf[64];
        const auto res = std::to_chars(buf, buf + sizeof(buf), v);
        out_.append(buf, res.ptr);
    }

    bool pretty_ = true;
    u32 indentStep_ = 2;
    u32 depth_ = 0;
    std::string out_;
};

#if CYSIGYR_WITH_EDITOR_META
void writeEditorMeta(JsonWriter& w, const EditorMeta& ed) {
    w.beginObject();
    bool first = true;
    w.key("category", first);
    w.stringVal(ed.category != nullptr ? ed.category : "");
    w.key("tooltip", first);
    w.stringVal(ed.tooltip != nullptr ? ed.tooltip : "");
    w.key("displayName", first);
    w.stringVal(ed.displayName != nullptr ? ed.displayName : "");
    w.key("hasRange", first);
    w.boolVal(ed.hasRange);
    if (ed.hasRange) {
        w.key("min", first);
        w.f64Val(ed.minValue);
        w.key("max", first);
        w.f64Val(ed.maxValue);
        w.key("step", first);
        w.f64Val(ed.step);
    }
    w.endObject(false);
}

void writeAttributes(JsonWriter& w, const AttributeSet& attrs) {
    w.beginObject();
    bool first = true;
    std::vector<AttributeEntry> sorted(attrs.begin(), attrs.end());
    std::sort(sorted.begin(), sorted.end(), [](const AttributeEntry& a, const AttributeEntry& b) {
        return a.key < b.key;
    });
    for (const AttributeEntry& entry : sorted) {
        w.key(entry.key, first);
        w.stringVal(entry.value);
    }
    w.endObject(sorted.empty());
}
#endif

#if CYSIGYR_WITH_SCRIPT_BINDINGS
/// "scriptAttributes": {...}, written only when there is one (schemas without script attributes are unchanged).
void writeScriptAttributes(JsonWriter& w, const ScriptAttributeSet& attrs, bool& first) {
    if (attrs.empty()) {
        return;
    }
    w.key("scriptAttributes", first);
    w.beginObject();
    std::vector<AttributeEntry> sorted(attrs.begin(), attrs.end());
    std::sort(sorted.begin(), sorted.end(), [](const AttributeEntry& a, const AttributeEntry& b) {
        return a.key < b.key;
    });
    bool entryFirst = true;
    for (const AttributeEntry& entry : sorted) {
        w.key(entry.key, entryFirst);
        w.stringVal(entry.value);
    }
    w.endObject(false);
}

/// `key`: {"returnTypeId": ..., "paramTypeIds": [...]}, written only for a callable.
void writeCallableSignature(JsonWriter& w, std::string_view key, const CallableSignature* signature, bool& first) {
    if (signature == nullptr) {
        return;
    }
    w.key(key, first);
    w.beginObject();
    bool cf = true;
    w.key("returnTypeId", cf);
    w.stringVal(hexU64(signature->returnTypeId.value()));
    w.key("paramTypeIds", cf);
    w.beginArray();
    bool pf = true;
    for (const TypeId id : signature->params()) {
        w.arrayItem(pf);
        w.stringVal(hexU64(id.value()));
    }
    w.endArray(signature->paramCount == 0);
    w.endObject(false);
}
#endif

[[nodiscard]] std::string buildCanonicalBodyJson(const TypeRegistry& registry, const SchemaExportOptions& options,
                                                 u32 initialDepth = 0) {
    // Shared snapshots keep every TypeMeta/EnumMeta alive even if a module is unregistered concurrently.
    const auto allEnums = registry.enumsSnapshotSorted();
    const auto allTypes = registry.typesSnapshotSorted();

    JsonWriter w(options.prettyPrint, options.indentSpaces, initialDepth);
    w.beginObject();
    bool rootFirst = true;

    w.key("enums", rootFirst);
    w.beginArray();
    bool enumFirst = true;
    usize enumCount = 0;
    for (const auto& e : allEnums) {
        if (options.filterModule.isValid() && e->moduleId != options.filterModule) {
            continue;
        }
        ++enumCount;
        w.arrayItem(enumFirst);
        w.beginObject();
        bool f = true;
        w.key("id", f);
        w.stringVal(hexU64(e->id.value()));
        w.key("canonicalName", f);
        w.stringVal(e->canonicalName);
        w.key("moduleId", f);
        w.stringVal(hexU64(e->moduleId.value()));
        w.key("underlyingTypeId", f);
        w.stringVal(hexU64(e->underlyingTypeId.value()));
        w.key("size", f);
        w.u64Val(e->size);
        w.key("alignment", f);
        w.u64Val(e->alignment);
        w.key("isBitFlags", f);
        w.boolVal(e->isBitFlags);
        w.key("flags", f);
        w.u64Val(cysokl::toUnderlying(e->flags));

        w.key("entries", f);
        w.beginArray();
        bool entryFirst = true;
        for (const EnumEntry& entry : e->entries) {
            w.arrayItem(entryFirst);
            w.beginObject();
            bool ef = true;
            w.key("name", ef);
            w.stringVal(entry.name);
            w.key("value", ef);
            w.i64Val(entry.value);
#if CYSIGYR_WITH_EDITOR_META
            if (!entry.editor.empty()) {
                w.key("editor", ef);
                writeEditorMeta(w, entry.editor);
            }
#endif
            w.endObject(false);
        }
        w.endArray(e->entries.empty());

#if CYSIGYR_WITH_EDITOR_META
        if (!e->editor.empty()) {
            w.key("editor", f);
            writeEditorMeta(w, e->editor);
        }
        if (!e->attributes.empty()) {
            w.key("attributes", f);
            writeAttributes(w, e->attributes);
        }
#endif
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        writeScriptAttributes(w, e->scriptAttributes, f);
#endif
        w.endObject(false);
    }
    w.endArray(enumCount == 0);

    w.key("types", rootFirst);
    w.beginArray();
    bool typeFirst = true;
    usize typeCount = 0;
    for (const auto& t : allTypes) {
        if (options.filterModule.isValid() && t->moduleId != options.filterModule) {
            continue;
        }
        ++typeCount;
        w.arrayItem(typeFirst);
        w.beginObject();
        bool f = true;
        w.key("id", f);
        w.stringVal(hexU64(t->id.value()));
        w.key("canonicalName", f);
        w.stringVal(t->canonicalName);
        w.key("moduleId", f);
        w.stringVal(hexU64(t->moduleId.value()));
        w.key("size", f);
        w.u64Val(t->size);
        w.key("alignment", f);
        w.u64Val(t->alignment);
        w.key("flags", f);
        w.u64Val(cysokl::toUnderlying(t->flags));
        w.key("canCreate", f);
        w.boolVal(t->canCreate());

        w.key("bases", f);
        w.beginArray();
        bool baseFirst = true;
        for (const BaseClassMeta& b : t->bases) {
            w.arrayItem(baseFirst);
            w.beginObject();
            bool bf = true;
            w.key("baseTypeId", bf);
            w.stringVal(hexU64(b.baseTypeId.value()));
            w.key("pointerOffset", bf);
            w.i64Val(static_cast<i64>(b.pointerOffset));
            w.endObject(false);
        }
        w.endArray(t->bases.empty());

        w.key("fields", f);
        w.beginArray();
        bool fieldFirst = true;
        for (const FieldMeta& fld : t->fields) {
            w.arrayItem(fieldFirst);
            w.beginObject();
            bool ff = true;
            w.key("name", ff);
            w.stringVal(fld.name);
            w.key("fieldId", ff);
            w.u64Val(fld.id.value());
            w.key("typeId", ff);
            w.stringVal(hexU64(fld.typeId.value()));
            w.key("size", ff);
            w.u64Val(fld.size);
            w.key("alignment", ff);
            w.u64Val(fld.alignment);
            w.key("flags", ff);
            w.u64Val(cysokl::toUnderlying(fld.flags));
#if CYSIGYR_WITH_EDITOR_META
            if (!fld.editor.empty()) {
                w.key("editor", ff);
                writeEditorMeta(w, fld.editor);
            }
            if (!fld.attributes.empty()) {
                w.key("attributes", ff);
                writeAttributes(w, fld.attributes);
            }
#endif
#if CYSIGYR_WITH_SERIALIZATION_META
            w.key("serialization", ff);
            w.beginObject();
            bool sf = true;
            w.key("version", sf);
            w.u64Val(fld.serialization.version);
            w.key("deprecatedVersion", sf);
            w.u64Val(fld.serialization.deprecatedVersion);
            w.key("required", sf);
            w.boolVal(fld.serialization.required);
            w.endObject(false);
#endif
#if CYSIGYR_WITH_SCRIPT_BINDINGS
            writeScriptAttributes(w, fld.scriptAttributes, ff);
#endif
            w.endObject(false);
        }
        w.endArray(t->fields.empty());

#if CYSIGYR_WITH_SCRIPT_BINDINGS
        w.key("methods", f);
        w.beginArray();
        bool methodFirst = true;
        for (const MethodMeta& m : t->methods) {
            w.arrayItem(methodFirst);
            w.beginObject();
            bool mf = true;
            w.key("name", mf);
            w.stringVal(m.name);
            w.key("methodId", mf);
            w.stringVal(hexU64(m.id.value()));
            w.key("returnTypeId", mf);
            w.stringVal(hexU64(m.returnTypeId.value()));
            w.key("flags", mf);
            w.u64Val(cysokl::toUnderlying(m.flags));
            w.key("params", mf);
            w.beginArray();
            bool pf = true;
            for (const ParamMeta& p : m.params) {
                w.arrayItem(pf);
                w.beginObject();
                bool pmf = true;
                w.key("name", pmf);
                w.stringVal(p.name);
                w.key("typeId", pmf);
                w.stringVal(hexU64(p.typeId.value()));
                w.key("hasDefault", pmf);
                w.boolVal(p.hasDefault);
                writeCallableSignature(w, "callable", p.callable, pmf);
                w.endObject(false);
            }
            w.endArray(m.params.empty());
            writeCallableSignature(w, "returnCallable", m.returnCallable, mf);
#if CYSIGYR_WITH_EDITOR_META
            if (!m.editor.empty()) {
                w.key("editor", mf);
                writeEditorMeta(w, m.editor);
            }
#endif
            writeScriptAttributes(w, m.scriptAttributes, mf);
            w.endObject(false);
        }
        w.endArray(t->methods.empty());

        w.key("signals", f);
        w.beginArray();
        bool sigFirst = true;
        for (const SignalMeta& s : t->signals) {
            w.arrayItem(sigFirst);
            w.beginObject();
            bool sf = true;
            w.key("name", sf);
            w.stringVal(s.name);
            w.key("signalId", sf);
            w.stringVal(hexU64(s.id.value()));
            w.key("flags", sf);
            w.u64Val(cysokl::toUnderlying(s.flags));
            w.key("params", sf);
            w.beginArray();
            bool pf = true;
            for (const ParamMeta& p : s.params) {
                w.arrayItem(pf);
                w.beginObject();
                bool pmf = true;
                w.key("name", pmf);
                w.stringVal(p.name);
                w.key("typeId", pmf);
                w.stringVal(hexU64(p.typeId.value()));
                writeCallableSignature(w, "callable", p.callable, pmf);
                w.endObject(false);
            }
            w.endArray(s.params.empty());
            writeScriptAttributes(w, s.scriptAttributes, sf);
            w.endObject(false);
        }
        w.endArray(t->signals.empty());
#endif

        // Synthetic container types only (other types keep their 0.1 schema).
        if (t->sequence != nullptr) {
            w.key("sequence", f);
            w.beginObject();
            bool cf = true;
            w.key("elementTypeId", cf);
            w.stringVal(hexU64(t->sequence->elementTypeId.value()));
            w.endObject(false);
        }
        if (t->map != nullptr) {
            w.key("map", f);
            w.beginObject();
            bool cf = true;
            w.key("keyTypeId", cf);
            w.stringVal(hexU64(t->map->keyTypeId.value()));
            w.key("valueTypeId", cf);
            w.stringVal(hexU64(t->map->valueTypeId.value()));
            w.endObject(false);
        }

#if CYSIGYR_WITH_EDITOR_META
        if (!t->editor.empty()) {
            w.key("editor", f);
            writeEditorMeta(w, t->editor);
        }
        if (!t->attributes.empty()) {
            w.key("attributes", f);
            writeAttributes(w, t->attributes);
        }
#endif
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        writeScriptAttributes(w, t->scriptAttributes, f);
#endif
        w.endObject(false);
    }
    w.endArray(typeCount == 0);

    w.endObject(false);
    return w.take();
}

} // namespace

bool SchemaDiff::hasBreakingChanges() const noexcept {
    for (const SchemaDiffEntry& e : entries) {
        if (e.breaking) {
            return true;
        }
    }
    return false;
}

std::string SchemaDiff::toJson(bool prettyPrint) const {
    JsonWriter w(prettyPrint, 2);
    w.beginObject();
    bool first = true;
    w.key("hasBreakingChanges", first);
    w.boolVal(hasBreakingChanges());
    w.key("entries", first);
    w.beginArray();
    bool ef = true;
    for (const SchemaDiffEntry& e : entries) {
        w.arrayItem(ef);
        w.beginObject();
        bool f = true;
        w.key("kind", f);
        const char* kindStr = e.kind == SchemaDiffKind::Added     ? "added"
                              : e.kind == SchemaDiffKind::Removed ? "removed"
                                                                  : "modified";
        w.stringVal(kindStr);
        w.key("breaking", f);
        w.boolVal(e.breaking);
        w.key("path", f);
        w.stringVal(e.path);
        w.key("detail", f);
        w.stringVal(e.detail);
        w.endObject(false);
    }
    w.endArray(entries.empty());
    w.endObject(false);
    return w.take();
}

u64 SchemaExporter::computeSchemaHash(const TypeRegistry& registry, ModuleId filterModule) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Schema/ComputeHash");
    SchemaExportOptions compactOpts{};
    compactOpts.prettyPrint = false;
    compactOpts.filterModule = filterModule;
    const std::string body = buildCanonicalBodyJson(registry, compactOpts);
    return cysokl::xxh64(body);
}

std::string SchemaExporter::exportJson(const TypeRegistry& registry, const SchemaExportOptions& options) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Schema/ExportJson");
    // The hash is always computed over the compact body; when the export itself is compact, reuse it
    // instead of serializing the registry twice. The pretty body is indented one level (nested in "schema").
    SchemaExportOptions compactOpts = options;
    compactOpts.prettyPrint = false;
    const std::string compactBody = buildCanonicalBodyJson(registry, compactOpts);
    const u64 hash = cysokl::xxh64(compactBody);
    const std::string prettyBody = options.prettyPrint ? buildCanonicalBodyJson(registry, options, 1) : std::string{};
    const std::string& body = options.prettyPrint ? prettyBody : compactBody;

    JsonWriter w(options.prettyPrint, options.indentSpaces);
    w.beginObject();
    bool first = true;
    w.key("schemaVersion", first);
    w.stringVal("1.0");
    w.key("cysigyrVersion", first);
    w.stringVal(CYSIGYR_VERSION_STRING);
    w.key("schemaHash", first);
    w.stringVal(hexU64(hash));
    w.key("features", first);
    w.beginObject();
    bool ff = true;
    w.key("editorMeta", ff);
    w.boolVal(CYSIGYR_WITH_EDITOR_META != 0);
    w.key("scriptBindings", ff);
    w.boolVal(CYSIGYR_WITH_SCRIPT_BINDINGS != 0);
    w.key("serializationMeta", ff);
    w.boolVal(CYSIGYR_WITH_SERIALIZATION_META != 0);
    w.endObject(false);
    w.key("schema", first);
    w.raw(body);
    w.endObject(false);
    return w.take();
}

SchemaSnapshot SchemaExporter::captureSnapshot(const TypeRegistry& registry, ModuleId filterModule) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Schema/CaptureSnapshot");
    SchemaSnapshot snap{};
    snap.schemaHash = computeSchemaHash(registry, filterModule);

    for (const auto& e : registry.enumsSnapshotSorted()) {
        if (filterModule.isValid() && e->moduleId != filterModule) {
            continue;
        }
        SchemaEnumSnapshot es{};
        es.id = e->id;
        es.canonicalName = e->canonicalName;
        es.isBitFlags = e->isBitFlags;
        for (const EnumEntry& entry : e->entries) {
            es.entries.emplace_back(entry.name, entry.value);
        }
        snap.enums.push_back(std::move(es));
    }

    for (const auto& t : registry.typesSnapshotSorted()) {
        if (filterModule.isValid() && t->moduleId != filterModule) {
            continue;
        }
        SchemaTypeSnapshot ts{};
        ts.id = t->id;
        ts.canonicalName = t->canonicalName;
        ts.size = t->size;
        ts.alignment = t->alignment;
        for (const BaseClassMeta& b : t->bases) {
            ts.baseTypeIds.push_back(b.baseTypeId);
        }
        for (const FieldMeta& fld : t->fields) {
            ts.fields.push_back(SchemaFieldSnapshot{fld.name, fld.id, fld.typeId, fld.flags, fld.size});
        }
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        for (const MethodMeta& m : t->methods) {
            SchemaMethodSnapshot ms{};
            ms.name = m.name;
            ms.id = m.id;
            ms.returnTypeId = m.returnTypeId;
            ms.flags = m.flags;
            for (const ParamMeta& p : m.params) {
                ms.paramTypeIds.push_back(p.typeId);
            }
            ts.methods.push_back(std::move(ms));
        }
        for (const SignalMeta& s : t->signals) {
            SchemaSignalSnapshot ss{};
            ss.name = s.name;
            ss.id = s.id;
            for (const ParamMeta& p : s.params) {
                ss.paramTypeIds.push_back(p.typeId);
            }
            ts.signals.push_back(std::move(ss));
        }
#endif
        snap.types.push_back(std::move(ts));
    }

    return snap;
}

namespace {

[[nodiscard]] constexpr u32 bits(FieldFlags f) noexcept { return static_cast<u32>(f); }
[[nodiscard]] constexpr u32 bits(MethodFlags f) noexcept { return static_cast<u32>(f); }

} // namespace

SchemaDiff SchemaExporter::diff(const SchemaSnapshot& before, const SchemaSnapshot& after) {
    CYSIGYR_TRACE_SCOPE("CySigyr/Schema/Diff");
    SchemaDiff out{};

    // --- Enums diff ----------------------------------------------------------------------------
    std::unordered_map<std::string_view, const SchemaEnumSnapshot*> beforeEnums;
    std::unordered_map<std::string_view, const SchemaEnumSnapshot*> afterEnums;
    for (const auto& e : before.enums) {
        beforeEnums.emplace(e.canonicalName, &e);
    }
    for (const auto& e : after.enums) {
        afterEnums.emplace(e.canonicalName, &e);
    }

    for (const auto& e : before.enums) {
        const auto it = afterEnums.find(e.canonicalName);
        if (it == afterEnums.end()) {
            out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Removed, true, "enum:" + e.canonicalName,
                                                  "Enum removed"});
            continue;
        }
        const SchemaEnumSnapshot& ae = *it->second;
        if (ae.isBitFlags != e.isBitFlags) {
            // Changes how stored values are interpreted (single value vs. OR-ed mask).
            out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Modified, true, "enum:" + e.canonicalName,
                                                  "Enum bit-flags mode changed"});
        }
        for (const auto& [name, val] : e.entries) {
            const auto found = std::find_if(ae.entries.begin(), ae.entries.end(),
                                            [&](const auto& p) { return p.first == name; });
            if (found == ae.entries.end()) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Removed, true,
                                                      "enum:" + e.canonicalName + "." + name, "Enum entry removed"});
            } else if (found->second != val) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Modified, true,
                                                      "enum:" + e.canonicalName + "." + name,
                                                      "Enum numeric value changed"});
            }
        }
        for (const auto& [name, val] : ae.entries) {
            const auto found = std::find_if(e.entries.begin(), e.entries.end(),
                                            [&](const auto& p) { return p.first == name; });
            if (found == e.entries.end()) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Added, false,
                                                      "enum:" + e.canonicalName + "." + name, "Enum entry added"});
            }
        }
    }
    for (const auto& e : after.enums) {
        if (beforeEnums.find(e.canonicalName) == beforeEnums.end()) {
            out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Added, false, "enum:" + e.canonicalName,
                                                  "Enum added"});
        }
    }

    // --- Types diff ----------------------------------------------------------------------------
    std::unordered_map<std::string_view, const SchemaTypeSnapshot*> beforeTypes;
    std::unordered_map<std::string_view, const SchemaTypeSnapshot*> afterTypes;
    for (const auto& t : before.types) {
        beforeTypes.emplace(t.canonicalName, &t);
    }
    for (const auto& t : after.types) {
        afterTypes.emplace(t.canonicalName, &t);
    }

    for (const auto& t : before.types) {
        const auto it = afterTypes.find(t.canonicalName);
        if (it == afterTypes.end()) {
            out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Removed, true, "type:" + t.canonicalName,
                                                  "Type removed"});
            continue;
        }
        const SchemaTypeSnapshot& at = *it->second;
        const std::string typePath = "type:" + t.canonicalName;

        // Layout / hierarchy: binary consumers (serialized blobs, C ABI, script bindings) depend on these.
        if (at.size != t.size || at.alignment != t.alignment) {
            out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Modified, true, typePath,
                                                  "Type size or alignment changed"});
        }
        if (at.baseTypeIds != t.baseTypeIds) {
            out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Modified, true, typePath, "Base classes changed"});
        }

        // Fields
        for (const auto& fld : t.fields) {
            const auto found = std::find_if(at.fields.begin(), at.fields.end(),
                                            [&](const SchemaFieldSnapshot& x) { return x.name == fld.name; });
            if (found == at.fields.end()) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Removed, true,
                                                      "type:" + t.canonicalName + ".field:" + fld.name,
                                                      "Field removed"});
            } else if (found->typeId != fld.typeId || found->id != fld.id) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Modified, true,
                                                      "type:" + t.canonicalName + ".field:" + fld.name,
                                                      "Field typeId or fieldId changed"});
            } else if (found->size != fld.size) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Modified, true,
                                                      "type:" + t.canonicalName + ".field:" + fld.name,
                                                      "Field size changed"});
            } else if (found->flags != fld.flags) {
                // Only newly forbidding writes breaks existing writers; other flag changes are informational.
                const u32 ro = bits(FieldFlags::ReadOnly);
                const bool becameReadOnly = (bits(found->flags) & ro) != 0 && (bits(fld.flags) & ro) == 0;
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Modified, becameReadOnly,
                                                      "type:" + t.canonicalName + ".field:" + fld.name,
                                                      becameReadOnly ? "Field became read-only"
                                                                     : "Field flags changed"});
            }
        }
        for (const auto& fld : at.fields) {
            const auto found = std::find_if(t.fields.begin(), t.fields.end(),
                                            [&](const SchemaFieldSnapshot& x) { return x.name == fld.name; });
            if (found == t.fields.end()) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Added, false,
                                                      "type:" + t.canonicalName + ".field:" + fld.name,
                                                      "Field added"});
            }
        }

        // Methods
        for (const auto& m : t.methods) {
            const auto found = std::find_if(at.methods.begin(), at.methods.end(),
                                            [&](const SchemaMethodSnapshot& x) { return x.name == m.name; });
            if (found == at.methods.end()) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Removed, true,
                                                      "type:" + t.canonicalName + ".method:" + m.name,
                                                      "Method removed"});
            } else if (found->returnTypeId != m.returnTypeId || found->paramTypeIds != m.paramTypeIds) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Modified, true,
                                                      "type:" + t.canonicalName + ".method:" + m.name,
                                                      "Method signature changed"});
            } else if (found->flags != m.flags) {
                // Static / const changes alter the calling convention (instance required or mutability).
                const u32 callMask = bits(MethodFlags::Static) | bits(MethodFlags::Const);
                const bool callChanged = (bits(found->flags) & callMask) != (bits(m.flags) & callMask);
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Modified, callChanged,
                                                      "type:" + t.canonicalName + ".method:" + m.name,
                                                      callChanged ? "Method static/const qualifier changed"
                                                                  : "Method flags changed"});
            }
        }
        for (const auto& m : at.methods) {
            const auto found = std::find_if(t.methods.begin(), t.methods.end(),
                                            [&](const SchemaMethodSnapshot& x) { return x.name == m.name; });
            if (found == t.methods.end()) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Added, false,
                                                      "type:" + t.canonicalName + ".method:" + m.name,
                                                      "Method added"});
            }
        }

        // Signals
        for (const auto& s : t.signals) {
            const auto found = std::find_if(at.signals.begin(), at.signals.end(),
                                            [&](const SchemaSignalSnapshot& x) { return x.name == s.name; });
            if (found == at.signals.end()) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Removed, true,
                                                      "type:" + t.canonicalName + ".signal:" + s.name,
                                                      "Signal removed"});
            } else if (found->paramTypeIds != s.paramTypeIds) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Modified, true,
                                                      "type:" + t.canonicalName + ".signal:" + s.name,
                                                      "Signal signature changed"});
            }
        }
        for (const auto& s : at.signals) {
            const auto found = std::find_if(t.signals.begin(), t.signals.end(),
                                            [&](const SchemaSignalSnapshot& x) { return x.name == s.name; });
            if (found == t.signals.end()) {
                out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Added, false,
                                                      "type:" + t.canonicalName + ".signal:" + s.name,
                                                      "Signal added"});
            }
        }
    }
    for (const auto& t : after.types) {
        if (beforeTypes.find(t.canonicalName) == beforeTypes.end()) {
            out.entries.push_back(SchemaDiffEntry{SchemaDiffKind::Added, false, "type:" + t.canonicalName,
                                                  "Type added"});
        }
    }

    return out;
}

} // namespace cysigyr
