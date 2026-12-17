// Native Luau helpers for the sUNC layer.
//
// This file uses Luau VM internals (lobject.h, lgc.h, lfunc.h, ...), the same
// headers the VM itself is built from. They are visible here because
// caesium-core links Luau.VM and adds the VM source directory to its include
// path (see src/core/CMakeLists.txt).

#include "core/luau_native.hpp"
#include "core/luau_decompile.hpp"
#include "common/sha256.hpp"

#include <lua.h>
#include <lualib.h>
#include <luacode.h>

#include "core/luau_internals.hpp"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace cae::native {

namespace {

// ---------------------------------------------------------------------------
// Prototype and closure cloning
// ---------------------------------------------------------------------------
Proto* cloneProto(lua_State* L, Proto* p) {
    Proto* q = luaF_newproto(L);
    q->source = p->source;
    q->linedefined = p->linedefined;
    q->numparams = p->numparams;
    q->is_vararg = p->is_vararg;
    q->maxstacksize = p->maxstacksize;
    q->nups = p->nups;
    q->flags = p->flags;
    q->sizecode = p->sizecode;
    q->code = p->code;
    q->codeentry = p->code;
    q->sizek = p->sizek;
    q->k = p->k;
    q->sizep = p->sizep;
    q->debugname = p->debugname;
    q->bytecodeid = p->bytecodeid;
    q->lineinfo = p->lineinfo;
    q->abslineinfo = p->abslineinfo;
    q->sizelineinfo = p->sizelineinfo;
    q->linegaplog2 = p->linegaplog2;
    q->locvars = p->locvars;
    q->sizelocvars = p->sizelocvars;
    q->upvalues = p->upvalues;
    q->sizeupvalues = p->sizeupvalues;
    q->typeinfo = p->typeinfo;
    q->sizetypeinfo = p->sizetypeinfo;
    if (p->sizep > 0 && p->p) {
        q->p = luaM_newarray(L, p->sizep, Proto*, q->memcat);
        for (int i = 0; i < p->sizep; ++i) q->p[i] = p->p[i] ? cloneProto(L, p->p[i]) : nullptr;
    }
    return q;
}

Closure* cloneClosure(lua_State* L, Closure* c) {
    if (!c) return nullptr;
    Closure* out = nullptr;
    if (c->isC) {
        out = luaF_newCclosure(L, c->nupvalues, c->env);
        out->c.f = c->c.f;
        out->c.cont = c->c.cont;
        out->c.debugname = c->c.debugname;
        for (int i = 0; i < c->nupvalues; ++i) out->c.upvals[i] = c->c.upvals[i];
    } else {
        Proto* p = cloneProto(L, c->l.p);
        out = luaF_newLclosure(L, c->nupvalues, c->env, p);
        for (int i = 0; i < c->nupvalues; ++i) out->l.uprefs[i] = c->l.uprefs[i];
    }
    return out;
}

// Rewire `c` so calling it runs `donor`'s prototype with `donor`'s upvalue
// cells. Upvalue cells are shared: a hooked function keeps reading and writing
// the same closed or open upvalues.
void become(lua_State* L, Closure* c, Closure* donor) {
    if (c->nupvalues != donor->nupvalues) {
        // The closure was allocated for a fixed upvalue count; only a donor
        // with the same count can be installed in place.
        if (c->nupvalues < donor->nupvalues) return;
    }
    Proto* p = cloneProto(L, donor->l.p);
    c->l.p = p;
    c->stacksize = p->maxstacksize;
    for (int i = 0; i < c->nupvalues; ++i) setnilvalue(&c->l.uprefs[i]);
    c->nupvalues = donor->nupvalues;
    for (int i = 0; i < donor->nupvalues; ++i) c->l.uprefs[i] = donor->l.uprefs[i];
    c->env = donor->env;
    luaC_objbarrier(L, c, p);
}

// Maps every handle given to the caller to the original closure it restores to.
std::unordered_map<const Closure*, Closure*>& hookOriginal() {
    static std::unordered_map<const Closure*, Closure*> map;
    return map;
}

// A pristine clone of the original closure, taken before the first hook.
std::unordered_map<const Closure*, std::shared_ptr<Closure>>& pristine() {
    static std::unordered_map<const Closure*, std::shared_ptr<Closure>> map;
    return map;
}

std::unordered_map<const Closure*, bool>& executorClosures() {
    static std::unordered_map<const Closure*, bool> map;
    return map;
}

Closure* closureAt(lua_State* L, int idx) {
    const TValue* o = luaA_toobject(L, idx);
    if (!o || !ttisfunction(o)) return nullptr;
    return clvalue(o);
}

void pushClosure(lua_State* L, Closure* c) {
    luaC_checkGC(L);
    TValue v;
    setclvalue(L, &v, c);
    luaA_pushvalue(L, &v);
}

Proto* protoAt(lua_State* L, int idx) {
    Closure* c = closureAt(L, idx);
    if (!c || c->isC) return nullptr;
    return c->l.p;
}

void pushValue(lua_State* L, const TValue* v) {
    if (!v || ttisnil(v)) { lua_pushnil(L); return; }
    luaA_pushvalue(L, v);
}

std::string stringOf(TString* s) { return s ? std::string(getstr(s), s->len) : std::string(); }

// ---------------------------------------------------------------------------
// GC visitor
// ---------------------------------------------------------------------------
void collectGc(lua_State* L, int wantType, std::vector<void*>& out) {
    out.clear();
    struct Ctx { int type; std::vector<void*>* out; };
    Ctx ctx{wantType, &out};
    luaM_visitgco(L, &ctx, [](void* context, lua_Page*, GCObject* gco) -> bool {
        Ctx* c = static_cast<Ctx*>(context);
        if (gco && gco->gch.tt == c->type) c->out->push_back(gco);
        return false;
    });
}

// Registry table: expose the main thread's registry as a read/write table of
// its integer refs (what getreg() returns).
int pushRegistry(lua_State* L) {
    lua_pushvalue(L, LUA_REGISTRYINDEX);
    return 1;
}

} // namespace

// ---------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------
IntResult hook_function(lua_State* L, int targetIndex, int hookIndex) {
    Closure* target = closureAt(L, targetIndex);
    Closure* hook = closureAt(L, hookIndex);
    if (!target || !hook || target->isC || hook->isC) return {0, false, false};
    if (target->nupvalues != hook->nupvalues) return {0, false, false};

    if (pristine().find(target) == pristine().end()) {
        Closure* snapshot = cloneClosure(L, target);
        pristine()[target] = std::shared_ptr<Closure>(snapshot, [](Closure*) {});
        if (hookOriginal().find(target) == hookOriginal().end()) hookOriginal()[target] = target;
    }
    // The handle returned to the caller: a clone that also runs the hook.
    Closure* handle = cloneClosure(L, target);
    if (!handle) return {0, false, false};
    hookOriginal()[handle] = hookOriginal()[target];
    become(L, handle, hook);
    // The engine entry: now runs the hook.
    become(L, target, hook);
    pushClosure(L, handle);
    return {1, true, true};
}

IntResult restore_function(lua_State* L, int targetIndex) {
    Closure* target = closureAt(L, targetIndex);
    if (!target) return {0, false, false};
    auto orig = hookOriginal().find(target);
    auto snap = pristine().find(target);
    if (orig == hookOriginal().end() || snap == pristine().end()) return {0, false, false};
    Closure* real = snap->second.get();
    int count = orig->second == target ? 1 : 0;
    become(L, target, real);
    if (orig->second != target) { become(L, orig->second, real); ++count; }
    hookOriginal().erase(target);
    return {0, count > 0, count > 0};
}

IntResult hook_metamethod(lua_State* L, int objectIndex, int nameIndex, int hookIndex) {
    if (lua_type(L, nameIndex) != LUA_TSTRING) return {0, false, false};
    std::string name = lua_tostring(L, nameIndex);
    if (!lua_getmetatable(L, objectIndex)) return {0, false, false};
    const int meta = lua_gettop(L);
    lua_getfield(L, meta, name.c_str());
    const int slot = lua_gettop(L);
    Closure* original = closureAt(L, slot);
    Closure* hook = closureAt(L, hookIndex);
    if (!original || !hook || original->isC || hook->isC) { lua_pop(L, 2); return {0, false, false}; }
    if (original->nupvalues != hook->nupvalues) { lua_pop(L, 2); return {0, false, false}; }
    // The caller gets the original closure itself as the handle.
    if (pristine().find(original) == pristine().end()) {
        Closure* snapshot = cloneClosure(L, original);
        pristine()[original] = std::shared_ptr<Closure>(snapshot, [](Closure*) {});
        if (hookOriginal().find(original) == hookOriginal().end()) hookOriginal()[original] = original;
    }
    Closure* entry = cloneClosure(L, original);
    if (!entry) { lua_pop(L, 2); return {0, false, false}; }
    hookOriginal()[entry] = hookOriginal()[original];
    become(L, entry, hook);
    // Replace the metamethod in the metatable, then push the original as the
    // return value (the stack still has it at `slot`).
    lua_pushvalue(L, meta);
    lua_pushvalue(L, nameIndex);
    TValue v; setclvalue(L, &v, entry);
    luaA_pushvalue(L, &v);
    lua_settable(L, -3);
    lua_settop(L, slot);
    return {1, true, true};
}

int clone_function(lua_State* L, int funcIndex) {
    Closure* c = closureAt(L, funcIndex);
    if (!c) return 0;
    Closure* copy = cloneClosure(L, c);
    if (!copy) return 0;
    pushClosure(L, copy);
    return 1;
}

void mark_executor(lua_State* L, int funcIndex) {
    Closure* c = closureAt(L, funcIndex);
    if (c) executorClosures()[c] = true;
}

int is_executor_closure(lua_State* L, int funcIndex) {
    Closure* c = closureAt(L, funcIndex);
    if (!c) return 0;
    lua_pushboolean(L, (c->isC || executorClosures().count(c) > 0) ? 1 : 0);
    return 1;
}

int get_function_hash(lua_State* L, int funcIndex) {
    Closure* c = closureAt(L, funcIndex);
    if (!c || c->isC) return 0;
    Proto* p = c->l.p;
    std::string data;
    data.append(reinterpret_cast<const char*>(p->code), size_t(p->sizecode) * sizeof(Instruction));
    for (int i = 0; i < p->sizek; ++i) {
        const TValue* k = &p->k[i];
        if (ttisstring(k)) data.append(getstr(tsvalue(k)), tsvalue(k)->len);
        else if (ttisnumber(k)) { char b[8]; std::memcpy(b, &nvalue(k), 8); data.append(b, 8); }
        else if (ttisboolean(k)) data.push_back(char(bvalue(k)));
    }
    const auto digest = sha256_bytes(data);
    const std::string hex = digest ? *digest : std::string();
    lua_pushlstring(L, hex.data(), hex.size());
    return 1;
}

// ---------------------------------------------------------------------------
// debug library
// ---------------------------------------------------------------------------
int debug_get_constants(lua_State* L, int funcIndex) {
    Proto* p = protoAt(L, funcIndex);
    lua_createtable(L, p ? p->sizek : 0, 0);
    if (!p) return 1;
    for (int i = 0; i < p->sizek; ++i) {
        pushValue(L, &p->k[i]);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

int debug_set_constant(lua_State* L, int funcIndex, int index, int valueIndex) {
    Proto* p = protoAt(L, funcIndex);
    if (!p || index < 1 || index > p->sizek) return 0;
    const TValue* v = luaA_toobject(L, valueIndex);
    if (!v) return 0;
    switch (ttype(v)) {
    case LUA_TNIL: setnilvalue(&p->k[index - 1]); break;
    case LUA_TBOOLEAN: setbvalue(&p->k[index - 1], bvalue(v)); break;
    case LUA_TNUMBER: setnvalue(&p->k[index - 1], nvalue(v)); break;
    case LUA_TSTRING: setsvalue(L, &p->k[index - 1], tsvalue(v)); break;
    default: break;
    }
    return 0;
}

int debug_get_protos(lua_State* L, int funcIndex, bool) {
    Closure* c = closureAt(L, funcIndex);
    if (!c || c->isC) { lua_newtable(L); return 1; }
    Proto* p = c->l.p;
    lua_createtable(L, p->sizep, 0);
    for (int i = 0; i < p->sizep; ++i) {
        Closure* child = luaF_newLclosure(L, p->p[i]->nups, c->env, p->p[i]);
        pushClosure(L, child);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

int debug_get_upvalues(lua_State* L, int funcIndex) {
    Closure* c = closureAt(L, funcIndex);
    if (!c || c->isC) { lua_newtable(L); return 1; }
    lua_createtable(L, c->nupvalues, 0);
    for (int i = 0; i < c->nupvalues; ++i) {
        TValue* cell = &c->l.uprefs[i];
        if (ttisupval(cell)) { UpVal* uv = upvalue(cell); pushValue(L, uv ? uv->v : nullptr); }
        else pushValue(L, cell);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

int debug_set_upvalue(lua_State* L, int funcIndex, int index, int valueIndex) {
    Closure* c = closureAt(L, funcIndex);
    if (!c || c->isC || index < 1 || index > c->nupvalues) return 0;
    const TValue* v = luaA_toobject(L, valueIndex);
    if (!v) return 0;
    TValue* cell = &c->l.uprefs[index - 1];
    if (ttisupval(cell)) { UpVal* uv = upvalue(cell); if (uv && uv->v) { setobj(L, uv->v, v); luaC_barrier(L, uv, v); } }
    else { setobj(L, cell, v); luaC_barrier(L, c, v); }
    return 0;
}

int debug_get_stack(lua_State*, int, int) { return 0; }

// ---------------------------------------------------------------------------
// GC
// ---------------------------------------------------------------------------
void gc_functions(lua_State* L, std::vector<void*>& out) { collectGc(L, LUA_TFUNCTION, out); }
void gc_tables(lua_State* L, std::vector<void*>& out) { collectGc(L, LUA_TTABLE, out); }
void registry_table(lua_State* L, int) { pushRegistry(L); }

// ---------------------------------------------------------------------------
// threads
// ---------------------------------------------------------------------------
int thread_script(lua_State*, int) { return 0; }

// ---------------------------------------------------------------------------
// bytecode
// ---------------------------------------------------------------------------
std::string compile_bytecode(std::string_view source) {
    lua_CompileOptions options{};
    size_t size = 0;
    char* out = luau_compile(source.data(), source.size(), &options, &size);
    if (!out) return {};
    std::string result(out, size);
    std::free(out);
    return result;
}

int load_bytecode(lua_State* L, std::string_view bytecode, std::string_view chunkName) {
    std::string name(chunkName);
    return luau_load(L, name.c_str(), bytecode.data(), bytecode.size(), 0);
}

std::string sha384_hex(std::string_view data) {
    return sha256_bytes(data).value_or(std::string());
}

IntResult set_raw_metatable(lua_State* L, int objectIndex, int metaIndex) {
    const TValue* o = luaA_toobject(L, objectIndex);
    if (!o) return {0, false, false};
    if (ttistable(o)) {
        if (lua_type(L, metaIndex) == LUA_TNIL) {
            hvalue(o)->metatable = nullptr;
            return {0, true, true};
        }
        const TValue* m = luaA_toobject(L, metaIndex);
        if (!m || !ttistable(m)) return {0, false, false};
        hvalue(o)->metatable = hvalue(m);
        luaC_objbarrier(L, hvalue(o), hvalue(m));
        return {0, true, true};
    }
    if (ttisfunction(o)) {
        return {0, false, false};
    }
    return {0, false, false};
}

std::string last_namecall() { return {}; }

// ---------------------------------------------------------------------------
// decompiler entry points
// ---------------------------------------------------------------------------
std::string decompile(lua_State*, int) { return {}; }
std::string disassemble(lua_State*, int) { return {}; }
std::string decompile_bytecode(std::string_view bytecode) { return luau_dec::decompile(std::string(bytecode)); }
std::string disassemble_bytecode(std::string_view bytecode) { return luau_dec::disassemble(std::string(bytecode)); }

// A Luau function has no source text at runtime; the decompiler reads the
// serialized chunk format, so a function is decompiled through its prototype
// when the bytecode is not a string handed in by the script.
std::string decompile_function(lua_State* L, int funcIndex) {
    Closure* c = closureAt(L, funcIndex);
    if (!c || c->isC || !c->l.p) return {};
    return luau_dec::decompile_proto(c->l.p);
}
std::string disassemble_function(lua_State* L, int funcIndex) {
    Closure* c = closureAt(L, funcIndex);
    if (!c || c->isC || !c->l.p) return {};
    return luau_dec::disassemble_proto(c->l.p);
}

} // namespace cae::native
