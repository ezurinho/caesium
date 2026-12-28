#include "core/vm_hook.hpp"

#include "common/json.hpp"
#include "common/signature.hpp"

#include <psapi.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <optional>
#include <utility>

namespace cae::vmhook {

namespace {

constexpr size_t kPatchSize = 14; // FF 25 00 00 00 00 + 8-byte address
constexpr size_t kTrampolineBytes = 128;
constexpr uint64_t kFnvOffset = 1469598103934665603ULL;
constexpr uint64_t kFnvPrime = 1099511628211ULL;

bool executable(DWORD protect) {
    if (protect & PAGE_GUARD) return false;
    const DWORD base = protect & 0xFF;
    return base == PAGE_EXECUTE || base == PAGE_EXECUTE_READ || base == PAGE_EXECUTE_READWRITE ||
           base == PAGE_EXECUTE_WRITECOPY;
}

// One decoded x86-64 instruction: its length and the fields a trampoline has
// to relocate when the instruction moves to another address.
struct Decoded {
    size_t length = 0;
    bool ok = false;
    bool rel32 = false;        // E8 / E9 / 0F 8x: rel32 field at rel_offset
    bool rel8 = false;         // EB / 7x / E0-E3: rel8 field at rel_offset
    bool rip_relative = false; // ModRM mod=0 rm=5: disp32 field at disp_offset
    size_t rel_offset = 0;
    size_t disp_offset = 0;
    size_t opcode_offset = 0;  // where the primary opcode byte starts
    uint8_t opcode = 0;        // primary opcode byte (0x0F for the two-byte map)
};

// Length decoder for the instructions that show up in function prologues.
// It covers the one-byte map, the 0F map and the 0F 38 / 0F 3A maps, with
// ModRM, SIB, displacement and immediate sizes. Unknown opcodes fail closed
// so the hook refuses the target instead of copying a broken prologue.
bool decode_instruction(const uint8_t* code, size_t max, Decoded& out) {
    out = Decoded{};
    if (!code || max == 0) return false;
    size_t i = 0;
    bool operand16 = false;
    bool rex_w = false;
    while (i < max) {
        const uint8_t b = code[i];
        if (b == 0x66) {
            operand16 = true;
            ++i;
            continue;
        }
        if (b == 0x67 || b == 0xF0 || b == 0xF2 || b == 0xF3 || b == 0x2E || b == 0x36 ||
            b == 0x3E || b == 0x26 || b == 0x64 || b == 0x65) {
            ++i;
            continue;
        }
        break;
    }
    if (i < max && code[i] >= 0x40 && code[i] <= 0x4F) {
        rex_w = (code[i] & 0x08) != 0;
        ++i;
    }
    if (i >= max) return false;

    out.opcode_offset = i;
    const uint8_t op = code[i++];
    out.opcode = op;
    bool has_modrm = false;
    int imm = 0;
    uint8_t modrm = 0;

    if (op == 0x0F) {
        if (i >= max) return false;
        const uint8_t op2 = code[i++];
        if (op2 == 0x38) {
            if (i >= max) return false;
            ++i;
            has_modrm = true;
        } else if (op2 == 0x3A) {
            if (i >= max) return false;
            ++i;
            has_modrm = true;
            imm = 1;
        } else {
            switch (op2) {
            case 0x00: case 0x01: case 0x02: case 0x03:
            case 0x0D:
            case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
            case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F:
            case 0x20: case 0x21: case 0x22: case 0x23:
            case 0x28: case 0x29: case 0x2A: case 0x2B: case 0x2C: case 0x2D: case 0x2E: case 0x2F:
            case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
            case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F:
            case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
            case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
            case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66: case 0x67:
            case 0x68: case 0x69: case 0x6A: case 0x6B: case 0x6C: case 0x6D: case 0x6E: case 0x6F:
            case 0x74: case 0x75: case 0x76:
            case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F:
            case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97:
            case 0x98: case 0x99: case 0x9A: case 0x9B: case 0x9C: case 0x9D: case 0x9E: case 0x9F:
            case 0xA3:
            case 0xA5:
            case 0xAB:
            case 0xAD:
            case 0xAE:
            case 0xAF:
            case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7:
            case 0xB8: case 0xB9:
            case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
            case 0xC0: case 0xC1:
            case 0xC3:
            case 0xC7:
            case 0xD0: case 0xD1: case 0xD2: case 0xD3: case 0xD4: case 0xD5: case 0xD6: case 0xD7:
            case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
            case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0xE4: case 0xE5: case 0xE6: case 0xE7:
            case 0xE8: case 0xE9: case 0xEA: case 0xEB: case 0xEC: case 0xED: case 0xEE: case 0xEF:
            case 0xF0: case 0xF1: case 0xF2: case 0xF3: case 0xF4: case 0xF5: case 0xF6: case 0xF7:
            case 0xF8: case 0xF9: case 0xFA: case 0xFB: case 0xFC: case 0xFD: case 0xFE:
                has_modrm = true;
                break;
            case 0x05: case 0x06: case 0x07: case 0x08: case 0x09: case 0x0B:
            case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
            case 0x77:
            case 0xA0: case 0xA1: case 0xA2:
            case 0xA8: case 0xA9: case 0xAA:
            case 0xC8: case 0xC9: case 0xCA: case 0xCB: case 0xCC: case 0xCD: case 0xCE: case 0xCF:
                break;
            case 0x70: case 0x71: case 0x72: case 0x73:
                has_modrm = true;
                imm = 1;
                break;
            case 0x80: case 0x81: case 0x82: case 0x83: case 0x84: case 0x85: case 0x86: case 0x87:
            case 0x88: case 0x89: case 0x8A: case 0x8B: case 0x8C: case 0x8D: case 0x8E: case 0x8F:
                out.rel32 = true;
                out.rel_offset = i;
                imm = 4;
                break;
            case 0xA4:
            case 0xAC:
                has_modrm = true;
                imm = 1;
                break;
            case 0xBA:
                has_modrm = true;
                imm = 1;
                break;
            case 0xC2:
            case 0xC4:
            case 0xC5:
            case 0xC6:
                has_modrm = true;
                imm = 1;
                break;
            case 0xFF:
                has_modrm = true;
                break;
            default:
                return false;
            }
        }
    } else {
        switch (op) {
        case 0x00: case 0x01: case 0x02: case 0x03:
        case 0x08: case 0x09: case 0x0A: case 0x0B:
        case 0x10: case 0x11: case 0x12: case 0x13:
        case 0x18: case 0x19: case 0x1A: case 0x1B:
        case 0x20: case 0x21: case 0x22: case 0x23:
        case 0x28: case 0x29: case 0x2A: case 0x2B:
        case 0x30: case 0x31: case 0x32: case 0x33:
        case 0x38: case 0x39: case 0x3A: case 0x3B:
        case 0x63:
        case 0x84: case 0x85: case 0x86: case 0x87: case 0x88: case 0x89: case 0x8A: case 0x8B:
        case 0x8C: case 0x8D: case 0x8E: case 0x8F:
        case 0xD0: case 0xD1: case 0xD2: case 0xD3:
        case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
        case 0xFE: case 0xFF:
            has_modrm = true;
            break;
        case 0x04: case 0x0C: case 0x14: case 0x1C: case 0x24: case 0x2C: case 0x34: case 0x3C:
        case 0x6A: case 0xA8: case 0xCD: case 0xE4: case 0xE5: case 0xE6: case 0xE7:
            imm = 1;
            break;
        case 0x05: case 0x0D: case 0x15: case 0x1D: case 0x25: case 0x2D: case 0x35: case 0x3D:
        case 0x68: case 0xA9:
            imm = operand16 ? 2 : 4;
            break;
        case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
        case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
            break;
        case 0x69:
            has_modrm = true;
            imm = operand16 ? 2 : 4;
            break;
        case 0x6B:
            has_modrm = true;
            imm = 1;
            break;
        case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
        case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F:
        case 0xE0: case 0xE1: case 0xE2: case 0xE3:
        case 0xEB:
            out.rel8 = true;
            out.rel_offset = i;
            imm = 1;
            break;
        case 0x80:
            has_modrm = true;
            imm = 1;
            break;
        case 0x81:
            has_modrm = true;
            imm = operand16 ? 2 : 4;
            break;
        case 0x83:
            has_modrm = true;
            imm = 1;
            break;
        case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97:
        case 0x98: case 0x99: case 0x9A: case 0x9B: case 0x9C: case 0x9D: case 0x9E: case 0x9F:
        case 0xA4: case 0xA5: case 0xA6: case 0xA7:
        case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF:
        case 0xC3: case 0xC9: case 0xCB: case 0xCC: case 0xCF:
        case 0xD7:
        case 0xEC: case 0xED: case 0xEE: case 0xEF:
        case 0xF1: case 0xF4: case 0xF5:
        case 0xF8: case 0xF9: case 0xFA: case 0xFB: case 0xFC: case 0xFD:
            break;
        case 0xA0: case 0xA1: case 0xA2: case 0xA3:
            imm = 8;
            break;
        case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7:
            imm = 1;
            break;
        case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
            imm = rex_w ? 8 : (operand16 ? 2 : 4);
            break;
        case 0xC0: case 0xC1:
            has_modrm = true;
            imm = 1;
            break;
        case 0xC2:
            imm = 2;
            break;
        case 0xC6:
            has_modrm = true;
            imm = 1;
            break;
        case 0xC7:
            has_modrm = true;
            imm = operand16 ? 2 : 4;
            break;
        case 0xC8:
            imm = 3;
            break;
        case 0xCA:
            imm = 2;
            break;
        case 0xE8: case 0xE9:
            out.rel32 = true;
            out.rel_offset = i;
            imm = 4;
            break;
        case 0xF6:
            has_modrm = true;
            break;
        case 0xF7:
            has_modrm = true;
            break;
        default:
            return false;
        }
    }

    if (has_modrm) {
        if (i >= max) return false;
        modrm = code[i++];
        const uint8_t mod = modrm >> 6;
        const uint8_t rm = modrm & 7;
        if (mod != 3 && rm == 4) {
            if (i >= max) return false;
            const uint8_t sib = code[i++];
            const uint8_t base = sib & 7;
            if (mod == 0 && base == 5) {
                out.disp_offset = i;
                i += 4;
            }
        } else if (mod == 0 && rm == 5) {
            out.rip_relative = true;
            out.disp_offset = i;
            i += 4;
        }
        if (mod == 1) {
            i += 1;
        } else if (mod == 2) {
            if (!out.rip_relative) out.disp_offset = i;
            i += 4;
        }
        if ((op == 0xF6 || op == 0xF7) && op != 0x0F) {
            const uint8_t reg = (modrm >> 3) & 7;
            if (reg == 0 || reg == 1) imm = op == 0xF6 ? 1 : (operand16 ? 2 : 4);
        }
    }
    i += static_cast<size_t>(imm);
    if (i > max) return false;
    out.length = i;
    out.ok = true;
    return true;
}

uintptr_t allocate_near(uintptr_t target, size_t size) {
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const uintptr_t granularity =
        info.dwAllocationGranularity ? static_cast<uintptr_t>(info.dwAllocationGranularity) : 0x10000ULL;
    const uintptr_t min = reinterpret_cast<uintptr_t>(info.lpMinimumApplicationAddress);
    const uintptr_t max = reinterpret_cast<uintptr_t>(info.lpMaximumApplicationAddress);
    const uintptr_t limit = 0x70000000ULL;
    const auto try_alloc = [&](uintptr_t candidate) -> uintptr_t {
        if (candidate < min || candidate > max - size) return 0;
        void* memory = VirtualAlloc(reinterpret_cast<void*>(candidate), size,
                                    MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        return memory ? reinterpret_cast<uintptr_t>(memory) : 0;
    };
    for (int direction = 1; direction >= -1; direction -= 2) {
        uintptr_t cursor = target;
        for (int step = 0; step < 4096; ++step) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (!VirtualQuery(reinterpret_cast<LPCVOID>(cursor), &mbi, sizeof(mbi))) break;
            const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
            const uintptr_t end = base + mbi.RegionSize;
            if (mbi.State == MEM_FREE && end - base >= size) {
                const uintptr_t candidate =
                    direction > 0 ? ((base + granularity - 1) & ~(granularity - 1))
                                  : ((end - size) & ~(granularity - 1));
                const uintptr_t distance =
                    candidate > target ? candidate - target : target - candidate;
                if (candidate >= base && candidate + size <= end && distance <= limit) {
                    if (const uintptr_t hit = try_alloc(candidate)) return hit;
                }
            }
            if (direction > 0) {
                if (end <= cursor) break;
                cursor = end;
                if (cursor - target > limit) break;
            } else {
                if (base <= min) break;
                cursor = base - 1;
                if (target - cursor > limit) break;
            }
        }
    }
    void* memory = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    return memory ? reinterpret_cast<uintptr_t>(memory) : 0;
}

bool build_trampoline(uintptr_t target, uintptr_t trampoline, size_t& copied, std::string& error) {
    size_t target_offset = 0;
    size_t tramp_offset = 0;
    while (target_offset < kPatchSize) {
        const uint8_t* source = reinterpret_cast<const uint8_t*>(target + target_offset);
        Decoded decoded;
        if (!decode_instruction(source, 15, decoded)) {
            error = "cannot decode the prologue at +" + std::to_string(target_offset);
            return false;
        }
        if (tramp_offset + decoded.length + 16 > kTrampolineBytes) {
            error = "prologue is too long";
            return false;
        }
        const intptr_t shift = static_cast<intptr_t>(target + target_offset) -
                               static_cast<intptr_t>(trampoline + tramp_offset);
        if (decoded.rel8) {
            // A short branch cannot reach the trampoline: expand it to the
            // long form (7x -> 0F 8x rel32, EB -> E9 rel32). The loop forms
            // (E0-E3) have no long form, so the hook refuses the target.
            if (decoded.opcode < 0x70 || decoded.opcode > 0x7F) {
                if (decoded.opcode != 0xEB) {
                    error = "prologue has a short loop branch";
                    return false;
                }
            }
            int8_t rel = 0;
            std::memcpy(&rel, source + decoded.rel_offset, 1);
            const uintptr_t dest = target + target_offset + decoded.length +
                                   static_cast<intptr_t>(rel);
            const size_t prefix = decoded.opcode_offset;
            const size_t emitted = prefix + (decoded.opcode == 0xEB ? 5 : 6);
            if (tramp_offset + emitted + 16 > kTrampolineBytes) {
                error = "prologue is too long";
                return false;
            }
            std::memcpy(reinterpret_cast<void*>(trampoline + tramp_offset), source, prefix);
            uint8_t* out = reinterpret_cast<uint8_t*>(trampoline + tramp_offset + prefix);
            if (decoded.opcode == 0xEB) {
                out[0] = 0xE9;
            } else {
                out[0] = 0x0F;
                out[1] = static_cast<uint8_t>(0x80 + (decoded.opcode & 0x0F));
            }
            const size_t rel_at = prefix + (decoded.opcode == 0xEB ? 1 : 2);
            const intptr_t next = static_cast<intptr_t>(trampoline + tramp_offset + emitted);
            const intptr_t new_rel = static_cast<intptr_t>(dest) - next;
            if (new_rel < std::numeric_limits<int32_t>::min() ||
                new_rel > std::numeric_limits<int32_t>::max()) {
                error = "trampoline is too far for a relative branch";
                return false;
            }
            const int32_t value = static_cast<int32_t>(new_rel);
            std::memcpy(out + rel_at, &value, 4);
            target_offset += decoded.length;
            tramp_offset += emitted;
            continue;
        }
        std::memcpy(reinterpret_cast<void*>(trampoline + tramp_offset), source, decoded.length);
        if (decoded.rel32) {
            int32_t rel = 0;
            std::memcpy(&rel, source + decoded.rel_offset, 4);
            const intptr_t new_rel = static_cast<intptr_t>(rel) + shift;
            if (new_rel < std::numeric_limits<int32_t>::min() ||
                new_rel > std::numeric_limits<int32_t>::max()) {
                error = "trampoline is too far for a relative branch";
                return false;
            }
            const int32_t value = static_cast<int32_t>(new_rel);
            std::memcpy(reinterpret_cast<void*>(trampoline + tramp_offset + decoded.rel_offset),
                        &value, 4);
        } else if (decoded.rip_relative) {
            int32_t disp = 0;
            std::memcpy(&disp, source + decoded.disp_offset, 4);
            const intptr_t new_disp = static_cast<intptr_t>(disp) + shift;
            if (new_disp < std::numeric_limits<int32_t>::min() ||
                new_disp > std::numeric_limits<int32_t>::max()) {
                error = "trampoline is too far for a rip-relative operand";
                return false;
            }
            const int32_t value = static_cast<int32_t>(new_disp);
            std::memcpy(reinterpret_cast<void*>(trampoline + tramp_offset + decoded.disp_offset),
                        &value, 4);
        }
        target_offset += decoded.length;
        tramp_offset += decoded.length;
    }
    const uint8_t jump[6] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
    std::memcpy(reinterpret_cast<void*>(trampoline + tramp_offset), jump, sizeof(jump));
    const uintptr_t back = target + target_offset;
    std::memcpy(reinterpret_cast<void*>(trampoline + tramp_offset + 6), &back, 8);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(trampoline),
                          tramp_offset + 14);
    copied = target_offset;
    return true;
}

bool install_patch(uintptr_t target, void* detour, uint8_t* saved, uintptr_t& trampoline_out,
                   std::string& error) {
    std::memcpy(saved, reinterpret_cast<const void*>(target), kPatchSize);
    const uintptr_t trampoline = allocate_near(target, kTrampolineBytes);
    if (!trampoline) {
        error = "could not allocate a trampoline near the target";
        return false;
    }
    size_t copied = 0;
    if (!build_trampoline(target, trampoline, copied, error)) {
        VirtualFree(reinterpret_cast<void*>(trampoline), 0, MEM_RELEASE);
        return false;
    }
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(target), kPatchSize, PAGE_EXECUTE_READWRITE, &old)) {
        error = "VirtualProtect failed on the target";
        VirtualFree(reinterpret_cast<void*>(trampoline), 0, MEM_RELEASE);
        return false;
    }
    uint8_t jump[kPatchSize] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
    const uintptr_t to = reinterpret_cast<uintptr_t>(detour);
    std::memcpy(jump + 6, &to, 8);
    std::memcpy(reinterpret_cast<void*>(target), jump, kPatchSize);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(target), kPatchSize);
    DWORD ignored = 0;
    VirtualProtect(reinterpret_cast<void*>(target), kPatchSize, old, &ignored);
    trampoline_out = trampoline;
    return true;
}

void remove_patch(uintptr_t target, uintptr_t trampoline, const uint8_t* saved) {
    if (!target) return;
    DWORD old = 0;
    if (VirtualProtect(reinterpret_cast<void*>(target), kPatchSize, PAGE_EXECUTE_READWRITE, &old)) {
        std::memcpy(reinterpret_cast<void*>(target), saved, kPatchSize);
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(target), kPatchSize);
        DWORD ignored = 0;
        VirtualProtect(reinterpret_cast<void*>(target), kPatchSize, old, &ignored);
    }
    if (trampoline) VirtualFree(reinterpret_cast<void*>(trampoline), 0, MEM_RELEASE);
}

std::optional<uintptr_t> scan_executable(uintptr_t base, size_t size,
                                         const signature::Pattern& pattern) {
    if (!base || !size || pattern.bytes.empty()) return std::nullopt;
    uintptr_t cursor = base;
    const uintptr_t end = base + size;
    while (cursor < end) {
        MEMORY_BASIC_INFORMATION info{};
        if (!VirtualQuery(reinterpret_cast<LPCVOID>(cursor), &info, sizeof(info))) break;
        const uintptr_t region = reinterpret_cast<uintptr_t>(info.BaseAddress);
        const size_t length = info.RegionSize;
        if (executable(info.Protect) && region >= base && region + length <= end) {
            const auto* data = reinterpret_cast<const uint8_t*>(region);
            if (const auto hit = signature::find(data, length, pattern)) {
                return region + *hit;
            }
        }
        if (region + length <= cursor) break;
        cursor = region + length;
    }
    return std::nullopt;
}

} // namespace

uint64_t hash_bytes(const void* data, size_t size) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint64_t hash = kFnvOffset;
    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= kFnvPrime;
    }
    return hash;
}

size_t instruction_length(const uint8_t* code, size_t max) {
    Decoded decoded;
    if (!decode_instruction(code, max, decoded)) return 0;
    return decoded.length;
}

bool make_fingerprint(std::string_view name, std::string_view pattern, Fingerprint& out,
                      std::string& error) {
    error.clear();
    std::string compile_error;
    const auto compiled = signature::compile(pattern, compile_error);
    if (!compiled) {
        error = compile_error;
        return false;
    }
    out.name = std::string(name);
    out.pattern = std::string(pattern);
    out.hash = 0;
    out.fixed = 0;
    uint64_t hash = kFnvOffset;
    for (const int value : compiled->bytes) {
        if (value < 0) continue;
        hash ^= static_cast<uint8_t>(value);
        hash *= kFnvPrime;
        ++out.fixed;
    }
    out.hash = hash;
    return true;
}

bool hash_at(const Fingerprint& fingerprint, const uint8_t* bytes, size_t size, uint64_t& out) {
    std::string compile_error;
    const auto compiled = signature::compile(fingerprint.pattern, compile_error);
    if (!compiled || compiled->bytes.size() > size) return false;
    uint64_t hash = kFnvOffset;
    for (size_t i = 0; i < compiled->bytes.size(); ++i) {
        if (compiled->bytes[i] < 0) continue;
        hash ^= bytes[i];
        hash *= kFnvPrime;
    }
    out = hash;
    return true;
}

VmHook::~VmHook() { disarm(); }

int VmHook::arm(HMODULE module, const std::vector<HookSpec>& specs, std::string& error) {
    error.clear();
    disarm();
    if (!module) {
        error = "module is null";
        return 0;
    }
    MODULEINFO info{};
    if (!GetModuleInformation(GetCurrentProcess(), module, &info, sizeof(info))) {
        error = "GetModuleInformation failed";
        return 0;
    }
    const uintptr_t base = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
    const size_t size = info.SizeOfImage;
    int armed = 0;
    for (const auto& spec : specs) {
        HookResult result;
        result.name = spec.fingerprint.name;
        if (!spec.detour) {
            result.error = "no detour";
            results_.push_back(std::move(result));
            continue;
        }
        std::string compile_error;
        const auto pattern = signature::compile(spec.fingerprint.pattern, compile_error);
        if (!pattern) {
            result.error = "bad pattern: " + compile_error;
            results_.push_back(std::move(result));
            continue;
        }
        const auto hit = scan_executable(base, size, *pattern);
        if (!hit) {
            result.error = "pattern not found";
            results_.push_back(std::move(result));
            continue;
        }
        result.address = *hit;
        uint64_t hash = 0;
        if (!hash_at(spec.fingerprint, reinterpret_cast<const uint8_t*>(*hit),
                     pattern->bytes.size(), hash) ||
            hash != spec.fingerprint.hash) {
            result.error = "hash mismatch";
            results_.push_back(std::move(result));
            continue;
        }
        Patch patch;
        uintptr_t trampoline = 0;
        std::string patch_error;
        if (!install_patch(*hit, spec.detour, patch.saved, trampoline, patch_error)) {
            result.error = patch_error;
            results_.push_back(std::move(result));
            continue;
        }
        patch.target = *hit;
        patch.trampoline = trampoline;
        patch.armed = true;
        result.trampoline = trampoline;
        result.armed = true;
        patches_.push_back(patch);
        results_.push_back(std::move(result));
        ++armed;
    }
    armed_ = armed;
    if (armed == 0 && error.empty()) error = "no hook was armed";
    return armed;
}

void VmHook::disarm() {
    for (auto& patch : patches_) {
        if (patch.armed) remove_patch(patch.target, patch.trampoline, patch.saved);
    }
    patches_.clear();
    results_.clear();
    armed_ = 0;
}

void* VmHook::original(std::string_view name) const {
    for (const auto& result : results_) {
        if (result.armed && result.name == name) {
            return reinterpret_cast<void*>(result.trampoline);
        }
    }
    return nullptr;
}

// ---- Luau VM hooks ---------------------------------------------------------

namespace {

LuauHooks* g_luau = nullptr;

using LuauLoadFn = int (*)(void* L, const char* chunkname, const char* data, size_t size, int env);
using LuaResumeFn = int (*)(void* L, void* from, int nargs);
using LuaDThrowFn = void (*)(void* L, int errcode);

int detour_luau_load(void* L, const char* chunkname, const char* data, size_t size, int env) {
    LuauHooks* hooks = g_luau;
    if (!hooks) return 0;
    hooks->note_load(chunkname, size);
    const auto original = reinterpret_cast<LuauLoadFn>(hooks->original("luau_load"));
    return original ? original(L, chunkname, data, size, env) : 0;
}

int detour_lua_resume(void* L, void* from, int nargs) {
    LuauHooks* hooks = g_luau;
    if (!hooks) return 0;
    hooks->note_resume();
    const auto original = reinterpret_cast<LuaResumeFn>(hooks->original("lua_resume"));
    return original ? original(L, from, nargs) : 0;
}

void detour_luaD_throw(void* L, int errcode) {
    LuauHooks* hooks = g_luau;
    if (!hooks) return;
    hooks->note_throw(errcode);
    const auto original = reinterpret_cast<LuaDThrowFn>(hooks->original("luaD_throw"));
    if (original) original(L, errcode);
}

} // namespace

std::vector<Fingerprint> default_fingerprints() {
    // Patterns come from public executor sources and the Luau 0.750 source
    // build; no RVA is stored. The scanner reports a target as not found when
    // the live build differs, and the hash check refuses a wrong hit.
    struct Entry {
        const char* name;
        const char* pattern;
    };
    static const Entry entries[] = {
        {"luau_load",
         "48 89 5C 24 ? 48 89 4C 24 ? 55 56 57 41 54 41 55 41 56 41 57 48 81 EC ? ? ? ? "
         "49 8B E9 4D 8B F0 48 8B FA 4C 8B F9 45 0F B6 28 44 88 6C 24 ? BE ? ? ? ? 45 84 ED "
         "75 4C 48 C7 C3 ? ? ? ? 48 FF C3 80 3C 1A 00 75 F7 4C 8B CB 4C 8B C7 BA ? ? ? ? "
         "48 8D 8C 24 ? ? ? ? E8 ? ? ? ? 49 8D 4E ? 44 8D 4D ? 48 89 4C 24 ? 4C 8B C0 48 8D "
         "15 ? ? ? ? 49 8B CF E8 ? ? ? ? E9 01 0E 00 00 41 8D 45 ? 3C 03 0F 87 A8 0D 00 00 "
         "48 8B 69 ? 48 89 6C 24 ? 48 8B 45 ? 48 39 45 48 72 12"},
        {"lua_resume",
         "48 89 74 24 ? 57 48 83 EC ? 49 63 F0 48 8B F9 44 8B C6 E8 ? ? ? ? 85 C0 75 ?"},
        {"luaD_throw",
         "48 83 EC ? 44 8B C2 48 8B D1 48 8D 4C 24 ? E8 ? ? ? ? 48 8D 15 ? ? ? ? 48 8D 4C "
         "24 ? E8 ? ? ? ?"},
    };
    std::vector<Fingerprint> out;
    for (const auto& entry : entries) {
        Fingerprint fingerprint;
        std::string error;
        if (make_fingerprint(entry.name, entry.pattern, fingerprint, error)) {
            out.push_back(std::move(fingerprint));
        }
    }
    return out;
}

bool fingerprints_from_json(std::string_view text, std::vector<Fingerprint>& out,
                            std::string& error) {
    error.clear();
    out.clear();
    std::string parse_error;
    const auto root = json::parse(text, parse_error);
    if (!root || !root->is_object()) {
        error = "invalid signature file: " + parse_error;
        return false;
    }
    const auto* hooks = root->find("vm_hooks");
    if (!hooks || !hooks->is_array()) return false;
    for (const auto& entry : hooks->items()) {
        if (!entry.is_object()) continue;
        const auto* name = entry.find("name");
        const auto* pattern = entry.find("pattern");
        if (!name || !name->is_string() || !pattern || !pattern->is_string()) continue;
        Fingerprint fingerprint;
        std::string compile_error;
        if (!make_fingerprint(name->as_string(), pattern->as_string(), fingerprint, compile_error)) {
            error = "vm_hooks entry '" + name->as_string() + "': " + compile_error;
            return false;
        }
        out.push_back(std::move(fingerprint));
    }
    return !out.empty();
}

LuauHooks::LuauHooks() = default;

LuauHooks::~LuauHooks() { disarm(); }

int LuauHooks::arm(HMODULE module, const std::vector<Fingerprint>& fingerprints,
                   std::string& error) {
    disarm();
    std::vector<HookSpec> specs;
    for (const auto& fingerprint : fingerprints) {
        HookSpec spec;
        spec.fingerprint = fingerprint;
        if (fingerprint.name == "luau_load") {
            spec.detour = reinterpret_cast<void*>(&detour_luau_load);
        } else if (fingerprint.name == "lua_resume") {
            spec.detour = reinterpret_cast<void*>(&detour_lua_resume);
        } else if (fingerprint.name == "luaD_throw") {
            spec.detour = reinterpret_cast<void*>(&detour_luaD_throw);
        } else {
            continue;
        }
        specs.push_back(std::move(spec));
    }
    g_luau = this;
    const int armed = hook_.arm(module, specs, error);
    if (armed == 0) g_luau = nullptr;
    return armed;
}

void LuauHooks::disarm() {
    hook_.disarm();
    if (g_luau == this) g_luau = nullptr;
}

void LuauHooks::set_callbacks(LoadCallback on_load, ResumeCallback on_resume,
                              ThrowCallback on_throw) {
    std::lock_guard lock(mutex_);
    on_load_ = std::move(on_load);
    on_resume_ = std::move(on_resume);
    on_throw_ = std::move(on_throw);
}

Stats LuauHooks::stats() const {
    std::lock_guard lock(mutex_);
    return stats_;
}

void LuauHooks::note_load(const char* chunk, size_t size) {
    LoadCallback callback;
    {
        std::lock_guard lock(mutex_);
        ++stats_.luau_load_calls;
        stats_.last_script_size = size;
        stats_.last_chunk = chunk ? chunk : "";
        callback = on_load_;
    }
    if (callback) callback(chunk, size);
}

void LuauHooks::note_resume() {
    ResumeCallback callback;
    {
        std::lock_guard lock(mutex_);
        ++stats_.lua_resume_calls;
        callback = on_resume_;
    }
    if (callback) callback();
}

void LuauHooks::note_throw(int code) {
    ThrowCallback callback;
    {
        std::lock_guard lock(mutex_);
        ++stats_.luaD_throw_calls;
        stats_.last_error_code = code;
        callback = on_throw_;
    }
    if (callback) callback(code);
}

} // namespace cae::vmhook
