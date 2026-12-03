// CySigyr - SchemaExporter.h
// Deterministic .cysigyr.json schema exporter and structural schema diffing for code generators
// (.d.luau, .cs, Nodal node catalogs, documentation, migration checks).
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Config.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Version.h"
#include "cysigyr/reflect/TypeRegistry.h"

#include <string>
#include <vector>

namespace cysigyr {

struct SchemaExportOptions {
    bool prettyPrint = true;
    u32 indentSpaces = 2;
    ModuleId filterModule{}; ///< Invalid (0) exports all registered modules.
};

struct SchemaFieldSnapshot {
    std::string name;
    FieldId id{};
    TypeId typeId{};
    FieldFlags flags = FieldFlags::None;
    usize size = 0;
};

struct SchemaMethodSnapshot {
    std::string name;
    MethodId id{};
    TypeId returnTypeId{};
    MethodFlags flags = MethodFlags::None;
    std::vector<TypeId> paramTypeIds;
};

struct SchemaSignalSnapshot {
    std::string name;
    SignalId id{};
    std::vector<TypeId> paramTypeIds;
};

struct SchemaTypeSnapshot {
    TypeId id{};
    std::string canonicalName;
    usize size = 0;
    usize alignment = 0;
    std::vector<TypeId> baseTypeIds;
    std::vector<SchemaFieldSnapshot> fields;
    std::vector<SchemaMethodSnapshot> methods;
    std::vector<SchemaSignalSnapshot> signals;
};

struct SchemaEnumSnapshot {
    TypeId id{};
    std::string canonicalName;
    bool isBitFlags = false;
    std::vector<std::pair<std::string, i64>> entries;
};

struct SchemaSnapshot {
    u64 schemaHash = 0;
    std::vector<SchemaEnumSnapshot> enums;
    std::vector<SchemaTypeSnapshot> types;
};

enum class SchemaDiffKind : u8 {
    Added = 0,
    Removed,
    Modified,
};

struct SchemaDiffEntry {
    SchemaDiffKind kind = SchemaDiffKind::Modified;
    bool breaking = false;
    std::string path;   ///< e.g. "type:game.HealthComponent.field:hp"
    std::string detail; ///< Human-readable explanation of the change.
};

struct SchemaDiff {
    std::vector<SchemaDiffEntry> entries;

    [[nodiscard]] bool isEmpty() const noexcept { return entries.empty(); }
    [[nodiscard]] CYSIGYR_API bool hasBreakingChanges() const noexcept;
    [[nodiscard]] CYSIGYR_API std::string toJson(bool prettyPrint = true) const;
};

class SchemaExporter {
public:
    /// Exports the registry contents as deterministic RFC 8259 JSON (.cysigyr.json).
    /// Ordering is independent of registration order (types and enums sorted by canonicalName).
    [[nodiscard]] CYSIGYR_API static std::string exportJson(const TypeRegistry& registry,
                                                            const SchemaExportOptions& options = {});

    /// Computes a deterministic XXH64 hash of the canonical schema representation.
    [[nodiscard]] CYSIGYR_API static u64 computeSchemaHash(const TypeRegistry& registry,
                                                           ModuleId filterModule = ModuleId{});

    /// Captures a lightweight structural snapshot suitable for diffing across hot-reloads or versions.
    [[nodiscard]] CYSIGYR_API static SchemaSnapshot captureSnapshot(const TypeRegistry& registry,
                                                                    ModuleId filterModule = ModuleId{});

    /// Computes a deterministic diff between `before` and `after`, flagging breaking ABI/wire changes.
    [[nodiscard]] CYSIGYR_API static SchemaDiff diff(const SchemaSnapshot& before, const SchemaSnapshot& after);
};

} // namespace cysigyr
