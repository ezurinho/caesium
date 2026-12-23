# Round 0.107.0 - Decompiler rewrite and clean sandbox exit

Date: 2026-12-23. Scope: fix the sandbox exit crash, make the Luau
decompiler produce readable source for real scripts, and add a test that runs
the sandbox command line hidden.

## Sources checked

1. **Luau VM bytecode loader** (`VM/src/lvmload.cpp` in the Luau source used by
   the build) - the serialized chunk format: header (version, type version,
   userdata remapping), string table, proto table with a size prefix per proto
   (version >= 12), child prototypes stored as function ids, debug names and
   local names stored as string ids, feedback vector slots, and the main proto
   id. This showed why `decompile(compilebytecode(src))` failed for chunks with
   strings, tables or child functions: the decoder read children inline and
   debug names as inline strings.
2. **Luau compiler debug levels** (`Compiler/src/Compiler.cpp`) - line info is
   emitted at `debugLevel >= 1`, but local variable debug info
   (`pushDebugLocal`) is only emitted at `debugLevel >= 2`. The sandbox used
   level 1, so the decompiler never saw local names. Level 2 keeps line info
   and local names, so `debug.getstack` still works and the decompiler can name
   parameters, locals and loop variables.
3. **Luau bytecode reference** (`Common/include/Luau/Bytecode.h`) - operand
   layouts used by the decompiler: comparison jumps are two-word instructions
   with the right register in the AUX word, `JUMPXEQK*` store the NOT flag in
   bit 31 and the constant index in the low 24 bits, `SETLIST` takes the table
   in A, source start in B, count + 1 in C and the first index in AUX,
   `NAMECALL` copies the source register into A + 1 for `self`, and `CALLFB`
   has the same A/B/C layout as `CALL`.
4. **sUNC documentation** <https://docs.sunc.io/> (decompile,
   getscriptbytecode, getscriptfromthread) - `decompile` is part of the
   documented executor surface; scripts call it on a function or bytecode
   string, so readable output matters for the sandbox and for any script that
   inspects another function.
5. **Community wishlists** (WeAreDevs forum thread
   <https://wearedevs.net/forum/t/36954>, Roblox DevForum script editor and
   decompiler threads, and the paid workspaces Wave <https://getwave.gg/>,
   Potassium <https://www.potassium.pro/>, Xeno <https://www.xeno.now/>) - the
   repeated asks are multi-instance, auto-execute, a script hub, tab recovery,
   console redirect, a complete decompiler, sUNC stubs, editor minimap and
   folding, bracket colors, Drawing API and an account manager. Caesium already
   has the script hub, tab recovery, console and sUNC stubs; this round fixes
   the decompiler and the sandbox crash, which were the two real bugs found
   while testing those features.

## What changed

- **Sandbox exit crash.** `Core::~Core()` in `src/sandbox/main.cpp` called
  `FreeLibrary(caesium-core.dll)` while the engine thread was still leaving
  `run()`. The code was unmapped under the thread and the process crashed with
  0xC0000005 on exit (reproduced with the 0.105.0 and 0.106.0 release zips).
  The module now stays loaded until the process exits. `CaesiumShutdown` in
  `src/core/exports.cpp` waits for the worker thread (up to 2 s) before
  closing its handle.
- **Local names.** `SandboxRuntime::run_chunk`, `compile_chunk`,
  `l_loadstring` and `native::compile_bytecode` now compile with
  `debugLevel = 2`. The decompiler reads the debug locals, declares parameters
  in the header, declares locals at their initializer, and names loop
  variables.
- **Control flow.** The decompiler tracks a block stack for `if`, `while`,
  `repeat` and `for` blocks, closes every block with `end` at the right pc and
  indents `else` and `end` at the block level. `repeat ... until` loops are
  found by a pre-scan of backward jumps whose exit test is the jump right
  before them. Comparison jumps read the right register from the AUX word and
  `JUMPXEQK*` read the NOT bit and constant index correctly.
- **Expressions and tables.** `NEWTABLE`, `DUPTABLE`, `SETLIST`, `SETTABLE`,
  `SETTABLEKS` and `SETTABLEN` fold into table literals; field writes print
  `t.c = 3` and `obj.Name`; `NAMECALL` sets the self register and `CALL`
  skips it so method calls print `obj:Fire(v)`; `CALLFB` is handled like
  `CALL`; multiple results print `local q, r = ...`; varargs print
  `select("#", ...)` and `return n, ...`; nested functions are re-indented
  under their parent.
- **Bytecode path.** `decodeProto` reads child prototypes as function ids and
  debug names as string ids; `protoFromVm` copies table constants (keys and
  values) and import names from the live VM. The disassembler prints a
  `locals:` line.
- **Tests.** `test-core-e2e` now has 2 tests. The protocol test gained checks
  for locals, tables, lists, repeat, methods, closures and calls, and the new
  `sandbox_cli_diagnose_exits_clean` runs `caesium-sandbox.exe --diagnose`
  hidden, waits for exit, checks exit code 0 and checks the JSON has `version`
  and `mode: sandbox`.
