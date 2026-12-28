#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

namespace cae::vmhook {

// FNV-1a 64-bit hash of a byte range.
uint64_t hash_bytes(const void* data, size_t size);

// Length of one x86-64 instruction at `code` (up to `max` bytes). Returns 0
// when the opcode is not in the decoder table.
size_t instruction_length(const uint8_t* code, size_t max);

// A function fingerprint: an IDA-style pattern (hex bytes and '?' wildcards)
// and the hash of its fixed bytes. The scanner finds the pattern in the
// module's executable pages and checks the hash at the hit before it patches
// anything, so a stale or edited fingerprint never hooks a wrong address.
// No RVA is stored: the address always comes from the scan.
struct Fingerprint {
    std::string name;
    std::string pattern;
    uint64_t hash = 0;
    size_t fixed = 0;
};

// Compiles the pattern and computes its hash. Returns false with a reason
// when the pattern is empty or has a bad token.
bool make_fingerprint(std::string_view name, std::string_view pattern, Fingerprint& out,
                      std::string& error);

// Hashes the fixed bytes of the pattern at `bytes` (wildcards are skipped).
bool hash_at(const Fingerprint& fingerprint, const uint8_t* bytes, size_t size, uint64_t& out);

// One hook to arm: the fingerprint and the detour that replaces the target.
struct HookSpec {
    Fingerprint fingerprint;
    void* detour = nullptr;
};

// What happened to one fingerprint.
struct HookResult {
    std::string name;
    uintptr_t address = 0;   // 0 when the pattern was not found
    uintptr_t trampoline = 0;
    bool armed = false;
    std::string error;
};

// Inline hooks armed by hash scan. Each hook writes a 14-byte absolute jump
// at the target and builds a trampoline with the copied prologue, so the
// detour can call the original function. disarm() puts the original bytes
// back and frees the trampolines.
class VmHook {
public:
    VmHook() = default;
    ~VmHook();
    VmHook(const VmHook&) = delete;
    VmHook& operator=(const VmHook&) = delete;

    // Scans the module's executable pages for each fingerprint and installs an
    // inline detour. Returns the number of hooks armed. The first error is
    // copied into `error`; per-target results are in results().
    int arm(HMODULE module, const std::vector<HookSpec>& specs, std::string& error);
    // Restores every patched prologue and frees the trampolines.
    void disarm();
    bool armed() const { return armed_ > 0; }
    const std::vector<HookResult>& results() const { return results_; }
    // The original function for a hooked name (the trampoline), or nullptr.
    void* original(std::string_view name) const;

private:
    struct Patch {
        uintptr_t target = 0;
        uintptr_t trampoline = 0;
        uint8_t saved[14] = {};
        bool armed = false;
    };
    std::vector<Patch> patches_;
    std::vector<HookResult> results_;
    int armed_ = 0;
};

// ---- Luau VM hooks ---------------------------------------------------------

// What the hooks saw. Written from the game's threads, read by the engine.
struct Stats {
    uint64_t luau_load_calls = 0;
    uint64_t lua_resume_calls = 0;
    uint64_t luaD_throw_calls = 0;
    uint64_t last_script_size = 0;
    int last_error_code = 0;
    std::string last_chunk;
};

using LoadCallback = std::function<void(const char* chunk, size_t size)>;
using ResumeCallback = std::function<void()>;
using ThrowCallback = std::function<void(int code)>;

// The three fingerprints the core ships: luau_load, lua_resume and luaD_throw.
std::vector<Fingerprint> default_fingerprints();

// Reads {"vm_hooks":[{"name":"luau_load","pattern":"..."}]} from the
// signature file. Returns false when the file has no vm_hooks list.
bool fingerprints_from_json(std::string_view text, std::vector<Fingerprint>& out,
                            std::string& error);

// The three Luau entry points with their typed detours. Only one LuauHooks
// can be armed at a time: the detours are plain functions and find the
// instance through a file-static pointer.
class LuauHooks {
public:
    LuauHooks();
    ~LuauHooks();
    LuauHooks(const LuauHooks&) = delete;
    LuauHooks& operator=(const LuauHooks&) = delete;

    int arm(HMODULE module, const std::vector<Fingerprint>& fingerprints, std::string& error);
    void disarm();
    bool armed() const { return hook_.armed(); }
    const std::vector<HookResult>& results() const { return hook_.results(); }
    void* original(std::string_view name) const { return hook_.original(name); }
    void set_callbacks(LoadCallback on_load, ResumeCallback on_resume, ThrowCallback on_throw);
    Stats stats() const;

    // Called by the detours before the original function runs.
    void note_load(const char* chunk, size_t size);
    void note_resume();
    void note_throw(int code);

private:
    VmHook hook_;
    LoadCallback on_load_;
    ResumeCallback on_resume_;
    ThrowCallback on_throw_;
    mutable std::mutex mutex_;
    Stats stats_;
};

} // namespace cae::vmhook
