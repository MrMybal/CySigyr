// CySigyr - Attributes.h
// Reflection flags (FieldFlags, MethodFlags, SignalFlags, TypeFlags), EditorMeta,
// SerializationMeta, and lightweight AttributeSet metadata containers.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Types.h"
#include "cysokl/containers/SmallVector.h"
#include "cysokl/types/BitFlags.h"

#include <memory>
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
    /// A static-only holder of functions exposed to scripts as a library (`math.lerp`), never instantiated by
    /// scripts: the cheap way to bind free functions (static methods of an empty struct).
    Namespace = 1u << 8,
    /// Synthetic container type (cysokl::Vector<T>): TypeMeta::sequence is set.
    Sequence = 1u << 9,
    /// Synthetic container type (cysokl::HashMap<K, V>): TypeMeta::map is set.
    Map = 1u << 10,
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

// ---------------------------------------------------------------------------------------------------
// Script attributes (CYSIGYR_WITH_SCRIPT_BINDINGS): metadata for script runtimes and binding generators, kept
// apart from the editor AttributeSet so that Shipping builds with script bindings but without editor metadata
// still have them. Pointer-sized until the first attribute is set (most members have none).
// ---------------------------------------------------------------------------------------------------

/// Well-known script attribute keys. Runtimes may define their own ("luau.inline", "cs.namespace", ...): use a
/// runtime prefix for those.
namespace script_attr {
inline constexpr std::string_view kName = "script.name";       ///< Name exposed to scripts instead of the C++ one.
inline constexpr std::string_view kLibrary = "script.library"; ///< Library / module the member is exposed in.
inline constexpr std::string_view kHidden = "script.hidden";   ///< Not exposed to scripts at all.
inline constexpr std::string_view kDeprecated = "deprecated";  ///< Value: deprecation message (may be empty).
inline constexpr std::string_view kDeprecatedSince = "deprecated.since";             ///< Value: version.
inline constexpr std::string_view kDeprecatedReplacement = "deprecated.replacement"; ///< Value: replacement name.
} // namespace script_attr

class ScriptAttributeSet {
public:
    ScriptAttributeSet() noexcept = default;
    ScriptAttributeSet(const ScriptAttributeSet& other)
        : set_(other.set_ != nullptr ? std::make_unique<AttributeSet>(*other.set_) : nullptr) {}
    ScriptAttributeSet(ScriptAttributeSet&&) noexcept = default;
    ScriptAttributeSet& operator=(const ScriptAttributeSet& other) {
        if (this != &other) {
            set_ = other.set_ != nullptr ? std::make_unique<AttributeSet>(*other.set_) : nullptr;
        }
        return *this;
    }
    ScriptAttributeSet& operator=(ScriptAttributeSet&&) noexcept = default;
    ~ScriptAttributeSet() = default;

    /// Keys and values must have static storage duration (string literals), like AttributeSet.
    void set(std::string_view key, std::string_view value = {}) {
        if (set_ == nullptr) {
            set_ = std::make_unique<AttributeSet>();
        }
        set_->set(key, value);
    }

    [[nodiscard]] bool has(std::string_view key) const noexcept { return find(key) != nullptr; }
    [[nodiscard]] const AttributeEntry* find(std::string_view key) const noexcept {
        return set_ != nullptr ? set_->find(key) : nullptr;
    }
    [[nodiscard]] std::string_view get(std::string_view key, std::string_view fallback = {}) const noexcept {
        return set_ != nullptr ? set_->get(key, fallback) : fallback;
    }
    [[nodiscard]] usize size() const noexcept { return set_ != nullptr ? set_->size() : 0; }
    [[nodiscard]] bool empty() const noexcept { return set_ == nullptr || set_->empty(); }
    [[nodiscard]] const AttributeEntry* begin() const noexcept { return set_ != nullptr ? set_->begin() : nullptr; }
    [[nodiscard]] const AttributeEntry* end() const noexcept { return set_ != nullptr ? set_->end() : nullptr; }
    void clear() noexcept { set_.reset(); }

    /// The script name of a member: script.name when set, else `cppName`.
    [[nodiscard]] std::string_view scriptName(std::string_view cppName) const noexcept { return get(script_attr::kName, cppName); }
    [[nodiscard]] bool isHidden() const noexcept { return has(script_attr::kHidden); }
    [[nodiscard]] bool isDeprecated() const noexcept { return has(script_attr::kDeprecated); }

private:
    std::unique_ptr<AttributeSet> set_;
};

static_assert(sizeof(ScriptAttributeSet) == sizeof(void*), "ScriptAttributeSet is pointer-sized until used");

} // namespace cysigyr
