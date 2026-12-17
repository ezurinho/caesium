#pragma once

#include <string>
#include <string_view>

struct lua_State;

namespace cae::sunc {

// Registers the C helpers the Luau sUNC layer (sunc_lib.cpp) calls:
//   hookfunction_raw, restorefunction_raw, hookmetamethod_raw, clonefunction_raw,
//   isexecutorclosure_raw, getfunctionhash_raw, debuggetconstants_raw,
//   debugsetconstant_raw, debuggetprotos_raw, debuggetupvalues_raw,
//   debugsetupvalue_raw, debuggetstack_raw, gcFunctions_raw, gcTables_raw,
//   getreg_raw, getconnections_raw, base64encode_raw, base64decode_raw,
//   lz4compress_raw, lz4decompress_raw, compilebytecode_raw, loadbytecode_raw,
//   sha384_raw, rawsetmetatable_raw, namecallmethod_raw, threadscript_raw.
void register_helpers(lua_State* L);

} // namespace cae::sunc
