// CySigyr - EnumMeta.h
// Runtime enum metadata (values, names, bitflags, toString/fromString).
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Config.h"
#include "cysigyr/core/Attributes.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Version.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cysigyr {

struct EnumEntry {
    std::string name;
    i64 value = 0;
#if CYSIGYR_WITH_EDITOR_META
    EditorMeta editor{};
#endif
};

struct EnumMeta {
    TypeId id{};
    ModuleId moduleId = kDefaultModuleId;
    std::string canonicalName;
    TypeId underlyingTypeId{};
    usize size = 0;
    usize alignment = 0;
    bool isBitFlags = false;
    TypeFlags flags = TypeFlags::Enum;
    std::vector<EnumEntry> entries;
#if CYSIGYR_WITH_EDITOR_META
    EditorMeta editor{};
    AttributeSet attributes{};
#endif
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    ScriptAttributeSet scriptAttributes{}; ///< Script-facing attributes (script.name, script.library, ...).
#endif

    [[nodiscard]] CYSIGYR_API const EnumEntry* findByName(std::string_view name) const noexcept;
    [[nodiscard]] CYSIGYR_API const EnumEntry* findByValue(i64 value) const noexcept;

    /// Returns the exact name for a single enumerator value, or std::nullopt if not found.
    [[nodiscard]] CYSIGYR_API std::optional<std::string_view> toString(i64 value) const noexcept;

    /// Formats either a single value or a pipe-separated bitflag combination ("A | B").
    [[nodiscard]] CYSIGYR_API std::string formatValue(i64 value) const;

    /// Parses either a single enumerator name or a pipe-separated bitflag string ("A | B").
    [[nodiscard]] CYSIGYR_API std::optional<i64> fromString(std::string_view text) const noexcept;

    [[nodiscard]] CYSIGYR_API bool isValidValue(i64 value) const noexcept;
};

} // namespace cysigyr
