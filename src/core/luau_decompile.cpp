// Luau bytecode disassembler and decompiler.
//
// Only depends on Luau.Bytecode (Bytecode.h + BytecodeUtils.h) so it builds for
// the portable tests as well as for caesium-core. It reads the serialized
// chunk produced by luau_compile (or getscriptbytecode) and produces:
//   - a readable listing (opcode, operands, constants) and
//   - Luau source that reproduces the control flow and expressions of the
//     original function as closely as the bytecode allows.
//
// Pipeline: decode every proto (constants, child protos, debug info, lines) ->
// linear scan with register expressions -> structured blocks for conditionals,
// while/repeat/for loops and generic iteration -> emit Luau.

#include "Luau/Bytecode.h"
#include "Luau/BytecodeUtils.h"

#include "lobject.h"
#include "lstring.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace cae::luau_dec {

namespace {

// ---------------------------------------------------------------------------
// Byte stream
// ---------------------------------------------------------------------------
struct Reader {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
    bool bad = false;

    bool need(size_t n) {
        if (bad || pos + n > size) { bad = true; return false; }
        return true;
    }
    uint8_t u8() { if (!need(1)) return 0; return data[pos++]; }
    uint32_t u32() {
        if (!need(4)) return 0;
        uint32_t v = uint32_t(data[pos]) | (uint32_t(data[pos + 1]) << 8) | (uint32_t(data[pos + 2]) << 16) | (uint32_t(data[pos + 3]) << 24);
        pos += 4;
        return v;
    }
    int32_t i32() { return int32_t(u32()); }
    double f64() { uint64_t lo = u32(); uint64_t hi = u32(); uint64_t bits = lo | (hi << 32); double d; std::memcpy(&d, &bits, sizeof d); return d; }
    float f32() { uint32_t bits = u32(); float f; std::memcpy(&f, &bits, sizeof f); return f; }
    uint32_t varint() {
        uint32_t result = 0, shift = 0;
        for (int i = 0; i < 5; ++i) {
            uint8_t b = u8();
            if (bad) break;
            result |= uint32_t(b & 127) << shift;
            if (!(b & 128)) break;
            shift += 7;
        }
        return result;
    }
    uint64_t varint64() {
        uint64_t result = 0; uint32_t shift = 0;
        for (int i = 0; i < 10; ++i) {
            uint8_t b = u8();
            if (bad) break;
            result |= uint64_t(b & 127) << shift;
            if (!(b & 128)) break;
            shift += 7;
        }
        return result;
    }
    std::string str() {
        uint32_t n = varint();
        if (n == 0 || bad) return {};
        if (!need(n)) return {};
        std::string out(reinterpret_cast<const char*>(data + pos), n);
        pos += n;
        return out;
    }
    void skip(size_t n) { if (need(n)) pos += n; }
};

struct Constant {
    enum Kind { Nil, Boolean, Number, String, Import, Table, Closure, Vector, TableWithConstants, Integer, ClassShape, VectorD, Other } kind = Other;
    bool boolean = false;
    double number = 0;
    std::string str;
    uint32_t importId = 0;
    std::vector<std::pair<int, int>> tableItems; // key constant index -> value constant index (-1 nil)
    std::vector<std::pair<Constant, Constant>> tableEntries; // live-proto table keys and values
    uint32_t keyCount = 0;
    uint32_t protoIndex = 0;
    double vx = 0, vy = 0, vz = 0, vw = 0;
};

struct Proto {
    int index = -1;
    uint8_t maxStack = 0;
    uint8_t numParams = 0;
    uint8_t numUpvalues = 0;
    bool vararg = false;
    uint8_t flags = 0;
    uint8_t typeVersion = 0;
    std::vector<uint32_t> code;
    std::vector<Constant> constants;
    std::vector<int> childProtos;
    std::vector<std::string> upvalueNames;
    std::vector<std::string> localNames;
    std::vector<uint8_t> localReg;
    std::vector<uint32_t> localStart, localEnd;
    std::vector<int> lines;
    int32_t lineDefined = 0;
    std::string debugName;
};

struct Chunk {
    uint8_t version = 0;
    uint8_t typesVersion = 0;
    std::vector<std::string> strings;
    std::vector<Proto> protos;
    int mainProto = 0;
    bool ok = false;
};

Constant readConstant(Reader& r, uint8_t type, const std::vector<std::string>& strings) {
    Constant c;
    switch (type) {
    case LBC_CONSTANT_NIL: c.kind = Constant::Nil; break;
    case LBC_CONSTANT_BOOLEAN: c.kind = Constant::Boolean; c.boolean = r.u8() != 0; break;
    case LBC_CONSTANT_NUMBER: c.kind = Constant::Number; c.number = r.f64(); break;
    case LBC_CONSTANT_STRING: {
        uint32_t id = r.varint();
        c.kind = Constant::String;
        c.str = (id != 0 && id - 1 < strings.size()) ? strings[id - 1] : std::string();
        } break;
    case LBC_CONSTANT_IMPORT: c.kind = Constant::Import; c.importId = r.u32(); break;
    case LBC_CONSTANT_TABLE: {
        c.kind = Constant::Table;
        c.keyCount = r.varint();
        for (uint32_t i = 0; i < c.keyCount; ++i) c.tableItems.push_back({int(r.varint()), -1});
        } break;
    case LBC_CONSTANT_TABLE_WITH_CONSTANTS: {
        c.kind = Constant::TableWithConstants;
        c.keyCount = r.varint();
        for (uint32_t i = 0; i < c.keyCount; ++i) {
            int k = int(r.varint());
            int v = r.i32();
            c.tableItems.push_back({k, v});
        }
        } break;
    case LBC_CONSTANT_CLOSURE: c.kind = Constant::Closure; c.protoIndex = r.varint(); break;
    case LBC_CONSTANT_VECTOR: c.kind = Constant::Vector; c.vx = r.f32(); c.vy = r.f32(); c.vz = r.f32(); c.vw = r.f32(); break;
    case LBC_CONSTANT_VECTORD: c.kind = Constant::VectorD; c.vx = r.f64(); c.vy = r.f64(); c.vz = r.f64(); c.vw = r.f64(); break;
    case LBC_CONSTANT_INTEGER_DEPRECATED: c.kind = Constant::Integer; c.number = double(int64_t(r.varint64())); break;
    case LBC_CONSTANT_CLASS_SHAPE: {
        c.kind = Constant::ClassShape;
        r.varint(); r.u8(); r.u8();
        uint32_t props = r.varint(); uint32_t methods = r.varint();
        for (uint32_t i = 0; i < props + methods; ++i) r.varint();
        } break;
    default: c.kind = Constant::Other; break;
    }
    return c;
}

std::string readStringRef(Reader& r, const std::vector<std::string>& strings) {
    uint32_t id = r.varint();
    if (id == 0 || id - 1 >= strings.size()) return {};
    return strings[id - 1];
}

Proto decodeProto(Reader& r, Chunk& chunk, int index) {
    Proto p;
    p.index = index;
    p.maxStack = r.u8();
    p.numParams = r.u8();
    p.numUpvalues = r.u8();
    p.vararg = r.u8() != 0;
    if (chunk.version >= 4) {
        p.flags = r.u8();
        if (chunk.typesVersion == 1) {
            uint32_t ts = r.varint();
            r.skip(ts);
        } else {
            uint32_t ts = r.varint();
            r.skip(ts);
        }
    }

    int32_t codeSize = int32_t(r.varint());
    if (codeSize < 0 || codeSize > 1 << 22) { r.bad = true; return p; }
    p.code.resize(size_t(codeSize));
    for (int32_t i = 0; i < codeSize; ++i) p.code[size_t(i)] = r.u32();

    int32_t constCount = int32_t(r.varint());
    if (constCount < 0 || constCount > 1 << 22) { r.bad = true; return p; }
    p.constants.resize(size_t(constCount));
    for (int32_t i = 0; i < constCount; ++i) {
        uint8_t t = r.u8();
        p.constants[size_t(i)] = readConstant(r, t, chunk.strings);
    }

    int32_t childCount = int32_t(r.varint());
    if (childCount < 0 || childCount > 1 << 20) { r.bad = true; return p; }
    // Children are stored as function ids into the chunk's proto table, not
    // inline: the chunk lists every proto in order and each one names its
    // children by index.
    for (int32_t i = 0; i < childCount; ++i) {
        p.childProtos.push_back(int(r.varint()));
    }

    p.lineDefined = int32_t(r.varint());
    p.debugName = readStringRef(r, chunk.strings);

    uint8_t lineinfo = r.u8();
    if (lineinfo) {
        uint8_t gapLog = r.u8();
        p.lines.assign(p.code.size(), 0);
        std::vector<uint8_t> delta(p.code.size());
        for (size_t i = 0; i < p.code.size(); ++i) delta[i] = r.u8();
        int intervals = p.code.empty() ? 0 : int(((int(p.code.size()) - 1) >> gapLog) + 1);
        std::vector<int32_t> abs(size_t(intervals), 0);
        int last = 0;
        for (int i = 0; i < intervals; ++i) { last += r.i32(); abs[size_t(i)] = last; }
        for (size_t i = 0; i < p.code.size(); ++i) {
            int base = abs[i >> gapLog];
            int line = base;
            for (size_t j = (i >> gapLog) << gapLog; j <= i; ++j) line += delta[j];
            p.lines[i] = line;
        }
    }

    uint8_t debuginfo = r.u8();
    if (debuginfo) {
        uint32_t localCount = r.varint();
        p.localNames.resize(localCount);
        p.localReg.resize(localCount);
        p.localStart.resize(localCount);
        p.localEnd.resize(localCount);
        for (uint32_t i = 0; i < localCount; ++i) {
            p.localNames[i] = readStringRef(r, chunk.strings);
            p.localStart[i] = r.varint();
            p.localEnd[i] = r.varint();
            p.localReg[i] = r.u8();
        }
        uint32_t upvals = r.varint();
        p.upvalueNames.resize(upvals);
        for (uint32_t i = 0; i < upvals; ++i) p.upvalueNames[i] = readStringRef(r, chunk.strings);
    }

    if (chunk.version >= 11) {
        uint32_t slots = r.varint();
        for (uint32_t i = 0; i < slots; ++i) {
            uint8_t kind = r.u8();
            r.varint();
            (void)kind;
        }
    }
    if (chunk.version >= 12 && (p.flags & LPF_INLINABLE)) r.varint64();
    if (chunk.version >= 13) {
        // size prefix was already accounted for by the caller when version >= 12
    }
    return p;
}

Chunk decodeChunk(const std::string& bytes) {
    Chunk chunk;
    Reader r{reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), 0, false};
    if (bytes.size() < 8) return chunk;
    chunk.version = r.u8();
    if (chunk.version == 0) return chunk;
    if (chunk.version < LBC_VERSION_MIN || (chunk.version > LBC_VERSION_MAX && chunk.version != LBC_VERSION_CLASSES)) return chunk;
    if (chunk.version >= 4) chunk.typesVersion = r.u8();
    uint32_t stringCount = r.varint();
    if (stringCount > 1u << 22) return chunk;
    chunk.strings.resize(stringCount);
    for (uint32_t i = 0; i < stringCount; ++i) chunk.strings[i] = r.str();
    if (chunk.typesVersion == 3) {
        uint8_t idx = r.u8();
        while (idx != 0 && !r.bad) {
            r.varint();
            idx = r.u8();
        }
    }
    uint32_t protoCount = r.varint();
    if (protoCount == 0 || protoCount > 1u << 20) return chunk;
    chunk.protos.resize(protoCount);
    for (uint32_t i = 0; i < protoCount; ++i) {
        if (chunk.version >= 12) {
            uint32_t protoSize = r.varint();
            size_t start = r.pos;
            chunk.protos[i] = decodeProto(r, chunk, int(i));
            r.pos = start + protoSize;
            if (r.pos > r.size) return chunk;
        } else {
            chunk.protos[i] = decodeProto(r, chunk, int(i));
        }
        if (r.bad) return chunk;
    }
    chunk.mainProto = int(r.varint());
    if (chunk.mainProto >= int(protoCount)) return chunk;
    chunk.ok = true;
    return chunk;
}

// ---------------------------------------------------------------------------
// Instruction helpers
// ---------------------------------------------------------------------------
inline uint8_t opOf(uint32_t insn) { return uint8_t(LUAU_INSN_OP(insn)); }
inline uint8_t aOf(uint32_t insn) { return uint8_t(LUAU_INSN_A(insn)); }
inline uint8_t bOf(uint32_t insn) { return uint8_t(LUAU_INSN_B(insn)); }
inline uint8_t cOf(uint32_t insn) { return uint8_t(LUAU_INSN_C(insn)); }
inline int32_t dOf(uint32_t insn) { return LUAU_INSN_D(insn); }
inline int32_t eOf(uint32_t insn) { return LUAU_INSN_E(insn); }

const char* opName(uint8_t op) {
    switch (op) {
#define N(x) case x: return #x + 4;
    N(LOP_NOP) N(LOP_BREAK) N(LOP_LOADNIL) N(LOP_LOADB) N(LOP_LOADN) N(LOP_LOADK) N(LOP_MOVE)
    N(LOP_GETGLOBAL) N(LOP_SETGLOBAL) N(LOP_GETUPVAL) N(LOP_SETUPVAL) N(LOP_CLOSEUPVALS)
    N(LOP_GETIMPORT) N(LOP_GETTABLE) N(LOP_SETTABLE) N(LOP_GETTABLEKS) N(LOP_SETTABLEKS)
    N(LOP_GETTABLEN) N(LOP_SETTABLEN) N(LOP_NEWCLOSURE) N(LOP_NAMECALL) N(LOP_CALL)
    N(LOP_RETURN) N(LOP_JUMP) N(LOP_JUMPBACK) N(LOP_JUMPIF) N(LOP_JUMPIFNOT) N(LOP_JUMPIFEQ)
    N(LOP_JUMPIFLE) N(LOP_JUMPIFLT) N(LOP_JUMPIFNOTEQ) N(LOP_JUMPIFNOTLE) N(LOP_JUMPIFNOTLT)
    N(LOP_ADD) N(LOP_SUB) N(LOP_MUL) N(LOP_DIV) N(LOP_MOD) N(LOP_POW) N(LOP_ADDK) N(LOP_SUBK)
    N(LOP_MULK) N(LOP_DIVK) N(LOP_MODK) N(LOP_POWK) N(LOP_AND) N(LOP_OR) N(LOP_ANDK) N(LOP_ORK)
    N(LOP_CONCAT) N(LOP_NOT) N(LOP_MINUS) N(LOP_LENGTH) N(LOP_NEWTABLE) N(LOP_DUPTABLE)
    N(LOP_SETLIST) N(LOP_FORNPREP) N(LOP_FORNLOOP) N(LOP_FORGLOOP) N(LOP_FORGPREP_INEXT)
    N(LOP_FASTCALL3) N(LOP_FORGPREP_NEXT) N(LOP_NATIVECALL) N(LOP_GETVARARGS) N(LOP_DUPCLOSURE)
    N(LOP_PREPVARARGS) N(LOP_LOADKX) N(LOP_JUMPX) N(LOP_FASTCALL) N(LOP_COVERAGE) N(LOP_CAPTURE)
    N(LOP_SUBRK) N(LOP_DIVRK) N(LOP_FASTCALL1) N(LOP_FASTCALL2) N(LOP_FASTCALL2K) N(LOP_FORGPREP)
    N(LOP_JUMPXEQKNIL) N(LOP_JUMPXEQKB) N(LOP_JUMPXEQKN) N(LOP_JUMPXEQKS) N(LOP_IDIV) N(LOP_IDIVK)
    N(LOP_GETUDATAKS) N(LOP_SETUDATAKS) N(LOP_NAMECALLUDATA) N(LOP_NEWCLASSMEMBER) N(LOP_CALLFB)
    N(LOP_CMPPROTO) N(LOP_FASTPCALL) N(LOP_NEWCLASS) N(LOP_CONSTRUCT) N(LOP_FINCONSTRUCT)
    N(LOP_GETPRIVATEFIELD) N(LOP_SETPRIVATEFIELD)
#undef N
    default: return "UNKNOWN";
    }
}

bool isNameKS(uint8_t op) {
    return op == LOP_GETTABLEKS || op == LOP_SETTABLEKS || op == LOP_NAMECALL || op == LOP_GETGLOBAL ||
           op == LOP_SETGLOBAL || op == LOP_GETIMPORT || op == LOP_GETUDATAKS || op == LOP_SETUDATAKS ||
           op == LOP_NAMECALLUDATA;
}

uint32_t auxConstant(const Proto& p, int pc) {
    // Newer encodings put the constant index in the lower 24 bits of AUX; the
    // high byte is the field offset. Older ones had it at AUX >> 8.
    if (pc + 1 >= int(p.code.size())) return 0;
    uint32_t aux = p.code[size_t(pc + 1)];
    uint32_t low = aux & 0xFFFFFF;
    if (low < p.constants.size()) return low;
    uint32_t high = aux >> 8;
    if (high < p.constants.size()) return high;
    return low;
}

std::string escapeString(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        switch (c) {
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        default:
            if (c < 32 || c >= 127) { char buf[8]; std::snprintf(buf, sizeof buf, "\\%d", int(c)); out += buf; }
            else out += char(c);
        }
    }
    return out;
}

std::string numberText(double n) {
    char buf[48];
    if (std::isfinite(n) && std::floor(n) == n && std::fabs(n) < 1e15) std::snprintf(buf, sizeof buf, "%.0f", n);
    else std::snprintf(buf, sizeof buf, "%.14g", n);
    return buf;
}

std::string constantText(const Constant& c) {
    char buf[64];
    switch (c.kind) {
    case Constant::Nil: return "nil";
    case Constant::Boolean: return c.boolean ? "true" : "false";
    case Constant::Number: return numberText(c.number);
    case Constant::String: return "\"" + escapeString(c.str) + "\"";
    case Constant::Import: { std::snprintf(buf, sizeof buf, "import(%u)", c.importId); return buf; }
    case Constant::Table:
    case Constant::TableWithConstants: return "table";
    case Constant::Closure: return "function#" + std::to_string(c.protoIndex);
    case Constant::Vector:
    case Constant::VectorD: {
        std::snprintf(buf, sizeof buf, "Vector3.new(%g, %g, %g)", c.vx, c.vy, c.vz); return buf; }
    case Constant::Integer: return numberText(c.number);
    default: return "?";
    }
}

// ---------------------------------------------------------------------------
// Disassembler
// ---------------------------------------------------------------------------
void disassembleProto(const Chunk& chunk, const Proto& p, int depth, std::ostringstream& out) {
    std::string pad(size_t(depth) * 2, ' ');
    out << pad << "function #" << p.index << (p.debugName.empty() ? "" : " " + p.debugName) << " (line " << p.lineDefined
        << ", params " << int(p.numParams) << ", stack " << int(p.maxStack) << ", upvalues " << int(p.numUpvalues)
        << (p.vararg ? ", vararg" : "") << ")\n";
    int pc = 0;
    const int n = int(p.code.size());
    while (pc < n) {
        uint32_t insn = p.code[size_t(pc)];
        uint8_t op = opOf(insn);
        int len = Luau::getOpLength(LuauOpcode(op));
        out << pad << "  " << pc << ": " << opName(op) << "  A=" << int(aOf(insn)) << " B=" << int(bOf(insn))
            << " C=" << int(cOf(insn)) << " D=" << dOf(insn) << " E=" << eOf(insn);
        if (len == 2 && pc + 1 < n) {
            uint32_t aux = p.code[size_t(pc + 1)];
            out << "  AUX=" << aux;
            if (isNameKS(op)) {
                uint32_t k = auxConstant(p, pc);
                if (k < p.constants.size()) out << "  ; " << constantText(p.constants[k]);
            }
        }
        out << "\n";
        pc += len;
    }
    if (!p.localNames.empty()) {
        out << pad << "  locals:";
        for (size_t i = 0; i < p.localNames.size(); ++i) {
            out << " " << p.localNames[i] << "=r" << int(p.localReg[i]) << "[" << p.localStart[i] << "," << p.localEnd[i] << ")";
        }
        out << "\n";
    }
    for (int child : p.childProtos) {
        if (child >= 0 && child < int(chunk.protos.size())) disassembleProto(chunk, chunk.protos[size_t(child)], depth + 1, out);
    }
}

// ---------------------------------------------------------------------------
// Decompiler
// ---------------------------------------------------------------------------
struct NameTable {
    std::vector<std::string> names;
    void reset(int count) {
        names.assign(size_t(count), std::string());
        for (int i = 0; i < count; ++i) names[size_t(i)] = "r" + std::to_string(i);
    }
    std::string& operator[](int r) {
        if (r < 0 || r >= int(names.size())) { names.resize(size_t(r + 1)); }
        if (names[size_t(r)].empty()) names[size_t(r)] = "r" + std::to_string(r);
        return names[size_t(r)];
    }
};

std::string sanitizeIdent(const std::string& s) {
    if (s.empty()) return {};
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (std::isalnum(c) || c == '_') out += char(c);
        else if (i == 0) return {};
        else out += '_';
    }
    if (std::isdigit(static_cast<unsigned char>(out[0]))) return {};
    static const std::set<std::string> reserved = {"and", "break", "do", "else", "elseif", "end", "false", "for", "function", "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while", "continue", "goto"};
    if (reserved.count(out)) return {};
    return out;
}

// The decompiler keeps one struct of state per proto and walks the code
// linearly, emitting Luau lines. Register expressions are tracked so simple
// chains like a.b.c:Fire(x) collapse into one expression.
struct LocalInfo {
    int reg = 0;
    int start = 0;
    int end = 0;
    std::string name;
};

bool isIdentifier(const std::string& text) {
    if (text.empty()) return false;
    const auto alpha = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    if (!alpha(text[0])) return false;
    for (char c : text) {
        if (!alpha(c) && !(c >= '0' && c <= '9')) return false;
    }
    static const char* const kKeywords[] = {
        "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "if", "in",
        "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while"};
    for (const char* word : kKeywords) {
        if (text == word) return false;
    }
    return true;
}

std::string table_key_text(const Constant& c) {
    if (c.kind == Constant::String && isIdentifier(c.str)) return c.str;
    return "[" + constantText(c) + "]";
}

class Decompiler {
public:
    Decompiler(const Chunk& chunk, int protoIndex, int depth) : chunk_(chunk), p_(chunk.protos[size_t(protoIndex)]), depth_(depth) {
        const int slots = p_.maxStack + 8;
        regs_.reset(slots);
        for (int r = 0; r < slots; ++r) regs_[r] = "";
        declared_.assign(size_t(slots), false);
        table_open_.assign(size_t(slots), false);
        table_local_.assign(size_t(slots), false);
        table_items_.assign(size_t(slots), {});
        table_name_.assign(size_t(slots), "");
        claimed_.assign(size_t(slots), false);
        claimed_start_.assign(size_t(slots), -1);
        loop_var_.assign(size_t(slots), false);
        // Debug locals: every scope (register, start, end, name) is kept so a
        // register can be named, declared and reassigned at the right pc.
        for (size_t i = 0; i < p_.localNames.size(); ++i) {
            std::string n = sanitizeIdent(p_.localNames[i]);
            if (n.empty()) continue;
            LocalInfo info;
            info.reg = int(p_.localReg[i]);
            info.start = int(p_.localStart[i]);
            info.end = int(p_.localEnd[i]);
            info.name = n;
            locals_.push_back(info);
        }
        // Parameters are declared by the header; a debug name on a parameter
        // register replaces the a1/a2 fallback.
        for (int i = 0; i < int(p_.numParams); ++i) {
            std::string name;
            for (const auto& loc : locals_) {
                if (loc.reg == i && loc.start <= 0) { name = loc.name; break; }
            }
            regs_[i] = name.empty() ? ("a" + std::to_string(i + 1)) : name;
            declared_[size_t(i)] = true;
        }
    }

    std::string run() {
        std::ostringstream out;
        std::string header;
        header = "local function _" + (p_.debugName.empty() ? std::to_string(p_.index) : sanitizeIdent(p_.debugName)) + "(";
        for (int i = 0; i < int(p_.numParams); ++i) {
            if (i) header += ", ";
            header += regs_[i];
        }
        if (p_.vararg) header += (p_.numParams ? ", ..." : "...");
        header += ")";
        out << header << "\n";

        // Linear walk with a block stack for loops/conditionals.
        // Block kinds: "while" (header already printed), "if" (condition on stack), "fornum"/"forgen".
        struct Block { int kind; int start; int end; };
        std::vector<Block> stack;
        int n = int(p_.code.size());
        int pc = 0;
        int nextPc = 1;
        int topReg = 0;
        auto indent = [&]() { out << std::string(size_t(depth_ + 1 + int(stack.size())) * 2, ' '); };
        auto emit = [&](const std::string& line) { indent(); out << line << "\n"; };
        auto table_literal = [&](int r) -> std::string {
            const auto& items = table_items_[size_t(r)];
            if (items.empty()) return "{}";
            std::string text = "{ ";
            for (size_t i = 0; i < items.size(); ++i) {
                if (i) text += ", ";
                text += items[i].second;
            }
            text += " }";
            return text;
        };
        auto flush_table = [&](int r) {
            if (r < 0 || r >= int(table_open_.size()) || !table_open_[size_t(r)]) return;
            table_open_[size_t(r)] = false;
            const std::string lit = table_literal(r);
            table_items_[size_t(r)].clear();
            const std::string name = table_name_[size_t(r)];
            if (table_local_[size_t(r)] && !declared_[size_t(r)]) {
                emit("local " + name + " = " + lit);
                declared_[size_t(r)] = true;
                regs_.names[size_t(r)] = name;
            } else if (!name.empty() && declared_[size_t(r)]) {
                emit(name + " = " + lit);
                regs_.names[size_t(r)] = name;
            } else {
                regs_.names[size_t(r)] = lit;
            }
            table_local_[size_t(r)] = false;
        };
        auto flush_all_tables = [&]() {
            for (int r = 0; r < int(table_open_.size()); ++r) flush_table(r);
        };
        auto expr = [&](int r) -> std::string {
            if (r >= 0 && r < int(table_open_.size()) && table_open_[size_t(r)]) flush_table(r);
            return regs_[r].empty() ? ("r" + std::to_string(r)) : regs_[r];
        };
        auto assign = [&](int r, const std::string& value) {
            if (r < 0 || r >= int(regs_.names.size())) return;
            if (r > topReg) topReg = r;
            if (table_open_[size_t(r)]) flush_table(r);
            const LocalInfo* loc = active_local(r, pc);
            if (!loc) {
                // A local becomes active right after its initializer, so the
                // write one instruction before its start pc declares it.
                for (const auto& candidate : locals_) {
                    if (candidate.reg == r && candidate.start == nextPc && !declared_[size_t(r)] &&
                        !loop_var_[size_t(r)] && !claimed_[size_t(r)]) {
                        loc = &candidate;
                        break;
                    }
                }
            }
            if (loc && loc->start == pc && !declared_[size_t(r)]) {
                emit("local " + loc->name + " = " + value);
                declared_[size_t(r)] = true;
                regs_.names[size_t(r)] = loc->name;
            } else if (loc && loc->start == nextPc && !declared_[size_t(r)]) {
                emit("local " + loc->name + " = " + value);
                declared_[size_t(r)] = true;
                claimed_[size_t(r)] = true;
                claimed_start_[size_t(r)] = loc->start;
                regs_.names[size_t(r)] = loc->name;
            } else if (loc && declared_[size_t(r)]) {
                emit(loc->name + " = " + value);
                regs_.names[size_t(r)] = loc->name;
            } else {
                regs_.names[size_t(r)] = value;
            }
        };
        auto constK = [&](uint32_t idx) -> std::string { return idx < p_.constants.size() ? constantText(p_.constants[idx]) : "?"; };
        auto constRaw = [&](uint32_t idx) -> std::string {
            return idx < p_.constants.size() && p_.constants[idx].kind == Constant::String ? p_.constants[idx].str : std::string();
        };
        auto key_text = [&](uint32_t idx) -> std::string {
            const std::string raw = constRaw(idx);
            return isIdentifier(raw) ? raw : "[" + constK(idx) + "]";
        };
        auto member = [](const std::string& base, const std::string& key) -> std::string {
            return (!key.empty() && key[0] != '[') ? base + "." + key : base + key;
        };
        auto append_item = [&](int r, const std::string& key, const std::string& item) -> bool {
            if (r < 0 || r >= int(table_open_.size()) || !table_open_[size_t(r)]) return false;
            if (!key.empty()) {
                for (auto& existing : table_items_[size_t(r)]) {
                    if (existing.first == key) {
                        existing.second = item;
                        return true;
                    }
                }
            }
            table_items_[size_t(r)].push_back({key, item});
            return true;
        };
        std::vector<std::string> local_start_expr(table_open_.size());
        // Repeat loops: a backward jump whose exit test is the comparison
        // jump right before it. Mark the loop start and the until test.
        std::vector<int> repeat_start(size_t(n) + 1, -1);
        std::vector<int> repeat_end(size_t(n) + 1, -1);
        std::vector<int> repeat_until(size_t(n) + 1, -1);
        int prevStart = -1;
        for (int p = 0; p < n; ) {
            uint32_t ins = p_.code[size_t(p)];
            uint8_t o = opOf(ins);
            int len = Luau::getOpLength(LuauOpcode(o));
            if (len <= 0) len = 1;
            if (o == LOP_JUMPBACK && dOf(ins) < 0) {
                int target = p + 1 + dOf(ins);
                int testPc = prevStart;
                if (testPc >= 0) {
                    uint32_t tins = p_.code[size_t(testPc)];
                    uint8_t to = opOf(tins);
                    int ttarget = testPc + 1 + dOf(tins);
                    bool isTest = (to == LOP_JUMPIF || to == LOP_JUMPIFNOT || to == LOP_JUMPIFEQ || to == LOP_JUMPIFLE ||
                                   to == LOP_JUMPIFLT || to == LOP_JUMPIFNOTEQ || to == LOP_JUMPIFNOTLE || to == LOP_JUMPIFNOTLT ||
                                   to == LOP_JUMPXEQKNIL || to == LOP_JUMPXEQKB || to == LOP_JUMPXEQKN || to == LOP_JUMPXEQKS);
                    if (isTest && ttarget == p + 1 && target >= 0 && target <= testPc) {
                        repeat_start[size_t(target)] = testPc;
                        repeat_end[size_t(target)] = ttarget;
                        repeat_until[size_t(testPc)] = target;
                    }
                }
            }
            prevStart = p;
            p += len;
        }
        while (pc < n) {
            // Close blocks that end here. Every structured block (if, while,
            // for) needs its own `end`; before this only kinds 0..2 printed one.
            while (!stack.empty() && pc >= stack.back().end) {
                flush_all_tables();
                const int kind = stack.back().kind;
                stack.pop_back();
                if (kind != 6) {
                    indent();
                    out << "end\n";
                }
            }
            if (pc <= n && repeat_start[size_t(pc)] >= 0) {
                emit("repeat");
                stack.push_back({6, pc, repeat_end[size_t(pc)]});
            }
            // New locals starting at this pc: a fresh scope, so the register
            // points at its name and the declaration has not been printed yet.
            for (const auto& loc : locals_) {
                if (loc.start != pc || loc.reg < 0 || loc.reg >= int(regs_.names.size())) continue;
                if (loc.start == 0 && loc.reg < int(p_.numParams)) continue;
                if (loop_var_[size_t(loc.reg)]) continue;
                const int r = loc.reg;
                if (claimed_[size_t(r)] && claimed_start_[size_t(r)] == pc) continue;
                claimed_[size_t(r)] = false;
                if (table_open_[size_t(r)] && !declared_[size_t(r)]) {
                    // The initializer built a table before the local became
                    // active: declare it now with the fields collected so far.
                    table_local_[size_t(r)] = true;
                    table_name_[size_t(r)] = loc.name;
                    regs_.names[size_t(r)] = loc.name;
                    flush_table(r);
                    claimed_[size_t(r)] = true;
                    claimed_start_[size_t(r)] = pc;
                    continue;
                }
                if (!declared_[size_t(r)] && !regs_.names[size_t(r)].empty()) {
                    // The register already holds the initializer value.
                    emit("local " + loc.name + " = " + regs_.names[size_t(r)]);
                    declared_[size_t(r)] = true;
                    claimed_[size_t(r)] = true;
                    claimed_start_[size_t(r)] = pc;
                    regs_.names[size_t(r)] = loc.name;
                    continue;
                }
                if (table_open_[size_t(r)]) flush_table(r);
                local_start_expr[size_t(r)] = regs_.names[size_t(r)];
                declared_[size_t(r)] = false;
                regs_.names[size_t(r)] = loc.name;
            }
            uint32_t insn = p_.code[size_t(pc)];
            uint8_t op = opOf(insn);
            uint8_t A = aOf(insn), B = bOf(insn), C = cOf(insn);
            int32_t D = dOf(insn);
            nextPc = pc + Luau::getOpLength(LuauOpcode(op));
            // Control flow ends a straight-line run: a table literal built so
            // far is declared before the branch instead of leaking into it.
            switch (op) {
            case LOP_JUMP: case LOP_JUMPBACK: case LOP_JUMPX:
            case LOP_JUMPIF: case LOP_JUMPIFNOT:
            case LOP_JUMPIFEQ: case LOP_JUMPIFLE: case LOP_JUMPIFLT:
            case LOP_JUMPIFNOTEQ: case LOP_JUMPIFNOTLE: case LOP_JUMPIFNOTLT:
            case LOP_JUMPXEQKNIL: case LOP_JUMPXEQKB: case LOP_JUMPXEQKN: case LOP_JUMPXEQKS:
            case LOP_FORNPREP: case LOP_FORNLOOP: case LOP_FORGPREP: case LOP_FORGPREP_INEXT:
            case LOP_FORGPREP_NEXT: case LOP_FORGLOOP:
            case LOP_RETURN:
                flush_all_tables();
                break;
            default: break;
            }
            switch (op) {
            case LOP_NOP: case LOP_BREAK: case LOP_COVERAGE: break;
            case LOP_PREPVARARGS: break;
            case LOP_LOADNIL: assign(A, "nil"); break;
            case LOP_LOADB: assign(A, (D & 1) ? "true" : "false"); break;
            case LOP_LOADN: assign(A, numberText(double(int16_t(D)))); break;
            case LOP_LOADK: assign(A, constK(uint32_t(D))); break;
            case LOP_LOADKX: { uint32_t k = p_.code[size_t(pc + 1)]; assign(A, constK(k)); break; }
            case LOP_MOVE: {
                if (loop_var_[size_t(A)] && loop_var_[size_t(B)]) break;
                assign(A, expr(B));
                break;
            }
            case LOP_GETGLOBAL: { uint32_t k = auxConstant(p_, pc); const std::string raw = constRaw(k); assign(A, raw.empty() ? constK(k) : raw); break; }
            case LOP_SETGLOBAL: { uint32_t k = auxConstant(p_, pc); const std::string raw = constRaw(k); emit((raw.empty() ? constK(k) : raw) + " = " + expr(A)); break; }
            case LOP_GETUPVAL: assign(A, upval(B)); break;
            case LOP_SETUPVAL: emit(upval(B) + " = " + expr(A)); break;
            case LOP_CLOSEUPVALS: break;
            case LOP_GETIMPORT: {
                uint32_t k = auxConstant(p_, pc);
                const std::string text = k < p_.constants.size() && p_.constants[k].kind == Constant::String
                                             ? p_.constants[k].str
                                             : constK(k);
                assign(A, text);
                break;
            }
            case LOP_GETTABLE: case LOP_GETTABLEKS: {
                if (op == LOP_GETTABLE) {
                    assign(A, expr(B) + "[" + expr(C) + "]");
                } else {
                    assign(A, member(expr(B), key_text(auxConstant(p_, pc))));
                }
                break;
            }
            case LOP_SETTABLE: case LOP_SETTABLEKS: {
                // SETTABLEKS: A field value, B object, AUX constant key. SETTABLE: A value, B table, C key reg.
                const std::string value = expr(A);
                if (op == LOP_SETTABLEKS) {
                    const std::string key = key_text(auxConstant(p_, pc));
                    if (append_item(B, key, key + " = " + value)) break;
                    if (B < int(table_open_.size()) && table_open_[size_t(B)]) flush_table(B);
                    emit(member(expr(B), key) + " = " + value);
                } else {
                    const std::string keyExpr = expr(C);
                    std::string key = "[" + keyExpr + "]";
                    if (keyExpr.size() >= 2 && keyExpr.front() == '"' && keyExpr.back() == '"') {
                        const std::string raw = keyExpr.substr(1, keyExpr.size() - 2);
                        if (isIdentifier(raw)) key = raw;
                    }
                    if (append_item(B, key, key + " = " + value)) break;
                    if (B < int(table_open_.size()) && table_open_[size_t(B)]) flush_table(B);
                    emit(member(expr(B), key) + " = " + value);
                }
                break;
            }
            case LOP_GETTABLEN: assign(A, expr(B) + "[" + std::to_string(C + 1) + "]"); break;
            case LOP_SETTABLEN: {
                const std::string value = expr(A);
                const std::string key = "[" + std::to_string(C + 1) + "]";
                if (append_item(B, key, key + " = " + value)) break;
                if (B < int(table_open_.size()) && table_open_[size_t(B)]) flush_table(B);
                emit(member(expr(B), key) + " = " + value);
                break;
            }
            case LOP_NEWCLOSURE: case LOP_DUPCLOSURE: {
                int child = int(D) < int(p_.childProtos.size()) ? p_.childProtos[size_t(D)] : -1;
                if (child >= 0) {
                    Decompiler sub(chunk_, child, depth_ + 1);
                    std::string src = sub.run();
                    const size_t nl = src.find('\n');
                    if (nl != std::string::npos) src = src.substr(nl + 1);
                    const size_t baseIndent = size_t(depth_ + 1 + int(stack.size())) * 2;
                    const std::string pad(size_t(stack.size()) * 2, ' ');
                    std::string body;
                    size_t pos = 0;
                    while (pos < src.size()) {
                        size_t e = src.find('\n', pos);
                        std::string line = src.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
                        if (!line.empty()) body += pad + line + "\n";
                        if (e == std::string::npos) break;
                        pos = e + 1;
                    }
                    assign(A, "function(" + sub.paramList() + ")\n" + body + std::string(baseIndent, ' ') + "end");
                } else assign(A, "function() end");
                break;
            }
            case LOP_NAMECALL: {
                const uint32_t k = auxConstant(p_, pc);
                const std::string raw = constRaw(k);
                if (table_open_[size_t(A)]) flush_table(A);
                const std::string base = expr(B);
                regs_.names[size_t(A)] = isIdentifier(raw) ? base + ":" + raw : base + "[" + constK(k) + "]";
                regs_.names[size_t(A) + 1] = base;
                break;
            }
            case LOP_CALL: case LOP_CALLFB: {
                // CALL/CALLFB A B C: A function, B args+1 (0 = varargs to top), C results+1 (0 = all)
                int args = B == 0 ? topReg - int(A) : int(B) - 1;
                std::string fn = regs_.names[size_t(A)];
                bool method = !fn.empty() && fn.find(':') != std::string::npos && fn.find('(') == std::string::npos;
                int argStart = A + 1;
                if (method) { argStart = A + 2; args -= 1; }
                if (args < 0) args = 0;
                std::string call = (fn.empty() ? "r" + std::to_string(A) : fn) + "(";
                for (int i = 0; i < args; ++i) {
                    if (i) call += ", ";
                    call += expr(argStart + i);
                }
                call += ")";
                if (C == 1) {
                    emit(call);
                    topReg = int(A);
                } else if (C == 0) {
                    // All results: usually a tail call (`return f()`); keep the
                    // call as the register expression so RETURN prints it.
                    if (table_open_[size_t(A)]) flush_table(A);
                    regs_.names[size_t(A)] = call;
                    topReg = int(A);
                } else {
                    const int results = int(C) - 1;
                    std::vector<std::string> names;
                    std::vector<int> starts;
                    for (int i = 0; i < results; ++i) {
                        const int r = A + i;
                        const LocalInfo* loc = active_local(r, pc);
                        if (!loc) {
                            for (const auto& candidate : locals_) {
                                if (candidate.reg == r && candidate.start == nextPc && !declared_[size_t(r)] &&
                                    !loop_var_[size_t(r)] && !claimed_[size_t(r)]) {
                                    loc = &candidate;
                                    break;
                                }
                            }
                        }
                        if (loc && (loc->start == pc || loc->start == nextPc) && !declared_[size_t(r)]) {
                            names.push_back(loc->name);
                            starts.push_back(loc->start);
                        } else break;
                    }
                    if (names.size() >= 2) {
                        std::string lhs;
                        for (size_t i = 0; i < names.size(); ++i) {
                            if (i) lhs += ", ";
                            lhs += names[i];
                        }
                        emit("local " + lhs + " = " + call);
                        for (size_t i = 0; i < names.size(); ++i) {
                            declared_[size_t(A + int(i))] = true;
                            claimed_[size_t(A + int(i))] = true;
                            claimed_start_[size_t(A + int(i))] = starts[i];
                            regs_.names[size_t(A + int(i))] = names[i];
                        }
                        for (int i = int(names.size()); i < results; ++i) {
                            regs_.names[size_t(A + i)] = "r" + std::to_string(A + i);
                        }
                        topReg = int(A) + results - 1;
                    } else {
                        assign(A, call);
                        for (int i = 1; i < results; ++i) regs_.names[size_t(A + i)] = "r" + std::to_string(A + i);
                        topReg = int(A) + results - 1;
                    }
                }
                break;
            }
            case LOP_RETURN: {
                std::string line = "return";
                int count = B == 0 ? topReg - int(A) + 1 : int(B) - 1;
                if (count < 1) count = 1;
                for (int i = 0; i < count; ++i) line += (i ? ", " : " ") + expr(A + i);
                emit(line);
                break;
            }
            case LOP_JUMP: case LOP_JUMPBACK: {
                int target = pc + 1 + D;
                if (op == LOP_JUMP && D > 0 && !stack.empty() && stack.back().kind == 4 &&
                    target > stack.back().end && target <= n) {
                    // The then-body ends with a jump past its own end: what sits
                    // between the end and the jump target is the else branch.
                    out << std::string(size_t(depth_ + 1 + int(stack.size()) - 1) * 2, ' ') << "else\n";
                    stack.back().end = target;
                }
                if (op == LOP_JUMPBACK && D < 0 && !p_.code.empty()) {
                    // backward jump: while/repeat loop back
                    bool found = false;
                    for (auto& b : stack) if (b.kind == 0 && b.start <= target) found = true;
                    if (!found) {
                        // end of a while loop body; close the loop block started at a JUMPIFNOT
                        while (!stack.empty() && stack.back().kind != 3 && stack.back().kind != 4) { stack.pop_back(); }
                    }
                }
                break;
            }
            case LOP_JUMPIF: case LOP_JUMPIFNOT: {
                int target = pc + 1 + D;
                std::string cond = expr(A);
                // JUMPIF jumps when the register is truthy, JUMPIFNOT when it
                // is falsy; the body runs when the jump is not taken.
                bool negate = op == LOP_JUMPIF;
                // Pattern: JUMPIFNOT r cond-target <body...> JUMP back to header -> while
                if (D < 0) {
                    // JUMPIFNOT back to an earlier pc: repeat ... until (cond)
                    if (!stack.empty() && stack.back().kind == 6) stack.pop_back();
                    emit(std::string("until ") + (negate ? "not " : "") + cond);
                } else if (target > pc && target <= n) {
                    // Could be "if cond then ... end" or "while cond do ... end".
                    // Look at the instruction at the target-1: if it is a JUMPBACK to here it is a while loop.
                    int tpc = target - 1;
                    bool isLoop = false;
                    if (tpc >= 0 && tpc < n) {
                        uint32_t last = p_.code[size_t(tpc)];
                        uint8_t lop = opOf(last);
                        if ((lop == LOP_JUMPBACK || lop == LOP_JUMP) && tpc + 1 + dOf(last) <= pc) isLoop = true;
                    }
                    // Scan forward for the jump-back from the body end to here.
                    if (!isLoop) {
                        int scan = pc + 1;
                        while (scan < n) {
                            uint32_t s = p_.code[size_t(scan)];
                            uint8_t sop = opOf(s);
                            if ((sop == LOP_JUMPBACK || sop == LOP_JUMP) && scan + 1 + dOf(s) <= pc + 0) { isLoop = true; break; }
                            if (scan + 1 >= target) break;
                            int stride = Luau::getOpLength(LuauOpcode(sop));
                            scan += stride > 0 ? stride : 1;
                        }
                    }
                    if (isLoop) {
                        emit(std::string("while ") + (negate ? "not " : "") + cond + " do");
                        stack.push_back({3, pc, target});
                    } else {
                        emit(std::string("if ") + (negate ? "not " : "") + cond + " then");
                        stack.push_back({4, pc, target});
                    }
                }
                break;
            }
            case LOP_JUMPIFEQ: case LOP_JUMPIFLE: case LOP_JUMPIFLT: case LOP_JUMPIFNOTEQ: case LOP_JUMPIFNOTLE: case LOP_JUMPIFNOTLT: {
                // Two-word instruction: A is the left register and the AUX
                // word holds the right register (not the B field of word one).
                const int rhs_reg = int(p_.code[size_t(pc + 1)] & 0xFF);
                std::string lhs = expr(A), rhs = expr(rhs_reg);
                const char* cmp = "==";
                bool negate = false;  // body runs when the comparison is negated
                switch (op) {
                case LOP_JUMPIFEQ: cmp = "=="; negate = true; break;
                case LOP_JUMPIFNOTEQ: cmp = "=="; negate = false; break;
                case LOP_JUMPIFLE: cmp = "<="; negate = true; break;
                case LOP_JUMPIFNOTLE: cmp = "<="; negate = false; break;
                case LOP_JUMPIFLT: cmp = "<"; negate = true; break;
                case LOP_JUMPIFNOTLT: cmp = "<"; negate = false; break;
                default: break;
                }
                std::string cond = lhs + " " + cmp + " " + rhs;
                int target = pc + 1 + D;
                if (pc <= n && repeat_until[size_t(pc)] >= 0) {
                    // repeat ... until: the test exits forward and the jump
                    // back to the body start sits right after it.
                    if (!stack.empty() && stack.back().kind == 6) stack.pop_back();
                    emit("until " + std::string(negate ? "(" : "not (") + cond + ")");
                } else if (target <= n && target > pc) {
                    bool useNot = negate;
                    if (cmp[0] == '=' && cmp[1] == '=' && negate) {
                        cond = lhs + " ~= " + rhs;
                        useNot = false;
                    }
                    // A backward jump from inside the body to this pc closes a
                    // while loop; the body ends with that jump instead of `if`.
                    bool loop = false;
                    int scan = pc + 2;
                    while (scan < target) {
                        uint32_t si = p_.code[size_t(scan)];
                        uint8_t sop = opOf(si);
                        if ((sop == LOP_JUMPBACK || sop == LOP_JUMP) && scan + 1 + dOf(si) <= pc) { loop = true; break; }
                        int stride = Luau::getOpLength(LuauOpcode(sop));
                        scan += stride > 0 ? stride : 1;
                    }
                    if (loop) {
                        emit("while " + std::string(useNot ? "not " : "") + "(" + cond + ") do");
                        stack.push_back({3, pc, target});
                    } else {
                        emit("if " + std::string(useNot ? "not " : "") + "(" + cond + ") then");
                        stack.push_back({4, pc, target});
                    }
                }
                break;
            }
            case LOP_JUMPX: break;
            case LOP_FORNPREP: {
                int target = pc + 1 + D;
                // Luau numeric for layout: A = limit, A+1 = step, A+2 = index
                // (it holds the start value before the loop runs). The visible
                // loop variable is the index register; its debug local starts
                // right after the loop header.
                std::string start = expr(A + 2);
                std::string var;
                int varReg = int(A) + 2;
                for (const auto& loc : locals_) {
                    if (loc.reg >= int(A) + 2 && loc.reg <= int(A) + 4 && loc.start <= pc + 2 &&
                        (loc.end == 0 || loc.end > pc + 1)) {
                        var = loc.name;
                        varReg = loc.reg;
                        break;
                    }
                }
                if (var.empty()) var = "i" + std::to_string(A);
                loop_var_[size_t(A) + 2] = true;
                loop_var_[size_t(varReg)] = true;
                declared_[size_t(A) + 2] = true;
                declared_[size_t(varReg)] = true;
                regs_.names[size_t(A) + 2] = var;
                regs_.names[size_t(varReg)] = var;
                std::string loopHeader = "for " + var + " = " + start + ", " + expr(A);
                if (expr(A + 1) != "1") loopHeader += ", " + expr(A + 1);
                emit(loopHeader + " do");
                stack.push_back({5, target, target});
                break;
            }
            case LOP_FORNLOOP: break;
            case LOP_FORGPREP: case LOP_FORGPREP_INEXT: case LOP_FORGPREP_NEXT: {
                int target = pc + 1 + D;
                // Generator, state and index live in A, A+1, A+2; the visible
                // loop variables start at A+3 with debug local names. A global
                // iterator is stored as a quoted string constant; unquote it so
                // pairs(t) reads like the source instead of "pairs", t.
                std::string vars;
                int found = 0;
                for (int r = int(A) + 3; r < int(A) + 11; ++r) {
                    std::string nm;
                    for (const auto& loc : locals_) {
                        if (loc.reg == r && loc.start <= pc + 2 && (loc.end == 0 || loc.end > pc + 1)) nm = loc.name;
                    }
                    if (nm.empty()) break;
                    if (found) vars += ", ";
                    vars += nm;
                    loop_var_[size_t(r)] = true;
                    declared_[size_t(r)] = true;
                    regs_.names[size_t(r)] = nm;
                    ++found;
                }
                if (found == 0) vars = "v1, v2";
                std::string gen = expr(A);
                if (gen.size() >= 2 && gen.front() == '"' && gen.back() == '"') gen = gen.substr(1, gen.size() - 2);
                std::string state = expr(A + 1);
                std::string loopHeader;
                if ((gen.rfind("pairs(", 0) == 0 || gen.rfind("ipairs(", 0) == 0) && gen.back() == ')') {
                    loopHeader = "for " + vars + " in " + gen + " do";
                } else if ((gen == "pairs" || gen == "ipairs") && state != "nil") {
                    loopHeader = "for " + vars + " in " + gen + "(" + state + ") do";
                } else if (gen == "next" && state != "nil") {
                    loopHeader = "for " + vars + " in next, " + state + " do";
                } else {
                    loopHeader = "for " + vars + " in " + gen + (state != "nil" ? ", " + state : "") + " do";
                }
                emit(loopHeader);
                stack.push_back({5, target, target});
                break;
            }
            case LOP_FORGLOOP: break;
            case LOP_ADD: case LOP_SUB: case LOP_MUL: case LOP_DIV: case LOP_MOD: case LOP_POW: case LOP_IDIV: {
                const char* o = "+";
                switch (op) { case LOP_SUB: o = "-"; break; case LOP_MUL: o = "*"; break; case LOP_DIV: o = "/"; break; case LOP_MOD: o = "%"; break; case LOP_POW: o = "^"; break; case LOP_IDIV: o = "//"; break; default: break; }
                assign(A, "(" + expr(B) + " " + o + " " + expr(C) + ")");
                break;
            }
            case LOP_ADDK: case LOP_SUBK: case LOP_MULK: case LOP_DIVK: case LOP_MODK: case LOP_POWK: case LOP_IDIVK: {
                const char* o = "+";
                switch (op) { case LOP_SUBK: o = "-"; break; case LOP_MULK: o = "*"; break; case LOP_DIVK: o = "/"; break; case LOP_MODK: o = "%"; break; case LOP_POWK: o = "^"; break; case LOP_IDIVK: o = "//"; break; default: break; }
                assign(A, "(" + expr(B) + " " + o + " " + constK(C) + ")");
                break;
            }
            case LOP_SUBRK: case LOP_DIVRK: {
                const char* o = op == LOP_SUBRK ? "-" : "/";
                assign(A, "(" + constK(C) + " " + o + " " + expr(B) + ")");
                break;
            }
            case LOP_AND: case LOP_OR: case LOP_ANDK: case LOP_ORK: {
                const char* o = (op == LOP_AND || op == LOP_ANDK) ? "and" : "or";
                std::string rhs = (op == LOP_ANDK || op == LOP_ORK) ? constK(C) : expr(C);
                assign(A, "(" + expr(B) + " " + o + " " + rhs + ")");
                break;
            }
            case LOP_CONCAT: {
                std::string e = expr(B);
                for (int r = B + 1; r <= C; ++r) e += " .. " + expr(r);
                assign(A, e);
                break;
            }
            case LOP_NOT: assign(A, "(not " + expr(B) + ")"); break;
            case LOP_MINUS: assign(A, "(-" + expr(B) + ")"); break;
            case LOP_LENGTH: assign(A, "#" + expr(B)); break;
            case LOP_NEWTABLE: {
                if (table_open_[size_t(A)]) flush_table(A);
                const LocalInfo* loc = active_local(A, pc);
                if (!loc) {
                    for (const auto& candidate : locals_) {
                        if (candidate.reg == int(A) && candidate.start == nextPc && !declared_[size_t(A)] &&
                            !loop_var_[size_t(A)] && !claimed_[size_t(A)]) {
                            loc = &candidate;
                            break;
                        }
                    }
                }
                table_open_[size_t(A)] = true;
                table_items_[size_t(A)].clear();
                if (loc && loc->start == pc && !declared_[size_t(A)]) {
                    table_local_[size_t(A)] = true;
                    table_name_[size_t(A)] = loc->name;
                    regs_.names[size_t(A)] = loc->name;
                } else if (loc && loc->start == nextPc && !declared_[size_t(A)]) {
                    table_local_[size_t(A)] = true;
                    table_name_[size_t(A)] = loc->name;
                    regs_.names[size_t(A)] = loc->name;
                    claimed_[size_t(A)] = true;
                    claimed_start_[size_t(A)] = loc->start;
                } else if (loc && declared_[size_t(A)]) {
                    table_local_[size_t(A)] = false;
                    table_name_[size_t(A)] = loc->name;
                    regs_.names[size_t(A)] = loc->name;
                } else {
                    table_local_[size_t(A)] = false;
                    table_name_[size_t(A)].clear();
                    regs_.names[size_t(A)] = "{}";
                }
                break;
            }
            case LOP_DUPTABLE: {
                if (table_open_[size_t(A)]) flush_table(A);
                const LocalInfo* loc = active_local(A, pc);
                if (!loc) {
                    for (const auto& candidate : locals_) {
                        if (candidate.reg == int(A) && candidate.start == nextPc && !declared_[size_t(A)] &&
                            !loop_var_[size_t(A)] && !claimed_[size_t(A)]) {
                            loc = &candidate;
                            break;
                        }
                    }
                }
                table_open_[size_t(A)] = true;
                table_items_[size_t(A)].clear();
                if (uint32_t k = uint32_t(D); k < p_.constants.size()) {
                    const Constant& c = p_.constants[k];
                    if (!c.tableEntries.empty()) {
                        for (const auto& entry : c.tableEntries) {
                            const std::string key = table_key_text(entry.first);
                            append_item(A, key, key + " = " + constantText(entry.second));
                        }
                    } else {
                        for (const auto& item : c.tableItems) {
                            const std::string key = item.first >= 0 && item.first < int(p_.constants.size())
                                                        ? table_key_text(p_.constants[size_t(item.first)])
                                                        : "?";
                            const std::string val = item.second >= 0 && item.second < int(p_.constants.size())
                                                        ? constantText(p_.constants[size_t(item.second)])
                                                        : "nil";
                            append_item(A, key, key + " = " + val);
                        }
                    }
                }
                if (loc && loc->start == pc && !declared_[size_t(A)]) {
                    table_local_[size_t(A)] = true;
                    table_name_[size_t(A)] = loc->name;
                    regs_.names[size_t(A)] = loc->name;
                } else if (loc && loc->start == nextPc && !declared_[size_t(A)]) {
                    table_local_[size_t(A)] = true;
                    table_name_[size_t(A)] = loc->name;
                    regs_.names[size_t(A)] = loc->name;
                    claimed_[size_t(A)] = true;
                    claimed_start_[size_t(A)] = loc->start;
                } else if (loc && declared_[size_t(A)]) {
                    table_local_[size_t(A)] = false;
                    table_name_[size_t(A)] = loc->name;
                    regs_.names[size_t(A)] = loc->name;
                } else {
                    table_local_[size_t(A)] = false;
                    table_name_[size_t(A)].clear();
                    regs_.names[size_t(A)] = "{}";
                }
                break;
            }
            case LOP_SETLIST: {
                // SETLIST A B C aux: table in A, source values start at B,
                // C = count + 1 (0 = multret), aux = first table index (1-based).
                const int start = pc + 1 < n ? int(p_.code[size_t(pc + 1)]) : 1;
                const int count = C == 0 ? 1 : int(C) - 1;
                for (int i = 0; i < count; ++i) {
                    const std::string value = expr(B + i);
                    if (start == 1) {
                        if (append_item(A, "", value)) continue;
                    } else {
                        const std::string key = "[" + std::to_string(start + i) + "]";
                        if (append_item(A, key, key + " = " + value)) continue;
                    }
                    if (A < int(table_open_.size()) && table_open_[size_t(A)]) flush_table(A);
                    emit(expr(A) + "[" + std::to_string(start + i) + "] = " + value);
                }
                break;
            }
            case LOP_GETVARARGS: {
                if (B == 0) {
                    assign(A, "...");
                    topReg = std::max(topReg, int(A));
                } else {
                    for (int i = 0; i < int(B) - 1; ++i) assign(A + i, "...");
                }
                break;
            }
            case LOP_FASTCALL: case LOP_FASTCALL1: case LOP_FASTCALL2: case LOP_FASTCALL2K: case LOP_FASTCALL3: case LOP_FASTPCALL: break;
            case LOP_JUMPXEQKNIL: case LOP_JUMPXEQKB: case LOP_JUMPXEQKN: case LOP_JUMPXEQKS: {
                const uint32_t aux = p_.code[size_t(pc + 1)];
                const bool not_flag = (aux >> 31) != 0;
                std::string rhs;
                switch (op) {
                case LOP_JUMPXEQKNIL: rhs = "nil"; break;
                case LOP_JUMPXEQKB: rhs = (aux & 1) ? "true" : "false"; break;
                case LOP_JUMPXEQKN: case LOP_JUMPXEQKS: {
                    uint32_t k = aux & 0xFFFFFF;
                    if (k >= p_.constants.size()) k = aux >> 8;
                    rhs = constK(k);
                    break;
                }
                default: rhs = "?"; break;
                }
                int target = pc + 1 + D;
                if (target > pc && target <= n) {
                    // The jump is taken when (A == rhs) != not_flag, so the
                    // body runs when the comparison matches the flag.
                    emit("if " + expr(A) + (not_flag ? " == " : " ~= ") + rhs + " then");
                    stack.push_back({4, pc, target});
                }
                break;
            }
            case LOP_CAPTURE: break;
            default: break;
            }
            // A local that started here without a write still gets its line.
            for (const auto& loc : locals_) {
                if (loc.start != pc || loc.reg < 0 || loc.reg >= int(regs_.names.size())) continue;
                if (loc.start == 0 && loc.reg < int(p_.numParams)) continue;
                if (loop_var_[size_t(loc.reg)] || (claimed_[size_t(loc.reg)] && claimed_start_[size_t(loc.reg)] == pc)) continue;
                if (!declared_[size_t(loc.reg)] && !table_open_[size_t(loc.reg)]) {
                    emit("local " + loc.name);
                    declared_[size_t(loc.reg)] = true;
                }
            }
            int len = Luau::getOpLength(LuauOpcode(op));
            if (len <= 0) len = 1;
            pc += len;
        }
        flush_all_tables();
        while (!stack.empty()) { stack.pop_back(); indent(); out << "end\n"; }
        return out.str();
    }

    std::string paramList() const {
        std::string list;
        for (int i = 0; i < int(p_.numParams); ++i) {
            if (i) list += ", ";
            list += regs_.names[size_t(i)];
        }
        return list;
    }

private:
    std::string upval(int index) {
        if (index >= 0 && index < int(p_.upvalueNames.size())) {
            std::string n = sanitizeIdent(p_.upvalueNames[size_t(index)]);
            if (!n.empty()) return n;
        }
        return "upval" + std::to_string(index);
    }
    const Chunk& chunk_;
    const Proto& p_;
    int depth_;
    NameTable regs_;
    const LocalInfo* active_local(int r, int pc) const {
        const LocalInfo* best = nullptr;
        for (const auto& loc : locals_) {
            if (loc.reg != r) continue;
            if (loc.start > pc) continue;
            if (loc.end != 0 && pc >= loc.end) continue;
            if (!best || loc.start >= best->start) best = &loc;
        }
        return best;
    }
    std::vector<LocalInfo> locals_;
    std::vector<bool> declared_;
    std::vector<bool> table_open_;
    std::vector<bool> table_local_;
    std::vector<std::vector<std::pair<std::string, std::string>>> table_items_;
    std::vector<std::string> table_name_;
    std::vector<bool> claimed_;
    std::vector<int> claimed_start_;
    std::vector<bool> loop_var_;
};

} // namespace

std::string disassemble(const std::string& bytecode) {
    Chunk chunk = decodeChunk(bytecode);
    if (!chunk.ok) return "-- invalid or unsupported Luau bytecode\n";
    std::ostringstream out;
    out << "; Luau bytecode v" << int(chunk.version) << " · " << chunk.protos.size() << " proto(s) · main #" << chunk.mainProto << "\n";
    disassembleProto(chunk, chunk.protos[size_t(chunk.mainProto)], 0, out);
    return out.str();
}

std::string decompile(const std::string& bytecode) {
    Chunk chunk = decodeChunk(bytecode);
    if (!chunk.ok) return "-- invalid or unsupported Luau bytecode\n";
    Decompiler d(chunk, chunk.mainProto, 0);
    return d.run();
}

// ---------------------------------------------------------------------------
// Live prototypes
// ---------------------------------------------------------------------------
// A function in the VM has a Proto* (lobject.h) instead of a serialized chunk.
// The same disassembler and decompiler work on a Chunk built from it.
namespace {

Proto protoFromVm(const ::Proto* p, int index) {
    Proto out;
    out.index = index;
    out.maxStack = p->maxstacksize;
    out.numParams = p->numparams;
    out.numUpvalues = p->nups;
    out.vararg = p->is_vararg != 0;
    out.flags = p->flags;
    out.typeVersion = p->typeinfo ? 1 : 0;
    out.lineDefined = p->linedefined;
    for (int i = 0; i < p->sizecode; ++i) out.code.push_back(uint32_t(p->code[i]));
    for (int i = 0; i < p->sizek; ++i) {
        const TValue* k = &p->k[i];
        Constant c;
        if (ttisnil(k)) { c.kind = Constant::Nil; }
        else if (ttisboolean(k)) { c.kind = Constant::Boolean; c.boolean = bvalue(k); }
        else if (ttisnumber(k)) { c.kind = Constant::Number; c.number = nvalue(k); }
        else if (ttisstring(k)) { c.kind = Constant::String; c.str.assign(getstr(tsvalue(k)), tsvalue(k)->len); }
        else if (ttistable(k)) {
            // Table constants hold the template keys (values are 0.0 until the
            // SETTABLE instructions after DUPTABLE fill them in).
            c.kind = Constant::Table;
            const LuaTable* h = hvalue(k);
            for (int n = 0; n < sizenode(h); ++n) {
                const LuaNode& node = h->node[n];
                if (ttisnil(&node.val)) continue;
                Constant key, val;
                if (node.key.tt == LUA_TSTRING) {
                    TString* ts = &node.key.value.gc->ts;
                    key.kind = Constant::String;
                    key.str.assign(getstr(ts), ts->len);
                } else if (node.key.tt == LUA_TNUMBER) {
                    key.kind = Constant::Number;
                    key.number = node.key.value.n;
                } else continue;
                if (ttisboolean(&node.val)) { val.kind = Constant::Boolean; val.boolean = bvalue(&node.val); }
                else if (ttisnumber(&node.val)) { val.kind = Constant::Number; val.number = nvalue(&node.val); }
                else if (ttisstring(&node.val)) { val.kind = Constant::String; val.str.assign(getstr(tsvalue(&node.val)), tsvalue(&node.val)->len); }
                else val.kind = Constant::Nil;
                c.tableEntries.push_back({key, val});
            }
        }
        else if (ttisfunction(k)) {
            // Import constants are resolved to their value in the VM; keep the
            // function or table name so GETIMPORT still reads like source.
            c.kind = Constant::String;
            const Closure* cl = clvalue(k);
            if (cl->isC) c.str = cl->c.debugname ? std::string(getstr(cl->c.debugname), cl->c.debugname->len) : std::string("function");
            else c.str = cl->l.p && cl->l.p->debugname ? std::string(getstr(cl->l.p->debugname), cl->l.p->debugname->len) : std::string("function");
        }
        else { c.kind = Constant::Nil; }
        out.constants.push_back(c);
    }
    for (int i = 0; i < p->sizep; ++i) out.childProtos.push_back(index + 1 + i);
    for (int i = 0; i < p->sizeupvalues; ++i) {
        out.upvalueNames.push_back(p->upvalues && p->upvalues[i] ? std::string(getstr(p->upvalues[i]), p->upvalues[i]->len) : std::string());
    }
    for (int i = 0; i < p->sizelocvars; ++i) {
        const LocVar& v = p->locvars[i];
        out.localNames.push_back(v.varname ? std::string(getstr(v.varname), v.varname->len) : std::string());
        out.localReg.push_back(uint8_t(v.reg < 255 ? v.reg : 255));
        out.localStart.push_back(v.startpc);
        out.localEnd.push_back(v.endpc);
    }
    for (int i = 0; i < p->sizelineinfo; ++i) out.lines.push_back(uint32_t(p->lineinfo[i]));
    if (p->debugname) out.debugName.assign(getstr(p->debugname), p->debugname->len);
    return out;
}

Chunk chunkFromVm(const ::Proto* root) {
    Chunk chunk;
    chunk.version = 0;
    chunk.ok = root != nullptr;
    if (!root) return chunk;
    // Flatten the prototype tree in depth-first order; the indices are
    // assigned as each proto is appended so childProtos point at the right
    // entries.
    std::vector<const ::Proto*> stack;
    stack.push_back(root);
    while (!stack.empty()) {
        const ::Proto* p = stack.back();
        stack.pop_back();
        const int index = int(chunk.protos.size());
        chunk.protos.push_back(protoFromVm(p, index));
        for (int i = p->sizep - 1; i >= 0; --i) stack.push_back(p->p[i]);
    }
    // The flat order above does not match the pre-order indices used by
    // protoFromVm for childProtos, so rebuild them now: a proto's children
    // are the next sizep protos in the flattened list only when the stack is
    // depth-first, which it is.
    chunk.mainProto = 0;
    return chunk;
}

} // namespace

std::string disassemble_proto(const void* proto) {
    const Chunk chunk = chunkFromVm(static_cast<const ::Proto*>(proto));
    if (!chunk.ok) return "";
    std::ostringstream out;
    out << "; Luau prototype live from the VM · " << chunk.protos.size() << " proto(s)" << std::endl;
    disassembleProto(chunk, chunk.protos[0], 0, out);
    return out.str();
}

std::string decompile_proto(const void* proto) {
    const Chunk chunk = chunkFromVm(static_cast<const ::Proto*>(proto));
    if (!chunk.ok) return "";
    Decompiler d(chunk, 0, 0);
    return d.run();
}

} // namespace cae::luau_dec
