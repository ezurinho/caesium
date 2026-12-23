# Round 0.111.0 - Decompiler fixes: conditions, loops, boolean values and tables

Date: 2026-12-23. Scope: the decompiler from 0.107.0 printed simple
straight-line code, but probe scripts showed wrong output for common Luau
patterns: `and`/`or` conditions, `break`/`continue`, method call chains,
if-expressions, comparison values (`local ok = a > 1 and b < 5`), repeat
chains, table constructors with dynamic fields, and the final function `end`
was missing. This round fixes those patterns in `src/core/luau_decompile.cpp`.

## Sources checked

1. **roblox/luau - `Common/include/Luau/Bytecode.h`** (the repo is pinned at
   tag 0.750 in `CMakeLists.txt`)
   <https://github.com/roblox/luau/blob/master/Common/include/Luau/Bytecode.h>.
   Op layouts used: `LOADB` A=register, B=value, C=jump offset (used to
   compile comparison results into booleans); `JUMPIFEQ/LE/LT/NOTEQ/NOTLE/NOTLT`
   A=register 1, D=jump offset, AUX=register 2; `JUMPXEQKNIL/KB/KN/KS` AUX
   holds the constant index in the low 24 bits and the NOT flag in bit 31;
   `JUMPIF/JUMPIFNOT` A=register, D=offset; `RETURN` B = number of values + 1
   (or 0 for multret), so B = 1 is a bare `return`; `FORGPREP` D lands on the
   `FORGLOOP` at the end of a generic for.
2. **roblox/luau - `Common/include/Luau/BytecodeUtils.h`**
   <https://github.com/roblox/luau/blob/master/Common/include/Luau/BytecodeUtils.h>.
   `getOpLength` returns 2 for the comparison jumps and the `*KS`/`GETIMPORT`/
   `NAMECALL`/`DUPTABLE` style ops because they carry an AUX word.
3. **roblox/luau - `VM/src/lvmexecute.cpp`** (LOADB case)
   <https://github.com/roblox/luau/blob/master/VM/src/lvmexecute.cpp>:
   `setbvalue(ra, b); pc += c;` - the skip count C is relative to the next
   instruction.
4. **roblox/luau - `Compiler/src/Compiler.cpp`** (condition and expression
   codegen) <https://github.com/roblox/luau/blob/master/Compiler/src/Compiler.cpp>.
   Read the jump shapes fixed below: `and`/`or` conditions emit jump chains
   that share the body or the end target; OR groups jump into the body and end
   with one skip jump; comparison values emit `JUMPIF* -> true;
   LOADB false skip 1; LOADB true`; `a and b or c` conditions start with a
   jump to the `c` check; `break` at the end of an if-then is a plain JUMP to
   the loop exit and `continue` is a plain JUMP to the FORNLOOP/FORGLOOP or
   the while back edge.
5. **Luau syntax reference** <https://luau.org/syntax#if-expression> and
   <https://luau.org/syntax#conditionals>: if-expressions (`if a then b else c`)
   and the `continue` statement, both used by the decompiler output.
6. **Executor feature lists** (Ionize <https://ionize.cc/features>, LinusWare
   <https://linusware.org/features>): a decompiler is a standard feature; one
   that returns wrong statements is worse than none, which is why this round is
   fixes only.

## What changed (`src/core/luau_decompile.cpp`)

- **Conditions.** `parseChain` now handles `and`/`or` chains of comparisons
  with constant operands loaded between the jumps (the pure loads are consumed
  into the condition state), OR groups whose closing jump is a positive
  comparison (`JUMPIFNOTEQ` to the end), negated terms (`if not a or not b`),
  `(a or b) and c` with the OR group parenthesised, and `(a and b) or c`
  (jump-if-not-a to the `c` check, jump-if-b to the body, then the `c` test).
- **break / continue.** A conditional jump to the loop exit prints
  `if cond then break end`; one to the loop back edge prints
  `if cond then continue end`. A plain JUMP to the loop exit or back edge
  prints `break` / `continue` (before, `if i == 3 then found = k break end`
  lost the break). Generic for blocks now end after `FORGLOOP` (before,
  `FORGLOOP` was treated as the end, so jumps to it printed `break` and the
  loop closed one instruction early).
- **return.** `RETURN` with B = 1 is a bare `return`; before, it printed
  `return <first register>`.
- **Method call chains.** `NAMECALL` records which register holds a method
  call, so `obj:A():B()` no longer passes `obj` twice; a string or literal base
  is parenthesised (`("value: %*"):format(x)`), which also makes the output
  valid Luau again.
- **Ternary / if-expressions and and-or values.** `local x = if a then b else c`
  prints `(if a then b else c)`, nested if-expressions recurse, and the else
  block is found from the then jump target instead of assuming one instruction.
  Comparison jumps can open the pattern too, so `{ count = (0 < b) and b or 0 }`
  folds.
- **Boolean results.** New `evalBoolResult` reads the `JUMPIF* -> true;
  LOADB false skip 1; LOADB true` shape: `local x = a > 1`, `return a == b`,
  `t.ok = a > 1 and b < 5`, `a > 1 and b < 5 and c == 3`, `a or (b < 5)`,
  `a and (b < 5)`, `not (a > 1)`. Before, every comparison value printed a
  broken empty `if`.
- **Short-circuit values.** `local x = a and f()`, `a or f()`,
  `return a and f()`, `print(a and b or "none")`, `(a and b or c) + 1`.
- **repeat ... until.** The until condition may use several jumps with
  constants loaded between them (`until a and b`, `until (n <= i) and (i < 0)`),
  and a while loop whose header jumps to the exit is no longer read as a repeat.
- **if-expression in assignments.** `local r = 0 if a then r = 5 end` prints the
  `if` again instead of `r = (a and a)`.
- **Table constructors with dynamic fields.** `DUPTABLE` plus `SETTABLE` now
  keep collecting into the literal (`{ enabled = true, name = (a or "default"),
  count = ((0 < b) and b or 0) }`); tables are flushed before real control
  flow instead of before every conditional jump (which are often value
  expressions like `a or "default"`).
- **Function end.** Every decompiled function now ends with `end`, so
  `loadstring(decompile(fn))` compiles; child closures still print one `end`.

## Tests

- `test-core-e2e`: new `decomp3` block with 25 checks: clean conditions
  (`if a and b then`, `if a or b then`, `if (a == 1) and (b == 2) then`,
  `if (a == 1) or (b == 2) then`, `if (a and b) or c then`, `while a and b do`),
  break and continue (`if (i == 3) then break end`,
  `if (i == 2) then continue end`, `until (i == n) or (10 < i)`,
  `until (n <= i) and (i < 0)`), method chain
  (`obj:FindFirstChild("A"):GetChildren()`), if-expressions
  (`local x = (if a then b else c)`,
  `(if a then b else (if c then 1 else 2))`), and/or values
  (`return (a and b or c)`, `return (a and f())`, `return (a or (b or c))`),
  comparison values (`local ok = (1 < a) and (b < 5)`,
  `local ok = (1 < a) or (b < 5)`,
  `local ok = (1 < a) and (b < 5) and (c == 3)`), assignment in an if
  (`if a then` + `r = 5`, and not `a = (a and a)`), the table literal with
  dynamic fields, the generic for with a break, the guard
  (`if not player or not player.Character then` + bare `return`), nested loops
  with break, and a string method call. A loop checks that all 25 decompiled
  functions compile with `loadstring`.
- `test-common` 56/56, `test-core-e2e` 2/2, `test-portable` 53/53,
  `test-ui` 167/167, `test-inject` 35/35 (rerun after the local Roblox
  process test), `test-update` 3/3, ctest 6/6.
- 408 hidden renders at six sizes, 0 failures (UI unchanged).
- Probe scripts: 109 functions covering conditions, loops, values, tables and
  realistic Roblox-style helpers; all decompiled outputs compile with
  `loadstring`.

## What is still unproven

- The decompiler is still a pattern matcher over bytecode, not a full
  compiler-grade reconstruction. Exotic shapes (mixed `(a and b) or (c and d)`
  with function calls, `goto`, generic for over unusual iterators) may still
  print approximated code.
- No live Roblox client was decompiled this round; probes run in the sandbox
  with the same Luau compiler (0.750).
