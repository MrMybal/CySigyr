// CySigyr - TypeBuilder.h
// Fluent C++20 reflection DSL (TypeBuilder, EnumBuilder, ModuleRegistrationScope) and
// StaticTypeRegistrar backing CYSIGYR_REFLECT / CYSIGYR_REFLECT_ENUM.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/core/AnyView.h"
#include "cysigyr/core/ArgBinding.h"
#include "cysigyr/core/Attributes.h"
#include "cysigyr/core/Config.h"
#include "cysigyr/core/ScriptFunction.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Variant.h"
#include "cysigyr/reflect/EnumMeta.h"
#include "cysigyr/reflect/FieldMeta.h"
#include "cysigyr/reflect/MethodMeta.h"
#include "cysigyr/reflect/SignalMeta.h"
#include "cysigyr/reflect/TypeMeta.h"
#include "cysigyr/reflect/TypeRegistry.h"
#include "cysokl/containers/HashMap.h"
#include "cysokl/memory/AlignedAlloc.h"
#include "cysokl/types/Status.h"

#include <array>
#include <initializer_list>
#include <new>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

// Module of the current translation unit (also defined by Macros.h, which includes this header).
#ifndef CYSIGYR_DETAIL_CURRENT_MODULE_ID
#if defined(CYSIGYR_CURRENT_MODULE_NAME)
#define CYSIGYR_DETAIL_CURRENT_MODULE_ID() ::cysigyr::ModuleId::fromName(CYSIGYR_CURRENT_MODULE_NAME)
#else
#define CYSIGYR_DETAIL_CURRENT_MODULE_ID() ::cysigyr::kDefaultModuleId
#endif
#endif

namespace cysigyr {

namespace detail {

/// "cysokl.HashMap<" + key name + "," + value name + ">", built at compile time.
template <typename K, typename V>
struct HashMapTypeName {
    static constexpr std::string_view kPrefix{"cysokl.HashMap<"};
    static constexpr std::string_view kKey = canonicalTypeName<K>();
    static constexpr std::string_view kValue = canonicalTypeName<V>();
    static constexpr usize kSize = kPrefix.size() + kKey.size() + 1 + kValue.size() + 1;

    static constexpr std::array<char, kSize> build() noexcept {
        std::array<char, kSize> out{};
        usize at = 0;
        for (const char c : kPrefix) {
            out[at++] = c;
        }
        for (const char c : kKey) {
            out[at++] = c;
        }
        out[at++] = ',';
        for (const char c : kValue) {
            out[at++] = c;
        }
        out[at] = '>';
        return out;
    }

    static constexpr std::array<char, kSize> kChars = build();
};

} // namespace detail

/// cysokl::HashMap<K, V> (default hasher, equality and allocator; key and value with canonical names) is named
/// "cysokl.HashMap<K,V>", e.g. "cysokl.HashMap<string,i32>".
template <typename K, typename V>
    requires(HasCanonicalTypeName<K> && HasCanonicalTypeName<V>)
struct TypeNameTrait<cysokl::HashMap<K, V>> {
    static constexpr bool kDefined = true;
    static constexpr std::string_view name{detail::HashMapTypeName<K, V>::kChars.data(),
                                           detail::HashMapTypeName<K, V>::kSize};
};

namespace detail {

// --- Member pointer traits ---------------------------------------------------------------------
template <typename T>
struct MemberFieldTraits;

template <typename ClassT, typename ValueT>
struct MemberFieldTraits<ValueT ClassT::*> {
    using Class = ClassT;
    using Value = ValueT;
};

template <typename T>
struct SignalMemberTraits {
    static constexpr bool kIsSignal = false;
};

template <typename ClassT, typename... Args>
struct SignalMemberTraits<Signal<Args...> ClassT::*> {
    static constexpr bool kIsSignal = true;
    using Class = ClassT;
    using ArgsTuple = std::tuple<Args...>;
    static constexpr usize kArity = sizeof...(Args);
};

template <typename T>
struct MethodTraits;

template <typename ClassT, typename RetT, typename... Args>
struct MethodTraits<RetT (ClassT::*)(Args...)> {
    using Class = ClassT;
    using Return = RetT;
    using ArgsTuple = std::tuple<Args...>;
    static constexpr bool kIsConst = false;
    static constexpr bool kIsStatic = false;
    static constexpr usize kArity = sizeof...(Args);
};

template <typename ClassT, typename RetT, typename... Args>
struct MethodTraits<RetT (ClassT::*)(Args...) noexcept> : MethodTraits<RetT (ClassT::*)(Args...)> {};

template <typename ClassT, typename RetT, typename... Args>
struct MethodTraits<RetT (ClassT::*)(Args...) const> {
    using Class = ClassT;
    using Return = RetT;
    using ArgsTuple = std::tuple<Args...>;
    static constexpr bool kIsConst = true;
    static constexpr bool kIsStatic = false;
    static constexpr usize kArity = sizeof...(Args);
};

template <typename ClassT, typename RetT, typename... Args>
struct MethodTraits<RetT (ClassT::*)(Args...) const noexcept> : MethodTraits<RetT (ClassT::*)(Args...) const> {};

template <typename RetT, typename... Args>
struct MethodTraits<RetT (*)(Args...)> {
    using Class = void;
    using Return = RetT;
    using ArgsTuple = std::tuple<Args...>;
    static constexpr bool kIsConst = false;
    static constexpr bool kIsStatic = true;
    static constexpr usize kArity = sizeof...(Args);
};

template <typename RetT, typename... Args>
struct MethodTraits<RetT (*)(Args...) noexcept> : MethodTraits<RetT (*)(Args...)> {};

/// Sequence fields (cysokl::Vector<T>): FieldMeta::sequence points at one constant SequenceOps per type.
template <typename V>
struct SequenceTraits {
    static constexpr bool kIsSequence = false;
};

template <typename T>
struct SequenceTraits<cysokl::SmallVector<T, 0, cysokl::GlobalAllocator>> {
    static constexpr bool kIsSequence = HasCanonicalTypeName<T>;
    using Element = T;
    using Sequence = cysokl::SmallVector<T, 0, cysokl::GlobalAllocator>;

    static usize size(const void* s) noexcept { return static_cast<const Sequence*>(s)->size(); }
    static void* element(void* s, usize i) noexcept {
        auto* v = static_cast<Sequence*>(s);
        return i < v->size() ? static_cast<void*>(v->data() + i) : nullptr;
    }
    static const void* constElement(const void* s, usize i) noexcept {
        const auto* v = static_cast<const Sequence*>(s);
        return i < v->size() ? static_cast<const void*>(v->data() + i) : nullptr;
    }
    static cysokl::Status resize(void* s, usize count) noexcept {
        try {
            static_cast<Sequence*>(s)->resize(count);
            return cysokl::Status::success();
        } catch (...) {
            return cysokl::Status(cysokl::ErrorCode::OutOfMemory, "Sequence resize failed");
        }
    }
};

template <typename V>
inline constexpr SequenceOps kSequenceOps{
    TypeId::of<typename SequenceTraits<V>::Element>(),
    &SequenceTraits<V>::size,
    &SequenceTraits<V>::element,
    &SequenceTraits<V>::constElement,
    std::is_default_constructible_v<typename SequenceTraits<V>::Element> ? &SequenceTraits<V>::resize : nullptr,
};

/// Map fields (cysokl::HashMap<K, V>): FieldMeta::map / TypeMeta::map point at one constant MapOps per type.
template <typename M>
struct MapTraits {
    static constexpr bool kIsMap = false;
};

template <typename K, typename V>
struct MapTraits<cysokl::HashMap<K, V>> {
    static constexpr bool kIsMap = HasCanonicalTypeName<K> && HasCanonicalTypeName<V>;
    using Key = K;
    using Value = V;
    using Map = cysokl::HashMap<K, V>;
    /// String keys are looked up from the Variant's string view: no K is built.
    static constexpr bool kStringKey = std::is_same_v<K, std::string> || std::is_same_v<K, cysokl::String>;

    template <typename MapT>
    static auto* lookup(MapT& map, const Variant& key) noexcept {
        if constexpr (kStringKey) {
            if (const auto sv = key.asStringView()) {
                return map.find(*sv);
            }
        }
        auto k = key.template extract<K>();
        return k.ok() ? map.find(k.value()) : nullptr;
    }

    static usize size(const void* m) noexcept { return static_cast<const Map*>(m)->size(); }
    static const void* find(const void* m, const Variant& key) noexcept {
        return lookup(*static_cast<const Map*>(m), key);
    }
    static void* findMut(void* m, const Variant& key) noexcept { return lookup(*static_cast<Map*>(m), key); }
    static cysokl::Status insertOrAssign(void* m, const Variant& key, const Variant& value) noexcept {
        auto k = key.template extract<K>();
        if (k.failed()) {
            return k.status();
        }
        auto v = value.template extract<V>();
        if (v.failed()) {
            return v.status();
        }
        static_cast<Map*>(m)->insertOrAssign(std::move(k).value(), std::move(v).value());
        return cysokl::Status::success();
    }
    static bool erase(void* m, const Variant& key) noexcept {
        auto& map = *static_cast<Map*>(m);
        if constexpr (kStringKey) {
            if (const auto sv = key.asStringView()) {
                return map.erase(*sv);
            }
        }
        auto k = key.template extract<K>();
        return k.ok() && map.erase(k.value());
    }
    static void clear(void* m) noexcept { static_cast<Map*>(m)->clear(); }
    static void forEach(const void* m, MapOps::ConstVisitor visitor) noexcept {
        for (const auto entry : *static_cast<const Map*>(m)) {
            if (!visitor(&entry.key, &entry.value)) {
                return;
            }
        }
    }
    static void forEachMut(void* m, MapOps::Visitor visitor) noexcept {
        for (auto entry : *static_cast<Map*>(m)) {
            if (!visitor(&entry.key, &entry.value)) {
                return;
            }
        }
    }
};

template <typename M>
[[nodiscard]] constexpr MapOps makeMapOps() noexcept {
    using Traits = MapTraits<M>;
    MapOps ops{};
    ops.keyTypeId = TypeId::of<typename Traits::Key>();
    ops.valueTypeId = TypeId::of<typename Traits::Value>();
    ops.size = &Traits::size;
    ops.find = &Traits::find;
    ops.findMut = &Traits::findMut;
    if constexpr (std::is_move_constructible_v<typename Traits::Key> &&
                  std::is_move_constructible_v<typename Traits::Value>) {
        ops.insertOrAssign = &Traits::insertOrAssign;
    }
    ops.erase = &Traits::erase;
    ops.clear = &Traits::clear;
    ops.forEach = &Traits::forEach;
    ops.forEachMut = &Traits::forEachMut;
    return ops;
}

template <typename M>
inline constexpr MapOps kMapOps = makeMapOps<M>();

/// Copy / move of an instance into a Variant tagged with a runtime TypeId (TypeMeta::boxing).
template <typename T>
struct BoxingTraits {
    static constexpr bool kInline = std::is_trivially_copyable_v<T> && sizeof(T) <= Variant::kInlinePodMax &&
                                    alignof(T) <= 8;

    static Variant copy(const void* instance, TypeId id) noexcept {
        const T& value = *static_cast<const T*>(instance);
        if constexpr (kInline) {
            return Variant::fromInlinePod(value, id);
        } else {
            return Variant::fromHeapObject(value, id);
        }
    }

    static Variant move(void* instance, TypeId id) noexcept {
        T& value = *static_cast<T*>(instance);
        if constexpr (kInline) {
            return Variant::fromInlinePod(value, id);
        } else {
            return Variant::fromHeapObjectMoved(std::move(value), id);
        }
    }
};

template <typename T>
[[nodiscard]] constexpr BoxingOps makeBoxingOps() noexcept {
    BoxingOps ops{};
    // A HeapObject box clones by copy: boxing needs a copyable type.
    if constexpr (!std::is_abstract_v<T> && std::is_copy_constructible_v<T>) {
        ops.copy = &BoxingTraits<T>::copy;
        if constexpr (std::is_nothrow_move_constructible_v<T>) {
            ops.move = &BoxingTraits<T>::move;
        }
    }
    return ops;
}

template <typename T>
inline constexpr BoxingOps kBoxingOps = makeBoxingOps<T>();

template <typename T>
inline constexpr bool kIsReflectedContainer =
    SequenceTraits<std::remove_cv_t<T>>::kIsSequence || MapTraits<std::remove_cv_t<T>>::kIsMap;

/// True when BaseT is an unambiguous, NON-virtual base of DerivedT (a static_cast downcast is ill-formed
/// for virtual and ambiguous bases). A virtual base has no fixed offset, so it cannot be reflected.
template <typename DerivedT, typename BaseT>
concept NonVirtualBaseOf = std::is_base_of_v<BaseT, DerivedT> && requires(BaseT* b) { static_cast<DerivedT*>(b); };

/// Derived -> base pointer delta, computed on the TypeBuilder prototype when one exists.
template <typename DerivedT, typename BaseT>
[[nodiscard]] isize baseOffset(const DerivedT* prototype) noexcept {
    static_assert(NonVirtualBaseOf<DerivedT, BaseT>,
                  "CySigyr: base<B>() requires an unambiguous non-virtual base class (virtual bases have no fixed offset)");
    if (prototype != nullptr) {
        const BaseT* b = prototype;
        return reinterpret_cast<const byte*>(b) - reinterpret_cast<const byte*>(prototype);
    }
    // No prototype (T not default-constructible): for a non-virtual base the derived->base conversion is a pure
    // constant pointer adjustment that never reads the object, so it can be evaluated on suitably aligned storage.
    alignas(DerivedT) static const byte storage[sizeof(DerivedT)]{};
    const auto* d = reinterpret_cast<const DerivedT*>(storage);
    const BaseT* b = d;
    return reinterpret_cast<const byte*>(b) - reinterpret_cast<const byte*>(d);
}

template <typename T>
TypeFactoryOps makeFactoryOps() noexcept {
    TypeFactoryOps ops{};
    if constexpr (!std::is_abstract_v<T> && std::is_default_constructible_v<T>) {
        ops.create = []() noexcept -> void* {
            constexpr usize kAlign = alignof(T) > alignof(std::max_align_t) ? alignof(T) : alignof(std::max_align_t);
            void* mem = cysokl::alignedAlloc(sizeof(T), kAlign);
            if (mem == nullptr) {
                return nullptr;
            }
            return new (mem) T();
        };
        ops.destroy = [](void* ptr) noexcept {
            if (ptr != nullptr) {
                static_cast<T*>(ptr)->~T();
                cysokl::alignedFree(ptr);
            }
        };
        ops.constructInPlace = [](void* mem) noexcept {
            if (mem != nullptr) {
                new (mem) T();
            }
        };
        ops.destructInPlace = [](void* ptr) noexcept {
            if (ptr != nullptr) {
                static_cast<T*>(ptr)->~T();
            }
        };
    }
    if constexpr (!std::is_abstract_v<T> && std::is_copy_constructible_v<T>) {
        ops.copyInPlace = [](void* dst, const void* src) noexcept {
            if (dst != nullptr && src != nullptr) {
                new (dst) T(*static_cast<const T*>(src));
            }
        };
    }
    return ops;
}

// --- Synthetic container types ---------------------------------------------------------------------
// Every cysokl::Vector<T> / cysokl::HashMap<K, V> used as a field, a method parameter or a return type gets a
// TypeMeta of its own (TypeFlags::Sequence / TypeFlags::Map), so that a runtime can find the container's
// operations from its TypeId alone. Each module that uses such a type holds one static declaration for it
// (StaticContainerRegistrar<C, module>), registered like a CYSIGYR_REFLECT: the first module (lowest module id)
// wins, the others are refused silently (no failure record) and take over when it unloads.

template <typename C>
[[nodiscard]] TypeMeta makeContainerTypeMeta(std::string_view canonicalName, ModuleId moduleId) {
    TypeMeta meta{};
    meta.canonicalName = std::string(canonicalName);
    meta.id = TypeId::fromName(canonicalName);
    meta.moduleId = moduleId;
    meta.size = sizeof(C);
    meta.alignment = alignof(C);
    meta.isTriviallyCopyable = std::is_trivially_copyable_v<C>;
    meta.isTriviallyDestructible = std::is_trivially_destructible_v<C>;
    meta.factory = makeFactoryOps<C>();
    meta.boxing = &kBoxingOps<C>;
    if constexpr (SequenceTraits<C>::kIsSequence) {
        meta.sequence = &kSequenceOps<C>;
        meta.flags |= TypeFlags::Sequence;
    } else {
        meta.map = &kMapOps<C>;
        meta.flags |= TypeFlags::Map;
    }
    return meta;
}

template <typename C, u64 ModuleHash>
struct StaticContainerRegistrar final : StaticDeclaration {
    StaticContainerRegistrar() noexcept {
        apply = &applyTo;
        canonicalName = canonicalTypeName<C>();
        moduleId = ModuleId::fromValue(ModuleHash);
        typeId = TypeId::of<C>();
        isEnum = false;
        linkStaticDeclaration(*this);
    }

    ~StaticContainerRegistrar() { unlinkStaticDeclaration(*this); }

    StaticContainerRegistrar(const StaticContainerRegistrar&) = delete;
    StaticContainerRegistrar& operator=(const StaticContainerRegistrar&) = delete;

    static StaticContainerRegistrar instance;

private:
    static cysokl::Status applyTo(StaticDeclaration& self, TypeRegistry& registry) {
        const cysokl::Status status =
            registry.registerType(makeContainerTypeMeta<C>(self.canonicalName, self.moduleId));
        // Another module already provides this container type: expected, not a failure worth reporting.
        if (!status.ok() && status.code() != cysokl::ErrorCode::AlreadyExists) {
            registry.recordStaticRegistrationFailure(self.canonicalName, status);
        }
        return status;
    }
};

template <typename C, u64 ModuleHash>
StaticContainerRegistrar<C, ModuleHash> StaticContainerRegistrar<C, ModuleHash>::instance{};

/// Makes the module declare the container type of `T` (and of its elements, keys and values), if it is one.
template <typename T, u64 ModuleHash>
void declareContainer() noexcept {
    using Bare = std::remove_cvref_t<T>;
    if constexpr (SequenceTraits<Bare>::kIsSequence) {
        static_cast<void>(&StaticContainerRegistrar<Bare, ModuleHash>::instance);
        declareContainer<typename SequenceTraits<Bare>::Element, ModuleHash>();
    } else if constexpr (MapTraits<Bare>::kIsMap) {
        static_cast<void>(&StaticContainerRegistrar<Bare, ModuleHash>::instance);
        declareContainer<typename MapTraits<Bare>::Key, ModuleHash>();
        declareContainer<typename MapTraits<Bare>::Value, ModuleHash>();
    }
}

/// Module of the translation unit (CYSIGYR_CURRENT_MODULE_NAME), for the container declarations made by the builder.
/// Internal linkage, and passed on as a defaulted template argument of the builder member templates: translation
/// units of different modules get different specializations, which the linker never merges.
static constexpr u64 kCurrentModuleHash = CYSIGYR_DETAIL_CURRENT_MODULE_ID().value();

#if CYSIGYR_WITH_SCRIPT_BINDINGS

template <typename TupleT, u64 ModuleHash, usize... I>
void populateParams(cysokl::SmallVector<ParamMeta, 8>& out, std::initializer_list<std::string_view> names,
                    std::index_sequence<I...>) {
    const std::string_view* namePtr = names.begin();
    const usize nameCount = names.size();
    [[maybe_unused]] auto pushOne = [&](usize idx, TypeId tid, const CallableSignature* callable) {
        ParamMeta p{};
        if (idx < nameCount && !namePtr[idx].empty()) {
            p.name = std::string(namePtr[idx]);
        } else {
            p.name = "arg" + std::to_string(idx);
        }
        p.typeId = tid;
        p.callable = callable;
        out.push_back(std::move(p));
    };
    (pushOne(I, TypeId::of<std::remove_cvref_t<std::tuple_element_t<I, TupleT>>>(),
             callableSignatureOf<std::tuple_element_t<I, TupleT>>()),
     ...);
    (declareContainer<std::tuple_element_t<I, TupleT>, ModuleHash>(), ...);
}

// A method may fail: one that returns cysokl::Status or cysokl::Result<T> gives its caller nothing or a T, and its
// failure is the failure of the call, which a script language raises as an error of the script. This is how a host
// function refuses what a script asks of it.
template <typename R>
struct MethodReturnTraits {
    using Value = R;
    static constexpr bool kFallible = false;
};
template <>
struct MethodReturnTraits<cysokl::Status> {
    using Value = void;
    static constexpr bool kFallible = true;
};
template <typename T>
struct MethodReturnTraits<cysokl::Result<T>> {
    using Value = T;
    static constexpr bool kFallible = true;
};

/// What a method returned, as the thunk gives it back: its value, nothing, or its failure.
template <typename R>
cysokl::Result<Variant> methodReturned(R&& returned) noexcept {
    using Bare = std::remove_cvref_t<R>;
    if constexpr (std::is_same_v<Bare, cysokl::Status>) {
        if (returned.failed()) {
            return cysokl::Status(returned);
        }
        return Variant::makeVoid();
    } else if constexpr (MethodReturnTraits<Bare>::kFallible) {
        if (!returned.ok()) {
            return returned.status();
        }
        if constexpr (std::is_void_v<typename MethodReturnTraits<Bare>::Value>) {
            return Variant::makeVoid();
        } else {
            return Variant::fromValue(std::forward<R>(returned).value());
        }
    } else {
        return Variant::fromValue(std::forward<R>(returned));
    }
}

template <auto MethodPtr, typename Traits, usize... I>
cysokl::Result<Variant> invokeMethodThunkImpl(AnyMutView instance,
                                              [[maybe_unused]] cysokl::Span<const Variant> args,
                                              std::index_sequence<I...>) noexcept {
    using TupleT = typename Traits::ArgsTuple;
    using RetT = typename Traits::Return;

    // `const T&` parameters of boxed types bind to the argument's payload or pointer target (no copy).
    BoundArgs<std::tuple_element_t<I, TupleT>...> bound;
    const cysokl::Status bindStatus = bound.bind(args);
    if (bindStatus.failed()) {
        return bindStatus;
    }

    if constexpr (Traits::kIsStatic) {
        if constexpr (std::is_void_v<RetT>) {
            MethodPtr(std::get<I>(bound.args()).get()...);
            return Variant::makeVoid();
        } else {
            return methodReturned(MethodPtr(std::get<I>(bound.args()).get()...));
        }
    } else {
        using ClassT = typename Traits::Class;
        if (!instance.isValid()) {
            return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Null instance for method call");
        }
        if constexpr (Traits::kIsConst) {
            const auto* obj = static_cast<const ClassT*>(instance.rawPtr());
            if constexpr (std::is_void_v<RetT>) {
                (obj->*MethodPtr)(std::get<I>(bound.args()).get()...);
                return Variant::makeVoid();
            } else {
                return methodReturned((obj->*MethodPtr)(std::get<I>(bound.args()).get()...));
            }
        } else {
            auto* obj = static_cast<ClassT*>(instance.rawPtr());
            if constexpr (std::is_void_v<RetT>) {
                (obj->*MethodPtr)(std::get<I>(bound.args()).get()...);
                return Variant::makeVoid();
            } else {
                return methodReturned((obj->*MethodPtr)(std::get<I>(bound.args()).get()...));
            }
        }
    }
}

template <auto MethodPtr>
MethodMeta::ThunkFn makeMethodThunk() noexcept {
    using Traits = MethodTraits<decltype(MethodPtr)>;
    return [](AnyMutView instance, cysokl::Span<const Variant> args) noexcept -> cysokl::Result<Variant> {
        return invokeMethodThunkImpl<MethodPtr, Traits>(instance, args, std::make_index_sequence<Traits::kArity>{});
    };
}

#endif // CYSIGYR_WITH_SCRIPT_BINDINGS

} // namespace detail

// ---------------------------------------------------------------------------------------------------
// FieldBuilder
// ---------------------------------------------------------------------------------------------------
class FieldBuilder {
public:
    explicit FieldBuilder(FieldMeta& field) noexcept : field_(field) {}

    FieldBuilder& flags(FieldFlags f) noexcept {
        field_.flags |= f;
        return *this;
    }

    FieldBuilder& defaultValue(Variant v) noexcept {
        field_.defaultValue = std::move(v);
        return *this;
    }

    FieldBuilder& editor([[maybe_unused]] const EditorMeta& meta) noexcept {
#if CYSIGYR_WITH_EDITOR_META
        field_.editor = meta;
#endif
        return *this;
    }

    constexpr FieldBuilder& editor(EmptyEditorMetaTag) noexcept { return *this; }

    FieldBuilder& serialization([[maybe_unused]] const SerializationMeta& meta) noexcept {
#if CYSIGYR_WITH_SERIALIZATION_META
        field_.serialization = meta;
#endif
        return *this;
    }

    constexpr FieldBuilder& serialization(EmptySerializationMetaTag) noexcept { return *this; }

    FieldBuilder& attribute([[maybe_unused]] std::string_view key, [[maybe_unused]] std::string_view value = {}) {
#if CYSIGYR_WITH_EDITOR_META
        field_.attributes.set(key, value);
#endif
        return *this;
    }

    /// Script-facing attribute (script.name, script.hidden, deprecated, ...; see script_attr). Key and value must
    /// be string literals. No-op when CYSIGYR_WITH_SCRIPT_BINDINGS == 0.
    FieldBuilder& scriptAttribute([[maybe_unused]] std::string_view key, [[maybe_unused]] std::string_view value = {}) {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        field_.scriptAttributes.set(key, value);
#endif
        return *this;
    }

private:
    FieldMeta& field_;
};

#if CYSIGYR_WITH_SCRIPT_BINDINGS
// ---------------------------------------------------------------------------------------------------
// MethodBuilder & SignalBuilder
// ---------------------------------------------------------------------------------------------------
class MethodBuilder {
public:
    explicit MethodBuilder(MethodMeta& method) noexcept : method_(method) {}

    MethodBuilder& flags(MethodFlags f) noexcept {
        method_.flags |= f;
        return *this;
    }

    MethodBuilder& paramDefault(usize paramIndex, Variant value) noexcept {
        if (paramIndex < method_.params.size()) {
            method_.params[paramIndex].hasDefault = true;
            method_.params[paramIndex].defaultValue = std::move(value);
        }
        return *this;
    }

    MethodBuilder& editor([[maybe_unused]] const EditorMeta& meta) noexcept {
#if CYSIGYR_WITH_EDITOR_META
        method_.editor = meta;
#endif
        return *this;
    }

    constexpr MethodBuilder& editor(EmptyEditorMetaTag) noexcept { return *this; }

    MethodBuilder& attribute([[maybe_unused]] std::string_view key, [[maybe_unused]] std::string_view value = {}) {
#if CYSIGYR_WITH_EDITOR_META
        method_.attributes.set(key, value);
#endif
        return *this;
    }

    /// Script-facing attribute (script.name, script.hidden, deprecated, ...; see script_attr). Key and value must
    /// be string literals. No-op when CYSIGYR_WITH_SCRIPT_BINDINGS == 0.
    MethodBuilder& scriptAttribute([[maybe_unused]] std::string_view key, [[maybe_unused]] std::string_view value = {}) {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        method_.scriptAttributes.set(key, value);
#endif
        return *this;
    }

private:
    MethodMeta& method_;
};

class SignalBuilder {
public:
    explicit SignalBuilder(SignalMeta& signal) noexcept : signal_(signal) {}

    SignalBuilder& flags(SignalFlags f) noexcept {
        signal_.flags |= f;
        return *this;
    }

    SignalBuilder& editor([[maybe_unused]] const EditorMeta& meta) noexcept {
#if CYSIGYR_WITH_EDITOR_META
        signal_.editor = meta;
#endif
        return *this;
    }

    constexpr SignalBuilder& editor(EmptyEditorMetaTag) noexcept { return *this; }

    SignalBuilder& attribute([[maybe_unused]] std::string_view key, [[maybe_unused]] std::string_view value = {}) {
#if CYSIGYR_WITH_EDITOR_META
        signal_.attributes.set(key, value);
#endif
        return *this;
    }

    /// Script-facing attribute (script.name, script.hidden, deprecated, ...; see script_attr). Key and value must
    /// be string literals. No-op when CYSIGYR_WITH_SCRIPT_BINDINGS == 0.
    SignalBuilder& scriptAttribute([[maybe_unused]] std::string_view key, [[maybe_unused]] std::string_view value = {}) {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        signal_.scriptAttributes.set(key, value);
#endif
        return *this;
    }

private:
    SignalMeta& signal_;
};
#endif // CYSIGYR_WITH_SCRIPT_BINDINGS

// ---------------------------------------------------------------------------------------------------
// TypeBuilder<T>
// ---------------------------------------------------------------------------------------------------
template <typename T>
class TypeBuilder {
    /// A single default-constructed T is used during registration to compute field offsets, base offsets
    /// and field default values. It is destroyed as soon as the builder goes out of scope.
    static constexpr bool kHasPrototype = std::is_default_constructible_v<T> && !std::is_abstract_v<T>;

public:
    TypeBuilder(std::string_view canonicalName, ModuleId moduleId = kDefaultModuleId) {
        if constexpr (kHasPrototype) {
            constexpr usize kAlign = alignof(T) > alignof(std::max_align_t) ? alignof(T) : alignof(std::max_align_t);
            if (void* mem = cysokl::alignedAlloc(sizeof(T), kAlign)) {
                prototype_ = ::new (mem) T();
            }
        }
        meta_.canonicalName = std::string(canonicalName);
        meta_.id = TypeId::fromName(canonicalName);
        meta_.moduleId = moduleId;
        meta_.size = sizeof(T);
        meta_.alignment = alignof(T);
        meta_.isTriviallyCopyable = std::is_trivially_copyable_v<T>;
        meta_.isTriviallyDestructible = std::is_trivially_destructible_v<T>;
        meta_.isAbstract = std::is_abstract_v<T>;
        if constexpr (std::is_abstract_v<T>) {
            meta_.flags |= TypeFlags::Abstract;
        }
        if constexpr (std::is_trivially_copyable_v<T>) {
            meta_.flags |= TypeFlags::Pod;
        }
        meta_.factory = detail::makeFactoryOps<T>();
        meta_.boxing = &detail::kBoxingOps<T>;
    }

    ~TypeBuilder() {
        if (prototype_ != nullptr) {
            prototype_->~T();
            cysokl::alignedFree(prototype_);
        }
    }

    TypeBuilder(const TypeBuilder&) = delete;
    TypeBuilder& operator=(const TypeBuilder&) = delete;

    TypeBuilder& flags(TypeFlags f) noexcept {
        meta_.flags |= f;
        return *this;
    }

    TypeBuilder& editor([[maybe_unused]] const EditorMeta& meta) noexcept {
#if CYSIGYR_WITH_EDITOR_META
        meta_.editor = meta;
#endif
        return *this;
    }

    constexpr TypeBuilder& editor(EmptyEditorMetaTag) noexcept { return *this; }

    TypeBuilder& attribute([[maybe_unused]] std::string_view key, [[maybe_unused]] std::string_view value = {}) {
#if CYSIGYR_WITH_EDITOR_META
        meta_.attributes.set(key, value);
#endif
        return *this;
    }

    /// Script-facing attribute (script.name, script.hidden, deprecated, ...; see script_attr). Key and value must
    /// be string literals. No-op when CYSIGYR_WITH_SCRIPT_BINDINGS == 0.
    TypeBuilder& scriptAttribute([[maybe_unused]] std::string_view key, [[maybe_unused]] std::string_view value = {}) {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        meta_.scriptAttributes.set(key, value);
#endif
        return *this;
    }

    template <typename BaseType>
    TypeBuilder& base() {
        static_assert(std::is_base_of_v<BaseType, T>, "TypeBuilder::base<BaseType>: BaseType must be a base of T");
        BaseClassMeta b{};
        b.baseTypeId = TypeId::of<BaseType>();
        b.pointerOffset = detail::baseOffset<T, BaseType>(prototype_);
        meta_.bases.push_back(b);
        return *this;
    }

    /// Reflects a data member pointer `&T::member`.
    template <auto MemberPtr, u64 ModuleHash = detail::kCurrentModuleHash>
    FieldBuilder field(std::string_view name, u32 explicitFieldId = 0) {
        using Traits = detail::MemberFieldTraits<decltype(MemberPtr)>;
        using OwnerT = typename Traits::Class;
        using ValueT = typename Traits::Value;
        static_assert(std::is_base_of_v<OwnerT, T>, "Field pointer must belong to T or a base class of T");

        FieldMeta fm{};
        fm.name = std::string(name);
        fm.id = explicitFieldId != 0 ? FieldId(explicitFieldId) : FieldId::fromName(name);
        fm.typeId = TypeId::of<std::remove_cvref_t<ValueT>>();
        fm.ownerTypeId = meta_.id;
        fm.size = sizeof(ValueT);
        fm.alignment = alignof(ValueT);
        fm.isConstMember = std::is_const_v<ValueT>;
        if constexpr (detail::SequenceTraits<std::remove_cv_t<ValueT>>::kIsSequence) {
            fm.sequence = &detail::kSequenceOps<std::remove_cv_t<ValueT>>;
        } else if constexpr (detail::MapTraits<std::remove_cv_t<ValueT>>::kIsMap) {
            fm.map = &detail::kMapOps<std::remove_cv_t<ValueT>>;
        }
        detail::declareContainer<ValueT, ModuleHash>();

        if (prototype_ != nullptr) {
            // `.*` accepts a pointer to a member of a base class of T (inherited fields are supported).
            const auto& member = prototype_->*MemberPtr;
            // The offset is taken on the prototype for every type, not only standard-layout ones: a member reached
            // without crossing a virtual base sits at the same place in every T, whatever else T holds (bases
            // with fields, std::string members, a vtable). Only a member behind a virtual base has no fixed
            // offset and keeps the getter/setter (copy) path.
            if constexpr (detail::NonVirtualBaseOf<T, OwnerT>) {
                fm.offset = static_cast<usize>(reinterpret_cast<const byte*>(&member) -
                                               reinterpret_cast<const byte*>(prototype_));
            }
            fm.defaultValue = Variant::fromValue(member);
        }

        fm.getter = [](AnyView instance) noexcept -> cysokl::Result<Variant> {
            const auto* obj = static_cast<const T*>(instance.rawPtr());
            return Variant::fromValue(obj->*MemberPtr);
        };

        if constexpr (!std::is_const_v<ValueT> && std::is_copy_assignable_v<ValueT>) {
            fm.setter = [](AnyMutView instance, const Variant& value) noexcept -> cysokl::Status {
                auto extracted = value.extract<std::remove_cvref_t<ValueT>>();
                if (extracted.failed()) {
                    return extracted.status();
                }
                auto* obj = static_cast<T*>(instance.rawPtr());
                obj->*MemberPtr = std::move(extracted).value();
                return cysokl::Status::success();
            };
        } else {
            fm.flags |= FieldFlags::ReadOnly;
        }

        meta_.fields.push_back(std::move(fm));
        return FieldBuilder(meta_.fields.back());
    }

    /// Reflects a method (member, const member, or static). Compiles to a constexpr no-op when
    /// CYSIGYR_WITH_SCRIPT_BINDINGS == 0 (zero thunks instantiated!).
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    template <auto MethodPtr, u64 ModuleHash = detail::kCurrentModuleHash>
    MethodBuilder method(std::string_view name, std::initializer_list<std::string_view> paramNames = {}) {
        using Traits = detail::MethodTraits<decltype(MethodPtr)>;
        static_assert(Traits::kArity <= MethodMeta::kMaxParams, "CySigyr: method exceeds kMaxParams (16)");

        MethodMeta mm{};
        mm.name = std::string(name);
        mm.id = MethodId::fromName(name);
        mm.ownerTypeId = meta_.id;
        // What the caller receives: nothing for a Status, T for a Result<T>, the return type otherwise.
        using Returned = typename detail::MethodReturnTraits<typename Traits::Return>::Value;
        mm.returnTypeId = TypeId::of<std::remove_cvref_t<Returned>>();
        if constexpr (Traits::kIsStatic) {
            mm.flags |= MethodFlags::Static;
        }
        if constexpr (Traits::kIsConst) {
            mm.flags |= MethodFlags::Const;
        }
        detail::populateParams<typename Traits::ArgsTuple, ModuleHash>(mm.params, paramNames,
                                                           std::make_index_sequence<Traits::kArity>{});
        mm.returnCallable = detail::callableSignatureOf<Returned>();
        detail::declareContainer<Returned, ModuleHash>();
        mm.thunk = detail::makeMethodThunk<MethodPtr>();

        meta_.methods.push_back(std::move(mm));
        return MethodBuilder(meta_.methods.back());
    }
#else
    template <auto MethodPtr>
    constexpr detail::NullMemberBuilder method(std::string_view,
                                               std::initializer_list<std::string_view> = {}) noexcept {
        return {};
    }
#endif

    /// Reflects a typed `Signal<Args...>` member. Compiles to a constexpr no-op when
    /// CYSIGYR_WITH_SCRIPT_BINDINGS == 0.
#if CYSIGYR_WITH_SCRIPT_BINDINGS
    template <auto SignalMemberPtr, u64 ModuleHash = detail::kCurrentModuleHash>
    SignalBuilder signal(std::string_view name, std::initializer_list<std::string_view> paramNames = {}) {
        using Traits = detail::SignalMemberTraits<decltype(SignalMemberPtr)>;
        static_assert(Traits::kIsSignal, "TypeBuilder::signal<Ptr>: pointer must point to a cysigyr::Signal<Args...> member");

        SignalMeta sm{};
        sm.name = std::string(name);
        sm.id = SignalId::fromName(name);
        sm.ownerTypeId = meta_.id;
        detail::populateParams<typename Traits::ArgsTuple, ModuleHash>(sm.params, paramNames,
                                                           std::make_index_sequence<Traits::kArity>{});

        sm.connectFn = [](AnyMutView instance, SignalRawCallback cb, void* userData, ModuleId ownerModule,
                          SignalUserDataDeleter deleter) noexcept -> cysokl::Result<SignalConnectionId> {
            auto* obj = static_cast<T*>(instance.rawPtr());
            const SignalConnectionId id = (obj->*SignalMemberPtr).connectRaw(cb, userData, ownerModule, deleter);
            if (id == kInvalidSignalConnection) {
                return cysokl::Status(cysokl::ErrorCode::InvalidArgument, "Null signal callback");
            }
            return id;
        };
        sm.disconnectFn = [](AnyMutView instance, SignalConnectionId id) noexcept -> cysokl::Status {
            auto* obj = static_cast<T*>(instance.rawPtr());
            return (obj->*SignalMemberPtr).disconnect(id)
                       ? cysokl::Status::success()
                       : cysokl::Status(cysokl::ErrorCode::NotFound, "Signal connection not found");
        };
        sm.disconnectModuleFn = [](AnyMutView instance, ModuleId modId) noexcept -> usize {
            auto* obj = static_cast<T*>(instance.rawPtr());
            return (obj->*SignalMemberPtr).disconnectModule(modId);
        };
        sm.emitFn = [](AnyView instance, cysokl::Span<const Variant> args) noexcept -> cysokl::Status {
            // Once for every listener: each converts the arguments itself, and has nobody to tell of a failure.
            CY_TRY(detail::checkArgs<typename Traits::ArgsTuple>(args));
            const auto* obj = static_cast<const T*>(instance.rawPtr());
            (obj->*SignalMemberPtr).emitDynamic(args);
            return cysokl::Status::success();
        };

        meta_.signals.push_back(std::move(sm));
        return SignalBuilder(meta_.signals.back());
    }
#else
    template <auto SignalMemberPtr>
    constexpr detail::NullMemberBuilder signal(std::string_view,
                                               std::initializer_list<std::string_view> = {}) noexcept {
        return {};
    }
#endif

    [[nodiscard]] TypeMeta build() && { return std::move(meta_); }
    [[nodiscard]] const TypeMeta& peek() const noexcept { return meta_; }

private:
    TypeMeta meta_;
    T* prototype_ = nullptr;
};

// ---------------------------------------------------------------------------------------------------
// EnumBuilder<E>
// ---------------------------------------------------------------------------------------------------
template <typename E>
class EnumBuilder {
    static_assert(std::is_enum_v<E>, "EnumBuilder requires an enum type");

public:
    EnumBuilder(std::string_view canonicalName, ModuleId moduleId = kDefaultModuleId) {
        meta_.canonicalName = std::string(canonicalName);
        meta_.id = TypeId::fromName(canonicalName);
        meta_.moduleId = moduleId;
        meta_.underlyingTypeId = TypeId::of<std::underlying_type_t<E>>();
        meta_.size = sizeof(E);
        meta_.alignment = alignof(E);
        meta_.flags = TypeFlags::Enum;
    }

    EnumBuilder& value(std::string_view name, E v) {
        EnumEntry entry{};
        entry.name = std::string(name);
        entry.value = static_cast<i64>(v);
        meta_.entries.push_back(std::move(entry));
        return *this;
    }

    EnumBuilder& value(std::string_view name, E v, [[maybe_unused]] const EditorMeta& ed) {
        EnumEntry entry{};
        entry.name = std::string(name);
        entry.value = static_cast<i64>(v);
#if CYSIGYR_WITH_EDITOR_META
        entry.editor = ed;
#endif
        meta_.entries.push_back(std::move(entry));
        return *this;
    }

    EnumBuilder& value(std::string_view name, E v, EmptyEditorMetaTag) { return value(name, v); }

    EnumBuilder& bitflags(bool enabled = true) noexcept {
        meta_.isBitFlags = enabled;
        meta_.flags = cysokl::withFlags(meta_.flags, TypeFlags::BitFlags, enabled);
        return *this;
    }

    EnumBuilder& flags(TypeFlags f) noexcept {
        meta_.flags |= f;
        return *this;
    }

    EnumBuilder& editor([[maybe_unused]] const EditorMeta& meta) noexcept {
#if CYSIGYR_WITH_EDITOR_META
        meta_.editor = meta;
#endif
        return *this;
    }

    constexpr EnumBuilder& editor(EmptyEditorMetaTag) noexcept { return *this; }

    EnumBuilder& attribute([[maybe_unused]] std::string_view key, [[maybe_unused]] std::string_view value = {}) {
#if CYSIGYR_WITH_EDITOR_META
        meta_.attributes.set(key, value);
#endif
        return *this;
    }

    /// Script-facing attribute (script.name, script.hidden, deprecated, ...; see script_attr). Key and value must
    /// be string literals. No-op when CYSIGYR_WITH_SCRIPT_BINDINGS == 0.
    EnumBuilder& scriptAttribute([[maybe_unused]] std::string_view key, [[maybe_unused]] std::string_view value = {}) {
#if CYSIGYR_WITH_SCRIPT_BINDINGS
        meta_.scriptAttributes.set(key, value);
#endif
        return *this;
    }

    [[nodiscard]] EnumMeta build() && { return std::move(meta_); }

private:
    EnumMeta meta_;
};

// ---------------------------------------------------------------------------------------------------
// ModuleRegistrationScope (Hot-Reload DLL safe RAII registration helper)
// ---------------------------------------------------------------------------------------------------
class ModuleRegistrationScope {
public:
    explicit ModuleRegistrationScope(TypeRegistry& registry, ModuleId moduleId,
                                     bool autoUnregisterOnDestroy = true) noexcept
        : registry_(registry), moduleId_(moduleId), autoUnregister_(autoUnregisterOnDestroy) {}

    explicit ModuleRegistrationScope(ModuleId moduleId, bool autoUnregisterOnDestroy = true) noexcept
        : ModuleRegistrationScope(TypeRegistry::global(), moduleId, autoUnregisterOnDestroy) {}

    ~ModuleRegistrationScope() {
        if (autoUnregister_ && moduleId_.isValid()) {
            registry_.unregisterModule(moduleId_);
        }
    }

    CY_NON_COPYABLE_NON_MOVABLE(ModuleRegistrationScope);

    template <typename T, typename Fn>
    cysokl::Status reflect(std::string_view canonicalName, Fn&& describeFn) {
        TypeBuilder<T> builder(canonicalName, moduleId_);
        describeFn(builder);
        return registry_.registerType(std::move(builder).build());
    }

    template <typename E, typename Fn>
    cysokl::Status reflectEnum(std::string_view canonicalName, Fn&& describeFn) {
        EnumBuilder<E> builder(canonicalName, moduleId_);
        describeFn(builder);
        return registry_.registerEnum(std::move(builder).build());
    }

    usize unregisterNow() {
        autoUnregister_ = false;
        return registry_.unregisterModule(moduleId_);
    }

    [[nodiscard]] ModuleId moduleId() const noexcept { return moduleId_; }

private:
    TypeRegistry& registry_;
    ModuleId moduleId_;
    bool autoUnregister_ = true;
};

// ---------------------------------------------------------------------------------------------------
// Static auto-registrars backing CYSIGYR_REFLECT / CYSIGYR_REFLECT_ENUM
// ---------------------------------------------------------------------------------------------------
namespace detail {

/// The object a CYSIGYR_REFLECT makes. Constructing it allocates nothing and touches no registry: it only links
/// itself into the process list of static declarations (TypeRegistry::registerStaticDeclarations builds and
/// registers the description later), unless a global registry is already installed (a module loaded while the
/// host runs), in which case it registers there at once. Its destructor takes the description back out of the
/// registry that holds it, if it is still owned by this module.
template <typename T>
struct StaticTypeRegistrar final : StaticDeclaration {
    using DescribeFn = void (*)(TypeBuilder<T>&);

    DescribeFn describe = nullptr;

    StaticTypeRegistrar(ModuleId modId, std::string_view name, DescribeFn fn) noexcept : describe(fn) {
        apply = &applyTo;
        canonicalName = name;
        moduleId = modId;
        typeId = TypeId::fromName(name);
        isEnum = false;
        linkStaticDeclaration(*this);
    }

    ~StaticTypeRegistrar() { unlinkStaticDeclaration(*this); }

    StaticTypeRegistrar(const StaticTypeRegistrar&) = delete;
    StaticTypeRegistrar& operator=(const StaticTypeRegistrar&) = delete;

private:
    static cysokl::Status applyTo(StaticDeclaration& self, TypeRegistry& registry) {
        auto& declaration = static_cast<StaticTypeRegistrar&>(self);
        cysokl::Status status = cysokl::Status::success();
        {
            TypeBuilder<T> builder(declaration.canonicalName, declaration.moduleId);
            if (declaration.describe != nullptr) {
                declaration.describe(builder);
            }
            status = registry.registerType(std::move(builder).build());
        }
        if (!status.ok()) {
            registry.recordStaticRegistrationFailure(declaration.canonicalName, status);
        }
        return status;
    }
};

/// The object a CYSIGYR_REFLECT_ENUM makes (same lifecycle as StaticTypeRegistrar).
template <typename E>
struct StaticEnumRegistrar final : StaticDeclaration {
    using DescribeFn = void (*)(EnumBuilder<E>&);

    DescribeFn describe = nullptr;

    StaticEnumRegistrar(ModuleId modId, std::string_view name, DescribeFn fn) noexcept : describe(fn) {
        apply = &applyTo;
        canonicalName = name;
        moduleId = modId;
        typeId = TypeId::fromName(name);
        isEnum = true;
        linkStaticDeclaration(*this);
    }

    ~StaticEnumRegistrar() { unlinkStaticDeclaration(*this); }

    StaticEnumRegistrar(const StaticEnumRegistrar&) = delete;
    StaticEnumRegistrar& operator=(const StaticEnumRegistrar&) = delete;

private:
    static cysokl::Status applyTo(StaticDeclaration& self, TypeRegistry& registry) {
        auto& declaration = static_cast<StaticEnumRegistrar&>(self);
        EnumBuilder<E> builder(declaration.canonicalName, declaration.moduleId);
        if (declaration.describe != nullptr) {
            declaration.describe(builder);
        }
        const cysokl::Status status = registry.registerEnum(std::move(builder).build());
        if (!status.ok()) {
            registry.recordStaticRegistrationFailure(declaration.canonicalName, status);
        }
        return status;
    }
};

} // namespace detail

} // namespace cysigyr
