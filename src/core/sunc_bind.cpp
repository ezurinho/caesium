// C helpers behind the sUNC Luau layer.
//
// Each *_raw function below is a thin wrapper around luau_native.hpp: the Lua
// side (sunc_lib.cpp) does argument checking, bookkeeping and aliases; this
// file only translates stack values and result lists.

#include "core/sunc_bind.hpp"
#include "core/luau_native.hpp"

#include <lua.h>
#include <lualib.h>

#include "core/luau_internals.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace cae::sunc {

namespace {

// Push a native value (GCObject pointer) as the matching Luau type. The GC
// keeps it alive because the Lua side stores it in a table it holds.
// A garbage-collected value is pushed from its raw GC object pointer. The GC
// keeps it alive because the Lua side stores it in a table it holds.
void pushObject(lua_State* L, void* object, int type) {
    if (!object) {
        lua_pushnil(L);
        return;
    }
    const TValue* o = static_cast<const TValue*>(object);
    (void)type;
    luaA_pushvalue(L, o);
}

int pushObjects(lua_State* L, const std::vector<void*>& objects, int type) {
    lua_createtable(L, static_cast<int>(objects.size()), 0);
    for (size_t i = 0; i < objects.size(); ++i) {
        pushObject(L, objects[i], type);
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    return 1;
}

// ---- hooks -----------------------------------------------------------------
int l_hookfunction_raw(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    const auto r = native::hook_function(L, 1, 2);
    if (!r.ok) luaL_error(L, "hookfunction: these two functions cannot be hooked (%s)", "prototype mismatch");
    return r.results;
}

int l_restorefunction_raw(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    const auto r = native::restore_function(L, 1);
    if (!r.ok) luaL_error(L, "restorefunction: function is not hooked");
    return 0;
}

int l_hookmetamethod_raw(lua_State* L) {
    luaL_checkany(L, 1);
    luaL_checkstring(L, 2);
    luaL_checktype(L, 3, LUA_TFUNCTION);
    const auto r = native::hook_metamethod(L, 1, 2, 3);
    if (!r.ok) luaL_error(L, "hookmetamethod: cannot hook that metamethod");
    return r.results;
}

int l_clonefunction_raw(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    if (native::clone_function(L, 1) != 1) luaL_error(L, "clonefunction: could not clone");
    return 1;
}

int l_isexecutorclosure_raw(lua_State* L) {
    if (lua_type(L, 1) != LUA_TFUNCTION) { lua_pushboolean(L, 0); return 1; }
    return native::is_executor_closure(L, 1);
}

int l_getfunctionhash_raw(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    if (lua_iscfunction(L, 1)) luaL_error(L, "getfunctionhash: C closures have no bytecode hash");
    if (native::get_function_hash(L, 1) != 1) luaL_error(L, "getfunctionhash: no bytecode available");
    return 1;
}

// ---- debug -----------------------------------------------------------------
int l_debuggetconstants_raw(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    return native::debug_get_constants(L, 1);
}

int l_debugsetconstant_raw(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    const int index = luaL_checkinteger(L, 2);
    luaL_checkany(L, 3);
    native::debug_set_constant(L, 1, index, 3);
    return 0;
}

int l_debuggetprotos_raw(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    return native::debug_get_protos(L, 1, lua_toboolean(L, 2) != 0);
}

int l_debuggetupvalues_raw(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    return native::debug_get_upvalues(L, 1);
}

int l_debugsetupvalue_raw(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    const int index = luaL_checkinteger(L, 2);
    luaL_checkany(L, 3);
    native::debug_set_upvalue(L, 1, index, 3);
    return 0;
}

int l_debuggetstack_raw(lua_State* L) {
    const int level = static_cast<int>(luaL_optinteger(L, 1, 0));
    const int index = static_cast<int>(luaL_optinteger(L, 2, 0));
    return native::debug_get_stack(L, level, index);
}

int l_debugsetstack_raw(lua_State* L) {
    const int level = static_cast<int>(luaL_optinteger(L, 1, 0));
    const int index = static_cast<int>(luaL_optinteger(L, 2, 0));
    luaL_checkany(L, 3);
    native::debug_set_stack(L, level, index, 3);
    return 0;
}

// ---- GC --------------------------------------------------------------------
int l_gcfunctions_raw(lua_State* L) {
    std::vector<void*> out;
    native::gc_functions(L, out);
    return pushObjects(L, out, LUA_TFUNCTION);
}

int l_gctables_raw(lua_State* L) {
    std::vector<void*> out;
    native::gc_tables(L, out);
    return pushObjects(L, out, LUA_TTABLE);
}

int l_getreg_raw(lua_State* L) {
    native::registry_table(L, 0);
    return 1;
}

int l_getconnections_raw(lua_State* L) {
    // Every signal in the sandbox keeps its connections in a plain table on
    // the signal object: { Function = fn, Enabled = true }.
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_getfield(L, 1, "_connections");
    if (lua_type(L, -1) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, 1, "_connections");
    }
    return 1;
}

// ---- encoding --------------------------------------------------------------
std::string base64Encode(const std::string& in) {
    static const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((in.size() + 2) / 3) * 4);
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        uint32_t v = (uint32_t(uint8_t(in[i])) << 16) | (uint32_t(uint8_t(in[i + 1])) << 8) | uint32_t(uint8_t(in[i + 2]));
        out += table[(v >> 18) & 63]; out += table[(v >> 12) & 63]; out += table[(v >> 6) & 63]; out += table[v & 63];
    }
    if (i + 1 == in.size()) {
        uint32_t v = uint32_t(uint8_t(in[i])) << 16;
        out += table[(v >> 18) & 63]; out += table[(v >> 12) & 63]; out += "==";
    } else if (i + 2 == in.size()) {
        uint32_t v = (uint32_t(uint8_t(in[i])) << 16) | (uint32_t(uint8_t(in[i + 1])) << 8);
        out += table[(v >> 18) & 63]; out += table[(v >> 12) & 63]; out += table[(v >> 6) & 63]; out += '=';
    }
    return out;
}

bool base64Decode(const std::string& in, std::string& out, std::string& error) {
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    out.clear();
    uint32_t buffer = 0;
    int bits = 0;
    int padding = 0;
    for (char c : in) {
        if (c == '=') { ++padding; continue; }
        if (c == '\r' || c == '\n' || c == ' ') continue;
        const int v = value(c);
        if (v < 0) { error = "base64decode: invalid character"; return false; }
        buffer = (buffer << 6) | uint32_t(v);
        bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back(char((buffer >> bits) & 0xFF)); }
    }
    (void)padding;
    return true;
}

int l_base64encode_raw(lua_State* L) {
    size_t length = 0;
    const char* text = luaL_checklstring(L, 1, &length);
    const std::string out = base64Encode(std::string(text, length));
    lua_pushlstring(L, out.data(), out.size());
    return 1;
}

int l_base64decode_raw(lua_State* L) {
    size_t length = 0;
    const char* text = luaL_checklstring(L, 1, &length);
    std::string out, error;
    if (!base64Decode(std::string(text, length), out, error)) luaL_error(L, "%s", error.c_str());
    lua_pushlstring(L, out.data(), out.size());
    return 1;
}

// LZ4 block format: real match finding with hash table, 64 KiB window.
std::string lz4Compress(const std::string& in) {
    if (in.empty()) return {};
    const int kHashLog = 12;
    const int kMaxDist = 65535;
    std::vector<int> table(size_t(1) << kHashLog, -1);
    auto hash4 = [&](size_t p) -> int {
        uint32_t v; std::memcpy(&v, in.data() + p, 4);
        return int((v * 2654435761u) >> (32 - kHashLog));
    };
    std::string out;
    size_t anchor = 0;
    size_t p = 0;
    if (in.size() > 12) {
        while (p + 4 <= in.size()) {
            const int h = hash4(p);
            const int ref = table[size_t(h)];
            table[size_t(h)] = int(p);
            if (ref >= 0 && int(p) - ref <= kMaxDist && std::memcmp(in.data() + ref, in.data() + p, 4) == 0) {
                // extend match
                size_t len = 4;
                while (p + len < in.size() && in[size_t(ref) + len] == in[p + len] && len < 65535 + 4) ++len;
                // literals before the match
                size_t lit = p - anchor;
                const size_t match = len - 4;
                unsigned char token = 0;
                if (lit >= 15) { token = 0xF0; } else token = static_cast<unsigned char>(lit << 4);
                if (match >= 15) token |= 0x0F;
                out.push_back(static_cast<char>(token));
                if (lit >= 15) {
                    size_t rem = lit - 15;
                    while (rem >= 255) { out.push_back(static_cast<char>(255)); rem -= 255; }
                    out.push_back(static_cast<char>(rem));
                }
                out.append(in, anchor, lit);
                const uint16_t offset = static_cast<uint16_t>(p - size_t(ref));
                out.push_back(static_cast<char>(offset & 0xFF));
                out.push_back(static_cast<char>(offset >> 8));
                if (match >= 15) {
                    size_t rem = match - 15;
                    while (rem >= 255) { out.push_back(static_cast<char>(255)); rem -= 255; }
                    out.push_back(static_cast<char>(rem));
                }
                p += len;
                anchor = p;
                continue;
            }
            ++p;
        }
    }
    // final literals
    size_t lit = in.size() - anchor;
    if (lit > 0) {
        unsigned char token = lit >= 15 ? 0xF0 : static_cast<unsigned char>(lit << 4);
        out.push_back(static_cast<char>(token));
        if (lit >= 15) {
            size_t rem = lit - 15;
            while (rem >= 255) { out.push_back(static_cast<char>(255)); rem -= 255; }
            out.push_back(static_cast<char>(rem));
        }
        out.append(in, anchor, lit);
    }
    return out;
}

bool lz4Decompress(const std::string& in, std::string& out) {
    out.clear();
    size_t p = 0;
    const size_t n = in.size();
    while (p < n) {
        const unsigned char token = static_cast<unsigned char>(in[p++]);
        size_t lit = token >> 4;
        if (lit == 15) {
            unsigned char b;
            do { if (p >= n) return false; b = static_cast<unsigned char>(in[p++]); lit += b; } while (b == 255);
        }
        if (p + lit > n) return false;
        out.append(in, p, lit);
        p += lit;
        if (p >= n) break;
        if (p + 2 > n) return false;
        const uint16_t offset = uint16_t(static_cast<unsigned char>(in[p])) | uint16_t(uint16_t(static_cast<unsigned char>(in[p + 1])) << 8);
        p += 2;
        if (offset == 0 || offset > out.size()) return false;
        size_t match = token & 0x0F;
        if (match == 15) {
            unsigned char b;
            do { if (p >= n) return false; b = static_cast<unsigned char>(in[p++]); match += b; } while (b == 255);
        }
        match += 4;
        const size_t start = out.size() - offset;
        for (size_t i = 0; i < match; ++i) out.push_back(out[start + i]);
    }
    return true;
}

int l_lz4compress_raw(lua_State* L) {
    size_t length = 0;
    const char* text = luaL_checklstring(L, 1, &length);
    const std::string out = lz4Compress(std::string(text, length));
    lua_pushlstring(L, out.data(), out.size());
    return 1;
}

int l_lz4decompress_raw(lua_State* L) {
    size_t length = 0;
    const char* text = luaL_checklstring(L, 1, &length);
    std::string out;
    if (!lz4Decompress(std::string(text, length), out)) luaL_error(L, "lz4decompress: invalid LZ4 data");
    lua_pushlstring(L, out.data(), out.size());
    return 1;
}

// ---- bytecode --------------------------------------------------------------
int l_compilebytecode_raw(lua_State* L) {
    size_t length = 0;
    const char* source = luaL_checklstring(L, 1, &length);
    const std::string out = native::compile_bytecode(std::string_view(source, length));
    if (out.empty()) { lua_pushnil(L); return 1; }
    lua_pushlstring(L, out.data(), out.size());
    return 1;
}

int l_loadbytecode_raw(lua_State* L) {
    size_t length = 0;
    const char* data = luaL_checklstring(L, 1, &length);
    const char* name = luaL_optlstring(L, 2, "=bytecode", nullptr);
    if (native::load_bytecode(L, std::string_view(data, length), name) != 0) {
        lua_pushnil(L);
        lua_insert(L, -2);
        return 2;
    }
    native::mark_executor(L, -1);
    return 1;
}

int l_sha384_raw(lua_State* L) {
    size_t length = 0;
    const char* data = luaL_checklstring(L, 1, &length);
    const std::string out = native::sha384_hex(std::string_view(data, length));
    lua_pushlstring(L, out.data(), out.size());
    return 1;
}

// ---- misc ------------------------------------------------------------------
int l_rawsetmetatable_raw(lua_State* L) {
    luaL_checkany(L, 1);
    luaL_checkany(L, 2);
    const auto r = native::set_raw_metatable(L, 1, 2);
    if (!r.ok) luaL_error(L, "setrawmetatable: cannot set this metatable");
    return 0;
}

int l_decompile_raw(lua_State* L) {
    if (lua_type(L, 1) == LUA_TSTRING) {
        size_t length = 0;
        const char* data = luaL_checklstring(L, 1, &length);
        const std::string out = native::decompile_bytecode(std::string_view(data, length));
        lua_pushlstring(L, out.data(), out.size());
        return 1;
    }
    if (lua_type(L, 1) == LUA_TFUNCTION) {
        const std::string out = native::decompile_function(L, 1);
        if (out.empty()) { lua_pushnil(L); return 1; }
        lua_pushlstring(L, out.data(), out.size());
        return 1;
    }
    luaL_error(L, "decompile: function or bytecode string expected");
    return 0;
}

int l_disassemble_raw(lua_State* L) {
    if (lua_type(L, 1) == LUA_TSTRING) {
        size_t length = 0;
        const char* data = luaL_checklstring(L, 1, &length);
        const std::string out = native::disassemble_bytecode(std::string_view(data, length));
        lua_pushlstring(L, out.data(), out.size());
        return 1;
    }
    if (lua_type(L, 1) == LUA_TFUNCTION) {
        const std::string out = native::disassemble_function(L, 1);
        if (out.empty()) { lua_pushnil(L); return 1; }
        lua_pushlstring(L, out.data(), out.size());
        return 1;
    }
    luaL_error(L, "disassemble: function or bytecode string expected");
    return 0;
}

int l_collectgarbage_raw(lua_State* L) {
    // A full collection happens while the chunk is running: the VM keeps its
    // live values on the stack, so this is the same as the base library's
    // collectgarbage("collect") that the sandbox does not expose.
    lua_gc(L, LUA_GCCOLLECT, 0);
    return 0;
}

int l_hookanchors_raw(lua_State* L) {
    lua_pushinteger(L, native::hook_anchor_count());
    return 1;
}

int l_namecallmethod_raw(lua_State* L) { lua_pushnil(L); return 1; }
int l_threadscript_raw(lua_State* L) { lua_pushnil(L); return 1; }

int l_threadfunction_raw(lua_State* L) {
    if (!lua_isthread(L, 1)) return 0;
    return native::thread_function(L, 1);
}

} // namespace

// ---- registration ----------------------------------------------------------

void register_helpers(lua_State* L) {
    static const luaL_Reg funcs[] = {
        {"hookfunction_raw", l_hookfunction_raw},
        {"hookanchors_raw", l_hookanchors_raw},
        {"collectgarbage_raw", l_collectgarbage_raw},
        {"restorefunction_raw", l_restorefunction_raw},
        {"hookmetamethod_raw", l_hookmetamethod_raw},
        {"clonefunction_raw", l_clonefunction_raw},
        {"isexecutorclosure_raw", l_isexecutorclosure_raw},
        {"getfunctionhash_raw", l_getfunctionhash_raw},
        {"debuggetconstants_raw", l_debuggetconstants_raw},
        {"debugsetconstant_raw", l_debugsetconstant_raw},
        {"debuggetprotos_raw", l_debuggetprotos_raw},
        {"debuggetupvalues_raw", l_debuggetupvalues_raw},
        {"debugsetupvalue_raw", l_debugsetupvalue_raw},
        {"debuggetstack_raw", l_debuggetstack_raw},
        {"debugsetstack_raw", l_debugsetstack_raw},
        {"gcfunctions_raw", l_gcfunctions_raw},
        {"gctables_raw", l_gctables_raw},
        {"getreg_raw", l_getreg_raw},
        {"getconnections_raw", l_getconnections_raw},
        {"base64encode_raw", l_base64encode_raw},
        {"base64decode_raw", l_base64decode_raw},
        {"lz4compress_raw", l_lz4compress_raw},
        {"lz4decompress_raw", l_lz4decompress_raw},
        {"compilebytecode_raw", l_compilebytecode_raw},
        {"loadbytecode_raw", l_loadbytecode_raw},
        {"sha384_raw", l_sha384_raw},
        {"rawsetmetatable_raw", l_rawsetmetatable_raw},
        {"decompile_raw", l_decompile_raw},
        {"disassemble_raw", l_disassemble_raw},
        {"namecallmethod_raw", l_namecallmethod_raw},
        {"threadscript_raw", l_threadscript_raw},
        {"threadfunction_raw", l_threadfunction_raw},
        {nullptr, nullptr},
    };
    // The helpers live in a table the Luau bootstrap reads once, so the
    // global sandbox stays clean.
    lua_newtable(L);
    for (const luaL_Reg* entry = funcs; entry->name; ++entry) {
        lua_pushcclosure(L, entry->func, entry->name, 0);
        lua_setfield(L, -2, entry->name);
    }
    lua_setglobal(L, "__caesium_sunc");
}

} // namespace cae::sunc
