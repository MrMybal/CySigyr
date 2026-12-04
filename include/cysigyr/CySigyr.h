// CySigyr - CySigyr.h
// Umbrella header for CySigyr.
// Prefer granular headers (<cysigyr/Macros.h>, <cysigyr/core/Variant.h>, etc.) in hot include paths.
//
// Copyright (c) 2026 MrMybal CyberAlien - MIT License
#pragma once

#include "cysigyr/Macros.h"
#include "cysigyr/core/AnyView.h"
#include "cysigyr/core/Attributes.h"
#include "cysigyr/core/ScriptCallable.h"
#include "cysigyr/core/ScriptFunction.h"
#include "cysigyr/core/Types.h"
#include "cysigyr/core/Variant.h"
#include "cysigyr/core/Version.h"

#if CYSIGYR_ENABLED
#include "cysigyr/reflect/ContainerOps.h"
#include "cysigyr/reflect/EnumMeta.h"
#include "cysigyr/reflect/FieldMeta.h"
#include "cysigyr/reflect/MethodMeta.h"
#include "cysigyr/reflect/SignalMeta.h"
#include "cysigyr/reflect/TypeBuilder.h"
#include "cysigyr/reflect/TypeMeta.h"
#include "cysigyr/reflect/TypeRegistry.h"
#include "cysigyr/schema/SchemaExporter.h"
#if CYSIGYR_WITH_SCRIPT_BINDINGS
#include "cysigyr/script/ScriptDebug.h"
#include "cysigyr/script/ScriptDebugGate.h"
#include "cysigyr/script/ScriptHost.h"
#include "cysigyr/script/ScriptLimits.h"
#include "cysigyr/script/ScriptRuntime.h"
#endif
#endif
