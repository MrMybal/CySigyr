// CySigyr - MethodMeta.h
// Runtime method metadata: signature, parameter names & defaults, flags, and zero-alloc thunk invoke().
// Stripped completely when CYSIGYR_WITH_SCRIPT_BINDINGS == 0.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/Config.h"
#include "cysigyr/core/AnyView.h"
#include "cysigyr/core/Attributes.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Variant.h"
#include "cysigyr/core/Version.h"
#include "cysokl/containers/SmallVector.h"
#include "cysokl/containers/Span.h"
#include "cysokl/types/Status.h"

#include <string>

namespace cysigyr {

#if CYSIGYR_WITH_SCRIPT_BINDINGS

struct ParamMeta {
    std::string name;
    TypeId typeId{};
    bool hasDefault = false;
    Variant defaultValue{};
    /// Signature of a ScriptFunction<R(Args...)> parameter (typeId is then cysigyr.Callable), nullptr otherwise.
    /// Static storage.
    const CallableSignature* callable = nullptr;
};

struct MethodMeta {
    static constexpr usize kMaxParams = 16;

    using ThunkFn = cysokl::Result<Variant> (*)(AnyMutView instance, cysokl::Span<const Variant> args) noexcept;

    std::string name;
    u64 nameHash = 0; ///< XXH64 of `name` (filled by TypeRegistry::registerType) for integer-compare lookups.
    MethodId id{};
    TypeId ownerTypeId{};
    TypeId returnTypeId{};
    MethodFlags flags = MethodFlags::None;
    cysokl::SmallVector<ParamMeta, 8> params;
    ThunkFn thunk = nullptr;
    /// Signature of a ScriptFunction<R(Args...)> return type, nullptr otherwise. Static storage.
    const CallableSignature* returnCallable = nullptr;
    ScriptAttributeSet scriptAttributes{}; ///< Script-facing attributes (script.name, deprecated, ...).

#if CYSIGYR_WITH_EDITOR_META
    EditorMeta editor{};
    AttributeSet attributes{};
#endif

    [[nodiscard]] bool isStatic() const noexcept { return cysokl::hasAny(flags, MethodFlags::Static); }
    [[nodiscard]] bool isConst() const noexcept { return cysokl::hasAny(flags, MethodFlags::Const); }

    /// Minimum number of arguments required (parameters without default values).
    [[nodiscard]] CYSIGYR_API usize minArgCount() const noexcept;

    /// Invokes this method on `instance` (ignored if static), filling trailing default parameters on the stack (0 alloc).
    [[nodiscard]] CYSIGYR_API cysokl::Result<Variant> invoke(AnyMutView instance,
                                                             cysokl::Span<const Variant> args = {}) const noexcept;

    /// Invokes a const or static method using a read-only AnyView.
    [[nodiscard]] CYSIGYR_API cysokl::Result<Variant> invokeConst(AnyView instance,
                                                                  cysokl::Span<const Variant> args = {}) const noexcept;
};

#endif // CYSIGYR_WITH_SCRIPT_BINDINGS

} // namespace cysigyr
