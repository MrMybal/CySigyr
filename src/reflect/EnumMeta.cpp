// CySigyr - EnumMeta.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/reflect/EnumMeta.h"

#include <charconv>

namespace cysigyr {

namespace {

[[nodiscard]] std::string_view trimSpaces(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) {
        sv.remove_suffix(1);
    }
    return sv;
}

/// The 64 bits of an enumerator name or of a whole decimal number (i64, or u64 above it): what formatValue writes.
[[nodiscard]] std::optional<u64> parseToken(const EnumMeta& meta, std::string_view token) noexcept {
    if (const EnumEntry* entry = meta.findByName(token)) {
        return static_cast<u64>(entry->value);
    }
    const char* const end = token.data() + token.size();
    i64 number = 0;
    if (const auto [stop, error] = std::from_chars(token.data(), end, number); error == std::errc{} && stop == end) {
        return static_cast<u64>(number);
    }
    u64 bits = 0;
    if (const auto [stop, error] = std::from_chars(token.data(), end, bits); error == std::errc{} && stop == end) {
        return bits;
    }
    return std::nullopt;
}

/// Whether an enum of this size and underlying type can hold `value` (EnumEntry::value: sign-extended when signed).
[[nodiscard]] bool holds(const EnumMeta& meta, i64 value) noexcept {
    if (meta.size == 0 || meta.size >= sizeof(i64)) { // 0: a description made by hand, without a size
        return true;
    }
    const TypeId underlying = meta.underlyingTypeId;
    const bool isUnsigned = underlying == TypeId::of<u8>() || underlying == TypeId::of<u16>() ||
                            underlying == TypeId::of<u32>() || underlying == TypeId::of<bool>();
    const u32 bits = static_cast<u32>(meta.size) * 8u;
    const i64 lowest = isUnsigned ? 0 : -(i64{1} << (bits - 1));
    const i64 highest = (i64{1} << (isUnsigned ? bits : bits - 1)) - 1;
    return value >= lowest && value <= highest;
}

} // namespace

const EnumEntry* EnumMeta::findByName(std::string_view name) const noexcept {
    for (const EnumEntry& entry : entries) {
        if (entry.name == name) {
            return &entry;
        }
    }
    return nullptr;
}

const EnumEntry* EnumMeta::findByValue(i64 value) const noexcept {
    for (const EnumEntry& entry : entries) {
        if (entry.value == value) {
            return &entry;
        }
    }
    return nullptr;
}

std::optional<std::string_view> EnumMeta::toString(i64 value) const noexcept {
    if (const EnumEntry* entry = findByValue(value)) {
        return std::string_view(entry->name);
    }
    return std::nullopt;
}

std::string EnumMeta::formatValue(i64 value) const {
    if (!isBitFlags) {
        if (const EnumEntry* exact = findByValue(value)) {
            return exact->name;
        }
        return std::to_string(value);
    }

    if (value == 0) {
        if (const EnumEntry* zeroEntry = findByValue(0)) {
            return zeroEntry->name;
        }
        return "0";
    }

    std::string result;
    u64 remaining = static_cast<u64>(value);
    for (const EnumEntry& entry : entries) {
        const u64 bits = static_cast<u64>(entry.value);
        if (bits != 0 && (remaining & bits) == bits) {
            if (!result.empty()) {
                result += " | ";
            }
            result += entry.name;
            remaining &= ~bits;
        }
    }
    if (result.empty()) {
        return std::to_string(value);
    }
    if (remaining != 0) {
        result += " | ";
        result += std::to_string(remaining);
    }
    return result;
}

std::optional<i64> EnumMeta::fromString(std::string_view text) const noexcept {
    const std::string_view trimmed = trimSpaces(text);
    if (trimmed.empty()) {
        return std::nullopt;
    }

    if (const EnumEntry* exact = findByName(trimmed)) {
        return exact->value;
    }

    if (!isBitFlags) {
        const auto number = parseToken(*this, trimmed);
        const EnumEntry* entry = number ? findByValue(static_cast<i64>(*number)) : nullptr;
        return entry != nullptr ? std::optional<i64>(entry->value) : std::nullopt;
    }

    u64 combined = 0;
    for (usize start = 0;;) {
        const usize pipe = trimmed.find('|', start);
        const std::string_view token =
            trimSpaces(pipe == std::string_view::npos ? trimmed.substr(start) : trimmed.substr(start, pipe - start));
        const auto bits = parseToken(*this, token);
        if (!bits) { // an empty token too
            return std::nullopt;
        }
        combined |= *bits;
        if (pipe == std::string_view::npos) {
            const i64 value = static_cast<i64>(combined);
            return holds(*this, value) ? std::optional<i64>(value) : std::nullopt;
        }
        start = pipe + 1;
    }
}

bool EnumMeta::isValidValue(i64 value) const noexcept {
    if (findByValue(value) != nullptr) {
        return true;
    }
    if (!isBitFlags) {
        return false;
    }
    u64 allKnownBits = 0;
    for (const EnumEntry& entry : entries) {
        allKnownBits |= static_cast<u64>(entry.value);
    }
    return (static_cast<u64>(value) & ~allKnownBits) == 0;
}

} // namespace cysigyr
