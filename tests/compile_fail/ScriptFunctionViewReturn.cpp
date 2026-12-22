// CySigyr - ScriptFunctionViewReturn.cpp
// Must not compile (cysigyr_add_refusal_test in CMakeLists.txt): a ScriptFunction that returns a std::string_view
// would give a view of the text held by the call's result, destroyed before the caller reads it.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License

#include "cysigyr/core/ScriptFunction.h"

#include <string_view>

cysokl::usize lengthOfName(const cysigyr::ScriptFunction<std::string_view(int)>& nameOf) {
    const auto name = nameOf(1);
    return name.ok() ? name.value().size() : 0;
}
