// CySigyr - MethodMeta.cpp
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/reflect/MethodMeta.h"

#include <memory>
#include <new>

namespace cysigyr {

#if CYSIGYR_WITH_SCRIPT_BINDINGS

usize MethodMeta::minArgCount() const noexcept {
    usize required = 0;
    for (usize i = 0; i < params.size(); ++i) {
        if (!params[i].hasDefault) {
            required = i + 1;
        }
    }
    return required;
}

cysokl::Result<Variant> MethodMeta::invoke(AnyMutView instance, cysokl::Span<const Variant> args) const noexcept {
    if (thunk == nullptr) {
        return cysokl::Status(cysokl::ErrorCode::NotSupported, "Method has no invocation thunk");
    }
    if (!isStatic()) {
        if (!instance.isValid()) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Null instance for non-static method");
        }
        // The thunk static_casts the raw pointer to the owner type: reject any other type (type confusion).
        // Inheritance is handled by TypeRegistry::invoke, which passes a view adjusted to the declaring type.
        if (ownerTypeId.isValid() && instance.typeId() != ownerTypeId) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Instance type does not own this method");
        }
    }
    const usize paramCount = params.size();
    if (args.size() > paramCount) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Too many arguments for method");
    }
    if (args.size() == paramCount) {
        return thunk(instance, args);
    }
    if (paramCount > kMaxParams) {
        return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Method exceeds kMaxParams");
    }
    for (usize i = args.size(); i < paramCount; ++i) {
        if (!params[i].hasDefault) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Missing required argument for method");
        }
    }

    // Fill missing trailing arguments from default values on the stack (zero heap allocation for SBO values).
    // Raw storage: only `paramCount` Variants are constructed (no zero-init of all kMaxParams slots).
    alignas(Variant) unsigned char storage[sizeof(Variant) * kMaxParams];
    Variant* filled = reinterpret_cast<Variant*>(storage);
    for (usize i = 0; i < args.size(); ++i) {
        ::new (static_cast<void*>(filled + i)) Variant(args[i]);
    }
    for (usize i = args.size(); i < paramCount; ++i) {
        ::new (static_cast<void*>(filled + i)) Variant(params[i].defaultValue);
    }
    filled = std::launder(filled);
    cysokl::Result<Variant> result = thunk(instance, cysokl::Span<const Variant>(filled, paramCount));
    std::destroy_n(filled, paramCount);
    return result;
}

cysokl::Result<Variant> MethodMeta::invokeConst(AnyView instance, cysokl::Span<const Variant> args) const noexcept {
    if (!isStatic() && !isConst()) {
        return cysokl::Status(cysokl::ErrorCode::PermissionDenied, "Cannot invoke non-const method on const view");
    }
    const AnyMutView mutView = AnyMutView::fromRaw(const_cast<void*>(instance.rawPtr()), instance.typeId());
    return invoke(mutView, args);
}

#endif // CYSIGYR_WITH_SCRIPT_BINDINGS

} // namespace cysigyr
