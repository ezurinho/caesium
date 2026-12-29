#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cae {

// What kind of check reported one finding. The problems view uses it to
// decide which rows get a quick fix and the editor uses the span to draw the
// underline.
enum class LintKind {
    Deprecated, LongLine, UnusedLocal, Unreachable, BuiltinWrite,
    LocalShadow, DuplicateLocal, DuplicateCondition, MisleadingAndOr,
    ForRange, Unbalanced, ComparisonPrecedence, ImportUnused, PlaceholderRead,
    DeprecatedGlobal, GlobalUsedAsLocal, UnknownType, TableLiteral, UninitializedLocal,
    UnknownGlobal, SameLineStatement, MultiLineStatement, DuplicateFunction,
    CommentDirective, IntegerParsing, ImplicitReturn, TableOperations, FormatString,
    UnknownMember, UnknownEnum, DotMethodCall, DeprecatedApi, ReadOnlyWrite
};

// Small static checks over a Luau script, run before F5 sends it. They are
// warnings, never errors: the script still runs, the console names the line.
struct LintFinding {
    int line = 0;
    std::string text;
    LintKind kind = LintKind::Deprecated;
    // Where the finding sits on the line, for the editor underline: byte
    // column (0-based) and byte length. Length 0 means the whole line.
    int column = 0;
    int length = 0;
    // The name the check points at (wait, spare, math); empty when there is
    // none. Quick fixes and the underline use it.
    std::string token;
    // Closest API name for an unknown member, enum, item or class; empty when
    // there is none. A case-only match gets a quick fix.
    std::string suggestion;
};

struct LintResult {
    std::vector<LintFinding> findings;
    // Counts per check, over the whole script: findings are capped, the
    // totals are not.
    int deprecated = 0;
    int long_line = 0;
    int unused = 0;
    int unreachable = 0;
    int builtin_write = 0;
    int shadow = 0;
    int duplicate_local = 0;
    int duplicate_condition = 0;
    int misleading_and_or = 0;
    int for_range = 0;
    int unbalanced = 0;
    int comparison_precedence = 0;
    int import_unused = 0;
    int placeholder_read = 0;
    int deprecated_global = 0;
    int global_local = 0;
    int unknown_type = 0;
    int table_literal = 0;
    int uninitialized = 0;
    int unknown_global = 0;
    int same_line_statement = 0;
    int multiline_statement = 0;
    int duplicate_function = 0;
    int comment_directive = 0;
    int integer_parsing = 0;
    int implicit_return = 0;
    int table_operations = 0;
    int format_string = 0;
    int unknown_member = 0;
    int unknown_enum = 0;
    int dot_method_call = 0;
    int deprecated_api = 0;
    int read_only_write = 0;
};

constexpr int kLintMaxLineLength = 120;
constexpr size_t kLintMaxFindings = 20;

// Finds deprecated globals (wait, spawn, delay called as bare globals, not
// `task.wait` or `obj.wait`), lines longer than kLintMaxLineLength, locals and
// local functions that are never used (names starting with `_` stay quiet),
// code after a `return` or `break` that can never run, and built-in globals
// (math, string, table, ...) that a plain assignment overwrites. Comments and
// string literals are skipped so a mention in a comment is not a warning.
// Also flags common Luau mistakes: a local that shadows another local in the
// same function, the same name twice in one declaration, a repeated condition
// in an if/elseif chain, `and false or` / `and nil or`, a numeric for loop
// that never runs or runs once, a local or plain assignment with a different
// number of names and values (calls and `...` on the right stay quiet), and
// `not X == Y` or a chained comparison without parentheses.
// Also checks the script against the bundled Roblox API dump: an unknown
// member on a known class (strict for `:` calls and property writes, near
// misses only for reads because `inst.Foo` may be a child), an unknown enum
// or enum item, a method called with `.` instead of `:`, deprecated members
// and enum items, and writes to read-only properties (`part.Mass = 10`).
// Suggestions name the closest API name; a case-only match gets a quick fix.
// Findings are capped at kLintMaxFindings, in source order.
LintResult lint_luau(std::string_view source);

// "line 3: wait() is deprecated; use task.wait()" for one finding.
std::string lint_message(const LintFinding& finding);

// Outcome of the quick fix: the rewritten script and how many calls changed.
struct FixResult {
    bool changed = false;
    int count = 0;
    std::string text;
};

// Rewrites every deprecated bare global call the linter reports:
// wait( -> task.wait(, spawn( -> task.spawn(, delay( -> task.delay(.
// Comments, strings, members and definitions stay untouched. The count
// matches lint_luau(...).deprecated.
FixResult fix_deprecated(std::string_view source);

// Quick fix for an unused local or local function: renames the declaration on
// that line to `_name` (Luau's convention for an intentional unused name).
// Only the declaration is renamed; the name was unused, so nothing else
// changes. Nothing happens when the line declares no such name or the name
// already starts with `_`.
FixResult fix_unused_name(std::string_view source, int line, std::string_view name);

// Quick fix for `not X == Y` (any comparison operator): wraps the comparison
// in parentheses so it reads `not (X == Y)`. `line` is 1-based and `column`
// is the 0-based byte column of the `not` token. Nothing happens when the
// token is not there or the comparison is already wrapped.
FixResult fix_comparison_precedence(std::string_view source, int line, int column);

// Quick fix for a chained comparison like `a == b == c`: wraps the left
// comparison in parentheses so it reads `(a == b) == c`. `line` is 1-based
// and `column` is the 0-based byte column of the second comparison operator.
// Nothing happens when the token is not there or the left side is empty.
FixResult fix_chained_comparison(std::string_view source, int line, int column);

// Quick fix for `a and false or b` / `a and nil or b`: the whole expression
// always picks the value after `or`, so the dead `X and false or` prefix is
// removed when the left side has no call. `line` is 1-based and `column` is
// the 0-based byte column of the `false` or `nil` token.
FixResult fix_misleading_and_or(std::string_view source, int line, int column);

// True when fix_misleading_and_or would change the script.
bool misleading_and_or_fixable(std::string_view source, int line, int column);

// Quick fix for a duplicate `elseif` condition: removes the whole branch that
// can never run. `line` is 1-based and `column` is the 0-based byte column of
// the first token of the duplicate condition.
FixResult fix_duplicate_condition(std::string_view source, int line, int column);

// Quick fix for a same-line statement: moves the second statement to its own
// line with the indentation of the block it sits in. `line` is 1-based and
// `column` is the 0-based byte column of the second statement.
FixResult fix_same_line_statement(std::string_view source, int line, int column);

// Quick fix for the TableOperations rows that have a safe rewrite:
// `table.insert(t, #t + 1, v)` -> `table.insert(t, v)` and an index 0
// argument becomes 1. `token` is the finding token (insert-append,
// insert-zero, remove-zero, move-zero, move-zero-to).
FixResult fix_table_operation(std::string_view source, int line, int column,
                              std::string_view token);

// Quick fix for the API lints: replaces the byte span at `line` (1-based),
// `column` (0-based) and `length` with `replacement`. Used for a case-only
// API name (`part.anchored` -> `part.Anchored`, `Enum.Material.plastic` ->
// `Enum.Material.Plastic`, `Instance.new("part")` -> `Instance.new("Part")`)
// and for a method called with `.` instead of `:` (`.` -> `:`). Nothing
// happens when the span is out of range or already holds `replacement`.
FixResult fix_replace_span(std::string_view source, int line, int column, int length,
                           std::string_view replacement);

// Replacement text for an API quick fix: the suggestion itself, or the
// suggestion inside the same quote when the finding points at a string
// literal (`Instance.new("part")`, `Enum.Material:FromName("plstic")`,
// `GetPropertyChangedSignal("anchored")`). Empty when there is no suggestion.
std::string api_fix_text(std::string_view source, const LintFinding& finding);

} // namespace cae
