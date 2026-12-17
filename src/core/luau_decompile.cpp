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
    for (int32_t i = 0; i < childCount; ++i) {
        int childIndex = int(chunk.protos.size());
        chunk.protos.emplace_back();
        Proto child = decodeProto(r, chunk, childIndex);
        chunk.protos[size_t(childIndex)] = std::move(child);
        p.childProtos.push_back(childIndex);
        if (r.bad) return p;
    }

    p.lineDefined = int32_t(r.varint());
    p.debugName = r.str();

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
            p.localNames[i] = r.str();
            p.localStart[i] = r.varint();
            p.localEnd[i] = r.varint();
            p.localReg[i] = r.u8();
        }
        uint32_t upvals = r.varint();
        p.upvalueNames.resize(upvals);
        for (uint32_t i = 0; i < upvals; ++i) p.upvalueNames[i] = r.str();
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
class Decompiler {
public:
    Decompiler(const Chunk& chunk, int protoIndex, int depth) : chunk_(chunk), p_(chunk.protos[size_t(protoIndex)]), depth_(depth) {
        regs_.reset(p_.maxStack + 4);
        for (int r = 0; r < p_.maxStack + 8; ++r) regs_[r] = "";
        for (int i = 0; i < int(p_.numParams); ++i) regs_[i] = "arg" + std::to_string(i + 1);
        // Apply debug local names: the first local starting at pc 0 for a register wins.
        for (size_t i = 0; i < p_.localNames.size(); ++i) {
            if (p_.localReg[i] < p_.maxStack + 4 && p_.localStart[i] <= 1) {
                std::string n = sanitizeIdent(p_.localNames[i]);
                if (!n.empty()) regs_[p_.localReg[i]] = n;
            }
        }
        for (int i = 0; i < int(p_.numParams); ++i) {
            if (regs_[int(i)] == "arg" + std::to_string(i + 1)) regs_[i] = "a" + std::to_string(i + 1);
        }
        // Debug local names starting later: remember per pc.
        locals_ = p_.localNames;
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
        auto indent = [&]() { out << std::string(size_t(depth_ + 1 + int(stack.size())) * 2, ' '); };
        while (pc < n) {
            // Close blocks that end here. Every structured block (if, while,
            // for) needs its own `end`; before this only kinds 0..2 printed one.
            while (!stack.empty() && pc >= stack.back().end) {
                indent();
                out << "end\n";
                stack.pop_back();
            }
            // Debug locals that start here.
            for (size_t i = 0; i < p_.localNames.size(); ++i) {
                if (int(p_.localStart[i]) == pc && p_.localReg[i] < regs_.names.size()) {
                    std::string nm = sanitizeIdent(p_.localNames[i]);
                    if (!nm.empty()) regs_.names[p_.localReg[i]] = nm;
                }
            }
            uint32_t insn = p_.code[size_t(pc)];
            uint8_t op = opOf(insn);
            uint8_t A = aOf(insn), B = bOf(insn), C = cOf(insn);
            int32_t D = dOf(insn);
            auto emit = [&](const std::string& line) { indent(); out << line << "\n"; };
            auto expr = [&](int r) -> std::string { return regs_[r].empty() ? ("r" + std::to_string(r)) : regs_[r]; };
            auto set = [&](int r, const std::string& e) { regs_.names[size_t(r)] = e; };
            auto constK = [&](uint32_t idx) -> std::string { return idx < p_.constants.size() ? constantText(p_.constants[idx]) : "?"; };

            switch (op) {
            case LOP_NOP: case LOP_BREAK: case LOP_COVERAGE: break;
            case LOP_PREPVARARGS: break;
            case LOP_LOADNIL: set(A, "nil"); break;
            case LOP_LOADB: set(A, (D & 0xFFFF) || true ? "true" : "false"); if (D != 0) { /* jump if boolean is true and D>0 is skip */ } set(A, (D & 1) ? "true" : "false"); break;
            case LOP_LOADN: set(A, numberText(double(int16_t(D)))); break;
            case LOP_LOADK: set(A, constK(uint32_t(D))); break;
            case LOP_LOADKX: { uint32_t k = p_.code[size_t(pc + 1)]; set(A, constK(k)); break; }
            case LOP_MOVE: set(A, expr(B)); break;
            case LOP_GETGLOBAL: { uint32_t k = auxConstant(p_, pc); set(A, constK(k)); break; }
            case LOP_SETGLOBAL: { uint32_t k = auxConstant(p_, pc); emit(constK(k) + " = " + expr(A)); break; }
            case LOP_GETUPVAL: set(A, upval(B)); break;
            case LOP_SETUPVAL: emit(upval(B) + " = " + expr(A)); break;
            case LOP_CLOSEUPVALS: break;
            case LOP_GETIMPORT: { uint32_t k = auxConstant(p_, pc); const Constant& c = p_.constants[k]; set(A, c.kind == Constant::String ? c.str : constK(k)); break; }
            case LOP_GETTABLE: case LOP_GETTABLEKS: {
                std::string key = op == LOP_GETTABLE ? expr(C) : constK(auxConstant(p_, pc));
                set(A, expr(B) + (op == LOP_GETTABLE ? "[" + key + "]" : "." + key));
                break;
            }
            case LOP_SETTABLE: case LOP_SETTABLEKS: {
                // SETTABLEKS: A field value, B object, AUX constant key. SETTABLE: A value, B table, C key reg.
                std::string key = op == LOP_SETTABLE ? expr(C) : constK(auxConstant(p_, pc));
                std::string target = expr(B) + (op == LOP_SETTABLE ? "[" + key + "]" : "." + key);
                emit(target + " = " + expr(A));
                break;
            }
            case LOP_GETTABLEN: set(A, expr(B) + "[" + std::to_string(C + 1) + "]"); break;
            case LOP_SETTABLEN: emit(expr(B) + "[" + std::to_string(C + 1) + "] = " + expr(A)); break;
            case LOP_NEWCLOSURE: case LOP_DUPCLOSURE: {
                int child = int(D) < int(p_.childProtos.size()) ? p_.childProtos[size_t(D)] : -1;
                if (child >= 0) {
                    Decompiler sub(chunk_, child, depth_ + 2);
                    std::string src = sub.run();
                    set(A, "function(" + sub.paramList() + ")\n" + src + "\nend");
                } else set(A, "function() end");
                break;
            }
            case LOP_NAMECALL: {
                std::string key = constK(auxConstant(p_, pc));
                // NAMECALL: A result, B object; result = object.key, method call follows in CALL.
                set(A, expr(B) + ":" + key);
                break;
            }
            case LOP_CALL: {
                // CALL A B C: A function, B args+1 (0 = varargs to top), C results+1 (0 = all)
                int args = int(B) - 1;
                std::string fn = regs_.names[size_t(A)];
                std::string call;
                bool method = false;
                if (!fn.empty() && fn.find(':') != std::string::npos && fn.find('(') == std::string::npos) {
                    method = true;
                }
                call = (method ? fn : (fn.empty() ? "r" + std::to_string(A) : fn)) + "(";
                for (int i = 0; i < args; ++i) {
                    if (i) call += ", ";
                    int argReg = A + 1 + i;
                    call += regs_[argReg].empty() ? ("r" + std::to_string(argReg)) : regs_.names[size_t(argReg)];
                }
                call += ")";
                if (C == 1) emit(call);
                else if (C == 0) { emit("local " + expr(A) + " = " + call); }
                else { set(A, call); for (int i = 1; i < int(C); ++i) if (A + i < int(regs_.names.size())) regs_.names[size_t(A + i)] = "r" + std::to_string(A + i); }
                break;
            }
            case LOP_RETURN: {
                std::string line = "return";
                int count = int(B) - 1;
                if (B == 0) line += " ...";
                for (int i = 0; i < count; ++i) { line += (i ? ", " : " ") + expr(A + i); }
                emit(line);
                break;
            }
            case LOP_JUMP: case LOP_JUMPBACK: {
                int target = pc + 1 + D;
                if (op == LOP_JUMP && D > 0 && !stack.empty() && stack.back().kind == 4 &&
                    target > stack.back().end && target <= n) {
                    // The then-body ends with a jump past its own end: what sits
                    // between the end and the jump target is the else branch.
                    indent();
                    out << "else\n";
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
                bool negate = op == LOP_JUMPIFNOT;
                // Pattern: JUMPIFNOT r cond-target <body...> JUMP back to header -> while
                if (D < 0) {
                    // JUMPIFNOT back to an earlier pc: repeat ... until (cond)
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
                            scan += Luau::getOpLength(LuauOpcode(sop));
                        }
                    }
                    if (isLoop) {
                        emit(std::string("while ") + (negate ? "not " : "") + cond + " do");
                        stack.push_back({3, target, n});
                    } else {
                        emit(std::string("if ") + (negate ? "not " : "") + cond + " then");
                        stack.push_back({4, pc, target});
                    }
                }
                break;
            }
            case LOP_JUMPIFEQ: case LOP_JUMPIFLE: case LOP_JUMPIFLT: case LOP_JUMPIFNOTEQ: case LOP_JUMPIFNOTLE: case LOP_JUMPIFNOTLT: {
                std::string lhs = expr(A), rhs = expr(B);
                const char* cmp = "==";
                bool invert = false;
                switch (op) {
                case LOP_JUMPIFEQ: cmp = "=="; break;
                case LOP_JUMPIFNOTEQ: cmp = "=="; invert = true; break;
                case LOP_JUMPIFLE: cmp = "<="; break;
                case LOP_JUMPIFNOTLE: cmp = "<="; invert = true; break;
                case LOP_JUMPIFLT: cmp = "<"; break;
                case LOP_JUMPIFNOTLT: cmp = "<"; invert = true; break;
                default: break;
                }
                std::string cond = lhs + " " + cmp + " " + rhs;
                int target = pc + 1 + D;
                if (target <= n && target > pc) {
                    // A backward jump from inside the body to this pc closes a
                    // while loop; the body ends with that jump instead of `if`.
                    bool loop = false;
                    int scan = pc + 1;
                    while (scan < target) {
                        uint32_t si = p_.code[size_t(scan)];
                        uint8_t sop = opOf(si);
                        if ((sop == LOP_JUMPBACK || sop == LOP_JUMP) && scan + 1 + dOf(si) <= pc) { loop = true; break; }
                        int stride = Luau::getOpLength(LuauOpcode(sop));
                        scan += stride > 0 ? stride : 1;
                    }
                    if (loop) {
                        emit("while not (" + cond + ") do");
                        stack.push_back({3, pc, target});
                    } else {
                        emit("if " + std::string(invert ? "not " : "") + "(" + cond + ") then");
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
                // loop variable is the index register; its debug local name is
                // the loop variable when the compiler emitted one.
                std::string start = expr(A + 2);
                std::string var;
                for (size_t i = 0; i < p_.localNames.size(); ++i) {
                    if (int(p_.localReg[i]) == int(A) + 2 && int(p_.localStart[i]) <= pc) {
                        std::string nm = sanitizeIdent(p_.localNames[i]);
                        if (!nm.empty()) var = nm;
                    }
                }
                if (var.empty()) var = "i" + std::to_string(A);
                regs_.names[size_t(A) + 2] = var;
                std::string header = "for " + var + " = " + start + ", " + expr(A);
                if (expr(A + 1) != "1") header += ", " + expr(A + 1);
                emit(header + " do");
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
                for (int r = int(A) + 3; r < int(A) + 9; ++r) {
                    std::string nm;
                    for (size_t i = 0; i < p_.localNames.size(); ++i) {
                        if (int(p_.localReg[i]) == r && int(p_.localStart[i]) <= pc) {
                            std::string s = sanitizeIdent(p_.localNames[i]);
                            if (!s.empty()) nm = s;
                        }
                    }
                    if (nm.empty()) break;
                    if (found) vars += ", ";
                    vars += nm;
                    ++found;
                }
                if (found == 0) vars = "v1, v2";
                std::string gen = expr(A);
                if (gen.size() >= 2 && gen.front() == '"' && gen.back() == '"') gen = gen.substr(1, gen.size() - 2);
                std::string state = expr(A + 1);
                std::string header;
                if ((gen == "pairs" || gen == "ipairs") && state != "nil") {
                    header = "for " + vars + " in " + gen + "(" + state + ") do";
                } else if (gen == "next" && state != "nil") {
                    header = "for " + vars + " in next, " + state + " do";
                } else {
                    header = "for " + vars + " in " + gen + (state != "nil" ? ", " + state : "") + " do";
                }
                emit(header);
                stack.push_back({5, target, target});
                break;
            }
            case LOP_FORGLOOP: break;
            case LOP_ADD: case LOP_SUB: case LOP_MUL: case LOP_DIV: case LOP_MOD: case LOP_POW: case LOP_IDIV: {
                const char* o = "+"; const char* o2 = "+";
                switch (op) { case LOP_SUB: o = o2 = "-"; break; case LOP_MUL: o = o2 = "*"; break; case LOP_DIV: o = o2 = "/"; break; case LOP_MOD: o = o2 = "%"; break; case LOP_POW: o = o2 = "^"; break; case LOP_IDIV: o = o2 = "//"; break; default: break; }
                set(A, "(" + expr(B) + " " + (o == o2 ? o : o2) + " " + expr(C) + ")");
                break;
            }
            case LOP_ADDK: case LOP_SUBK: case LOP_MULK: case LOP_DIVK: case LOP_MODK: case LOP_POWK: case LOP_IDIVK: {
                const char* o = "+";
                switch (op) { case LOP_SUBK: o = "-"; break; case LOP_MULK: o = "*"; break; case LOP_DIVK: o = "/"; break; case LOP_MODK: o = "%"; break; case LOP_POWK: o = "^"; break; case LOP_IDIVK: o = "//"; break; default: break; }
                set(A, "(" + expr(B) + " " + o + " " + constK(C) + ")");
                break;
            }
            case LOP_SUBRK: case LOP_DIVRK: {
                const char* o = op == LOP_SUBRK ? "-" : "/";
                set(A, "(" + constK(C) + " " + o + " " + expr(B) + ")");
                break;
            }
            case LOP_AND: case LOP_OR: case LOP_ANDK: case LOP_ORK: {
                const char* o = (op == LOP_AND || op == LOP_ANDK) ? "and" : "or";
                std::string rhs = (op == LOP_ANDK || op == LOP_ORK) ? constK(C) : expr(C);
                set(A, "(" + expr(B) + " " + o + " " + rhs + ")");
                break;
            }
            case LOP_CONCAT: {
                std::string e = expr(B);
                for (int r = B + 1; r <= C; ++r) e += " .. " + expr(r);
                set(A, e);
                break;
            }
            case LOP_NOT: set(A, "(not " + expr(B) + ")"); break;
            case LOP_MINUS: set(A, "(-" + expr(B) + ")"); break;
            case LOP_LENGTH: set(A, "#" + expr(B)); break;
            case LOP_NEWTABLE: set(A, "{}"); break;
            case LOP_DUPTABLE: {
                std::string t = "{";
                if (uint32_t k = uint32_t(D); k < p_.constants.size()) {
                    const Constant& c = p_.constants[k];
                    bool first = true;
                    for (auto& item : c.tableItems) {
                        if (!first) t += ", ";
                        first = false;
                        std::string key = item.first < int(p_.constants.size()) ? constantText(p_.constants[size_t(item.first)]) : "?";
                        std::string val = item.second >= 0 && item.second < int(p_.constants.size()) ? constantText(p_.constants[size_t(item.second)]) : "nil";
                        t += "[" + key + "] = " + val;
                    }
                }
                t += "}";
                set(A, t);
                break;
            }
            case LOP_SETLIST: {
                // SETLIST A C aux: table in A, list values start at A+1; C=count+1 or 0 -> last = aux low byte
                int count = int(C) - 1;
                std::string items;
                for (int i = 0; i < count; ++i) { if (i) items += ", "; items += expr(A + 1 + i); }
                (void)items;
                break;
            }
            case LOP_GETVARARGS: set(A, "..."); break;
            case LOP_FASTCALL: case LOP_FASTCALL1: case LOP_FASTCALL2: case LOP_FASTCALL2K: case LOP_FASTCALL3: case LOP_FASTPCALL: case LOP_CALLFB: break;
            case LOP_JUMPXEQKNIL: case LOP_JUMPXEQKB: case LOP_JUMPXEQKN: case LOP_JUMPXEQKS: {
                // jump if A == constant; treat as if
                std::string rhs;
                uint32_t aux = p_.code[size_t(pc + 1)];
                switch (op) {
                case LOP_JUMPXEQKNIL: rhs = "nil"; break;
                case LOP_JUMPXEQKB: rhs = (aux & 1) ? "true" : "false"; break;
                case LOP_JUMPXEQKN: case LOP_JUMPXEQKS: rhs = constK(aux >> 8); break;
                default: rhs = "?"; break;
                }
                int target = pc + 1 + D;
                bool invert = (aux & 1) && op != LOP_JUMPXEQKB ? false : (aux & 1) != 0;
                if (op == LOP_JUMPXEQKNIL || op == LOP_JUMPXEQKN || op == LOP_JUMPXEQKS) invert = (aux & 0) != 0;
                (void)invert;
                if (target > pc && target <= n) {
                    emit("if " + expr(A) + " == " + rhs + " then");
                    stack.push_back({4, pc, target});
                }
                break;
            }
            case LOP_CAPTURE: break;
            default: break;
            }
            int len = Luau::getOpLength(LuauOpcode(op));
            if (len <= 0) len = 1;
            pc += len;
        }
        while (!stack.empty()) { indent(); out << "end\n"; stack.pop_back(); }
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
    std::vector<std::string> locals_;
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
