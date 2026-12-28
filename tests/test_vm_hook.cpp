#include "harness.hpp"

#include "core/vm_hook.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace cae::vmhook;

namespace {

volatile int g_calls = 0;
volatile int g_last_first = 0;
volatile int g_last_count = 0;
volatile int g_bias = 0;
VmHook* g_test_hook = nullptr;

using SumFn = int (*)(const int* values, int count);

int detour_sum(const int* values, int count) {
    ++g_calls;
    g_last_first = values ? values[0] : 0;
    g_last_count = count;
    const auto original = reinterpret_cast<SumFn>(g_test_hook->original("sum"));
    return original ? original(values, count) : -1;
}

std::string pattern_from(const uint8_t* bytes, size_t count) {
    std::string pattern;
    char token[4] = {};
    for (size_t i = 0; i < count; ++i) {
        std::snprintf(token, sizeof(token), "%02X", bytes[i]);
        if (i) pattern += ' ';
        pattern += token;
    }
    return pattern;
}

} // namespace

extern "C" __declspec(noinline) int vmhook_test_sum(const int* values, int count) {
    int total = g_bias;
    for (int i = 0; i < count; ++i) {
        total += values[i] * 3 + 1;
    }
    return total;
}

TEST(vmhook_hashes_and_compiles_fingerprints) {
    const uint8_t bytes[4] = {0x48, 0x89, 0x5C, 0x24};
    const uint64_t hash = hash_bytes(bytes, sizeof(bytes));
    CHECK(hash != 0);
    CHECK(hash == hash_bytes(bytes, sizeof(bytes)));

    Fingerprint fingerprint;
    std::string error;
    CHECK(make_fingerprint("load", "48 89 5C 24 ? 55", fingerprint, error));
    CHECK(fingerprint.name == "load");
    CHECK(fingerprint.fixed == 5);
    CHECK(fingerprint.hash != 0);

    uint64_t at = 0;
    const uint8_t code[6] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x55};
    CHECK(hash_at(fingerprint, code, sizeof(code), at));
    CHECK(at == fingerprint.hash);

    const uint8_t other[6] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x56};
    CHECK(hash_at(fingerprint, other, sizeof(other), at));
    CHECK(at != fingerprint.hash);

    Fingerprint bad;
    CHECK(!make_fingerprint("bad", "48 ZZ", bad, error));
    CHECK(!error.empty());
}

TEST(vmhook_decodes_common_prologues) {
    const uint8_t mov_rsp_rbx[] = {0x48, 0x89, 0x5C, 0x24, 0x08};
    CHECK(instruction_length(mov_rsp_rbx, sizeof(mov_rsp_rbx)) == 5);
    const uint8_t push_rbp[] = {0x55};
    CHECK(instruction_length(push_rbp, sizeof(push_rbp)) == 1);
    const uint8_t push_r15[] = {0x41, 0x57};
    CHECK(instruction_length(push_r15, sizeof(push_r15)) == 2);
    const uint8_t sub_rsp_20[] = {0x48, 0x83, 0xEC, 0x20};
    CHECK(instruction_length(sub_rsp_20, sizeof(sub_rsp_20)) == 4);
    const uint8_t sub_rsp_88[] = {0x48, 0x81, 0xEC, 0x88, 0x00, 0x00, 0x00};
    CHECK(instruction_length(sub_rsp_88, sizeof(sub_rsp_88)) == 7);
    const uint8_t call_rel[] = {0xE8, 0x01, 0x02, 0x03, 0x04};
    CHECK(instruction_length(call_rel, sizeof(call_rel)) == 5);
    const uint8_t mov_rip[] = {0x48, 0x8B, 0x05, 0x10, 0x00, 0x00, 0x00};
    CHECK(instruction_length(mov_rip, sizeof(mov_rip)) == 7);
    const uint8_t jmp_rip[] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
    CHECK(instruction_length(jmp_rip, sizeof(jmp_rip)) == 6);
    const uint8_t je_rel32[] = {0x0F, 0x84, 0x10, 0x00, 0x00, 0x00};
    CHECK(instruction_length(je_rel32, sizeof(je_rel32)) == 6);
    const uint8_t je_rel8[] = {0x74, 0x05};
    CHECK(instruction_length(je_rel8, sizeof(je_rel8)) == 2);
    const uint8_t lea_rip[] = {0x48, 0x8D, 0x0D, 0x10, 0x00, 0x00, 0x00};
    CHECK(instruction_length(lea_rip, sizeof(lea_rip)) == 7);
    const uint8_t mov_r10[] = {0x4C, 0x8B, 0x51, 0x18};
    CHECK(instruction_length(mov_r10, sizeof(mov_r10)) == 4);
    const uint8_t movsxd[] = {0x49, 0x63, 0xF0};
    CHECK(instruction_length(movsxd, sizeof(movsxd)) == 3);
    const uint8_t ret[] = {0xC3};
    CHECK(instruction_length(ret, sizeof(ret)) == 1);
    const uint8_t int3[] = {0xCC};
    CHECK(instruction_length(int3, sizeof(int3)) == 1);
    const uint8_t nop6[] = {0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00};
    CHECK(instruction_length(nop6, sizeof(nop6)) == 6);
    const uint8_t movss_rip[] = {0xF3, 0x0F, 0x10, 0x05, 0x10, 0x00, 0x00, 0x00};
    CHECK(instruction_length(movss_rip, sizeof(movss_rip)) == 8);
    const uint8_t mov_rax_imm64[] = {0x48, 0xB8, 0x01, 0x02, 0x03, 0x04,
                                     0x05, 0x06, 0x07, 0x08};
    CHECK(instruction_length(mov_rax_imm64, sizeof(mov_rax_imm64)) == 10);
    const uint8_t unknown[] = {0x06};
    CHECK(instruction_length(unknown, sizeof(unknown)) == 0);
}

TEST(vmhook_arms_a_hash_hook_and_restores_the_prologue) {
    const auto* target = reinterpret_cast<const uint8_t*>(&vmhook_test_sum);
    const int values[3] = {2, 4, 6};
    const int expected = vmhook_test_sum(values, 3);

    Fingerprint fingerprint;
    std::string error;
    CHECK(make_fingerprint("sum", pattern_from(target, 24), fingerprint, error));

    VmHook hook;
    g_test_hook = &hook;
    g_calls = 0;
    HookSpec spec;
    spec.fingerprint = fingerprint;
    spec.detour = reinterpret_cast<void*>(&detour_sum);
    const int armed = hook.arm(GetModuleHandleW(nullptr), {spec}, error);
    CHECK(armed == 1);
    CHECK(hook.armed());
    CHECK(hook.results().size() == 1);
    if (!hook.results().empty()) {
        CHECK(hook.results()[0].armed);
        CHECK(hook.results()[0].address == reinterpret_cast<uintptr_t>(target));
        CHECK(hook.results()[0].error.empty());
    }
    CHECK(hook.original("sum") != nullptr);
    CHECK(hook.original("missing") == nullptr);
    CHECK(target[0] == 0xFF && target[1] == 0x25);

    const int got = vmhook_test_sum(values, 3);
    CHECK(got == expected);
    CHECK(g_calls == 1);
    CHECK(g_last_first == 2);
    CHECK(g_last_count == 3);

    hook.disarm();
    CHECK(!hook.armed());
    CHECK(hook.results().empty());
    CHECK(target[0] != 0xFF);
    const int after = vmhook_test_sum(values, 3);
    CHECK(after == expected);
    CHECK(g_calls == 1);
    g_test_hook = nullptr;
}

TEST(vmhook_refuses_a_wrong_hash) {
    const auto* target = reinterpret_cast<const uint8_t*>(&vmhook_test_sum);
    Fingerprint fingerprint;
    std::string error;
    CHECK(make_fingerprint("sum", pattern_from(target, 16), fingerprint, error));
    fingerprint.hash ^= 0x1234ULL;

    VmHook hook;
    HookSpec spec;
    spec.fingerprint = fingerprint;
    spec.detour = reinterpret_cast<void*>(&detour_sum);
    const int armed = hook.arm(GetModuleHandleW(nullptr), {spec}, error);
    CHECK(armed == 0);
    CHECK(!hook.armed());
    CHECK(hook.results().size() == 1);
    if (!hook.results().empty()) {
        CHECK(!hook.results()[0].armed);
        CHECK(hook.results()[0].error == "hash mismatch");
    }
    CHECK(target[0] != 0xFF);
}

TEST(vmhook_reports_a_missing_pattern_and_a_bad_module) {
    Fingerprint fingerprint;
    std::string error;
    CHECK(make_fingerprint("ghost", "DE AD BE EF 13 37 42 99", fingerprint, error));
    VmHook hook;
    HookSpec spec;
    spec.fingerprint = fingerprint;
    spec.detour = reinterpret_cast<void*>(&detour_sum);
    const int armed = hook.arm(GetModuleHandleW(nullptr), {spec}, error);
    CHECK(armed == 0);
    CHECK(hook.results().size() == 1);
    if (!hook.results().empty()) {
        CHECK(!hook.results()[0].armed);
        CHECK(hook.results()[0].error == "pattern not found");
    }

    std::string module_error;
    CHECK(hook.arm(nullptr, {spec}, module_error) == 0);
    CHECK(!module_error.empty());
}

TEST(vmhook_ships_three_default_fingerprints) {
    const auto fingerprints = default_fingerprints();
    CHECK(fingerprints.size() == 3);
    bool has_load = false;
    bool has_resume = false;
    bool has_throw = false;
    for (const auto& fingerprint : fingerprints) {
        CHECK(fingerprint.hash != 0);
        CHECK(fingerprint.fixed > 8);
        if (fingerprint.name == "luau_load") has_load = true;
        if (fingerprint.name == "lua_resume") has_resume = true;
        if (fingerprint.name == "luaD_throw") has_throw = true;
    }
    CHECK(has_load);
    CHECK(has_resume);
    CHECK(has_throw);

    std::vector<Fingerprint> parsed;
    std::string error;
    const std::string text =
        R"({"schema":1,"vm_hooks":[{"name":"luau_load","pattern":"48 89 5C 24 ? 55"}]})";
    CHECK(fingerprints_from_json(text, parsed, error));
    CHECK(parsed.size() == 1);
    if (!parsed.empty()) CHECK(parsed[0].name == "luau_load");

    std::vector<Fingerprint> none;
    CHECK(!fingerprints_from_json(R"({"schema":1,"symbols":[]})", none, error));
    CHECK(none.empty());
}
