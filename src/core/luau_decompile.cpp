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
        method_call_.assign(size_t(slots), false);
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
        // Block kinds: 3 while, 4 if, 5 for, 6 repeat. `header` is the loop
        // header pc (used to find the back-edge instruction for continue).
        struct Block { int kind; int start; int end; int header = -1; };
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
            if (r < int(method_call_.size())) method_call_[size_t(r)] = false;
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
        // Repeat loops: a JUMPBACK at p whose exit is p + len and whose
        // condition is a chain of jumps right before p that either loop back
        // (target p) or exit (target p + len). A while loop whose header jump
        // also exits at p + len is not a repeat: its JUMPBACK target is the
        // header, and the header itself jumps to the exit.
        std::vector<int> repeat_start(size_t(n) + 1, -1);
        std::vector<int> repeat_end(size_t(n) + 1, -1);
        std::vector<int> until_start(size_t(n) + 1, -1);
        std::vector<int> until_exit(size_t(n) + 1, -1);
        {
            std::vector<int> starts;
            for (int p = 0; p < n; ) {
                uint32_t ins = p_.code[size_t(p)];
                uint8_t o = opOf(ins);
                int len = Luau::getOpLength(LuauOpcode(o));
                if (len <= 0) len = 1;
                if (o == LOP_JUMPBACK && dOf(ins) < 0) {
                    const int backEdge = p;
                    const int exit = p + len;
                    const int start = p + 1 + dOf(ins);
                    if (start >= 0 && start <= p && exit <= n && start < n) {
                        // A while loop's condition sits at the loop start: a
                        // jump to the exit before any statement-like op. In a
                        // repeat loop the body comes first.
                        bool whileHeader = false;
                        for (int c = start; c < p; ) {
                            DecStep headerStep;
                            if (readStep(c, regs_.names, headerStep)) {
                                if (headerStep.target == exit) {
                                    whileHeader = true;
                                    break;
                                }
                            } else {
                                const uint8_t cop = opOf(p_.code[size_t(c)]);
                                const bool prefix = cop == LOP_LOADNIL || cop == LOP_LOADB || cop == LOP_LOADN ||
                                                    cop == LOP_LOADK || cop == LOP_LOADKX || cop == LOP_MOVE ||
                                                    cop == LOP_GETGLOBAL || cop == LOP_GETUPVAL || cop == LOP_GETIMPORT ||
                                                    cop == LOP_GETTABLE || cop == LOP_GETTABLEKS || cop == LOP_GETTABLEN;
                                if (!prefix) break;
                            }
                            const int plen = opLenAt(c);
                            if (plen <= 0) break;
                            c += plen;
                        }
                        if (!whileHeader) {
                            auto setupBetween = [&](int from, int to) {
                                for (int c = from; c < to; ) {
                                    const uint8_t co = opOf(p_.code[size_t(c)]);
                                    const bool ok = co == LOP_LOADK || co == LOP_LOADN || co == LOP_LOADNIL ||
                                                    co == LOP_LOADKX || co == LOP_MOVE || co == LOP_GETGLOBAL ||
                                                    co == LOP_GETUPVAL || co == LOP_GETIMPORT ||
                                                    (co == LOP_LOADB && int(cOf(p_.code[size_t(c)])) == 0);
                                    if (!ok) return false;
                                    const int cl = opLenAt(c);
                                    if (cl <= 0) return false;
                                    c += cl;
                                }
                                return true;
                            };
                            int chainStart = -1;
                            int expect = p;
                            bool sawExit = false;
                            for (int k = int(starts.size()) - 1; k >= 0; --k) {
                                const int s = starts[size_t(k)];
                                if (s >= p) continue;
                                DecStep st;
                                if (!readStep(s, regs_.names, st)) {
                                    // Pure loads between the chain jumps are part of the condition.
                                    if (s + opLenAt(s) <= expect && setupBetween(s + opLenAt(s), expect)) continue;
                                    break;
                                }
                                if (s + st.len > expect) break;
                                if (!setupBetween(s + st.len, expect)) break;
                                const bool loopsBack = st.target == p;
                                const bool exits = st.target == exit;
                                const bool internal = st.target > s + st.len && st.target < exit;
                                if (!loopsBack && !exits && !internal) break;
                                if (exits) sawExit = true;
                                chainStart = s;
                                expect = s;
                            }
                            if (chainStart >= 0 && sawExit) {
                                repeat_start[size_t(start)] = chainStart;
                                repeat_end[size_t(start)] = exit;
                                until_start[size_t(chainStart)] = backEdge;
                                until_exit[size_t(chainStart)] = exit;
                            }
                        }
                    }
                }
                starts.push_back(p);
                p += len;
            }
        }
        // Conditional jumps: value patterns (ternary / and-or), break and
        // continue inside loops, and if/while condition chains. Returns the
        // pc to continue from.
        auto handle_cond = [&](int jumpPc, int& outPc) -> bool {
            outPc = jumpPc + opLenAt(jumpPc);
            DecStep step;
            if (!readStep(jumpPc, regs_.names, step)) return true;
            // repeat ... until: the condition chain right before the JUMPBACK.
            if (jumpPc < int(until_start.size()) && until_start[size_t(jumpPc)] >= 0) {
                const int backEdge = until_start[size_t(jumpPc)];
                const int exit = until_exit[size_t(jumpPc)];
                EvalState untilState;
                untilState.names = regs_.names;
                untilState.method = method_call_;
                const std::string cond = untilExpr(jumpPc, backEdge, exit, untilState, 0);
                if (!stack.empty() && stack.back().kind == 6) stack.pop_back();
                flush_all_tables();
                if (cond.empty() || cond == "false") emit("until false");
                else emit("until " + cond);
                outPc = exit;
                return true;
            }
            {
                // Boolean result: `local ok = a > 1 and b < 5`, `return a == b`.
                int dst = -1;
                std::string value;
                int endPc = -1;
                if (evalBoolResult(jumpPc, regs_.names, dst, value, endPc) && endPc > jumpPc && endPc <= n) {
                    assign(dst, value);
                    outPc = endPc;
                    return true;
                }
            }
            const uint32_t ins = p_.code[size_t(jumpPc)];
            const uint8_t op = opOf(ins);
            const int T = step.target;
            const int thenPc = jumpPc + step.len;
            // Ternary / and-or value: cond jump -> T; then block; JUMP or
            // JUMPIF rD -> E; else block at T; E right after it. The then
            // block runs when the jump is not taken (step.skipCond).
            if (T > thenPc && T < n) {
                int j = -1;
                for (int a = thenPc; a < T; ) {
                    const uint32_t ains = p_.code[size_t(a)];
                    const uint8_t aop = opOf(ains);
                    if (aop == LOP_JUMP || aop == LOP_JUMPIF) {
                        const int at = a + 1 + dOf(ains);
                        if (at > T && at <= n) { j = a; break; }
                    }
                    const int len = opLenAt(a);
                    if (len <= 0) break;
                    a += len;
                }
                if (j >= 0) {
                    const uint32_t jins = p_.code[size_t(j)];
                    const uint8_t jop = opOf(jins);
                    const int E = j + 1 + dOf(jins);
                    if (E > T && E <= n) {
                        EvalState thenState;
                        thenState.names = regs_.names;
                        thenState.method = method_call_;
                        EvalState elseState = thenState;
                        std::string thenText;
                        std::string elseText;
                        int thenDst = -1;
                        int elseDst = -1;
                        if (evalValueBlock(thenState, thenPc, j, -1, 0, thenText, thenDst) &&
                            thenDst >= 0 &&
                            evalValueBlock(elseState, T, E, -1, 0, elseText, elseDst) &&
                            elseDst == thenDst) {
                            std::string value;
                            if (jop == LOP_JUMP) {
                                value = "(if " + step.skipCond + " then " + thenText + " else " + elseText + ")";
                            } else if (jop == LOP_JUMPIF && int(aOf(jins)) == thenDst) {
                                value = "(" + step.skipCond + " and " + parenthesizeOr(thenText) +
                                        " or " + parenthesizeAnd(elseText) + ")";
                            }
                            if (!value.empty()) {
                                assign(thenDst, value);
                                outPc = E;
                                return true;
                            }
                        }
                    }
                }
            }
            if (op == LOP_JUMPIF || op == LOP_JUMPIFNOT) {
                // Short-circuit value: JUMPIF(NOT) rX -> E with the then block
                // writing rX: rX = cond and/or value.
                if (step.target > thenPc && step.target <= n) {
                    const int rX = int(aOf(ins));
                    if (rX >= 0 && rX < int(regs_.names.size()) && !regs_.names[size_t(rX)].empty()) {
                        EvalState st;
                        st.names = regs_.names;
                        st.method = method_call_;
                        std::string inner;
                        int innerDst = -1;
                        if (evalValueBlock(st, thenPc, step.target, rX, 0, inner, innerDst) &&
                            innerDst == rX && !inner.empty()) {
                            const std::string cond = regs_.names[size_t(rX)];
                            const std::string value = op == LOP_JUMPIFNOT
                                ? "(" + cond + " and " + parenthesizeOr(inner) + ")"
                                : "(" + cond + " or " + parenthesizeAnd(inner) + ")";
                            assign(rX, value);
                            outPc = step.target;
                            return true;
                        }
                    }
                }
            }
            // break / continue: conditional jump to the loop exit or back edge.
            for (int k = int(stack.size()) - 1; k >= 0; --k) {
                const Block& b = stack[size_t(k)];
                if (b.kind != 3 && b.kind != 5 && b.kind != 6) continue;
                if (step.target == b.end) {
                    flush_all_tables();
                    emit("if " + step.jumpCond + " then break end");
                    return true;
                }
                int backEdge = -1;
                if (b.header >= 0 && b.header < b.end) {
                    for (int a = b.header; a < b.end; ) {
                        backEdge = a;
                        const int len = opLenAt(a);
                        if (len <= 0) break;
                        a += len;
                    }
                }
                if (backEdge >= 0 && step.target == backEdge) {
                    flush_all_tables();
                    emit("if " + step.jumpCond + " then continue end");
                    return true;
                }
                break;
            }
            // if / while condition chain (a and b, a or b, comparisons).
            std::string cond;
            int bodyStart = -1;
            int endTarget = -1;
            EvalState chainState;
            chainState.names = regs_.names;
            chainState.method = method_call_;
            if (parseChain(jumpPc, chainState, n, cond, bodyStart, endTarget) &&
                endTarget > bodyStart && endTarget <= n) {
                regs_.names = chainState.names;
                method_call_ = chainState.method;
                flush_all_tables();
                if (looksLikeLoop(bodyStart, endTarget, jumpPc)) {
                    emit("while " + cond + " do");
                    stack.push_back({3, jumpPc, endTarget, jumpPc});
                } else {
                    emit("if " + cond + " then");
                    stack.push_back({4, jumpPc, endTarget, jumpPc});
                }
                outPc = bodyStart;
            }
            return true;
        };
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
                stack.push_back({6, pc, repeat_end[size_t(pc)], pc});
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
            case LOP_FORNPREP: case LOP_FORNLOOP: case LOP_FORGPREP: case LOP_FORGPREP_INEXT:
            case LOP_FORGPREP_NEXT: case LOP_FORGLOOP:
            case LOP_RETURN:
                flush_all_tables();
                break;
            default: break;
            }
            if (isCondJumpOp(op)) {
                int outPc = pc;
                handle_cond(pc, outPc);
                pc = outPc;
                continue;
            }
            switch (op) {
            case LOP_NOP: case LOP_BREAK: case LOP_COVERAGE: break;
            case LOP_PREPVARARGS: break;
            case LOP_LOADNIL: assign(A, "nil"); break;
            case LOP_LOADB: {
                assign(A, (B & 1) ? "true" : "false");
                // LOADB sets a register to a boolean and jumps by C.
                pc += int(C);
                break;
            }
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
                    if (src.size() >= 4 && src.compare(src.size() - 4, 4, "end\n") == 0) src.resize(src.size() - 4);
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
                const std::string baseRaw = expr(B);
                const bool plainBase = !baseRaw.empty() &&
                                       ((std::isalpha(static_cast<unsigned char>(baseRaw[0])) || baseRaw[0] == '_') &&
                                        baseRaw != "true" && baseRaw != "false" && baseRaw != "nil");
                const std::string base = (plainBase || (!baseRaw.empty() && baseRaw[0] == '(')) ? baseRaw
                                                                                                  : "(" + baseRaw + ")";
                regs_.names[size_t(A)] = isIdentifier(raw) ? base + ":" + raw : base + "[" + constK(k) + "]";
                regs_.names[size_t(A) + 1] = baseRaw;
                if (A < int(method_call_.size())) method_call_[size_t(A)] = true;
                break;
            }
            case LOP_CALL: case LOP_CALLFB: {
                // CALL/CALLFB A B C: A function, B args+1 (0 = varargs to top), C results+1 (0 = all)
                int args = B == 0 ? topReg - int(A) : int(B) - 1;
                std::string fn = regs_.names[size_t(A)];
                const bool method = A < int(method_call_.size()) && method_call_[size_t(A)];
                if (A < int(method_call_.size())) method_call_[size_t(A)] = false;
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
                for (int i = 0; i < count; ++i) line += (i ? ", " : " ") + expr(A + i);
                emit(line);
                break;
            }
            case LOP_JUMP: case LOP_JUMPBACK: {
                int target = pc + 1 + D;
                bool loopJump = false;
                if (op == LOP_JUMP && D > 0) {
                    for (int k = int(stack.size()) - 1; k >= 0; --k) {
                        const Block& b = stack[size_t(k)];
                        if (b.kind == 4) continue;
                        if (b.kind != 3 && b.kind != 5 && b.kind != 6) break;
                        if (target == b.end) {
                            flush_all_tables();
                            emit("break");
                            loopJump = true;
                        } else if (b.header >= 0 && b.header < b.end) {
                            int backEdge = -1;
                            for (int a = b.header; a < b.end; ) {
                                backEdge = a;
                                const int len = opLenAt(a);
                                if (len <= 0) break;
                                a += len;
                            }
                            if (backEdge >= 0 && target == backEdge) {
                                flush_all_tables();
                                emit("continue");
                                loopJump = true;
                            }
                        }
                        break;
                    }
                }
                if (!loopJump && op == LOP_JUMP && D > 0 && !stack.empty() && stack.back().kind == 4 &&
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
                stack.push_back({5, target, target, pc});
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
                // FORGPREP lands on the FORGLOOP at the end of the loop; the
                // loop really ends after it.
                const int loopEnd = (target >= 0 && target < n && opOf(p_.code[size_t(target)]) == LOP_FORGLOOP)
                                        ? target + opLenAt(target)
                                        : target;
                stack.push_back({5, target, loopEnd, pc});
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
        out << "end\n";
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
    // A conditional jump decoded into the condition under which it is taken
    // (jumpCond) and the condition under which the next instruction runs
    // (skipCond). orCapable marks jumps taken when a positive condition holds,
    // which can act as OR terms that jump into the body.
    struct DecStep {
        bool isJump = false;
        bool orCapable = false;
        std::string jumpCond;
        std::string skipCond;
        int target = 0;
        int len = 1;
    };
    struct EvalState {
        std::vector<std::string> names;
        std::vector<bool> method;
    };

    static std::string regText(const std::vector<std::string>& names, int r) {
        if (r >= 0 && r < int(names.size()) && !names[size_t(r)].empty()) return names[size_t(r)];
        return "r" + std::to_string(r);
    }
    static std::string parenthesizeOr(const std::string& text) {
        return text.find(" or ") != std::string::npos ? "(" + text + ")" : text;
    }
    static std::string parenthesizeAnd(const std::string& text) {
        return text.find(" and ") != std::string::npos ? "(" + text + ")" : text;
    }
    std::string constKText(uint32_t idx) const {
        return idx < p_.constants.size() ? constantText(p_.constants[idx]) : std::string("?");
    }
    int opLenAt(int pc) const {
        if (pc < 0 || pc >= int(p_.code.size())) return 0;
        const int len = Luau::getOpLength(LuauOpcode(opOf(p_.code[size_t(pc)])));
        return len > 0 ? len : 1;
    }
    static bool isCondJumpOp(uint8_t op) {
        switch (op) {
        case LOP_JUMPIF: case LOP_JUMPIFNOT:
        case LOP_JUMPIFEQ: case LOP_JUMPIFLE: case LOP_JUMPIFLT:
        case LOP_JUMPIFNOTEQ: case LOP_JUMPIFNOTLE: case LOP_JUMPIFNOTLT:
        case LOP_JUMPXEQKNIL: case LOP_JUMPXEQKB: case LOP_JUMPXEQKN: case LOP_JUMPXEQKS:
            return true;
        default:
            return false;
        }
    }
    bool readStep(int pc, const std::vector<std::string>& names, DecStep& out) const {
        out = {};
        if (pc < 0 || pc >= int(p_.code.size())) return false;
        const uint32_t ins = p_.code[size_t(pc)];
        const uint8_t op = opOf(ins);
        if (!isCondJumpOp(op)) return false;
        out.isJump = true;
        out.len = opLenAt(pc);
        const uint8_t A = aOf(ins);
        out.target = pc + 1 + dOf(ins);
        if (op == LOP_JUMPIF) {
            out.jumpCond = regText(names, int(A));
            out.skipCond = "not " + out.jumpCond;
            out.orCapable = true;
        } else if (op == LOP_JUMPIFNOT) {
            const std::string r = regText(names, int(A));
            out.jumpCond = "not " + r;
            out.skipCond = r;
            out.orCapable = false;
        } else if (op == LOP_JUMPXEQKNIL || op == LOP_JUMPXEQKB || op == LOP_JUMPXEQKN || op == LOP_JUMPXEQKS) {
            const uint32_t aux = pc + 1 < int(p_.code.size()) ? p_.code[size_t(pc + 1)] : 0;
            const bool notFlag = (aux >> 31) != 0;
            std::string rhs;
            switch (op) {
            case LOP_JUMPXEQKNIL: rhs = "nil"; break;
            case LOP_JUMPXEQKB: rhs = (aux & 1) ? "true" : "false"; break;
            default: {
                uint32_t k = aux & 0xFFFFFF;
                if (k >= p_.constants.size()) k = aux >> 8;
                rhs = constKText(k);
                break;
            }
            }
            const std::string lhs = regText(names, int(A));
            const std::string eq = "(" + lhs + " == " + rhs + ")";
            const std::string ne = "(" + lhs + " ~= " + rhs + ")";
            out.jumpCond = notFlag ? ne : eq;
            out.skipCond = notFlag ? eq : ne;
            out.orCapable = false;
        } else {
            const int rhsReg = pc + 1 < int(p_.code.size()) ? int(p_.code[size_t(pc + 1)] & 0xFF) : -1;
            const std::string lhs = regText(names, int(A));
            const std::string rhs = regText(names, rhsReg);
            const char* cmp = "==";
            bool positive = true;
            switch (op) {
            case LOP_JUMPIFEQ: cmp = "=="; positive = true; break;
            case LOP_JUMPIFNOTEQ: cmp = "~="; positive = true; break;
            case LOP_JUMPIFLE: cmp = "<="; positive = true; break;
            case LOP_JUMPIFNOTLE: cmp = "<="; positive = false; break;
            case LOP_JUMPIFLT: cmp = "<"; positive = true; break;
            case LOP_JUMPIFNOTLT: cmp = "<"; positive = false; break;
            default: break;
            }
            const std::string cmpText = "(" + lhs + " " + cmp + " " + rhs + ")";
            std::string negText;
            if (cmp[0] == '=' && cmp[1] == '=') negText = "(" + lhs + " ~= " + rhs + ")";
            else if (cmp[0] == '~') negText = "(" + lhs + " == " + rhs + ")";
            else negText = "not " + cmpText;
            out.jumpCond = positive ? cmpText : negText;
            out.skipCond = positive ? negText : cmpText;
            out.orCapable = positive;
        }
        return true;
    }

    // Evaluates one pure instruction against a register-name state without
    // emitting anything. Returns false for statements and complex ops.
    bool evalSimple(EvalState& st, int pc, int& dst, std::string& text, bool& isMethod) const {
        dst = -1;
        text.clear();
        isMethod = false;
        if (pc < 0 || pc >= int(p_.code.size())) return false;
        const uint32_t ins = p_.code[size_t(pc)];
        const uint8_t op = opOf(ins);
        const uint8_t A = aOf(ins), B = bOf(ins), C = cOf(ins);
        const int32_t D = dOf(ins);
        auto name = [&](int r) { return regText(st.names, r); };
        auto member = [](const std::string& base, const std::string& key) -> std::string {
            return (!key.empty() && key[0] != '[') ? base + "." + key : base + key;
        };
        auto keyText = [&](uint32_t idx) -> std::string {
            const std::string raw = idx < p_.constants.size() && p_.constants[idx].kind == Constant::String
                                        ? p_.constants[idx].str
                                        : std::string();
            return isIdentifier(raw) ? raw : "[" + constKText(idx) + "]";
        };
        auto bin = [&](const char* o) { dst = int(A); text = "(" + name(B) + " " + o + " " + name(C) + ")"; };
        auto binK = [&](const char* o) { dst = int(A); text = "(" + name(B) + " " + o + " " + constKText(C) + ")"; };
        switch (op) {
        case LOP_MOVE: dst = int(A); text = name(B); break;
        case LOP_LOADNIL: dst = int(A); text = "nil"; break;
        case LOP_LOADB: dst = int(A); text = (D & 1) ? "true" : "false"; break;
        case LOP_LOADN: dst = int(A); text = numberText(double(int16_t(D))); break;
        case LOP_LOADK: dst = int(A); text = constKText(uint32_t(D)); break;
        case LOP_LOADKX:
            dst = int(A);
            text = pc + 1 < int(p_.code.size()) ? constKText(p_.code[size_t(pc + 1)]) : "?";
            break;
        case LOP_GETGLOBAL: {
            const uint32_t k = auxConstant(p_, pc);
            const std::string raw = k < p_.constants.size() && p_.constants[k].kind == Constant::String
                                        ? p_.constants[k].str
                                        : std::string();
            dst = int(A);
            text = raw.empty() ? constKText(k) : raw;
            break;
        }
        case LOP_GETUPVAL: dst = int(A); text = upval(B); break;
        case LOP_GETIMPORT: {
            const uint32_t k = auxConstant(p_, pc);
            dst = int(A);
            text = k < p_.constants.size() && p_.constants[k].kind == Constant::String
                       ? p_.constants[k].str
                       : constKText(k);
            break;
        }
        case LOP_GETTABLE: dst = int(A); text = name(B) + "[" + name(C) + "]"; break;
        case LOP_GETTABLEKS: dst = int(A); text = member(name(B), keyText(auxConstant(p_, pc))); break;
        case LOP_GETTABLEN: dst = int(A); text = name(B) + "[" + std::to_string(C + 1) + "]"; break;
        case LOP_ADD: bin("+"); break;
        case LOP_SUB: bin("-"); break;
        case LOP_MUL: bin("*"); break;
        case LOP_DIV: bin("/"); break;
        case LOP_MOD: bin("%"); break;
        case LOP_POW: bin("^"); break;
        case LOP_IDIV: bin("//"); break;
        case LOP_ADDK: binK("+"); break;
        case LOP_SUBK: binK("-"); break;
        case LOP_MULK: binK("*"); break;
        case LOP_DIVK: binK("/"); break;
        case LOP_MODK: binK("%"); break;
        case LOP_POWK: binK("^"); break;
        case LOP_IDIVK: binK("//"); break;
        case LOP_SUBRK: dst = int(A); text = "(" + constKText(C) + " - " + name(B) + ")"; break;
        case LOP_DIVRK: dst = int(A); text = "(" + constKText(C) + " / " + name(B) + ")"; break;
        case LOP_AND: bin("and"); break;
        case LOP_OR: bin("or"); break;
        case LOP_ANDK: dst = int(A); text = "(" + name(B) + " and " + constKText(C) + ")"; break;
        case LOP_ORK: dst = int(A); text = "(" + name(B) + " or " + constKText(C) + ")"; break;
        case LOP_CONCAT: {
            dst = int(A);
            std::string e = name(B);
            for (int r = B + 1; r <= C; ++r) e += " .. " + name(r);
            text = e;
            break;
        }
        case LOP_NOT: dst = int(A); text = "(not " + name(B) + ")"; break;
        case LOP_MINUS: dst = int(A); text = "(-" + name(B) + ")"; break;
        case LOP_LENGTH: dst = int(A); text = "#" + name(B); break;
        case LOP_NAMECALL: {
            const uint32_t k = auxConstant(p_, pc);
            const std::string raw = k < p_.constants.size() && p_.constants[k].kind == Constant::String
                                        ? p_.constants[k].str
                                        : std::string();
            if (int(A) + 1 >= int(st.names.size())) return false;
            const std::string base = name(B);
            st.names[size_t(A)] = isIdentifier(raw) ? base + ":" + raw : base + "[" + constKText(k) + "]";
            st.names[size_t(A) + 1] = base;
            st.method[size_t(A)] = true;
            st.method[size_t(A) + 1] = false;
            dst = -1;
            break;
        }
        case LOP_CALL: case LOP_CALLFB: {
            if (B == 0 || C == 0 || C == 1) return false;
            if (int(A) >= int(st.names.size()) || int(A) + int(B) > int(st.names.size())) return false;
            const bool method = st.method[size_t(A)];
            int argStart = int(A) + 1;
            int nargs = int(B) - 1;
            if (method) { argStart = int(A) + 2; nargs -= 1; }
            if (nargs < 0) nargs = 0;
            std::string call = name(A) + "(";
            for (int i = 0; i < nargs; ++i) {
                if (i) call += ", ";
                call += name(argStart + i);
            }
            call += ")";
            dst = int(A);
            text = call;
            isMethod = false;
            break;
        }
        default: return false;
        }
        return true;
    }

    // Evaluates a straight-line value block [start, end) into the text of the
    // value written to expectReg (or the last written register when -1).
    // Nested and/or jumps and nested if-expressions are folded in.
    bool evalValueBlock(EvalState& st, int start, int end, int expectReg, int depth,
                        std::string& outText, int& outDst) const {
        if (depth > 8 || start < 0 || end > int(p_.code.size()) || start >= end) return false;
        int lastDst = -1;
        bool wroteExpect = false;
        int pc = start;
        while (pc < end) {
            const uint32_t ins = p_.code[size_t(pc)];
            const uint8_t op = opOf(ins);
            if (op == LOP_JUMPIF || op == LOP_JUMPIFNOT) {
                DecStep step;
                if (!readStep(pc, st.names, step)) return false;
                if (step.target == end) {
                    const int r = int(aOf(ins));
                    if (r < 0 || r >= int(st.names.size()) || st.names[size_t(r)].empty()) return false;
                    const std::string cond = st.names[size_t(r)];
                    std::string inner;
                    int innerDst = -1;
                    if (!evalValueBlock(st, pc + step.len, end, r, depth + 1, inner, innerDst) ||
                        innerDst != r) {
                        return false;
                    }
                    const std::string combined = op == LOP_JUMPIFNOT
                        ? "(" + cond + " and " + parenthesizeOr(inner) + ")"
                        : "(" + cond + " or " + parenthesizeAnd(inner) + ")";
                    st.names[size_t(r)] = combined;
                    st.method[size_t(r)] = false;
                    lastDst = r;
                    if (r == expectReg) wroteExpect = true;
                    pc = end;
                    break;
                }
                const int T = step.target;
                if (T <= pc + step.len || T >= end) return false;
                int j = -1;
                int E2 = -1;
                for (int a = pc + step.len; a < T; ) {
                    const uint32_t ains = p_.code[size_t(a)];
                    const uint8_t aop = opOf(ains);
                    if (aop == LOP_JUMP || aop == LOP_JUMPIF) {
                        const int at = a + 1 + dOf(ains);
                        if (at > T && at <= end) { j = a; E2 = at; break; }
                    }
                    const int len = opLenAt(a);
                    if (len <= 0) break;
                    a += len;
                }
                if (j < 0) return false;
                EvalState thenState = st;
                EvalState elseState = st;
                std::string thenText;
                std::string elseText;
                int thenDst = -1;
                int elseDst = -1;
                if (!evalValueBlock(thenState, pc + step.len, j, -1, depth + 1, thenText, thenDst)) return false;
                if (!evalValueBlock(elseState, T, E2, -1, depth + 1, elseText, elseDst)) return false;
                if (thenDst < 0 || thenDst != elseDst) return false;
                const uint32_t jins = p_.code[size_t(j)];
                std::string combined;
                if (opOf(jins) == LOP_JUMPIF) {
                    if (int(aOf(jins)) != thenDst) return false;
                    combined = "(" + step.skipCond + " and " + parenthesizeOr(thenText) + " or " +
                               parenthesizeAnd(elseText) + ")";
                } else {
                    combined = "(if " + step.skipCond + " then " + thenText + " else " + elseText + ")";
                }
                st.names[size_t(thenDst)] = combined;
                st.method[size_t(thenDst)] = false;
                lastDst = thenDst;
                if (thenDst == expectReg) wroteExpect = true;
                pc = E2;
                continue;
            }
            int dst = -1;
            std::string text;
            bool isMethod = false;
            if (!evalSimple(st, pc, dst, text, isMethod)) return false;
            if (dst >= 0) {
                if (dst >= int(st.names.size())) return false;
                st.names[size_t(dst)] = text;
                st.method[size_t(dst)] = isMethod;
                lastDst = dst;
                if (dst == expectReg) wroteExpect = true;
            }
            pc += opLenAt(pc);
        }
        if (expectReg >= 0) {
            if (!wroteExpect) return false;
            if (expectReg >= int(st.names.size()) || st.names[size_t(expectReg)].empty()) return false;
            outText = st.names[size_t(expectReg)];
            outDst = expectReg;
        } else {
            if (lastDst < 0) return false;
            outText = st.names[size_t(lastDst)];
            outDst = lastDst;
        }
        return true;
    }

    // Boolean results: comparisons and and/or chains of them compile into
    // conditional jumps that set a register with LOADB true/false pairs.
    bool evalBoolResult(int pc, const std::vector<std::string>& names, int& outDst, std::string& outText,
                        int& outPc) const {
        const int n = int(p_.code.size());
        struct Tail {
            int dst = -1;
            std::string condTrue;
            int endPc = -1;
        };
        auto tailAt = [&](int jpc, const EvalState& s, Tail& t) {
            DecStep js;
            if (!readStep(jpc, s.names, js)) return false;
            const int F = jpc + js.len;
            if (F >= n) return false;
            const uint32_t fi = p_.code[size_t(F)];
            if (opOf(fi) != LOP_LOADB) return false;
            const int rD = int(aOf(fi));
            const bool v0 = (bOf(fi) & 1) != 0;
            const int skip = int(cOf(fi));
            if (skip == 1) {
                if (F + 1 >= n) return false;
                const uint32_t ti = p_.code[size_t(F + 1)];
                if (opOf(ti) != LOP_LOADB || int(aOf(ti)) != rD || int(cOf(ti)) != 0) return false;
                if (js.target != F + 1) return false;
                const bool v1 = (bOf(ti) & 1) != 0;
                if (v0 == v1) return false;
                t.dst = rD;
                t.condTrue = v1 ? js.jumpCond : js.skipCond;
                t.endPc = F + 2;
                return true;
            }
            if (skip == 0 && js.target == F + 1) {
                const std::string cur = regText(s.names, rD);
                if (cur == "false" && v0) {
                    t.dst = rD;
                    t.condTrue = js.skipCond;
                    t.endPc = F + 1;
                    return true;
                }
                if (cur == "true" && !v0) {
                    t.dst = rD;
                    t.condTrue = js.jumpCond;
                    t.endPc = F + 1;
                    return true;
                }
            }
            return false;
        };
        EvalState st;
        st.names = names;
        st.method.assign(names.size(), false);
        Tail tail;
        if (tailAt(pc, st, tail)) {
            outDst = tail.dst;
            outText = tail.condTrue;
            outPc = tail.endPc;
            return true;
        }
        struct Clause {
            std::string jumpCond;
            std::string skipCond;
            bool regJump = false;
            bool truthJump = false;
            int reg = -1;
        };
        std::vector<Clause> clauses;
        int end = -1;
        int at = pc;
        bool foundTail = false;
        while (at < n && clauses.size() < 12) {
            DecStep js;
            if (!readStep(at, st.names, js)) return false;
            if (tailAt(at, st, tail)) {
                if (end == -1) end = tail.endPc;
                else if (tail.endPc != end) return false;
                foundTail = true;
                break;
            }
            if (js.target <= at + js.len) return false;
            if (end == -1) end = js.target;
            else if (js.target != end) return false;
            const uint32_t ins = p_.code[size_t(at)];
            const uint8_t op = opOf(ins);
            Clause c;
            c.jumpCond = js.jumpCond;
            c.skipCond = js.skipCond;
            c.regJump = (op == LOP_JUMPIF || op == LOP_JUMPIFNOT);
            c.truthJump = (op == LOP_JUMPIF);
            c.reg = int(aOf(ins));
            clauses.push_back(c);
            at += js.len;
            while (at < n) {
                const uint8_t o = opOf(p_.code[size_t(at)]);
                const bool setup = o == LOP_LOADK || o == LOP_LOADN || o == LOP_LOADNIL || o == LOP_LOADKX ||
                                   o == LOP_MOVE || o == LOP_GETGLOBAL || o == LOP_GETUPVAL || o == LOP_GETIMPORT ||
                                   (o == LOP_LOADB && int(cOf(p_.code[size_t(at)])) == 0);
                if (!setup) break;
                int d = -1;
                std::string txt;
                bool m = false;
                if (!evalSimple(st, at, d, txt, m)) return false;
                if (d < 0 || d >= int(st.names.size())) return false;
                st.names[size_t(d)] = txt;
                st.method[size_t(d)] = m;
                at += opLenAt(at);
            }
        }
        if (!foundTail || clauses.empty()) return false;
        const int rD = tail.dst;
        const std::string prev = regText(names, rD);
        std::string expr;
        if (prev == "false") {
            expr = tail.condTrue;
            for (size_t i = clauses.size(); i-- > 0; ) {
                expr = clauses[i].skipCond + " and " + parenthesizeOr(expr);
            }
        } else if (prev == "true") {
            expr = tail.condTrue;
            for (size_t i = clauses.size(); i-- > 0; ) {
                expr = clauses[i].jumpCond + " or " + parenthesizeAnd(expr);
            }
        } else {
            bool allReg = true;
            for (const auto& c : clauses) {
                if (!c.regJump || c.reg != rD) allReg = false;
            }
            if (!allReg) return false;
            expr = tail.condTrue;
            for (size_t i = clauses.size(); i-- > 0; ) {
                expr = clauses[i].truthJump ? clauses[i].jumpCond + " or " + parenthesizeAnd(expr)
                                            : clauses[i].skipCond + " and " + parenthesizeOr(expr);
            }
        }
        if (expr.empty() || expr == "true" || expr == "false") return false;
        outDst = rD;
        outText = expr;
        outPc = end;
        return true;
    }

    // Parses a condition chain at pc: AND of clauses, where each clause is a
    // single skip jump or an OR group (jumps into the body + one jump to the
    // end). Pure loads between jumps (constant operands for the next compare)
    // are consumed into the condition state.
    bool parseChain(int pc, EvalState& st, int n, std::string& outCond, int& outBody, int& outEnd) const {
        EvalState cur = st;
        auto isSetupOp = [&](int c) {
            const uint8_t o = opOf(p_.code[size_t(c)]);
            return o == LOP_LOADK || o == LOP_LOADN || o == LOP_LOADB || o == LOP_LOADNIL || o == LOP_LOADKX ||
                   o == LOP_MOVE || o == LOP_GETGLOBAL || o == LOP_GETUPVAL || o == LOP_GETIMPORT ||
                   o == LOP_GETTABLE || o == LOP_GETTABLEKS || o == LOP_GETTABLEN;
        };
        auto consumeSetup = [&](EvalState& s, int& c, std::vector<int>& written) {
            EvalState tmp = s;
            int at = c;
            written.clear();
            while (at < n && isSetupOp(at)) {
                int d = -1;
                std::string txt;
                bool m = false;
                if (!evalSimple(tmp, at, d, txt, m)) break;
                if (d < 0 || d >= int(tmp.names.size())) break;
                tmp.names[size_t(d)] = txt;
                tmp.method[size_t(d)] = m;
                written.push_back(d);
                const int l = opLenAt(at);
                if (l <= 0) break;
                at += l;
            }
            if (written.empty()) return false;
            s = tmp;
            c = at;
            return true;
        };
        auto stepUses = [&](int c, const std::vector<int>& regs) {
            if (c < 0 || c >= n) return false;
            const uint32_t ins = p_.code[size_t(c)];
            const uint8_t o = opOf(ins);
            if (!isCondJumpOp(o) || o == LOP_JUMPXEQKNIL || o == LOP_JUMPXEQKB || o == LOP_JUMPXEQKN ||
                o == LOP_JUMPXEQKS) {
                return false;
            }
            const int r1 = int(aOf(ins));
            const int r2 = (o != LOP_JUMPIF && o != LOP_JUMPIFNOT && c + 1 < n)
                               ? int(p_.code[size_t(c + 1)] & 0xFF)
                               : -1;
            for (int r : regs) {
                if (r == r1 || r == r2) return true;
            }
            return false;
        };
        // (a and b) or c: jump-if-not-a to the c check, jump-if-b to the body.
        {
            DecStep first;
            if (readStep(pc, cur.names, first) && !first.orCapable) {
                const int j2pc = pc + first.len;
                DecStep j2;
                if (j2pc < n && readStep(j2pc, cur.names, j2) && j2.orCapable && j2.target != first.target &&
                    first.target == j2pc + j2.len && first.target < n) {
                    EvalState qs = cur;
                    int qat = first.target;
                    while (qat < n) {
                        const uint8_t o = opOf(p_.code[size_t(qat)]);
                        const bool setup = o == LOP_LOADK || o == LOP_LOADN || o == LOP_LOADNIL ||
                                           o == LOP_LOADKX || o == LOP_MOVE || o == LOP_GETGLOBAL ||
                                           o == LOP_GETUPVAL || o == LOP_GETIMPORT ||
                                           (o == LOP_LOADB && int(cOf(p_.code[size_t(qat)])) == 0);
                        if (!setup) break;
                        int d = -1;
                        std::string txt;
                        bool m = false;
                        if (!evalSimple(qs, qat, d, txt, m)) break;
                        if (d >= 0 && d < int(qs.names.size())) {
                            qs.names[size_t(d)] = txt;
                            qs.method[size_t(d)] = m;
                        }
                        qat += opLenAt(qat);
                    }
                    DecStep j3;
                    if (qat < n && readStep(qat, qs.names, j3) &&
                        j2.target == qat + j3.len && j3.target > j2.target) {
                        outCond = "(" + first.skipCond + " and " + j2.jumpCond + ") or " + j3.skipCond;
                        outBody = j2.target;
                        outEnd = j3.target;
                        st = qs;
                        return true;
                    }
                }
            }
        }
        int end = -1;
        std::vector<std::string> parts;
        int cursor = pc;
        int bodyStart = -1;
        bool any = false;
        while (cursor < n) {
            EvalState here = cur;
            int at = cursor;
            std::vector<int> written;
            const bool hadSetup = any && consumeSetup(here, at, written) && stepUses(at, written);
            if (!hadSetup) {
                here = cur;
                at = cursor;
            }
            DecStep first;
            if (!readStep(at, here.names, first)) break;
            std::string group;
            int nextCursor = -1;
            bool orGroup = false;
            if (first.target > at + first.len && first.target < n) {
                const int B = first.target;
                std::vector<std::string> terms;
                EvalState gs = here;
                int p = at;
                while (p < n) {
                    DecStep t;
                    if (!readStep(p, gs.names, t) || t.target != B) break;
                    terms.push_back(t.jumpCond);
                    p += (t.len > 0 ? t.len : 1);
                    EvalState g2 = gs;
                    int p2 = p;
                    std::vector<int> w2;
                    if (consumeSetup(g2, p2, w2) && stepUses(p2, w2)) {
                        gs = g2;
                        p = p2;
                    }
                }
                if (!terms.empty() && p < n && p > at) {
                    DecStep last;
                    if (readStep(p, gs.names, last) && B == p + last.len && last.target > B &&
                        (end == -1 || last.target == end)) {
                        end = last.target;
                        std::string g;
                        for (size_t i = 0; i < terms.size(); ++i) {
                            if (i) g += " or ";
                            g += terms[i];
                        }
                        g += " or " + last.skipCond;
                        group = g;
                        nextCursor = B;
                        here = gs;
                        orGroup = true;
                    }
                }
            }
            if (!orGroup) {
                if (first.target <= at + first.len) break;
                if (end == -1) end = first.target;
                else if (first.target != end) break;
                group = first.skipCond;
                nextCursor = at + first.len;
            }
            if (nextCursor <= at || nextCursor >= n) break;
            if (end <= nextCursor) break;
            parts.push_back(group);
            any = true;
            bodyStart = nextCursor;
            cur = here;
            cursor = nextCursor;
        }
        if (!any || bodyStart < 0 || end <= bodyStart) return false;
        std::string combined;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (i) combined += " and ";
            combined += parts.size() == 1 ? parts[i] : parenthesizeOr(parts[i]);
        }
        outCond = combined;
        outBody = bodyStart;
        outEnd = end;
        st = cur;
        return true;
    }

    // A block is a loop when its body ends with (or contains) a jump back to
    // the condition jump.
    bool looksLikeLoop(int bodyStart, int end, int jumpPc) const {
        if (end <= bodyStart || end > int(p_.code.size())) return false;
        int lastStart = -1;
        for (int scan = bodyStart; scan < end; ) {
            const uint32_t s = p_.code[size_t(scan)];
            const uint8_t sop = opOf(s);
            if ((sop == LOP_JUMPBACK || sop == LOP_JUMP) && scan + 1 + dOf(s) <= jumpPc) return true;
            lastStart = scan;
            const int len = opLenAt(scan);
            if (len <= 0) break;
            scan += len;
        }
        if (lastStart >= 0) {
            const uint32_t li = p_.code[size_t(lastStart)];
            const uint8_t lop = opOf(li);
            if ((lop == LOP_JUMPBACK || lop == LOP_JUMP) && lastStart + 1 + dOf(li) <= jumpPc) return true;
        }
        return false;
    }

    // repeat ... until: the condition under which evaluation from pc reaches
    // the loop exit (backEdge loops again, exit leaves the loop).
    std::string untilExpr(int pc, int backEdge, int exit, EvalState st, int depth) const {
        if (depth > 24) return {};
        if (pc == exit) return "true";
        if (pc == backEdge) return "false";
        if (pc < 0 || pc >= backEdge) return {};
        DecStep step;
        if (!readStep(pc, st.names, step)) {
            const uint8_t o = opOf(p_.code[size_t(pc)]);
            const bool setup = o == LOP_LOADK || o == LOP_LOADN || o == LOP_LOADNIL || o == LOP_LOADKX ||
                               o == LOP_MOVE || o == LOP_GETGLOBAL || o == LOP_GETUPVAL || o == LOP_GETIMPORT ||
                               (o == LOP_LOADB && int(cOf(p_.code[size_t(pc)])) == 0);
            if (!setup) return {};
            int d = -1;
            std::string txt;
            bool m = false;
            if (!evalSimple(st, pc, d, txt, m)) return {};
            if (d >= 0 && d < int(st.names.size())) {
                st.names[size_t(d)] = txt;
                st.method[size_t(d)] = m;
            }
            return untilExpr(pc + opLenAt(pc), backEdge, exit, st, depth + 1);
        }
        const std::string taken = untilExpr(step.target, backEdge, exit, st, depth + 1);
        if (taken.empty()) return {};
        const std::string fall = untilExpr(pc + step.len, backEdge, exit, st, depth + 1);
        if (fall.empty()) return {};
        const bool tTrue = taken == "true", tFalse = taken == "false";
        const bool fTrue = fall == "true", fFalse = fall == "false";
        if (tFalse && fFalse) return "false";
        if (tTrue && fTrue) return "true";
        if (tTrue && fFalse) return step.jumpCond;
        if (tFalse && fTrue) return step.skipCond;
        std::string result;
        if (tTrue) {
            result = step.jumpCond + " or " + parenthesizeAnd(fall);
        } else if (tFalse) {
            result = step.skipCond + " and " + parenthesizeOr(fall);
        } else if (fTrue) {
            result = step.jumpCond + " or " + step.skipCond;
        } else if (fFalse) {
            result = step.jumpCond + " and " + parenthesizeOr(taken);
        } else {
            result = "(" + step.jumpCond + " and " + parenthesizeOr(taken) + ") or (" + step.skipCond + " and " +
                     parenthesizeOr(fall) + ")";
        }
        if (result.find(" or ") != std::string::npos && result.find(" and ") != std::string::npos) {
            result = "(" + result + ")";
        }
        return result;
    }

    std::string upval(int index) const {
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
    std::vector<bool> method_call_;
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
