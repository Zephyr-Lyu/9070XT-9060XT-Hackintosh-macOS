//
//  Navi48Internal.h — what the Navi48Metal translation units share.
//  Internal to the bundle: not an interface for other code. The declarations are in the topic headers included below,
//  in the order the single-file source had them; a name shared only since a source file was split into several parts
//  is declared at the end of its topic header. A name under a "defined in" line is defined once, in that file, and
//  used by others. The parts include this header only, never a topic header on its own.
//
#pragma once
#define N48_SHARED __attribute__((visibility("hidden")))
#pragma clang diagnostic ignored "-Wnullability-completeness"   // as in a main source file: annotations are used where they matter

#include "Navi48InternalBase.h"
#include "Navi48InternalDevice.h"
#include "Navi48InternalDisplay.h"
#include "Navi48InternalResources.h"
#include "Navi48InternalPipelines.h"
#include "Navi48InternalCommands.h"
#include "Navi48InternalMetal4.h"
