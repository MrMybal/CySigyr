// CySigyr - Attributes.h
// Reflection flags (FieldFlags, MethodFlags, SignalFlags, TypeFlags), EditorMeta,
// SerializationMeta, and lightweight AttributeSet metadata containers.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Types.h"
#include "cysokl/containers/SmallVector.h"
#include "cysokl/types/BitFlags.h"

#include <string_view>

namespace cysigyr {

// ---------------------------------------------------------------------------------------------------
// Reflection BitFlags
// ---------------------------------------------------------------------------------------------------

enum class TypeFlags : u32 {
    None = 0,
    Abstract = 1u << 0,
    Scriptable = 1u << 1,
    Component = 1u << 2,
    Asset = 1u << 3,
    Pod = 1u << 4,
    Enum = 1u << 5,
    BitFlags = 1u << 6,
    Hidden = 1u << 7,
};
CY_ENABLE_BITFLAGS(TypeFlags);

enum class FieldFlags : u32 {
    None = 0,
    EditAnywhere = 1u << 0,
    VisibleAnywhere = 1u << 1,
    ReadOnly = 1u << 2,
    ScriptReadOnly = 1u << 3,
    ScriptReadWrite = 1u << 4,
    Replicated = 1u << 5,
    Transient = 1u << 6,
    SaveGame = 1u << 7,
    Hidden = 1u << 8,
    Deprecated = 1u << 9,
};
CY_ENABLE_BITFLAGS(FieldFlags);

enum class MethodFlags : u32 {
    None = 0,
    ScriptCallable = 1u << 0,
    Pure = 1u << 1,
    Const = 1u << 2,
    Static = 1u << 3,
    ServerRpc = 1u << 4,
    ClientRpc = 1u << 5,
    MulticastRpc = 1u << 6,
    EditorCallable = 1u << 7,
    Deprecated = 1u << 8,
};
CY_ENABLE_BITFLAGS(MethodFlags);

enum class SignalFlags : u32 {
    None = 0,
    ScriptBindable = 1u << 0,
    EditorVisible = 1u << 1,
    Deferred = 1u << 2,
};
CY_ENABLE_BITFLAGS(SignalFlags);

// ---------------------------------------------------------------------------------------------------
// Editor Metadata (stripped completely when CYSIGYR_WITH_EDITOR_META == 0)
// ---------------------------------------------------------------------------------------------------

struct EmptyEditorMetaTag {};

struct EditorMeta {
    const char* category = "";
    const char* tooltip = "";
    const char* displayName = "";
    f64 minValue = 0.0;
    f64 maxValue = 0.0;
    f64 step = 0.0;
    bool hasRange = false;

    [[nodiscard]] constexpr bool empty() const noexcept {
        return (category == nullptr || category[0] == '\0') && (tooltip == nullptr || tooltip[0] == '\0') &&
               (displayName == nullptr || displayName[0] == '\0') && !hasRange;
    }
};

[[nodiscard]] constexpr EditorMeta makeEditorMeta(const char* category) noexcept {
    EditorMeta m{};
    m.category = category != nullptr ? category : "";
    return m;
}

[[nodiscard]] constexpr EditorMeta makeEditorMeta(const char* category, const char* tooltip) noexcept {
    EditorMeta m{};
    m.category = category != nullptr ? category : "";
    m.tooltip = tooltip != nullptr ? tooltip : "";
    return m;
}

[[nodiscard]] constexpr EditorMeta makeEditorMeta(const char* category, const char* tooltip, f64 minVal,
                                                  f64 maxVal) noexcept {
    EditorMeta m{};
    m.category = category != nullptr ? category : "";
    m.tooltip = tooltip != nullptr ? tooltip : "";
    m.minValue = minVal;
    m.maxValue = maxVal;
    m.hasRange = true;
    return m;
}

[[nodiscard]] constexpr EditorMeta makeEditorMeta(const char* category, const char* tooltip, f64 minVal, f64 maxVal,
                                                  f64 step) noexcept {
    EditorMeta m{};
    m.category = category != nullptr ? category : "";
    m.tooltip = tooltip != nullptr ? tooltip : "";
    m.minValue = minVal;
    m.maxValue = maxVal;
    m.step = step;
    m.hasRange = true;
    return m;
}

[[nodiscard]] constexpr EditorMeta makeEditorMeta(const char* category, const char* tooltip, const char* displayName,
                                                  f64 minVal, f64 maxVal, f64 step = 0.0) noexcept {
    EditorMeta m{};
    m.category = category != nullptr ? category : "";
    m.tooltip = tooltip != nullptr ? tooltip : "";
    m.displayName = displayName != nullptr ? displayName : "";
    m.minValue = minVal;
    m.maxValue = maxVal;
    m.step = step;
    m.hasRange = true;
    return m;
}

// ---------------------------------------------------------------------------------------------------
// Serialization Metadata (stripped when CYSIGYR_WITH_SERIALIZATION_META == 0)
// ---------------------------------------------------------------------------------------------------

struct EmptySerializationMetaTag {};

struct SerializationMeta {
    u32 version = 1;
    u32 deprecatedVersion = 0;
    bool required = false;
};

[[nodiscard]] constexpr SerializationMeta makeSerializationMeta(u32 version, u32 deprecatedVersion = 0,
                                                                bool required = false) noexcept {
    return SerializationMeta{version, deprecatedVersion, required};
}

// ---------------------------------------------------------------------------------------------------
// Key/Value AttributeSet (non-owning static string literals; small-buffer inline up to 4 entries)
// ---------------------------------------------------------------------------------------------------

struct AttributeEntry {
    std::string_view key;
    std::string_view value;

    friend constexpr bool operator==(const AttributeEntry&, const AttributeEntry&) noexcept = default;
};

class AttributeSet {
public:
    void set(std::string_view key, std::string_view value = {}) {
        for (AttributeEntry& entry : entries_) {
            if (entry.key == key) {
                entry.value = value;
                return;
            }
        }
        entries_.push_back(AttributeEntry{key, value});
    }

    [[nodiscard]] bool has(std::string_view key) const noexcept { return find(key) != nullptr; }

    [[nodiscard]] const AttributeEntry* find(std::string_view key) const noexcept {
        for (const AttributeEntry& entry : entries_) {
            if (entry.key == key) {
                return &entry;
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::string_view get(std::string_view key, std::string_view fallback = {}) const noexcept {
        if (const AttributeEntry* entry = find(key)) {
            return entry->value;
        }
        return fallback;
    }

    [[nodiscard]] usize size() const noexcept { return entries_.size(); }
    [[nodiscard]] bool empty() const noexcept { return entries_.empty(); }
    [[nodiscard]] const AttributeEntry* data() const noexcept { return entries_.data(); }
    [[nodiscard]] const AttributeEntry* begin() const noexcept { return entries_.begin(); }
    [[nodiscard]] const AttributeEntry* end() const noexcept { return entries_.end(); }

    void clear() noexcept { entries_.clear(); }

private:
    cysokl::SmallVector<AttributeEntry, 4> entries_;
};

} // namespace cysigyr
