#pragma once

#include <string>
#include <string_view>
#include <vector>

struct lua_State;

namespace cae::native {

// Result of a helper that pushes 1 value on success: ok tells the caller whether
// the result is on the stack, changed tells whether anything was modified.
struct IntResult {
    int results = 0;
    bool ok = false;
    bool changed = false;
};

// ---- closure hooks ---------------------------------------------------------
// Replaces `target`'s proto with `hook`'s proto and returns a clone of the
// original that also runs the hook (sUNC chaining model).
IntResult hook_function(lua_State* L, int targetIndex, int hookIndex);
IntResult restore_function(lua_State* L, int targetIndex);
IntResult hook_metamethod(lua_State* L, int objectIndex, int nameIndex, int hookIndex);
int clone_function(lua_State* L, int funcIndex);
// Number of live hooks the helper keeps anchored across collections.
int hook_anchor_count();
int is_executor_closure(lua_State* L, int funcIndex);
void mark_executor(lua_State* L, int funcIndex);
int get_function_hash(lua_State* L, int funcIndex);

// ---- debug -----------------------------------------------------------------
int debug_get_constants(lua_State* L, int funcIndex);
int debug_set_constant(lua_State* L, int funcIndex, int index, int valueIndex);
int debug_get_protos(lua_State* L, int funcIndex, bool activated);
int debug_get_upvalues(lua_State* L, int funcIndex);
int debug_set_upvalue(lua_State* L, int funcIndex, int index, int valueIndex);
int debug_get_stack(lua_State* L, int level, int index);
IntResult debug_set_stack(lua_State* L, int level, int index, int valueIndex);

// ---- GC --------------------------------------------------------------------
void gc_functions(lua_State* L, std::vector<void*>& out);
void gc_tables(lua_State* L, std::vector<void*>& out);
void registry_table(lua_State* L, int index);

// ---- scripts / threads -----------------------------------------------------
int thread_script(lua_State* L, int threadIndex);
// Pushes the function a thread runs (or will run); 0 when there is none.
int thread_function(lua_State* L, int threadIndex);

// ---- bytecode --------------------------------------------------------------
std::string compile_bytecode(std::string_view source);
int load_bytecode(lua_State* L, std::string_view bytecode, std::string_view chunkName);
std::string sha384_hex(std::string_view data);

// ---- metatables ------------------------------------------------------------
IntResult set_raw_metatable(lua_State* L, int objectIndex, int metaIndex);

// ---- namecall --------------------------------------------------------------
std::string last_namecall();

// ---- decompiler ------------------------------------------------------------
std::string decompile_bytecode(std::string_view bytecode);
std::string disassemble_bytecode(std::string_view bytecode);
std::string decompile_function(lua_State* L, int funcIndex);
std::string disassemble_function(lua_State* L, int funcIndex);

} // namespace cae::native
