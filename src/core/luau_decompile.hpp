#pragma once

#include <string>
#include <string_view>

namespace cae::luau_dec {

// Human-readable listing of a Luau bytecode chunk (opcode, operands, constants).
std::string disassemble(const std::string& bytecode);
// Luau source reconstructed from the bytecode chunk.
std::string decompile(const std::string& bytecode);
// Same two operations on a live Luau prototype (a function in the VM).
struct Proto;
std::string disassemble_proto(const void* proto);
std::string decompile_proto(const void* proto);

} // namespace cae::luau_dec
