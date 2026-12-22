#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cae {

// Small static checks over a Luau script, run before F5 sends it. They are
// warnings, never errors: the script still runs, the console names the line.
struct LintFinding {
    int line = 0;
    std::string text;
};

struct LintResult {
    std::vector<LintFinding> findings;
    // True when the deprecated call is the only kind of finding on that line.
    int deprecated = 0;
    int long_line = 0;
};

constexpr int kLintMaxLineLength = 120;
constexpr size_t kLintMaxFindings = 20;

// Finds deprecated globals (wait, spawn, delay called as bare globals, not
// `task.wait` or `obj.wait`) and lines longer than kLintMaxLineLength.
// Comments and string literals are skipped so a mention in a comment is not a
// warning. Findings are capped at kLintMaxFindings, in source order.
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

} // namespace cae
