// CySigyr - EnumMeta.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/reflect/EnumMeta.h"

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
        return std::nullopt;
    }

    u64 combined = 0;
    usize start = 0;
    bool foundAny = false;
    while (start <= trimmed.size()) {
        const usize pipe = trimmed.find('|', start);
        const std::string_view token =
            trimSpaces(pipe == std::string_view::npos ? trimmed.substr(start) : trimmed.substr(start, pipe - start));
        if (token.empty()) {
            return std::nullopt;
        }
        const EnumEntry* entry = findByName(token);
        if (entry == nullptr) {
            return std::nullopt;
        }
        combined |= static_cast<u64>(entry->value);
        foundAny = true;
        if (pipe == std::string_view::npos) {
            break;
        }
        start = pipe + 1;
    }
    return foundAny ? std::optional<i64>(static_cast<i64>(combined)) : std::nullopt;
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
