// CySigyr - FieldOffsetRegression.cpp
// Direct field offsets for types that are not standard-layout (a base with fields, a std::string member, a vtable),
// zero-copy field views, dotted field paths ("place.x"), and the copy path kept for a field behind a virtual base.
// Also cysokl::String fields (read / written as text, like std::string) and cysokl::Vector<T> fields (canonical
// name "cysokl.Vector<T>", element-by-element access through FieldMeta::sequence).
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "TestFramework.h"
#include "cysigyr/CySigyr.h"

#include <atomic>
#include <cstdlib>
#include <new>
#include <string>
#include <type_traits>

// ---------------------------------------------------------------------------------------------------
// Allocation counter: every global operator new of this executable goes through here.
// ---------------------------------------------------------------------------------------------------
namespace {
std::atomic<long long> gAllocations{0};
} // namespace

void* operator new(std::size_t size) {
    gAllocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size != 0 ? size : 1)) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    gAllocations.fetch_add(1, std::memory_order_relaxed);
    return std::malloc(size != 0 ? size : 1);
}
void* operator new[](std::size_t size, const std::nothrow_t& tag) noexcept { return ::operator new(size, tag); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }

using namespace cysigyr;

namespace {

struct Vec3 {
    f64 x = 1.0;
    f64 y = 2.0;
    f64 z = 3.0;
};
static_assert(sizeof(Vec3) > 16, "the struct read through a view must not fit the Variant inline buffer");

struct BaseWithFields {
    i32 baseValue = 7;
};

/// Not standard-layout: both the base and the derived class have non-static data members.
struct WithBase : BaseWithFields {
    Vec3 place;
    i32 level = 3;
};

/// Not standard-layout: virtual table.
struct WithVTable {
    virtual ~WithVTable() = default;
    Vec3 place;
    f32 speed = 1.5f;
};

/// Not standard-layout with MSVC's std::string (and a non-trivial member everywhere).
struct WithString {
    std::string label = "a label long enough to leave the small string buffer";
    Vec3 place;
};

struct VirtualBase {
    i32 shared = 11;
};

/// A field reached through a virtual base has no fixed offset: it keeps the getter / setter (copy) path.
struct WithVirtualBase : virtual VirtualBase {
    i32 own = 5;
};

struct WithConstMember {
    const Vec3 origin{};
    Vec3 free{};
};

struct WithCysoklText {
    cysokl::String name = "orc";
    cysokl::Vector<f32> weights;
    cysokl::Vector<cysokl::String> tags;
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(Vec3, "offsets.Vec3");
CYSIGYR_DECLARE_TYPE_NAME(BaseWithFields, "offsets.BaseWithFields");
CYSIGYR_DECLARE_TYPE_NAME(WithBase, "offsets.WithBase");
CYSIGYR_DECLARE_TYPE_NAME(WithVTable, "offsets.WithVTable");
CYSIGYR_DECLARE_TYPE_NAME(WithString, "offsets.WithString");
CYSIGYR_DECLARE_TYPE_NAME(VirtualBase, "offsets.VirtualBase");
CYSIGYR_DECLARE_TYPE_NAME(WithVirtualBase, "offsets.WithVirtualBase");
CYSIGYR_DECLARE_TYPE_NAME(WithConstMember, "offsets.WithConstMember");
CYSIGYR_DECLARE_TYPE_NAME(WithCysoklText, "offsets.WithCysoklText");

namespace {

static_assert(!std::is_standard_layout_v<WithBase>);
static_assert(!std::is_standard_layout_v<WithVTable>);
static_assert(!std::is_standard_layout_v<WithVirtualBase>);

template <typename T, typename Describe>
void registerWith(TypeRegistry& registry, std::string_view name, Describe&& describe) {
    TypeBuilder<T> builder(name);
    describe(builder);
    const cysokl::Status status = registry.registerType(std::move(builder).build());
    CYSIGYR_CHECK(status.ok());
}

void registerAll(TypeRegistry& registry) {
    registerWith<Vec3>(registry, "offsets.Vec3", [](TypeBuilder<Vec3>& t) {
        t.field<&Vec3::x>("x");
        t.field<&Vec3::y>("y");
        t.field<&Vec3::z>("z");
    });
    registerWith<WithBase>(registry, "offsets.WithBase", [](TypeBuilder<WithBase>& t) {
        t.field<&BaseWithFields::baseValue>("baseValue"); // declared in the base, reflected on the derived type
        t.field<&WithBase::place>("place");
        t.field<&WithBase::level>("level");
    });
    registerWith<WithVTable>(registry, "offsets.WithVTable", [](TypeBuilder<WithVTable>& t) {
        t.field<&WithVTable::place>("place");
        t.field<&WithVTable::speed>("speed");
    });
    registerWith<WithString>(registry, "offsets.WithString", [](TypeBuilder<WithString>& t) {
        t.field<&WithString::label>("label");
        t.field<&WithString::place>("place");
    });
    registerWith<WithVirtualBase>(registry, "offsets.WithVirtualBase", [](TypeBuilder<WithVirtualBase>& t) {
        t.field<&VirtualBase::shared>("shared");
        t.field<&WithVirtualBase::own>("own");
    });
    registerWith<WithConstMember>(registry, "offsets.WithConstMember", [](TypeBuilder<WithConstMember>& t) {
        t.field<&WithConstMember::origin>("origin");
        t.field<&WithConstMember::free>("free");
    });
    registerWith<WithCysoklText>(registry, "offsets.WithCysoklText", [](TypeBuilder<WithCysoklText>& t) {
        t.field<&WithCysoklText::name>("name");
        t.field<&WithCysoklText::weights>("weights");
        t.field<&WithCysoklText::tags>("tags");
    });
}

[[nodiscard]] const FieldMeta* fieldOf(const TypeRegistry& registry, TypeId type, std::string_view name) {
    return registry.findFieldRecursive(type, name).field;
}

[[nodiscard]] usize expectedOffset(const void* object, const void* member) {
    return static_cast<usize>(static_cast<const byte*>(member) - static_cast<const byte*>(object));
}

/// Shared checks for a type holding `place` (a Vec3): offset, nested read and write, allocation-free view.
template <typename T>
void checkPlaceAccess(const TypeRegistry& registry, T& object) {
    const FieldMeta* place = fieldOf(registry, TypeId::of<T>(), "place");
    CYSIGYR_REQUIRE(place != nullptr);
    CYSIGYR_CHECK(place->hasDirectOffset());
    CYSIGYR_CHECK(place->offset == expectedOffset(&object, &object.place));

    // Nested path, read: the last segment goes through its getter, the first through the offset.
    auto y = registry.getFieldPath(AnyView::from(object), "place.y");
    CYSIGYR_REQUIRE(y.ok());
    CYSIGYR_CHECK(y.value().template extract<f64>().value() == 2.0);

    // Nested path, write.
    CYSIGYR_CHECK(registry.setFieldPath(AnyMutView::from(object), "place.y", Variant(-4.5)).ok());
    CYSIGYR_CHECK(object.place.y == -4.5);

    // Nested path, mutable view.
    auto z = registry.fieldView(AnyMutView::from(object), "place.z");
    CYSIGYR_REQUIRE(z.ok());
    CYSIGYR_REQUIRE(z.value().template is<f64>());
    *z.value().template tryAs<f64>() = 9.0;
    CYSIGYR_CHECK(object.place.z == 9.0);

    // Reading the whole struct (24 bytes) through a view copies nothing and allocates nothing.
    (void)registry.fieldView(AnyView::from(object), "place"); // warm the per-type member index
    const long long before = gAllocations.load();
    auto whole = registry.fieldView(AnyView::from(object), "place");
    const Vec3* seen = whole.ok() ? whole.value().template tryAs<Vec3>() : nullptr;
    const long long after = gAllocations.load();
    CYSIGYR_REQUIRE(seen != nullptr);
    CYSIGYR_CHECK(seen == &object.place);
    CYSIGYR_CHECK(seen->x == 1.0 && seen->z == 9.0);
    CYSIGYR_CHECK(after == before);
}

} // namespace

CYSIGYR_TEST(BaseWithFieldsHasOffsets) {
    TypeRegistry registry;
    registerAll(registry);
    WithBase object;
    checkPlaceAccess(registry, object);

    const FieldMeta* inherited = fieldOf(registry, TypeId::of<WithBase>(), "baseValue");
    CYSIGYR_REQUIRE(inherited != nullptr);
    CYSIGYR_CHECK(inherited->offset == expectedOffset(&object, &object.baseValue));
    const FieldMeta* level = fieldOf(registry, TypeId::of<WithBase>(), "level");
    CYSIGYR_REQUIRE(level != nullptr);
    CYSIGYR_CHECK(level->offset == expectedOffset(&object, &object.level));
    auto view = registry.fieldView(AnyMutView::from(object), "baseValue");
    CYSIGYR_REQUIRE(view.ok() && view.value().is<i32>());
    *view.value().tryAs<i32>() = 70;
    CYSIGYR_CHECK(object.baseValue == 70);
}

CYSIGYR_TEST(VTableTypeHasOffsets) {
    TypeRegistry registry;
    registerAll(registry);
    WithVTable object;
    checkPlaceAccess(registry, object);
    const FieldMeta* speed = fieldOf(registry, TypeId::of<WithVTable>(), "speed");
    CYSIGYR_REQUIRE(speed != nullptr);
    CYSIGYR_CHECK(speed->offset == expectedOffset(&object, &object.speed));
    CYSIGYR_CHECK(speed->offset != 0); // the vtable pointer comes first
}

CYSIGYR_TEST(StringMemberTypeHasOffsets) {
    TypeRegistry registry;
    registerAll(registry);
    WithString object;
    checkPlaceAccess(registry, object);
    const FieldMeta* label = fieldOf(registry, TypeId::of<WithString>(), "label");
    CYSIGYR_REQUIRE(label != nullptr);
    CYSIGYR_CHECK(label->offset == expectedOffset(&object, &object.label));

    // A std::string read through the view: no copy of the (heap) text.
    (void)registry.fieldView(AnyView::from(object), "label");
    const long long before = gAllocations.load();
    auto view = registry.fieldView(AnyView::from(object), "label");
    const std::string* text = view.ok() ? view.value().tryAs<std::string>() : nullptr;
    const long long after = gAllocations.load();
    CYSIGYR_REQUIRE(text != nullptr);
    CYSIGYR_CHECK(text == &object.label);
    CYSIGYR_CHECK(after == before);
}

CYSIGYR_TEST(VirtualBaseKeepsCopyPath) {
    TypeRegistry registry;
    registerAll(registry);
    WithVirtualBase object;

    const FieldMeta* shared = fieldOf(registry, TypeId::of<WithVirtualBase>(), "shared");
    CYSIGYR_REQUIRE(shared != nullptr);
    CYSIGYR_CHECK(!shared->hasDirectOffset());
    CYSIGYR_CHECK(!shared->view(AnyView::from(object)).isValid());
    CYSIGYR_CHECK(registry.fieldView(AnyView::from(object), "shared").status().code() ==
                  cysokl::ErrorCode::NotSupported);

    // The getter / setter path still works for it.
    auto value = registry.getFieldPath(AnyView::from(object), "shared");
    CYSIGYR_REQUIRE(value.ok());
    CYSIGYR_CHECK(value.value().extract<i32>().value() == 11);
    CYSIGYR_CHECK(registry.setField(AnyMutView::from(object), "shared", Variant(i32{12})).ok());
    CYSIGYR_CHECK(object.shared == 12);

    // The class's own field has a direct offset.
    const FieldMeta* own = fieldOf(registry, TypeId::of<WithVirtualBase>(), "own");
    CYSIGYR_REQUIRE(own != nullptr);
    CYSIGYR_CHECK(own->offset == expectedOffset(&object, &object.own));
}

CYSIGYR_TEST(PathErrorsAndConstMembers) {
    TypeRegistry registry;
    registerAll(registry);
    WithConstMember object;

    CYSIGYR_CHECK(registry.fieldView(AnyView::from(object), "origin.x").ok());
    CYSIGYR_CHECK(registry.fieldView(AnyMutView::from(object), "origin.x").status().code() ==
                  cysokl::ErrorCode::PermissionDenied);
    CYSIGYR_CHECK(registry.fieldView(AnyMutView::from(object), "origin").status().code() ==
                  cysokl::ErrorCode::PermissionDenied);
    CYSIGYR_CHECK(registry.setFieldPath(AnyMutView::from(object), "free.x", Variant(5.0)).ok());
    CYSIGYR_CHECK(object.free.x == 5.0);

    CYSIGYR_CHECK(registry.fieldView(AnyView::from(object), "free.nothing").status().code() ==
                  cysokl::ErrorCode::NotFound);
    CYSIGYR_CHECK(registry.fieldView(AnyView::from(object), "free..x").status().code() ==
                  cysokl::ErrorCode::InvalidArgument);
    CYSIGYR_CHECK(registry.fieldView(AnyView::from(object), "").status().code() ==
                  cysokl::ErrorCode::InvalidArgument);
    CYSIGYR_CHECK(registry.getFieldPath(AnyView{}, "free").status().code() == cysokl::ErrorCode::InvalidArgument);
}

static_assert(canonicalTypeName<cysokl::String>() == "cysokl.String");
static_assert(canonicalTypeName<cysokl::Vector<f32>>() == "cysokl.Vector<f32>");
static_assert(canonicalTypeName<cysokl::Vector<cysokl::Vector<cysokl::String>>>() ==
              "cysokl.Vector<cysokl.Vector<cysokl.String>>");
static_assert(TypeId::of<cysokl::Vector<i32>>() == TypeId::fromName("cysokl.Vector<i32>"));

CYSIGYR_TEST(CysoklStringFieldIsText) {
    TypeRegistry registry;
    registerAll(registry);
    WithCysoklText object;

    auto name = registry.getField(AnyView::from(object), "name");
    CYSIGYR_REQUIRE(name.ok());
    const auto text = name.value().asStringView();
    CYSIGYR_REQUIRE(text.has_value());
    CYSIGYR_CHECK(*text == "orc");

    CYSIGYR_CHECK(registry.setField(AnyMutView::from(object), "name", Variant("a goblin with a much longer name")).ok());
    CYSIGYR_CHECK(object.name.view() == "a goblin with a much longer name");
    CYSIGYR_CHECK(registry.setField(AnyMutView::from(object), "name", Variant(i32{3})).code() !=
                  cysokl::ErrorCode::Ok);

    const Variant copy = Variant::fromValue(cysokl::String("round trip"));
    auto back = copy.extract<cysokl::String>();
    CYSIGYR_REQUIRE(back.ok());
    CYSIGYR_CHECK(back.value().view() == "round trip");
}

CYSIGYR_TEST(CysoklVectorFieldIsASequence) {
    TypeRegistry registry;
    registerAll(registry);
    WithCysoklText object;

    const FieldMeta* weights = fieldOf(registry, TypeId::of<WithCysoklText>(), "weights");
    CYSIGYR_REQUIRE(weights != nullptr && weights->sequence != nullptr);
    CYSIGYR_CHECK(weights->typeId == TypeId::fromName("cysokl.Vector<f32>"));
    const SequenceOps& ops = *weights->sequence;
    CYSIGYR_CHECK(ops.elementTypeId == TypeId::of<f32>());

    auto view = registry.fieldView(AnyMutView::from(object), "weights");
    CYSIGYR_REQUIRE(view.ok());
    CYSIGYR_CHECK(ops.count(view.value()) == 0);
    CYSIGYR_REQUIRE(ops.resize != nullptr);
    CYSIGYR_CHECK(ops.resize(view.value().rawPtr(), 3).ok());
    CYSIGYR_CHECK(object.weights.size() == 3);
    for (usize i = 0; i < 3; ++i) {
        const AnyMutView element = ops.at(view.value(), i);
        CYSIGYR_REQUIRE(element.is<f32>());
        *element.tryAs<f32>() = static_cast<f32>(i) + 0.5f;
    }
    CYSIGYR_CHECK(object.weights[2] == 2.5f);
    CYSIGYR_CHECK(!ops.at(view.value(), 3).isValid());
    CYSIGYR_CHECK(!ops.at(AnyView(view.value()), 3).isValid());

    // Elements of a sequence of strings are text through Variant, like any cysokl::String.
    const FieldMeta* tags = fieldOf(registry, TypeId::of<WithCysoklText>(), "tags");
    CYSIGYR_REQUIRE(tags != nullptr && tags->sequence != nullptr);
    CYSIGYR_CHECK(tags->sequence->elementTypeId == TypeId::of<cysokl::String>());
    auto tagView = registry.fieldView(AnyMutView::from(object), "tags");
    CYSIGYR_REQUIRE(tagView.ok());
    CYSIGYR_CHECK(tags->sequence->resize(tagView.value().rawPtr(), 1).ok());
    cysokl::String* tag = tags->sequence->at(tagView.value(), 0).tryAs<cysokl::String>();
    CYSIGYR_REQUIRE(tag != nullptr);
    *tag = "boss";
    CYSIGYR_CHECK(object.tags[0].view() == "boss");

    // A non-sequence field has no sequence access.
    CYSIGYR_CHECK(fieldOf(registry, TypeId::of<WithCysoklText>(), "name")->sequence == nullptr);
}

int main() { return cysigyr::test::runAll("CySigyr.FieldOffsetRegression"); }
