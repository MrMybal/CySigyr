// CySigyr - ReferenceToScriptFunction.cpp
// Must not compile (cysigyr_add_refusal_test in CMakeLists.txt): a `T&` parameter is the caller's own object, found
// through a typed pointer. Every ScriptFunction has the same type name, whatever its signature: a pointer cannot say
// which one it designates.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/CySigyr.h"

namespace {

struct Owner {
    static void replace(cysigyr::ScriptFunction<int(int)>& callback) { callback = {}; }
};

} // namespace

CYSIGYR_DECLARE_TYPE_NAME(Owner, "refused.Owner");

cysigyr::TypeMeta describeOwner() {
    cysigyr::TypeBuilder<Owner> type("refused.Owner");
    type.method<&Owner::replace>("replace", {"callback"});
    return std::move(type).build();
}
