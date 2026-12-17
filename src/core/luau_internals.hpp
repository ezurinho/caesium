#pragma once

// Luau VM internals used by the sUNC helpers. Caesium links the VM static
// library, so the LUAI_FUNC symbols are in the same image; the headers mark
// them `dllimport` when LUA_BUILD_AS_DLL is set. Undefining it around these
// includes keeps the declarations callable from caesium-core.

#ifdef LUA_BUILD_AS_DLL
#undef LUA_BUILD_AS_DLL
#endif

#include "lapi.h"
#include "lfunc.h"
#include "lgc.h"
#include "lmem.h"
#include "lobject.h"
#include "lstate.h"
#include "lstring.h"
#include "ltable.h"
#include "ltm.h"
#include "lvm.h"
