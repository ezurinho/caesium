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
    q->code = nullptr;
    q->codeentry = nullptr;
    q->sizek = p->sizek;
    q->k = nullptr;
    q->sizep = p->sizep;
    q->debugname = p->debugname;
    q->bytecodeid = p->bytecodeid;
    q->lineinfo = nullptr;
    q->abslineinfo = nullptr;
    q->sizelineinfo = p->sizelineinfo;
    q->linegaplog2 = p->linegaplog2;
    q->locvars = nullptr;
    q->sizelocvars = p->sizelocvars;
    q->upvalues = nullptr;
    q->sizeupvalues = p->sizeupvalues;
    q->typeinfo = nullptr;
    q->sizetypeinfo = p->sizetypeinfo;
    // The clone shares the immutable arrays of the original (code, constants,
    // debug info); only the links the collector walks are per-clone. The
    // executable side (JIT data, feedback, laziness) is left empty: the
    // original proto owns those pointers and freeing the clone must not
    // release them twice.
    q->execdata = nullptr;
    q->exectarget = 0;
    q->execcount = 0;
    q->execflags = 0;
    q->feedbackvec = nullptr;
    q->feedbackvecsize = 0;
    q->debuginsn = nullptr;
    q->lazychunk = nullptr;
    // Deep clone: the collector frees a proto's code, constants, debug arrays
    // and children through the proto's own pointers. A clone that pointed at
    // the original's arrays would be freed twice (or read after free) once
    // either proto is collected, so each clone gets its own copy of everything
    // luaF_freeproto releases.
    if (p->sizecode > 0 && p->code) {
        q->code = luaM_newarray(L, p->sizecode, Instruction, q->memcat);
        std::memcpy(q->code, p->code, sizeof(Instruction) * static_cast<size_t>(p->sizecode));
        q->codeentry = q->code;
    }
    if (p->sizek > 0 && p->k) {
        q->k = luaM_newarray(L, p->sizek, TValue, q->memcat);
        std::memcpy(q->k, p->k, sizeof(TValue) * static_cast<size_t>(p->sizek));
    }
    if (p->sizelineinfo > 0 && p->lineinfo) {
        q->lineinfo = luaM_newarray(L, p->sizelineinfo, uint8_t, q->memcat);
        std::memcpy(q->lineinfo, p->lineinfo, sizeof(uint8_t) * static_cast<size_t>(p->sizelineinfo));
    }
    if (p->abslineinfo) {
        const int count = (p->sizecode >> p->linegaplog2) + (p->sizecode & ((1 << p->linegaplog2) - 1) ? 1 : 0) + 1;
        q->abslineinfo = luaM_newarray(L, count, int, q->memcat);
        std::memcpy(q->abslineinfo, p->abslineinfo, sizeof(int) * static_cast<size_t>(count));
    }
    if (p->sizelocvars > 0 && p->locvars) {
        q->locvars = luaM_newarray(L, p->sizelocvars, LocVar, q->memcat);
        std::memcpy(q->locvars, p->locvars, sizeof(LocVar) * static_cast<size_t>(p->sizelocvars));
    }
    if (p->sizeupvalues > 0 && p->upvalues) {
        q->upvalues = luaM_newarray(L, p->sizeupvalues, TString*, q->memcat);
        std::memcpy(q->upvalues, p->upvalues, sizeof(TString*) * static_cast<size_t>(p->sizeupvalues));
    }
    if (p->sizetypeinfo > 0 && p->typeinfo) {
        q->typeinfo = luaM_newarray(L, p->sizetypeinfo, uint8_t, q->memcat);
        std::memcpy(q->typeinfo, p->typeinfo, sizeof(uint8_t) * static_cast<size_t>(p->sizetypeinfo));
    }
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
    if (p->maxstacksize > c->stacksize) c->stacksize = p->maxstacksize;
    for (int i = 0; i < c->nupvalues; ++i) setnilvalue(&c->l.uprefs[i]);
    c->nupvalues = donor->nupvalues;
    for (int i = 0; i < donor->nupvalues; ++i) c->l.uprefs[i] = donor->l.uprefs[i];
    c->env = donor->env;
    luaC_objbarrier(L, c, p);
}

// Hook anchors are per lua_State. Each hook keeps the target closure, the
// installed hook closure and a pristine clone of the first original, plus
// every handle ever returned to the caller. The VM does not emit write
// barriers when raw pointers are rewired, and a later collector only sees the
// closures still reachable from the Lua side. Keeping the GC objects reachable
// from the registry (through a table the helper owns) makes hooks survive any
// number of collections and lets a later chunk restore the original.
struct HookAnchor {
    Closure* target = nullptr;
    Closure* original = nullptr;  // pristine clone taken before the first hook
    Closure* first = nullptr;     // the closure as it was before the first hook
    std::vector<Closure*> handles;
};

struct HookStore {
    std::unordered_map<const Closure*, HookAnchor> anchors;
    std::unordered_map<const Closure*, Closure*> byHandle;
};

std::unordered_map<lua_State*, HookStore>& hookStores() {
    static std::unordered_map<lua_State*, HookStore> map;
    return map;
}

HookStore& hookStore(lua_State* L) {
    // Hooks belong to the VM, not to the script thread that set them: every
    // chunk runs in its own coroutine, so key the store by the main thread.
    return hookStores()[lua_mainthread(L)];
}

// The anchor table lives in the registry under a key the GC marks: the
// registry is a root, and arrays in a table are traversed by the collector.
const char kAnchorKey[] = "caesium.hook_anchors";
const char kAnchorMeta[] = "caesium.hook_anchors.meta";

void pushAnchors(lua_State* L, bool create) {
    lua_getfield(L, LUA_REGISTRYINDEX, kAnchorKey);
    if (lua_type(L, -1) == LUA_TTABLE || !create) return;
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setfield(L, LUA_REGISTRYINDEX, kAnchorKey);
}

// Anchors a closure in the registry (a GC root) under a light userdata key
// derived from its pointer, so every live hook closure is a strong root and
// survives any number of collections.
void anchorClosure(lua_State* L, Closure* c) {
    if (!c) return;
    TValue v;
    setclvalue(L, &v, c);
    luaA_pushvalue(L, &v);
    lua_rawsetp(L, LUA_REGISTRYINDEX, c);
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
    HookStore& store = hookStore(L);
    HookAnchor& anchor = store.anchors[target];
    if (!anchor.target) {
        anchor.target = target;
        anchor.first = target;
        anchor.original = cloneClosure(L, target);
        anchorClosure(L, anchor.first);
        anchorClosure(L, anchor.original);
    }
    // The handle returned to the caller: a clone that runs the hook body but
    // keeps the pristine original reachable from the table.
    Closure* handle = cloneClosure(L, target);
    if (!handle) return {0, false, false};
    become(L, handle, hook);
    anchor.handles.push_back(handle);
    store.byHandle[handle] = target;
    anchorClosure(L, handle);
    // The engine entry: now runs the hook.
    become(L, target, hook);
    pushClosure(L, handle);
    return {1, true, true};
}

IntResult restore_function(lua_State* L, int targetIndex) {
    Closure* target = closureAt(L, targetIndex);
    if (!target) return {0, false, false};
    HookStore& store = hookStore(L);
    Closure* key = target;
    auto byHandle = store.byHandle.find(target);
    if (byHandle != store.byHandle.end()) key = byHandle->second;
    auto it = store.anchors.find(key);
    if (it == store.anchors.end() || !it->second.original) return {0, false, false};
    HookAnchor& anchor = it->second;
    become(L, anchor.target, anchor.original);
    anchorClosure(L, anchor.original);
    store.anchors.erase(it);
    store.byHandle.erase(target);
    return {0, true, true};
}

IntResult hook_metamethod(lua_State* L, int objectIndex, int nameIndex, int hookIndex) {
    if (lua_type(L, nameIndex) != LUA_TSTRING) return {0, false, false};
    const char* name = lua_tostring(L, nameIndex);
    if (!lua_getmetatable(L, objectIndex)) return {0, false, false};
    const int meta = lua_gettop(L);
    lua_getfield(L, meta, name);
    const int slot = lua_gettop(L);
    Closure* original = closureAt(L, slot);
    Closure* hook = closureAt(L, hookIndex);
    if (!original || !hook || original->isC || hook->isC) { lua_pop(L, 2); return {0, false, false}; }
    if (original->nupvalues != hook->nupvalues) { lua_pop(L, 2); return {0, false, false}; }
    HookStore& store = hookStore(L);
    HookAnchor& anchor = store.anchors[original];
    if (!anchor.target) {
        anchor.target = original;
        anchor.first = original;
        anchor.original = cloneClosure(L, original);
        anchorClosure(L, anchor.first);
        anchorClosure(L, anchor.original);
    }
    Closure* entry = cloneClosure(L, original);
    if (!entry) { lua_pop(L, 2); return {0, false, false}; }
    become(L, entry, hook);
    anchor.handles.push_back(entry);
    store.byHandle[entry] = original;
    anchorClosure(L, entry);
    lua_pushvalue(L, meta);
    lua_pushvalue(L, nameIndex);
    TValue v; setclvalue(L, &v, entry);
    luaA_pushvalue(L, &v);
    lua_settable(L, -3);
    lua_settop(L, slot);
    return {1, true, true};
}

int hook_anchor_count() {
    int total = 0;
    for (auto& entry : hookStores()) total += static_cast<int>(entry.second.anchors.size());
    return total;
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

int debug_get_stack(lua_State* L, int level, int index) {
    // Call chain: script -> debug.getstack (Lua) -> debuggetstack_raw (C) ->
    // l_debuggetstack_raw -> here, so the caller's level 1 is two frames up.
    const int lv = level + 2;
    if (level < 0 || index < 0) return 0;
    if (unsigned(lv) >= unsigned(L->ci - L->base_ci)) return 0;
    CallInfo* ci = L->ci - lv;
    if (index == 0) {
        lua_Debug ar{};
        if (!lua_getinfo(L, lv, "Sl", &ar)) return 0;
        lua_pushinteger(L, ar.currentline > 0 ? ar.currentline : ar.linedefined);
        return 1;
    }
    // Stack slot index: arguments first, then the frame's locals and temporaries.
    const int reg = index - 1;
    if (reg < 0 || ci->base + reg >= ci->top) {
        lua_pushnil(L);
        return 1;
    }
    luaC_threadbarrier(L);
    luaA_pushvalue(L, ci->base + reg);
    return 1;
}

IntResult debug_set_stack(lua_State* L, int level, int index, int valueIndex) {
    IntResult result;
    const int lv = level + 2;
    if (level < 0 || index <= 0) return result;
    if (unsigned(lv) >= unsigned(L->ci - L->base_ci)) return result;
    CallInfo* ci = L->ci - lv;
    const int reg = index - 1;
    if (reg < 0 || ci->base + reg >= ci->top) return result;
    TValue* from = L->base + (valueIndex - 1);
    setobj2s(L, ci->base + reg, from);
    result.ok = true;
    result.changed = true;
    return result;
}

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

int thread_function(lua_State* L, int threadIndex) {
    lua_State* co = lua_tothread(L, threadIndex);
    if (!co || !co->ci) return 0;
    const TValue* fn = co->ci->func;
    // A coroutine that has not started yet keeps its function just below the
    // top: the first resume calls it with no arguments.
    if (!fn || !ttisfunction(fn) || co->ci == co->base_ci) {
        fn = co->top > co->stack ? co->top - 1 : nullptr;
    }
    if (!fn || !ttisfunction(fn)) return 0;
    luaC_threadbarrier(L);
    luaA_pushvalue(L, fn);
    return 1;
}

// ---------------------------------------------------------------------------
// bytecode
// ---------------------------------------------------------------------------
std::string compile_bytecode(std::string_view source) {
    lua_CompileOptions options{};
    options.debugLevel = 2;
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
